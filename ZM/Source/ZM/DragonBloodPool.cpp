#include "DragonBloodPool.h"
#include "DragonBloodPoolSim.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTargetVolume.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ZMFluidInteractionSubsystem.h"
#include "ZMFluidRenderer.h"
#include "RenderingThread.h"
#include "RenderGraphBuilder.h"
#include "UObject/ConstructorHelpers.h"

ADragonBloodPool::ADragonBloodPool()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;

    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("PoolRoot"));

    Firelight = CreateDefaultSubobject<UPointLightComponent>(TEXT("Firelight"));
    Firelight->SetupAttachment(RootComponent);
    Firelight->SetRelativeLocation(FVector(0,0,142));
    Firelight->SetMobility(EComponentMobility::Movable);
    Firelight->SetCastShadows(false);
    Firelight->bUseInverseSquaredFalloff = false;
    Firelight->SetLightColor(FLinearColor(1.f,.24f,.042f));
    Firelight->SetAttenuationRadius(765.f);
    Firelight->SetIntensity(0.f);

    SurfaceMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("SurfaceVolumeBox"));
    SurfaceMesh->SetupAttachment(RootComponent);
    SurfaceMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SurfaceMesh->SetGenerateOverlapEvents(false);
    SurfaceMesh->SetCanEverAffectNavigation(false);
    SurfaceMesh->SetCastShadow(false);
    SurfaceMesh->bReceiveMobileCSMShadows = false;

    static ConstructorHelpers::FObjectFinder<UStaticMesh> BoxFinder(TEXT("/Engine/BasicShapes/Cube.Cube"));
    if (BoxFinder.Succeeded())
    {
        SurfaceMesh->SetStaticMesh(BoxFinder.Object);
    }
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatFinder(TEXT("/Game/ZM/Scene/Mines/Materials/M_DragonBloodPoolSurface.M_DragonBloodPoolSurface"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Fast(TEXT("/Game/ZM/Core/Volume/M_PoolBlocks.M_PoolBlocks"));
    BlockMaterial = Fast.Object;
    if (MatFinder.Succeeded())
    {
        SurfaceMaterial = MatFinder.Object;
    }
}

void ADragonBloodPool::FindSceneLights()
{
    bLightsSearched = true;
    UWorld* World = GetWorld();
    if (!World) return;

    UDirectionalLightComponent* BestDir = nullptr;
    float BestScore = -1.f;
    for (TActorIterator<ADirectionalLight> It(World); It; ++It)
    {
        if (UDirectionalLightComponent* Comp = Cast<UDirectionalLightComponent>(It->GetLightComponent()))
        {
            if (!Comp->IsVisible() || Comp->Intensity <= 0.f) continue;
            const float Score = (Comp->IsUsedAsAtmosphereSunLight() ? 100000.f : 0.f) + Comp->Intensity;
            if (Score > BestScore)
            {
                BestScore = Score;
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
}

void ADragonBloodPool::BeginPlay()
{
    Super::BeginPlay();

    if (GetWorld()->GetNetMode() == NM_DedicatedServer)
    {
        SetActorTickEnabled(false);
        return;
    }

    // Load material dynamically if placed before material existed
    if (!SurfaceMaterial)
    {
        SurfaceMaterial = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/ZM/Scene/Mines/Materials/M_DragonBloodPoolSurface.M_DragonBloodPoolSurface"));
    }

    if (!SurfaceMaterial || SurfaceMaterial->GetPathName() != TEXT("/Game/ZM/Scene/Mines/Materials/M_DragonBloodPoolSurface.M_DragonBloodPoolSurface"))
        BlockMaterial = nullptr;

    const FIntVector SafeDim(
        FMath::Clamp(FieldDim.X, 32, 160),
        FMath::Clamp(FieldDim.Y, 32, 160),
        FMath::Clamp(FieldDim.Z, 16, 96));
    FieldDim = SafeDim;

    OutputDensityTexture = NewObject<UTextureRenderTargetVolume>(this);
    OutputDensityTexture->bSupportsUAV = true;
    OutputDensityTexture->Filter = TF_Bilinear;
    OutputDensityTexture->Init(FieldDim.X, FieldDim.Y, FieldDim.Z, PF_R16F);
    OutputDensityTexture->UpdateResourceImmediate(true);

    // Match BasicShapes/Cube (100x100x100 cm) to our HalfBox volume sitting on Z=0
    SurfaceMesh->SetRelativeLocation(FVector(0.0, 0.0, HalfBox.Z));
    SurfaceMesh->SetRelativeScale3D(FVector(HalfBox.X * 0.02, HalfBox.Y * 0.02, HalfBox.Z * 0.02));

    if (SurfaceMaterial)
    {
        SurfaceMID = UMaterialInstanceDynamic::Create(SurfaceMaterial, this);
        SurfaceMID->SetTextureParameterValue(TEXT("PoolField"), OutputDensityTexture);
        SurfaceMesh->SetMaterial(0, SurfaceMID);
    }

    SimViewExtension = UZMFluidInteractionSubsystem::Renderer(GetWorld());
    FindSceneLights();
    SyncMaterial(true);

    UE_LOG(LogTemp, Display, TEXT("DragonBloodPool: Initialized %d particles (%d waterfall) field=%s at %s"),
        ParticleCount, WaterfallCount, *FieldDim.ToString(), *GetActorLocation().ToString());
}

void ADragonBloodPool::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (SimViewExtension.IsValid())
    {
        SimViewExtension->Remove(GetUniqueID());
        SimViewExtension.Reset();
    }
    FlushRenderingCommands();
    SurfaceMID = nullptr;
    OutputDensityTexture = nullptr;
    BlockTexture = nullptr;
    Super::EndPlay(EndPlayReason);
}

void ADragonBloodPool::SyncMaterial(bool bActive)
{
    if (!SurfaceMesh) return;
    SurfaceMesh->SetVisibility(bActive);
    Firelight->SetVisibility(bActive && FirelightStrength > 0.f);
    if (!bActive || !SurfaceMID) return;

    if (!bLightsSearched || !CachedDirLight.IsValid() || !CachedSkyLight.IsValid())
    {
        if (!bLightsSearched) FindSceneLights();
    }

    FVector LightDir = FVector(-0.55f, -0.25f, 0.78f).GetSafeNormal();
    FLinearColor LightCol(0.65f, 0.80f, 1.0f, 1.0f);
    FLinearColor SkyCol(0.28f, 0.45f, 0.68f, 1.0f);

    if (UDirectionalLightComponent* Dir = CachedDirLight.Get())
    {
        LightDir = (-Dir->GetForwardVector()).GetSafeNormal();
        const float RawI = FMath::Max(0.f, Dir->Intensity);
        const float NormI = (RawI > 25.f) ? FMath::Clamp(FMath::Log2(RawI) * 0.16f, 0.3f, 2.0f) : FMath::Clamp(RawI / 3.5f, 0.2f, 2.2f);
        LightCol = FLinearColor(Dir->GetLightColor()) * NormI;
    }
    if (USkyLightComponent* Sky = CachedSkyLight.Get())
    {
        SkyCol = FLinearColor(Sky->GetLightColor()) * FMath::Clamp(Sky->Intensity * 0.7f, 0.1f, 2.0f);
    }

    const FVector BoxCenterWS = SurfaceMesh->GetComponentLocation();
    SurfaceMID->SetVectorParameterValue(TEXT("PoolBoxCenterWS"), FLinearColor(BoxCenterWS.X, BoxCenterWS.Y, BoxCenterWS.Z, PoolRadius));
    SurfaceMID->SetVectorParameterValue(TEXT("PoolHalfBox"), FLinearColor(HalfBox.X, HalfBox.Y, HalfBox.Z, ElapsedSeconds));
    SurfaceMID->SetVectorParameterValue(TEXT("WaterfallLocal"), FLinearColor(WaterfallCenter.X, WaterfallCenter.Y, WaterfallCenter.Z, WaterfallSpreadX));
    SurfaceMID->SetVectorParameterValue(TEXT("MainLightDir"), FLinearColor(LightDir.X, LightDir.Y, LightDir.Z, 1.f));
    SurfaceMID->SetVectorParameterValue(TEXT("MainLightColor"), LightCol);
    SurfaceMID->SetVectorParameterValue(TEXT("SkyLightColor"), SkyCol);
    SurfaceMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
    SurfaceMID->SetVectorParameterValue(TEXT("AbsorptionColor"), AbsorptionColor);
    SurfaceMID->SetVectorParameterValue(TEXT("MoltenGlowColor"), MoltenGlowColor);

    SurfaceMID->SetScalarParameterValue(TEXT("IsoThreshold"), IsoThreshold);
    SurfaceMID->SetScalarParameterValue(TEXT("RayStepSize"), RayStepSize);
    SurfaceMID->SetScalarParameterValue(TEXT("MaxRaySteps"), float(MaxRaySteps));
    SurfaceMID->SetScalarParameterValue(TEXT("Absorption"), Absorption);
    SurfaceMID->SetScalarParameterValue(TEXT("MoltenGlowStrength"), MoltenGlowStrength);
    SurfaceMID->SetScalarParameterValue(TEXT("RefractionStrength"), RefractionStrength);
    SurfaceMID->SetScalarParameterValue(TEXT("FresnelPower"), FresnelPower);
    SurfaceMID->SetScalarParameterValue(TEXT("ReflectionStrength"), ReflectionStrength);
    SurfaceMID->SetScalarParameterValue(TEXT("GlossStrength"), GlossStrength);
    SurfaceMID->SetScalarParameterValue(TEXT("SpecularRoughness"), SpecularRoughness);
}

void ADragonBloodPool::Tick(float DeltaTime)
{
    Super::Tick(DeltaTime);
    if (!SimViewExtension.IsValid() || !OutputDensityTexture) return;

    // Auto-sleep when player leaves Room 0 (0.00 ms GPU in R1-R4!)
    FVector4f PlayerLocalPos(0.f, 0.f, 0.f, 0.f);
    FVector4f PlayerLocalVel(0.f, 0.f, 0.f, 0.f);
    bool bShouldSleep = false;

    if (UWorld* World = GetWorld())
    {
        if (APlayerController* PC = World->GetFirstPlayerController())
        {
            if (APawn* Pawn = PC->GetPawn())
            {
                const auto* Sample = UZMFluidInteractionSubsystem::FindSample(Pawn);
                const FVector DeltaWS = (Sample ? Sample->Position : Pawn->GetActorLocation()) - GetActorLocation();
                const float Dist = DeltaWS.Size2D();
                bShouldSleep = (Dist > SleepDistance);
                if (!bShouldSleep)
                {
                    const FVector VelWS = Sample ? Sample->Velocity : Pawn->GetVelocity();
                    // PoolSim uses a 19.5 cm average base height plus local swells.
                    const double SurfaceZ = GetActorLocation().Z + 19.5;
                    const float Coupling = !Sample ? 1.f : !Sample->bGrounded ? 0.f :
                        1.f - FMath::SmoothStep(36.f, 85.f, float(FMath::Abs(Sample->Contact.Z - SurfaceZ)));
                    PlayerLocalPos = FVector4f((float)DeltaWS.X, (float)DeltaWS.Y, (float)DeltaWS.Z,
                        Sample ? 103.f + Sample->Radius : 145.f);
                    PlayerLocalVel = FVector4f((float)VelWS.X, (float)VelWS.Y, (float)VelWS.Z, Coupling);
                }
            }
        }
    }

    const bool bWasSleeping = bIsSleeping;
    bIsSleeping = bShouldSleep;
    if (bIsSleeping)
    {
        if (!bWasSleeping) SimViewExtension->SubmitPool(GetUniqueID(), nullptr, {});
        SyncMaterial(false);
        return;
    }

    const float SafeDt = FMath::Clamp(DeltaTime, 0.001f, 0.033f);
    ElapsedSeconds += SafeDt;

    FTextureRenderTargetResource* OutRes = OutputDensityTexture->GameThread_GetRenderTargetResource();
    DragonBloodPoolSim::FSimDispatchParams Frame{};
    if (OutRes)
    {
        Frame.FieldDim = FieldDim;
        Frame.NumParticles = FMath::Clamp(ParticleCount, 128, 2048);
        Frame.PoolCount = FMath::Clamp(ParticleCount - WaterfallCount, 64, Frame.NumParticles);
        Frame.DeltaTime = SafeDt;
        Frame.ElapsedTime = ElapsedSeconds;
        Frame.PoolRadius = PoolRadius;
        Frame.SmoothH = SmoothH;
        Frame.RestDensity = RestDensity;
        Frame.PressureStiff = PressureStiff;
        Frame.Viscosity = Viscosity;
        Frame.SwirlStrength = SwirlStrength;
        Frame.SplashStrength = SplashStrength;
        // Evaluate each vent once per frame. The SPH impulses, volume, droplets
        // and reflected light all follow the same rupture time.
        float Flash = 0.f;
        for (int32 I = 0; I < 12; ++I)
        {
            const float Period = 2.55f + 0.29f * ((I * 7) % 5);
            const float Cycle = ElapsedSeconds / Period + FMath::Frac(I * 0.618034f);
            FRandomStream RNG(1729 + 613 * I + 37 * FMath::FloorToInt(Cycle));
            const float Life = FMath::Frac(Cycle);
            const float Angle = 2.399963f * I + RNG.FRandRange(-.26f,.26f);
            const float R = PoolRadius * ((I % 3 == 0 ? .46f : .72f) + RNG.FRandRange(-.07f,.06f));
            const float Radius = FMath::Min(PoolRadius - R - 8.f, BubbleRadius * RNG.FRandRange(I%3 ? .48f : .89f,1.f));
            const float Rise = FMath::SmoothStep(.04f,.56f,Life);
            const float Burst = FMath::SmoothStep(.56f,.61f,Life) * (1.f - FMath::SmoothStep(.61f,.82f,Life));
            const float Scale = Rise * (1.f - FMath::SmoothStep(.57f,.64f,Life));
            Frame.Vents[I] = FVector4f(FMath::Cos(Angle)*R,FMath::Sin(Angle)*R,
                (26.f + Radius * .98f) * Scale * BoilStrength, Radius * (.23f + .77f * Rise));
            Frame.Pulses[I] = FVector4f(Burst * BoilStrength, (Life - .575f)*Period,
                JetHeight * BoilStrength * RNG.FRandRange(.68f,1.1f), RNG.FRand()*6.28f);
            Flash += Burst * Radius / 78.f;
        }
        Firelight->SetIntensity(FirelightStrength * (2.1f + FMath::Min(Flash, 2.5f) * 1.65f * BoilStrength));
        Frame.HalfBox = FVector3f((float)HalfBox.X, (float)HalfBox.Y, (float)HalfBox.Z);
        Frame.WaterfallCenter = FVector3f((float)WaterfallCenter.X, (float)WaterfallCenter.Y, (float)WaterfallCenter.Z);
        Frame.WaterfallSpreadX = WaterfallSpreadX;
        Frame.PlayerLocalPos = PlayerLocalPos;
        Frame.PlayerLocalVel = PlayerLocalVel;
        Frame.BlurSigma = FieldBlurSigma;
        Frame.BlurPasses = FieldBlurPasses;
    }

    const auto* Previous = SurfaceMID.Get();
    const auto Blocks = ZMVolumeSurface::Prepare(SurfaceMesh, SurfaceMaterial, BlockMaterial, SurfaceMID,
        BlockTexture, FieldDim, IsoThreshold, true, OutRes != nullptr);
    if (Previous != SurfaceMID) SurfaceMID->SetTextureParameterValue(TEXT("PoolField"), OutputDensityTexture);
    SimViewExtension->SubmitPool(GetUniqueID(), OutRes, Frame, Blocks);
    SyncMaterial(true);
}
