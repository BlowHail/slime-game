#include "SlimeVolumeComponent.h"
#include "ZMPlayerCharacter.h"
#include "Components/CapsuleComponent.h"
#include "SlimeFieldBlur.h"
#include "NiagaraComponent.h"
#include "NiagaraSystem.h"
#include "NiagaraDataInterfaceRenderTargetVolume.h"
#include "Engine/TextureRenderTargetVolume.h"
#include "Components/StaticMeshComponent.h"
#include "Components/DecalComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"
#include "Engine/Engine.h"
#include "Engine/Font.h"
#include "EngineUtils.h"
#include "GameFramework/HUD.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "InputCoreTypes.h"
#include "SceneViewExtension.h"
#include "RenderingThread.h"
#include "RenderGraphBuilder.h"

#include "DynamicRHI.h"
#include "NiagaraGPUProfilerInterface.h"

// Runs a 3-pass separable 3D Gaussian blur on the slime density volume right after
// Niagara populates it and right before deferred decals & translucency sample it.
class FSlimeFieldBlurViewExtension : public FSceneViewExtensionBase
{
public:
    FSlimeFieldBlurViewExtension(const FAutoRegister& AutoRegister, UWorld* InWorld)
        : FSceneViewExtensionBase(AutoRegister)
        , TargetWorld(InWorld)
    {}

    struct FBlurParams
    {
        FTextureRHIRef SrcRHI;
        FTextureRHIRef DstRHI;
        FIntVector Dim = FIntVector::ZeroValue;
        float Sigma = 0.f;
        int32 Passes = 0;
        bool bActive = false;
    };

    void UpdateParams_GameThread(const FBlurParams& NewParams)
    {
        TSharedRef<FSlimeFieldBlurViewExtension, ESPMode::ThreadSafe> Self = StaticCastSharedRef<FSlimeFieldBlurViewExtension>(AsShared());
        ENQUEUE_RENDER_COMMAND(UpdateSlimeBlurParams)(
            [Self, NewParams](FRHICommandListImmediate&)
            {
                Self->Params = NewParams;
            });
    }

    virtual void SetupViewFamily(FSceneViewFamily& InViewFamily) override {}
    virtual void SetupView(FSceneViewFamily& InViewFamily, FSceneView& InView) override {}
    virtual void BeginRenderViewFamily(FSceneViewFamily& InViewFamily) override {}

    virtual bool IsActiveThisFrame_Internal(const FSceneViewExtensionContext& Context) const override
    {
        return Context.GetWorld() == TargetWorld.Get();
    }

    virtual void PreRenderBasePass_RenderThread(FRDGBuilder& GraphBuilder, bool bDepthBufferIsPopulated) override
    {
        if (!Params.bActive || Params.Passes <= 0 || Params.Sigma <= 0.05f)
        {
            return;
        }
        if (!Params.SrcRHI.IsValid() || !Params.DstRHI.IsValid())
        {
            return;
        }
        if (LastBlurredFrame == GFrameNumberRenderThread)
        {
            return;
        }
        LastBlurredFrame = GFrameNumberRenderThread;
        SlimeFieldBlur::DispatchBlur3D(
            GraphBuilder,
            Params.SrcRHI,
            Params.DstRHI,
            Params.Dim,
            Params.Sigma,
            Params.Passes);
    }

private:
    TWeakObjectPtr<UWorld> TargetWorld;
    FBlurParams Params;
    uint32 LastBlurredFrame = TNumericLimits<uint32>::Max();
};

// Subscribe only on request. Dispatch events exclude mesh draws and scene passes.
struct FSlimeGpuSample
{
    double Milliseconds = 0.;
    double LastResultTime = 0.;
#if WITH_NIAGARA_GPU_PROFILER && !UE_BUILD_SHIPPING
    FNiagaraGpuProfilerListener Listener;
    explicit FSlimeGpuSample(UNiagaraComponent* Component)
    {
        Listener.SetHandler([this, Owner = TWeakObjectPtr<UNiagaraComponent>(Component)](const FNiagaraGpuFrameResultsPtr& Frame)
        {
            if (!Frame || !Owner.IsValid()) return;
            double TotalUs = 0.;
            for (const auto& Event : Frame->DispatchResults)
            {
                if (Event.OwnerComponent.Get() == Owner.Get()) TotalUs += Event.DurationMicroseconds;
            }
            if (TotalUs <= 0.) return;
            const double Ms = TotalUs * 0.001;
            Milliseconds = LastResultTime > 0. ? FMath::Lerp(Milliseconds, Ms, 0.08) : Ms;
            LastResultTime = FPlatformTime::Seconds();
        });
        Listener.SetEnabled(true);
    }
#endif
};

void USlimeVolumeComponent::UpdateDebugTiming()
{
#if !UE_BUILD_SHIPPING
    if (!bShowDebugPanel)
    {
        GpuSample.Reset();
        LastSampleTime = 0.;
        return;
    }
    // Real elapsed time, including when the simulation uses a fixed timestep.
    const double Now = FPlatformTime::Seconds();
    const double Elapsed = Now - LastSampleTime;
    const double Alpha = 1. - FMath::Exp(-Elapsed * 5.);
    if (LastSampleTime > 0. && Elapsed > 0.)
        FrameMs = FrameMs > 0. ? FMath::Lerp(FrameMs, Elapsed * 1000., Alpha) : Elapsed * 1000.;
    LastSampleTime = Now;
    const double GPU = FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles());
    GpuMs = GPU > 0. && GpuMs > 0. ? FMath::Lerp(GpuMs, GPU, Alpha) : GPU;
#endif
}

void USlimeVolumeComponent::UpdatePoolSleep(float Dt)
{
    if (ActiveCount > 0 || TargetCount > 0)
    {
        EmptySeconds = 0.f;
        if (bPausedByPool)
        {
            Body->SetPaused(false);
            if (bHiddenByPool && PreviewMode != 4) Body->SetVisibility(true);
            bHiddenByPool = bPausedByPool = false;
        }
        return;
    }
    if (bPausedByPool || Body->IsPaused() || !Body->IsActive()) return;
    // Leave enough ticks for retired slots, ribbons and existing wet traces to clear.
    EmptySeconds += FMath::Clamp(Dt, 0.f, 0.1f);
    bool bFound = false;
    const float Lifetime = Body->GetVariableFloat(TEXT("User.ResidueLifetime"), bFound);
    if (EmptySeconds < FMath::Max(0.f, bFound ? Lifetime : 1.85f) + 0.25f) return;
    Body->SetPaused(true);
    bPausedByPool = true;
    bHiddenByPool = Body->IsVisible();
    if (bHiddenByPool) Body->SetVisibility(false);
}

USlimeVolumeComponent::USlimeVolumeComponent()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Box(TEXT("/Engine/BasicShapes/Cube.Cube"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Mat(TEXT("/Game/Slime/Niagara/Materials/M_SlimeSurface.M_SlimeSurface"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShadowMat(TEXT("/Game/Slime/Niagara/Materials/M_SlimeContactShadow.M_SlimeContactShadow"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> CausticsMat(TEXT("/Game/Slime/Niagara/Materials/M_SlimeContactCaustics.M_SlimeContactCaustics"));
    SurfaceBox = Box.Object;
    SurfaceMaterial = Mat.Object;
    ContactShadowMaterial = ShadowMat.Object;
    ContactCausticsMaterial = CausticsMat.Object;
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void USlimeVolumeComponent::SetSlimeVolume(float NewVolume)
{
    const int32 Limit = Capacity > 0 ? Capacity : MaxSlots;
    SlimeVolume = FMath::Clamp(FMath::IsFinite(NewVolume) ? NewVolume : 0.f, 0.f, Limit / 2000.f);
    const float MinBodyVol = FMath::Min(SlimeVolume, 0.30f);
    const float EffectiveVol = SlimeVolume > 0.f ? FMath::Max(MinBodyVol, SlimeVolume - FMath::Max(0.f, CombatOutMass)) : 0.f;
    TargetCount = FMath::Clamp(FMath::RoundToInt(EffectiveVol * 2000.f), 0, Limit);
}

void USlimeVolumeComponent::AddPermanentVolume(float DeltaVolume)
{
    if (!FMath::IsFinite(DeltaVolume) || FMath::IsNearlyZero(DeltaVolume)) return;
    SetSlimeVolume(SlimeVolume + DeltaVolume);
}

void USlimeVolumeComponent::SetCombatOutMass(float OutMassVolume)
{
    CombatOutMass = FMath::Max(0.f, FMath::IsFinite(OutMassVolume) ? OutMassVolume : 0.f);
    SetSlimeVolume(SlimeVolume);
}

void USlimeVolumeComponent::SetPuddleTarget(float InTargetAlpha)
{
    TargetPuddleAlpha = FMath::Clamp(FMath::IsFinite(InTargetAlpha) ? InTargetAlpha : 0.f, 0.f, 1.f);
}

void USlimeVolumeComponent::SetSlapDeform(const FVector& AimDir, float SweepSide, float Phase, float SweepProgress, float ReachCm)
{
    CurrentSlapPhase = FMath::Clamp(FMath::IsFinite(Phase) ? Phase : 0.f, -1.f, 1.f);
    if (!IsValid(Body)) return;
    const FVector Dir = AimDir.GetSafeNormal2D();
    const FVector SlapDirVec(Dir.IsNearlyZero() ? 1.0 : Dir.X, Dir.IsNearlyZero() ? 0.0 : Dir.Y, static_cast<double>(SweepSide));
    const FVector SlapStateVec(static_cast<double>(CurrentSlapPhase),
        static_cast<double>(FMath::Clamp(SweepProgress, -1.f, 1.f)),
        static_cast<double>(FMath::Clamp(ReachCm, 0.f, 155.f)));
    Body->SetVariableVec3(TEXT("User.SlapDir"), SlapDirVec);
    Body->SetVariableVec3(TEXT("User.SlapState"), SlapStateVec);
    bSlapDeformDirty = FMath::Abs(CurrentSlapPhase) > 0.001f;
}

void USlimeVolumeComponent::ClearSlapDeform()
{
    CurrentSlapPhase = 0.f;
    if (!IsValid(Body) || !bSlapDeformDirty) return;
    Body->SetVariableVec3(TEXT("User.SlapState"), FVector::ZeroVector);
    bSlapDeformDirty = false;
}

void USlimeVolumeComponent::CachePuddleBaseline()
{
    if (!IsValid(Body)) return;
    PuddleBaseline.MoveFlatten = Body->GetVariableFloat(TEXT("User.MoveFlatten"), PuddleBaseline.bHasMoveFlatten);
    PuddleBaseline.FrontFlatten = Body->GetVariableFloat(TEXT("User.FrontFlatten"), PuddleBaseline.bHasFrontFlatten);
    PuddleBaseline.TrailLength = Body->GetVariableFloat(TEXT("User.TrailLength"), PuddleBaseline.bHasTrailLength);
    PuddleBaseline.GravityStrength = Body->GetVariableFloat(TEXT("User.GravityStrength"), PuddleBaseline.bHasGravityStrength);
    PuddleBaseline.GroundSettling = Body->GetVariableFloat(TEXT("User.GroundSettling"), PuddleBaseline.bHasGroundSettling);
    PuddleBaseline.ShapeRetention = Body->GetVariableFloat(TEXT("User.ShapeRetention"), PuddleBaseline.bHasShapeRetention);
}

void USlimeVolumeComponent::UpdatePuddleVisual(float Dt)
{
    if (!IsValid(Body)) return;
    const float Rate = TargetPuddleAlpha > CurrentPuddleAlpha ? PuddleBlendInSpeed : PuddleBlendOutSpeed;
    CurrentPuddleAlpha = FMath::FInterpTo(CurrentPuddleAlpha, TargetPuddleAlpha, FMath::Clamp(Dt, 0.f, 0.05f), FMath::Max(1.f, Rate));
    if (TargetPuddleAlpha <= 0.f && CurrentPuddleAlpha < 0.002f) CurrentPuddleAlpha = 0.f;
    if (TargetPuddleAlpha >= 1.f && CurrentPuddleAlpha > 0.998f) CurrentPuddleAlpha = 1.f;

    // Never touch Niagara parameters while idle at baseline 0 to guarantee V0.8.5 parity.
    if (AppliedPuddleAlpha < 0.f && CurrentPuddleAlpha <= 0.f) return;
    if (FMath::IsNearlyEqual(CurrentPuddleAlpha, AppliedPuddleAlpha, 1e-4f)) return;
    AppliedPuddleAlpha = CurrentPuddleAlpha;

    auto ApplyParam = [&](const TCHAR* Name, bool bHas, float Base, float Target)
    {
        if (!bHas) return;
        Body->SetVariableFloat(Name, FMath::Lerp(Base, Target, CurrentPuddleAlpha));
    };
    ApplyParam(TEXT("User.MoveFlatten"), PuddleBaseline.bHasMoveFlatten, PuddleBaseline.MoveFlatten, FMath::Clamp(PuddleMoveFlatten, 0.f, 0.60f));
    ApplyParam(TEXT("User.FrontFlatten"), PuddleBaseline.bHasFrontFlatten, PuddleBaseline.FrontFlatten, FMath::Clamp(PuddleFrontFlatten, 0.f, 0.55f));
    ApplyParam(TEXT("User.TrailLength"), PuddleBaseline.bHasTrailLength, PuddleBaseline.TrailLength, FMath::Clamp(PuddleTrailLength, 0.f, 110.f));
    ApplyParam(TEXT("User.GravityStrength"), PuddleBaseline.bHasGravityStrength, PuddleBaseline.GravityStrength, FMath::Clamp(PuddleGravityStrength, 0.f, 980.f));
    ApplyParam(TEXT("User.GroundSettling"), PuddleBaseline.bHasGroundSettling, PuddleBaseline.GroundSettling, FMath::Clamp(PuddleGroundSettling, 0.f, 1.f));
    ApplyParam(TEXT("User.ShapeRetention"), PuddleBaseline.bHasShapeRetention, PuddleBaseline.ShapeRetention, FMath::Clamp(PuddleShapeRetention, 0.f, 1.f));
}

void USlimeVolumeComponent::ApplyColorPreset(ESlimeColorPreset NewPreset)
{
    ColorPreset = NewPreset;
    switch (NewPreset)
    {
    case ESlimeColorPreset::AquaCrystal:
        // Plan A: Crystal-clear water-aqua glass (冰泉水琉璃)
        GelColor = FLinearColor(0.04f, 0.90f, 0.84f);
        AbsorptionColor = FLinearColor(2.10f, 0.20f, 0.24f);
        CoreGlowColor = FLinearColor(0.34f, 1.00f, 0.96f);
        Absorption = 0.0040f;
        ScatterStrength = 0.03f;
        CoreGlowStrength = 0.30f;
        InternalFlowStrength = 0.04f;
        BubbleDensity = 0.42f;
        FresnelPower = 4.6f;
        ReflectionStrength = 1.00f;
        SpecularRoughness = 0.016f;
        TransmittedLightStrength = 0.44f;
        CausticsStrength = 0.28f;
        break;
    case ESlimeColorPreset::DragonBloodAmber:
        // Plan C: Crystal molten honey-gold to deep ruby-amber glass (龙血琥珀琉璃)
        GelColor = FLinearColor(0.98f, 0.34f, 0.025f);
        AbsorptionColor = FLinearColor(0.28f, 2.20f, 4.90f);
        CoreGlowColor = FLinearColor(1.00f, 0.62f, 0.10f);
        Absorption = 0.0155f;
        ScatterStrength = 0.03f;
        CoreGlowStrength = 0.72f;
        InternalFlowStrength = 0.04f;
        BubbleDensity = 0.36f;
        FresnelPower = 4.6f;
        ReflectionStrength = 1.00f;
        SpecularRoughness = 0.016f;
        TransmittedLightStrength = 0.58f;
        CausticsStrength = 0.26f;
        break;
    case ESlimeColorPreset::EmeraldJade:
        // Deeper translucent emerald-jade glass
        GelColor = FLinearColor(0.015f, 0.76f, 0.48f);
        AbsorptionColor = FLinearColor(3.10f, 0.42f, 0.85f);
        CoreGlowColor = FLinearColor(0.06f, 0.88f, 0.58f);
        Absorption = 0.014f;
        ScatterStrength = 0.10f;
        CoreGlowStrength = 0.18f;
        InternalFlowStrength = 0.28f;
        TransmittedLightStrength = 0.36f;
        CausticsStrength = 0.32f;
        break;
    default:
        break;
    }
    bSurfaceSynced = false;
}

#if WITH_EDITOR
void USlimeVolumeComponent::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
    Super::PostEditChangeProperty(PropertyChangedEvent);
    if (PropertyChangedEvent.Property && PropertyChangedEvent.Property->GetFName() == GET_MEMBER_NAME_CHECKED(USlimeVolumeComponent, ColorPreset))
    {
        if (ColorPreset != ESlimeColorPreset::Custom)
        {
            ApplyColorPreset(ColorPreset);
        }
    }
}
#endif

void USlimeVolumeComponent::HideLegacyOwnerShadows()
{
    if (!bHideLegacyOwnerShadows || !GetOwner()) return;

    TInlineComponentArray<UPrimitiveComponent*> Prims(GetOwner());
    for (UPrimitiveComponent* Prim : Prims)
    {
        if (!Prim || Prim == Body || Prim == Surface) continue;
        if (Prim->CastShadow || Prim->bCastHiddenShadow)
        {
            UE_LOG(LogTemp, Display, TEXT("SlimeVolume: Disabling legacy shadow on %s"), *Prim->GetName());
            Prim->SetCastShadow(false);
            Prim->bCastHiddenShadow = false;
            Prim->MarkRenderStateDirty();
        }
    }

    TInlineComponentArray<UDecalComponent*> Decals(GetOwner());
    for (UDecalComponent* Decal : Decals)
    {
        if (!Decal || Decal == ContactShadowDecal || Decal == ContactCausticsDecal) continue;
        UE_LOG(LogTemp, Display, TEXT("SlimeVolume: Hiding legacy decal %s"), *Decal->GetName());
        Decal->SetVisibility(false);
        Decal->SetHiddenInGame(true);
    }
}

void USlimeVolumeComponent::FindSceneLights()
{
    bLightsSearched = true;
    UWorld* World = GetWorld();
    if (!World) return;

    UDirectionalLightComponent* BestDir = nullptr;
    float BestDirScore = -1.f;
    for (TActorIterator<ADirectionalLight> It(World); It; ++It)
    {
        if (UDirectionalLightComponent* Comp = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
        {
            if (!Comp->IsVisible() || Comp->Intensity <= 0.f) continue;
            const float Score = (Comp->IsUsedAsAtmosphereSunLight() ? 100000.f : 0.f) + Comp->Intensity;
            if (Score > BestDirScore)
            {
                BestDirScore = Score;
                BestDir = Comp;
            }
        }
    }
    CachedDirLight = BestDir;

    USkyLightComponent* BestSky = nullptr;
    for (TActorIterator<ASkyLight> It(World); It; ++It)
    {
        if (USkyLightComponent* Comp = It->GetLightComponent())
        {
            if (Comp->IsVisible() && Comp->Intensity > 0.f)
            {
                BestSky = Comp;
                break;
            }
        }
    }
    CachedSkyLight = BestSky;

    if (BestDir)
    {
        UE_LOG(LogTemp, Display, TEXT("SlimeVolume: Found DirectionalLight %s dir=%s color=%s intensity=%.3f"),
            *BestDir->GetOwner()->GetName(), *(-BestDir->GetForwardVector()).ToString(),
            *FLinearColor(BestDir->GetLightColor()).ToString(), BestDir->Intensity);
    }
    if (BestSky)
    {
        UE_LOG(LogTemp, Display, TEXT("SlimeVolume: Found SkyLight %s color=%s intensity=%.3f"),
            *BestSky->GetOwner()->GetName(), *FLinearColor(BestSky->GetLightColor()).ToString(), BestSky->Intensity);
    }
}

void USlimeVolumeComponent::BeginPlay()
{
    Super::BeginPlay();
    TInlineComponentArray<UNiagaraComponent*> Components(GetOwner());
    for (auto* Candidate : Components)
    {
        if (Candidate->GetAsset() && Candidate->GetAsset()->GetFName() == TEXT("NS_Slime"))
        {
            Body = Candidate;
            break;
        }
    }
    if (!Body)
    {
        UE_LOG(LogTemp, Warning, TEXT("SlimeVolume: NS_Slime missing on %s"), *GetNameSafe(GetOwner()));
        SetComponentTickEnabled(false);
        return;
    }

    PoolCapacity = MaxSlots;
    Capacity = MaxSlots;
    if (ColorPreset != ESlimeColorPreset::Custom)
    {
        ApplyColorPreset(ColorPreset);
    }
    SetSlimeVolume(SlimeVolume);
    ActiveCount = TargetCount;
    SmoothedCount = ActiveCount;
    Body->AddTickPrerequisiteComponent(this);
    CachePuddleBaseline();
    Body->SetVariableInt(TEXT("User.ParticleCount"), Capacity);
    Upload();
    CreateSurface();
    CreateContactDecals();
    HideLegacyOwnerShadows();
    FindSceneLights();
    SyncSurface(0.f);
    // The inherited Niagara component may be auto-activated before BeginPlay.
    // Only restart once at startup so its one-shot burst uses this instance's capacity.
    Body->ReinitializeSystem();
#if !UE_BUILD_SHIPPING
    AHUD::OnHUDPostRender.AddUObject(this, &USlimeVolumeComponent::DrawDebugPanel);
#endif
}

void USlimeVolumeComponent::EndPlay(const EEndPlayReason::Type Reason)
{
#if !UE_BUILD_SHIPPING
    AHUD::OnHUDPostRender.RemoveAll(this);
#endif
    if (BlurViewExtension.IsValid())
    {
        FSlimeFieldBlurViewExtension::FBlurParams Empty;
        BlurViewExtension->UpdateParams_GameThread(Empty);
        BlurViewExtension.Reset();
    }
    FlushRenderingCommands();
    if (IsValid(Body)) Body->RemoveTickPrerequisiteComponent(this);
    if (IsValid(Surface)) Surface->DestroyComponent();
    if (IsValid(ContactShadowDecal)) ContactShadowDecal->DestroyComponent();
    if (IsValid(ContactCausticsDecal)) ContactCausticsDecal->DestroyComponent();
    Surface = nullptr;
    SurfaceMID = nullptr;
    ContactShadowDecal = nullptr;
    ContactCausticsDecal = nullptr;
    ContactShadowMID = nullptr;
    ContactCausticsMID = nullptr;
    DensityTexture = nullptr;
    BlurredDensityTexture = nullptr;
    GpuSample.Reset();
    Super::EndPlay(Reason);
}

void USlimeVolumeComponent::Upload()
{
    // All GPU stages use the very same prefix, independent of the requested target.
    Body->SetVariableInt(TEXT("User.ActiveCount"), ActiveCount);
    Body->SetVariableFloat(TEXT("User.SlimeVolume"), GetCurrentVolume());
    Body->SetVariableInt(TEXT("User.TargetCount"), TargetCount);
    UploadedTargetCount = TargetCount;
}

void USlimeVolumeComponent::HandleKeys(float Dt)
{
    auto* Pawn = Cast<APawn>(GetOwner());
    auto* PC = Pawn ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
    if (!PC || !PC->IsLocalController() || !bEnableDebugKeys) return;
    const auto Pressed = [PC](FKey Key){ return PC->IsInputKeyDown(Key) || PC->WasInputKeyJustPressed(Key); };
    const bool bToggle = Pressed(EKeys::F3);
    if (bToggle && !bPanelKeyDown) bShowDebugPanel = !bShowDebugPanel;
    bPanelKeyDown = bToggle;
    const bool bMode = Pressed(EKeys::F6);
    if (bMode && !bModeKeyDown)
    {
        PreviewMode = (PreviewMode + 1) % 5;
        if (!Surface && (PreviewMode == 2 || PreviewMode == 3)) PreviewMode = 4;
    }
    bModeKeyDown = bMode;
#if WITH_NIAGARA_GPU_PROFILER
    const bool bTiming = Pressed(EKeys::F7);
    if (bTiming && !bTimingKeyDown && bShowDebugPanel)
    {
        if (GpuSample) GpuSample.Reset();
        else GpuSample = MakeShared<FSlimeGpuSample>(Body.Get());
    }
    bTimingKeyDown = bTiming;
#endif
    const bool Up = Pressed(EKeys::Equals) || Pressed(EKeys::Add);
    const bool Down = Pressed(EKeys::Hyphen) || Pressed(EKeys::Subtract);
    const int32 Direction = int32(Up) - int32(Down);
    RepeatDelay -= Dt;
    if (PC->WasInputKeyJustPressed(EKeys::Zero) || PC->WasInputKeyJustPressed(EKeys::NumPadZero))
        SetSlimeVolume(1.f);
    else if (Direction && (Direction != LastDirection || RepeatDelay <= 0.f))
    {
        SetSlimeVolume(SlimeVolume + Direction * FMath::Max(1.f / 2000.f, TestVolumeStep));
        RepeatDelay = Direction != LastDirection ? 0.32f : 0.085f;
    }
    LastDirection = Direction;
}

void USlimeVolumeComponent::UpdateFlowState(float Dt)
{
    if (!IsValid(Body)) return;
    const FVector FootPos = Body->GetComponentLocation();
    if (!bHasPreviousFoot)
    {
        PreviousFootPos = FootPos;
        bHasPreviousFoot = true;
        return;
    }

    const float SafeDt = FMath::Clamp(Dt, 1e-4f, 0.05f);
    const FVector Delta = FootPos - PreviousFootPos;
    PreviousFootPos = FootPos;

    // Ignore sudden teleports so internal currents don't jump discontinuously.
    const FVector RawVel = (Delta.SizeSquared() < 150.f * 150.f) ? (Delta / SafeDt) : FVector::ZeroVector;
    // Heavy viscous damping so internal currents respond smoothly like thick liquid.
    const float Alpha = 1.f - FMath::Exp(-SafeDt * 3.5f);
    SmoothedVelocity = FMath::Lerp(SmoothedVelocity, RawVel, Alpha);

    if (SmoothedVelocity.SizeSquared() > 4.f)
    {
        LastFlowDir = SmoothedVelocity.GetSafeNormal();
    }

    // Gentle local viscous circulation (capped so fast running never causes rapid scrolling).
    const FVector AdvectVel = SmoothedVelocity.GetClampedToMaxSize(360.f) * FMath::Clamp(FlowAdvectScale, 0.f, 1.f);
    FlowOffset += AdvectVel * SafeDt;
}

void USlimeVolumeComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(Dt, TickType, TickFunction);
    if (!IsValid(Body)) return;
#if !UE_BUILD_SHIPPING
    HandleKeys(Dt);
    UpdateDebugTiming();
#endif
    SetSlimeVolume(SlimeVolume);
    const double Step = FMath::Max(0.01f, VolumePerSecond) * 2000.0 * FMath::Min(Dt, 0.05f);
    SmoothedCount += FMath::Clamp(TargetCount - SmoothedCount, -Step, Step);
    const int32 Count = FMath::Clamp(FMath::RoundToInt(SmoothedCount), 0, Capacity);
    if (ActiveCount != Count || UploadedTargetCount != TargetCount)
    {
        ActiveCount = Count;
        Upload();
    }
    UpdateFlowState(Dt);
    UpdatePuddleVisual(Dt);
    SyncSurface(Dt);
    UpdatePoolSleep(Dt);
}

void USlimeVolumeComponent::DrawDebugPanel(AHUD* HUD, UCanvas* Canvas)
{
    auto* Character = Cast<ACharacter>(GetOwner());
    if (!bShowDebugPanel || !HUD || !GEngine || !Character || !Character->IsLocallyControlled()
        || HUD->GetOwningPlayerController() != Character->GetController() || !Capacity) return;
    int32 Width=0, Height=0;
    HUD->GetOwningPlayerController()->GetViewportSize(Width,Height);
    if (Width <= 0 || Height <= 0) return;
    const float S = FMath::Clamp(FMath::Min(Width / 1280.f, Height / 720.f), 0.60f, 1.6f);
    const float X = Width - 272.f*S, Y = 18.f*S;
    const FLinearColor Mint(.13f,.96f,.69f), White(.90f,.96f,1.f), Grey(.49f,.65f,.71f);
    auto Rect = [&](float L,float T,float W,float H,FLinearColor C)
    {
        HUD->DrawRect(C,X+L*S,Y+T*S,W*S,H*S);
    };
    auto Label = [&](const FString& Text, float L, float T, float Size, FLinearColor Color, bool Right=false)
    {
        UFont* Font=GEngine->GetMediumFont();
        if (!Font) return;
        float W=0,H=0;
        HUD->GetTextSize(Text,W,H,Font,Size*S);
        HUD->DrawText(Text,Color,X+L*S-(Right ? W : 0.f),Y+T*S,Font,Size*S);
    };
    auto Number = [](int32 N){ return FText::AsNumber(N).ToString(); };
    Rect(0,0,254,404,FLinearColor(.006f,.018f,.028f,.90f));
    Rect(0,0,254,2,Mint);
    Label(TEXT("SLIME  /  DEBUG"),14,10,1.f,Mint);
    Label(Character->GetCharacterMovement()->IsFalling()?TEXT("Airborne"):TEXT("Grounded"),240,10,.92f,Grey,true);
    Label(TEXT("Active"),14,39,1.05f,White);
    Label(Number(ActiveCount),240,32,1.55f,Mint,true);
    Rect(14,64,226,4,FLinearColor(.055f,.11f,.135f));
    if (ActiveCount) Rect(14,64,226.f*ActiveCount/Capacity,4,Mint);
    auto Row = [&](const TCHAR* Key, FString Value, float T){
        Label(Key,14,T,.96f,Grey);
        Label(Value,240,T,.96f,White,true);
    };
    Row(TEXT("Target"),Number(TargetCount),76);
    Row(TEXT("Sleeping"),Number(Capacity-ActiveCount),96);
    Row(TEXT("Capacity"),Number(Capacity),116);
    const float Scale=FMath::Pow(GetCurrentVolume(),1.f/3.f);
    Row(TEXT("Volume"),FString::Printf(TEXT("%.5g"),GetCurrentVolume()),140);
    Row(TEXT("Body scale"),FString::Printf(TEXT("%.3f"),Scale),160);
    Row(TEXT("Rest radius"),FString::Printf(TEXT("%.1f cm"),42.f*Scale),180);
    Rect(14,206,226,1,FLinearColor(.07f,.15f,.17f));
    Row(TEXT("FPS / Frame"), FrameMs > 0. ? FString::Printf(TEXT("%.0f / %.2f ms"), 1000. / FrameMs, FrameMs) : TEXT("--"), 213);
    Row(TEXT("Frame GPU"), GpuMs > 0. ? FString::Printf(TEXT("%.2f ms"), GpuMs) : TEXT("N/A"), 233);
    FString Sim = TEXT("N/A");
#if WITH_NIAGARA_GPU_PROFILER
    Sim = TEXT("F7  Sample");
    if (GpuSample)
        Sim = LastSampleTime - GpuSample->LastResultTime < 0.5 ? FString::Printf(TEXT("%.2f ms"), GpuSample->Milliseconds) : TEXT("--");
#endif
    Row(TEXT("Slime compute"), bPausedByPool ? FString(TEXT("Paused")) : Sim, 253);
    Row(TEXT("F6  Preview"), PreviewMode == 0 ? TEXT("Particles") : PreviewMode == 1 ? TEXT("Light  1/4") : PreviewMode == 2 ? TEXT("Density") : PreviewMode == 3 ? TEXT("Surface") : TEXT("Sim only"), 273);
    const auto* Slime = Cast<AZMPlayerCharacter>(Character);
    Row(TEXT("Core radius"), FString::Printf(TEXT("%.1f cm"), Character->GetCapsuleComponent()->GetScaledCapsuleRadius()), 295);
    Row(TEXT("Passage"), Slime && Slime->IsInPassage() ? TEXT("Crossing") : TEXT("Free"), 315);
    if (Slime)
    {
        FString StateLabel = TEXT("Normal");
        switch (Slime->GetActionState())
        {
        case ESlimeActionState::PuddleSlide:     StateLabel = TEXT("Puddle"); break;
        case ESlimeActionState::PassageCrossing: StateLabel = TEXT("Crossing"); break;
        case ESlimeActionState::Attacking:       StateLabel = FString::Printf(TEXT("Attack [%d/3]"), Slime->GetCurrentComboStep() + 1); break;
        case ESlimeActionState::Recalling:       StateLabel = TEXT("Recall"); break;
        default: break;
        }
        Row(TEXT("Action"), StateLabel, 335);
        const float Cd = Slime->GetPuddleCooldownRemaining();
        const FString PuddleStr = Slime->IsPuddleSliding()
            ? (Slime->IsInvulnerable() ? TEXT("Slide [INVULN]") : (Slime->IsPuddleSustained() ? TEXT("Slide [HOLD]") : TEXT("Slide")))
            : (Cd > 0.01f ? FString::Printf(TEXT("CD %.2fs"), Cd) : TEXT("Ready"));
        Row(TEXT("Puddle"), PuddleStr, 355);
        if (Slime->GetActionState() == ESlimeActionState::Attacking)
            Row(TEXT("Slap cm / deg"), FString::Printf(TEXT("%.1f / %.1f"), Slime->GetSlapRadiusCm(), 2.f * Slime->GetSlapHalfAngleDeg()), 375);
        else
            Row(TEXT("Slap / Devour"), FString::Printf(TEXT("%.0f / %.0f cm"), Slime->GetSlapRadiusCm(), Slime->GetDevourRadiusCm()), 375);
    }
}

void USlimeVolumeComponent::CreateSurface()
{
    // The fixed 8000-slot pool covers even the high quality volume in 308 tiles per lane.
    if (!SurfaceBox || !SurfaceMaterial || GetWorld()->GetNetMode() == NM_DedicatedServer)
    {
        PreviewMode = 0;
        return;
    }
#if !UE_BUILD_SHIPPING
    FParse::Value(FCommandLine::Get(), TEXT("SlimeQuality="), DensityQuality);
#endif
    const int32 Q = FMath::Clamp(DensityQuality, 0, 2);
    FieldDim = FIntVector(96 + Q*32, 96 + Q*32, 64 + Q*16);

    DensityTexture = NewObject<UTextureRenderTargetVolume>(this);
    DensityTexture->bSupportsUAV = true;
    DensityTexture->Filter = TF_Bilinear;
    DensityTexture->Init(FieldDim.X, FieldDim.Y, FieldDim.Z, PF_R16F);
    DensityTexture->UpdateResourceImmediate(true);

    BlurredDensityTexture = NewObject<UTextureRenderTargetVolume>(this);
    BlurredDensityTexture->bSupportsUAV = true;
    BlurredDensityTexture->Filter = TF_Bilinear;
    BlurredDensityTexture->Init(FieldDim.X, FieldDim.Y, FieldDim.Z, PF_R16F);
    BlurredDensityTexture->UpdateResourceImmediate(true);

    BlurViewExtension = FSceneViewExtensions::NewExtension<FSlimeFieldBlurViewExtension>(GetWorld());

    Body->SetVariableTextureRenderTarget(TEXT("User.SlimeField"), DensityTexture);
    const FNiagaraVariable Key(FNiagaraTypeDefinition(UNiagaraDataInterfaceRenderTargetVolume::StaticClass()), TEXT("User.VolumeWriter"));
    auto* Writer = Cast<UNiagaraDataInterfaceRenderTargetVolume>(Body->GetOverrideParameters().GetDataInterface(Key));
    if (Writer && Writer->IsIn(Body)) Writer->Size = FieldDim;
    UE_LOG(LogTemp, Display, TEXT("SlimeField requested=%s writer=%s"), *FieldDim.ToString(), Writer ? *Writer->Size.ToString() : TEXT("missing"));

    bSurfaceSynced = false;
    bBoundBlurredTexture = false;
    SurfaceMID = UMaterialInstanceDynamic::Create(SurfaceMaterial, this);
    SurfaceMID->SetTextureParameterValue(TEXT("SlimeField"), DensityTexture);

    Surface = NewObject<UStaticMeshComponent>(GetOwner());
    Surface->SetupAttachment(Body);
    Surface->SetAbsolute(false, true, true);
    Surface->SetRelativeLocation(FVector(0,0,55));
    Surface->SetWorldScale3D(FVector(4.408,4.408,2.32));
    Surface->SetStaticMesh(SurfaceBox);
    Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    Surface->SetGenerateOverlapEvents(false);
    Surface->SetCanEverAffectNavigation(false);
    Surface->SetCastShadow(false);
    Surface->SetMaterial(0, SurfaceMID);
    Surface->RegisterComponent();
}

void USlimeVolumeComponent::CreateContactDecals()
{
    if (!Body || !DensityTexture || GetWorld()->GetNetMode() == NM_DedicatedServer) return;

    auto SpawnDecal = [&](UMaterialInterface* Mat, int32 SortOrder, TObjectPtr<UMaterialInstanceDynamic>& OutMID) -> UDecalComponent*
    {
        if (!Mat) return nullptr;
        OutMID = UMaterialInstanceDynamic::Create(Mat, this);
        OutMID->SetTextureParameterValue(TEXT("SlimeField"), DensityTexture);
        UDecalComponent* Decal = NewObject<UDecalComponent>(GetOwner());
        Decal->SetupAttachment(Body);
        Decal->SetAbsolute(false, true, true);
        // Project straight down (-X of decal points along -Z world).
        Decal->SetWorldRotation(FRotator(-90.f, 0.f, 0.f));
        Decal->SetRelativeLocation(FVector(0.f, 0.f, -20.f));
        // X = depth along vertical axis (+/- 180 cm covers ledge sag & jumps), Y/Z = horizontal volume extent.
        Decal->DecalSize = FVector(180.f, 220.4f, 220.4f);
        Decal->SortOrder = SortOrder;
        Decal->FadeScreenSize = 0.001f;
        Decal->SetDecalMaterial(OutMID);
        Decal->RegisterComponent();
        return Decal;
    };

    ContactShadowDecal = SpawnDecal(ContactShadowMaterial, 10, ContactShadowMID);
    ContactCausticsDecal = SpawnDecal(ContactCausticsMaterial, 11, ContactCausticsMID);
}

void USlimeVolumeComponent::SyncBlurState(bool bEnableBlur)
{
    const bool bWantBlur = bEnableBlur && FieldBlurPasses > 0 && FieldBlurSigma > 0.05f && DensityTexture && BlurredDensityTexture;
    if (BlurViewExtension.IsValid())
    {
        FSlimeFieldBlurViewExtension::FBlurParams P;
        P.bActive = bWantBlur;
        P.Dim = FieldDim;
        P.Sigma = FieldBlurSigma;
        P.Passes = FieldBlurPasses;
        if (bWantBlur)
        {
            FTextureRenderTargetResource* SrcRes = DensityTexture->GameThread_GetRenderTargetResource();
            FTextureRenderTargetResource* DstRes = BlurredDensityTexture->GameThread_GetRenderTargetResource();
            if (SrcRes && DstRes)
            {
                P.SrcRHI = SrcRes->GetRenderTargetTexture();
                P.DstRHI = DstRes->GetRenderTargetTexture();
            }
            if (!P.SrcRHI.IsValid() || !P.DstRHI.IsValid())
            {
                P.bActive = false;
            }
        }
        BlurViewExtension->UpdateParams_GameThread(P);
    }

    if (!bSurfaceSynced || bBoundBlurredTexture != bWantBlur)
    {
        bBoundBlurredTexture = bWantBlur;
        UTexture* FieldTex = bWantBlur ? static_cast<UTexture*>(BlurredDensityTexture) : static_cast<UTexture*>(DensityTexture);
        if (SurfaceMID) SurfaceMID->SetTextureParameterValue(TEXT("SlimeField"), FieldTex);
        if (ContactShadowMID) ContactShadowMID->SetTextureParameterValue(TEXT("SlimeField"), FieldTex);
        if (ContactCausticsMID) ContactCausticsMID->SetTextureParameterValue(TEXT("SlimeField"), FieldTex);
    }
}

void USlimeVolumeComponent::SyncLightingAndDecals(bool bVisible, float BodyScale)
{
    if (bUseSceneLights && (!bLightsSearched || !CachedDirLight.IsValid() || !CachedSkyLight.IsValid()))
    {
        if (!bLightsSearched) FindSceneLights();
    }

    // Default fallback lighting (overridden when scene lights are present).
    FVector LightDir = FVector(-0.51f, -0.38f, 0.87f).GetSafeNormal();
    FLinearColor LightCol(1.0f, 0.96f, 0.90f, 1.0f);
    float LightStrength = 1.0f;
    FLinearColor SkyCol(0.42f, 0.62f, 0.82f, 1.0f);

    if (bUseSceneLights)
    {
        if (UDirectionalLightComponent* Dir = CachedDirLight.Get())
        {
            LightDir = (-Dir->GetForwardVector()).GetSafeNormal();
            // Normalize typical UE5 directional intensities (3.14–10 lux or physical lux) cleanly.
            const float RawI = FMath::Max(0.f, Dir->Intensity);
            const float NormI = (RawI > 25.f) ? FMath::Clamp(FMath::Log2(RawI) * 0.16f, 0.3f, 2.2f) : FMath::Clamp(RawI / 5.0f, 0.15f, 2.5f);
            LightStrength = NormI * FMath::Max(0.f, SceneLightScale);
            LightCol = FLinearColor(Dir->GetLightColor()) * LightStrength;
        }
        if (USkyLightComponent* Sky = CachedSkyLight.Get())
        {
            const float SkyI = FMath::Clamp(Sky->Intensity * 0.72f, 0.05f, 2.5f) * FMath::Max(0.f, SkyLightScale);
            // Apply subtle natural atmospheric blue tint when SkyLight color is neutral white.
            const FLinearColor RawSky = FLinearColor(Sky->GetLightColor());
            const FLinearColor SkyTint(0.68f, 0.84f, 1.0f, 1.0f);
            SkyCol = (RawSky * SkyTint) * SkyI;
        }
    }
    else
    {
        LightCol *= FMath::Max(0.f, SceneLightScale);
        SkyCol *= FMath::Max(0.f, SkyLightScale);
    }

    const FLinearColor MainLightDirParam(LightDir.X, LightDir.Y, LightDir.Z, LightStrength);
    const FLinearColor FlowOffsetParam(FlowOffset.X, FlowOffset.Y, FlowOffset.Z, 0.f);
    const float SpeedNorm = FMath::Clamp(SmoothedVelocity.Size() / 500.f, 0.f, 1.f);
    const FLinearColor FlowDirSpeedParam(LastFlowDir.X, LastFlowDir.Y, LastFlowDir.Z, SpeedNorm);
    const FVector CenterWS = Surface ? Surface->GetComponentLocation() : (Body->GetComponentLocation() + FVector(0.f, 0.f, 55.f));
    const FLinearColor CenterParam(CenterWS.X, CenterWS.Y, CenterWS.Z, BodyScale);

    if (SurfaceMID)
    {
        SurfaceMID->SetVectorParameterValue(TEXT("MainLightDir"), MainLightDirParam);
        SurfaceMID->SetScalarParameterValue(TEXT("MainLightStrength"), LightStrength);
        SurfaceMID->SetVectorParameterValue(TEXT("MainLightColor"), LightCol);
        SurfaceMID->SetVectorParameterValue(TEXT("SkyLightColor"), SkyCol);
        SurfaceMID->SetVectorParameterValue(TEXT("FlowOffset"), FlowOffsetParam);
        SurfaceMID->SetVectorParameterValue(TEXT("FlowDir"), FlowDirSpeedParam);
        SurfaceMID->SetScalarParameterValue(TEXT("FlowSpeed"), SpeedNorm);
        SurfaceMID->SetScalarParameterValue(TEXT("BodyScale"), BodyScale);
    }

    const bool bShowDecals = bVisible && PreviewMode == 3;
    if (ContactShadowDecal) ContactShadowDecal->SetVisibility(bShowDecals && ShadowStrength > 0.001f);
    if (ContactCausticsDecal) ContactCausticsDecal->SetVisibility(bShowDecals && (CausticsStrength > 0.001f || TransmittedLightStrength > 0.001f));

    auto UpdateDecalMID = [&](UMaterialInstanceDynamic* MID)
    {
        if (!MID) return;
        MID->SetVectorParameterValue(TEXT("SlimeCenterWS"), CenterParam);
        MID->SetVectorParameterValue(TEXT("MainLightDir"), MainLightDirParam);
        MID->SetVectorParameterValue(TEXT("MainLightColor"), LightCol);
        MID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
        MID->SetVectorParameterValue(TEXT("AbsorptionColor"), AbsorptionColor);
        MID->SetVectorParameterValue(TEXT("FlowOffset"), FlowOffsetParam);
        MID->SetScalarParameterValue(TEXT("BodyScale"), BodyScale);
        MID->SetScalarParameterValue(TEXT("IsoThreshold"), IsoThreshold);
        MID->SetScalarParameterValue(TEXT("Absorption"), Absorption);
        MID->SetScalarParameterValue(TEXT("ShadowStrength"), ShadowStrength);
        MID->SetScalarParameterValue(TEXT("CausticsStrength"), CausticsStrength);
        MID->SetScalarParameterValue(TEXT("TransmittedLightStrength"), TransmittedLightStrength);
        MID->SetScalarParameterValue(TEXT("InternalFlowSpeed"), InternalFlowSpeed);
    };

    if (bShowDecals)
    {
        UpdateDecalMID(ContactShadowMID);
        UpdateDecalMID(ContactCausticsMID);
    }
}

void USlimeVolumeComponent::SyncSurface(float Dt)
{
    const bool bField = PreviewMode == 2 || PreviewMode == 3;
    if (LastPreview != PreviewMode)
    {
        LastPreview = PreviewMode;
        Body->SetVariableInt(TEXT("User.PreviewStride"), bField ? 0 : (PreviewMode == 1 ? 4 : 1));
        Body->SetVariableInt(TEXT("User.BuildSurface"), bField ? 1 : 0);
        if (bPausedByPool) bHiddenByPool = PreviewMode != 4;
        else Body->SetVisibility(PreviewMode != 4);
        if (SurfaceMID) SurfaceMID->SetScalarParameterValue(TEXT("DebugDensity"), PreviewMode == 2 ? 1.f : 0.f);
    }
    if (!Surface || !SurfaceMID) return;
    const bool bVisible = bField && ActiveCount > 0;
    Surface->SetVisibility(bVisible);

    // Enable 3D blur only in normal Surface mode (PreviewMode == 3) when active.
    SyncBlurState(bVisible && PreviewMode == 3);

    // Normalize the kernel integral and preserve a visible surface for tiny counts.
    // A normalized 3D poly6 kernel has variance R^2/11 along each axis.
    // Add the equivalent per-pass variance before splatting, avoiding extra 3D buffers.
    const float BaseRadius = FMath::Clamp(DensityRadius, 8.f, 13.7f);
    const float Sigma = 0.5f * FMath::Clamp(DensitySmoothRadius, 0.f, 5.f);
    const float Variance = FMath::Clamp(SurfaceSmoothIterations, 0, 3) * FMath::Clamp(DensitySmoothStrength, 0.f, 1.f) * Sigma * Sigma;
    const float Radius = FMath::Min(13.7f, FMath::Sqrt(BaseRadius * BaseRadius + 11.f * Variance));
    const float Gain = DensityStrength * FMath::Pow(9.207f / Radius, 3.f);
    const float Iso = FMath::Lerp(FMath::Min(0.026f, IsoThreshold), IsoThreshold, FMath::Clamp((ActiveCount - 1) / 36.f, 0.f, 1.f));
    const float Values[] = {
        Radius, Gain, Iso, SmoothStrength, NormalStrength, RayStepSize, float(MaxRaySteps),
        GelOpacity, Absorption, RimStrength, GlossStrength, ScatterStrength, NormalSmoothStrength,
        RefractionStrength, InternalFlowStrength, InternalFlowSpeed, BubbleDensity, FresnelPower,
        ReflectionStrength, CausticsStrength, SpecularRoughness, CoreGlowStrength,
        ShadowStrength, TransmittedLightStrength, FlowAdvectScale
    };
    static const FName Names[] = {
        TEXT("User.DensityRadius"), TEXT("User.DensityStrength"), TEXT("IsoThreshold"), TEXT("SmoothStrength"),
        TEXT("NormalStrength"), TEXT("RayStepSize"), TEXT("MaxRaySteps"), TEXT("GelOpacity"),
        TEXT("Absorption"), TEXT("RimStrength"), TEXT("GlossStrength"), TEXT("ScatterStrength"),
        TEXT("NormalSmoothStrength"), TEXT("RefractionStrength"), TEXT("InternalFlowStrength"),
        TEXT("InternalFlowSpeed"), TEXT("BubbleDensity"), TEXT("FresnelPower"), TEXT("ReflectionStrength"),
        TEXT("CausticsStrength"), TEXT("SpecularRoughness"), TEXT("CoreGlowStrength"),
        TEXT("ShadowStrength"), TEXT("TransmittedLightStrength"), TEXT("FlowAdvectScale")
    };
    static_assert(UE_ARRAY_COUNT(Names) == UE_ARRAY_COUNT(Values));
    static_assert(UE_ARRAY_COUNT(PreviousSurfaceValues) == UE_ARRAY_COUNT(Values));
    for (int32 I = 0; I < UE_ARRAY_COUNT(Values); ++I)
    {
        if (bSurfaceSynced && Values[I] == PreviousSurfaceValues[I]) continue;
        PreviousSurfaceValues[I] = Values[I];
        if (I < 2) Body->SetVariableFloat(Names[I], Values[I]);
        else SurfaceMID->SetScalarParameterValue(Names[I], Values[I]);
    }
    if (!bSurfaceSynced || PreviousGelColor != GelColor)
    {
        PreviousGelColor = GelColor;
        SurfaceMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
    }
    if (!bSurfaceSynced || PreviousAbsorptionColor != AbsorptionColor)
    {
        PreviousAbsorptionColor = AbsorptionColor;
        SurfaceMID->SetVectorParameterValue(TEXT("AbsorptionColor"), AbsorptionColor);
    }
    if (!bSurfaceSynced || PreviousCoreGlowColor != CoreGlowColor)
    {
        PreviousCoreGlowColor = CoreGlowColor;
        SurfaceMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);
    }
    if (!bSurfaceSynced || PreviousGroundBounceColor != GroundBounceColor)
    {
        PreviousGroundBounceColor = GroundBounceColor;
        SurfaceMID->SetVectorParameterValue(TEXT("GroundBounceColor"), GroundBounceColor);
    }

    const float BodyScale = FMath::Max(0.25f, FMath::Pow(FMath::Max(GetCurrentVolume(), 0.001f), 1.f / 3.f));
    SyncLightingAndDecals(bVisible, BodyScale);
    bSurfaceSynced = true;
}
