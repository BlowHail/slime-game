#include "SlimeCombatVfxComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Rendering/Texture2DResource.h"
#include "UObject/ConstructorHelpers.h"
#include <atomic>
#if WITH_EDITOR
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#endif

struct USlimeCombatVfxComponent::FTurfUpload
{
    FTurfUpload(int32 Width, int32 Height) : Region(0, 0, 0, 0, Width, Height)
    {
        Bytes.SetNumUninitialized(Width * Height);
    }
    FUpdateTextureRegion2D Region;
    TArray<uint8> Bytes;
    std::atomic<bool> bInFlight{false};
};

namespace
{
    TAutoConsoleVariable<int32> CVarGelQuality(TEXT("zm.Combat.GelQuality"), 2,
        TEXT("0 original, 1 simplified gel, 2 adaptive gel"));
    constexpr int32 GelStride = 8;
    TAutoConsoleVariable<int32> CVarBarrage(TEXT("zm.Combat.BarrageVfx"), 3,
        TEXT("0: original gel, 1: V0.21.3b, 2: layered liquid, 3: active gel. Requires GelQuality > 0."));
    TAutoConsoleVariable<int32> CVarWetTurf(TEXT("zm.Combat.WetTurf"), 1,
        TEXT("0: original ink, 1: wet film drawn behind the slime"));
    TAutoConsoleVariable<int32> CVarWhipVfx(TEXT("zm.Combat.WhipVfx"), 1,
        TEXT("0: legacy whip arc, 1: V0.21.3c aligned translucent whip arc, -1: missing-3c fallback to legacy, -2: simulate missing slash material"));
    const FName TurfHitNames[] = { TEXT("InkHit0"), TEXT("InkHit1"), TEXT("InkHit2") };
    const FName TurfFlowNames[] = { TEXT("InkFlow0"), TEXT("InkFlow1"), TEXT("InkFlow2") };
}

bool USlimeCombatVfxComponent::UseGel() const
{
    return GelISM && CVarGelQuality.GetValueOnGameThread() > 0;
}

bool USlimeCombatVfxComponent::UseBarrage() const
{
    return UseGel() && BarrageMID && CVarBarrage.GetValueOnGameThread() != 0;
}

bool USlimeCombatVfxComponent::UseLiquid() const
{
    return LiquidMID && UseBarrage() && CVarBarrage.GetValueOnGameThread() >= 2;
}

bool USlimeCombatVfxComponent::UseActiveGel() const
{
    return UseLiquid() && CVarBarrage.GetValueOnGameThread() >= 3;
}

void USlimeCombatVfxComponent::PrepareGelDetail(int32 MovingCount, float Dt)
{
    bFullDetail = MovingCount > 0 && MovingCount <= DetailCount && GelISM && CVarGelQuality.GetValueOnGameThread() >= 2;
    // Fade the whole volley across the detail boundary, including on a sudden split.
    const float Limit = FMath::Max(1.f, float(DetailCount));
    const float Target = 1.f - FMath::SmoothStep(0.55f * Limit, 1.25f * Limit, float(MovingCount));
    BarrageDetail = FMath::Lerp(BarrageDetail, Target, 1.f - FMath::Exp(-26.f * Dt));
    SatelliteDetail = 1.f - FMath::SmoothStep(Limit, 2.5f * Limit, float(MovingCount));
    if (!bFullDetail && !UseBarrage()) return;
    const APlayerController* PC = GetWorld()->GetFirstPlayerController();
    ViewOrigin = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : GetOwner()->GetActorLocation();
    // Arena cameras move back when the lens narrows. Match a 45-degree view
    // so that a large on-screen drop still has its close-up details.
    const float Fov = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetFOVAngle() : 45.f;
    LiquidDetailDistance = DetailDistance * FMath::Clamp(0.414214f /
        FMath::Tan(FMath::DegreesToRadians(FMath::Clamp(Fov, 15.f, 100.f) * 0.5f)), 1.f, 2.f);
}

bool USlimeCombatVfxComponent::ShowGelDetail(const FVector& Position) const
{
    return bFullDetail && FVector::DistSquared(ViewOrigin, Position) <= FMath::Square(UseLiquid() ? LiquidDetailDistance : DetailDistance);
}

USlimeCombatVfxComponent::USlimeCombatVfxComponent()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneObj(TEXT("/Engine/BasicShapes/Plane.Plane"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereObj(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderObj(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeObj(TEXT("/Engine/BasicShapes/Cone.Cone"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ArcMat(TEXT("/Game/ZM/Combat/M_SlimeSlapArc.M_SlimeSlapArc"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> DropMat(TEXT("/Game/ZM/Combat/M_SlimeDroplet.M_SlimeDroplet"));

    static ConstructorHelpers::FObjectFinder<UStaticMesh> DropMesh(TEXT("/Game/ZM/Combat/SM_GelDrop.SM_GelDrop"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Skin(TEXT("/Game/ZM/Combat/M_GelDrop.M_GelDrop"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> BarrageSkin(
        TEXT("/Game/ZM/Combat/M_GelDropBarrage.M_GelDropBarrage"), LOAD_NoWarn);
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> LiquidSkin(
        TEXT("/Game/ZM/Combat/M_GelDropLiquid.M_GelDropLiquid"), LOAD_NoWarn);
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> TurfMat(TEXT("/Game/ZM/Combat/M_SlimeTurfInk.M_SlimeTurfInk"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> WetMat(TEXT("/Game/ZM/Combat/M_SlimeTurfInkWet.M_SlimeTurfInkWet"));
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> SlashMat(
        TEXT("/Game/ZM/Combat/M_SlimeSlashArc.M_SlimeSlashArc"), LOAD_NoWarn);
    static ConstructorHelpers::FObjectFinderOptional<UMaterialInterface> Slash3cMat(
        TEXT("/Game/ZM/Combat/M_SlimeSlashArc3c.M_SlimeSlashArc3c"), LOAD_NoWarn);
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> RingMat(TEXT("/Game/ZM/Combat/M_SlimeShockRing.M_SlimeShockRing"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> BoltMat(TEXT("/Game/ZM/Combat/M_SlimeArcBolt.M_SlimeArcBolt"));
    GelMesh = DropMesh.Object;
    GelMaterial = Skin.Object;
    BarrageMaterial = BarrageSkin.Get();
    LiquidMaterial = LiquidSkin.Get();
    TurfInkMaterial = TurfMat.Object;
    WetTurfMaterial = WetMat.Get();
    SlashArcMaterial = SlashMat.Get();
    SlashArc3cMaterial = Slash3cMat.Get();
    ShockRingMaterial = RingMat.Object;
    ArcBoltMaterial = BoltMat.Object;
    PlaneMesh = PlaneObj.Object;
    SphereMesh = SphereObj.Object;
    CylinderMesh = CylinderObj.Object;
    ConeMesh = ConeObj.Object;
    SlapArcMaterial = ArcMat.Object;
    DropletMaterial = DropMat.Object;

    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
    Rng.Initialize(20261225);
}

void USlimeCombatVfxComponent::BeginPlay()
{
    Super::BeginPlay();
    EnsureComponents();
}

void USlimeCombatVfxComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (IsValid(DropletISM)) DropletISM->DestroyComponent();
    if (IsValid(BlobISM)) BlobISM->DestroyComponent();
    if (IsValid(ThreadISM)) ThreadISM->DestroyComponent();
    if (IsValid(SpikeISM)) SpikeISM->DestroyComponent();

    if (IsValid(GelISM)) GelISM->DestroyComponent();
    if (IsValid(AcidTrailISM)) AcidTrailISM->DestroyComponent();
    if (IsValid(TurfPatchISM)) TurfPatchISM->DestroyComponent();
    if (IsValid(TurfOverlayMesh)) TurfOverlayMesh->DestroyComponent();
    if (IsValid(SlashArcISM)) SlashArcISM->DestroyComponent();
    if (IsValid(ShockRingISM)) ShockRingISM->DestroyComponent();
    if (IsValid(ArcBoltISM)) ArcBoltISM->DestroyComponent();
    GelISM = nullptr;
    GelMID = nullptr;
    BarrageMID = nullptr;
    LiquidMID = nullptr;
    ResetGelContacts();
    AcidTrailISM = nullptr;
    AcidTrailMID = nullptr;
    AcidTransforms.Reset();
    TurfPatchISM = nullptr;
    TurfPatchMID = nullptr;
    TurfTransforms.Reset();
    TurfOverlayMesh = nullptr;
    TurfInkMID = nullptr;
    WetTurfMID = nullptr;
    TurfMaskTex = nullptr;
    for (auto& Upload : TurfUploads) Upload.Reset();
    TurfTexW = TurfTexH = 0;
    bTurfOverlayActive = false;
    SlashArcISM = nullptr;
    SlashArcTransforms.Reset();
    SlashArcData.Reset();
    SlashArcs.Reset();
    EffectiveSlashArcMode = SlimeWhipVisualMode::EMode::Hidden;
    ShockRingISM = nullptr;
    ShockRingTransforms.Reset();
    ShockRingData.Reset();
    ShockRings.Reset();
    ArcBoltISM = nullptr;
    ArcBoltMID = nullptr;
    ArcBoltTransforms.Reset();
    ArcBolts.Reset();
    DropletISM = nullptr;
    BlobISM = nullptr;
    ThreadISM = nullptr;
    SpikeISM = nullptr;
    SharedFluidMID = nullptr;
    Droplets.Reset();
    Spikes.Reset();
    bColorsSynced = false;
    Super::EndPlay(Reason);
}

void USlimeCombatVfxComponent::EnsureComponents()
{
    AActor* Owner = GetOwner();
    if (!Owner || !GetWorld() || GetWorld()->GetNetMode() == NM_DedicatedServer) return;

    if (!SharedFluidMID && DropletMaterial)
    {
        SharedFluidMID = UMaterialInstanceDynamic::Create(DropletMaterial, this);
    }

    if (!GelMID && GelMaterial)
    {
        GelMID = UMaterialInstanceDynamic::Create(GelMaterial, this);
        if (BarrageMaterial) BarrageMID = UMaterialInstanceDynamic::Create(BarrageMaterial, this);
        if (LiquidMaterial) LiquidMID = UMaterialInstanceDynamic::Create(LiquidMaterial, this);
    }

    auto CreatePoolISM = [&](TObjectPtr<UInstancedStaticMeshComponent>& Target, UStaticMesh* Mesh)
    {
        if (Target || !Mesh || !SharedFluidMID) return;
        UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Owner);
        ISM->SetStaticMesh(Mesh);
        const bool bGelPool = &Target == &GelISM;
        ISM->SetMaterial(0, bGelPool ? GelMID.Get() : SharedFluidMID.Get());
        if (bGelPool)
        {
            // These short-lived, unlit WPO shapes have no matching rigid SDF.
            // Moving them must not invalidate the global distance field or enter the TLAS.
            ISM->SetAffectDistanceFieldLighting(false);
            ISM->SetAffectDynamicIndirectLighting(false);
            ISM->SetVisibleInRayTracing(false);
            ISM->SetNumCustomDataFloats(GelStride);
            ISM->SetBoundsScale(4.f);
        }
        ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ISM->SetGenerateOverlapEvents(false);
        ISM->SetCanEverAffectNavigation(false);
        ISM->SetCastShadow(false);
        ISM->SetAbsolute(true, true, true);
        ISM->SetupAttachment(Owner->GetRootComponent());
        ISM->RegisterComponent();
        Target = ISM;
    };

    CreatePoolISM(DropletISM, SphereMesh);
    CreatePoolISM(BlobISM, SphereMesh);
    CreatePoolISM(ThreadISM, CylinderMesh);
    CreatePoolISM(SpikeISM, ConeMesh);
    if (GelMID) CreatePoolISM(GelISM, GelMesh);

    if (!AcidTrailISM && CylinderMesh && DropletMaterial)
    {
        AcidTrailMID = UMaterialInstanceDynamic::Create(DropletMaterial, this);
        if (AcidTrailMID)
        {
            AcidTrailMID->SetVectorParameterValue(TEXT("GelColor"), FLinearColor(0.16f, 0.96f, 0.34f, 1.f));
            AcidTrailMID->SetVectorParameterValue(TEXT("CoreGlowColor"), FLinearColor(0.68f, 1.00f, 0.30f, 1.f));
        }
        UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Owner);
        ISM->SetStaticMesh(CylinderMesh);
        if (AcidTrailMID) ISM->SetMaterial(0, AcidTrailMID);
        ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ISM->SetGenerateOverlapEvents(false);
        ISM->SetCanEverAffectNavigation(false);
        ISM->SetCastShadow(false);
        ISM->SetAffectDistanceFieldLighting(false);
        ISM->SetAffectDynamicIndirectLighting(false);
        ISM->SetVisibleInRayTracing(false);
        ISM->SetAbsolute(true, true, true);
        ISM->SetupAttachment(Owner->GetRootComponent());
        ISM->RegisterComponent();
        AcidTrailISM = ISM;
    }

    if (!TurfPatchISM && CylinderMesh && DropletMaterial)
    {
        TurfPatchMID = UMaterialInstanceDynamic::Create(DropletMaterial, this);
        if (TurfPatchMID)
        {
            // Electric Splatoon aqua-lime glossy slime turf distinct from amber body & red enemy telegraphs.
            TurfPatchMID->SetVectorParameterValue(TEXT("GelColor"), FLinearColor(0.05f, 0.88f, 0.72f, 1.f));
            TurfPatchMID->SetVectorParameterValue(TEXT("CoreGlowColor"), FLinearColor(0.42f, 1.00f, 0.78f, 1.f));
        }
        UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Owner);
        ISM->SetStaticMesh(CylinderMesh);
        if (TurfPatchMID) ISM->SetMaterial(0, TurfPatchMID);
        ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ISM->SetGenerateOverlapEvents(false);
        ISM->SetCanEverAffectNavigation(false);
        ISM->SetCastShadow(false);
        ISM->SetAffectDistanceFieldLighting(false);
        ISM->SetAffectDynamicIndirectLighting(false);
        ISM->SetVisibleInRayTracing(false);
        ISM->SetAbsolute(true, true, true);
        ISM->SetupAttachment(Owner->GetRootComponent());
        ISM->RegisterComponent();
        TurfPatchISM = ISM;
    }

    if (!TurfOverlayMesh && PlaneMesh && TurfInkMaterial)
    {
        TurfInkMID = UMaterialInstanceDynamic::Create(TurfInkMaterial, this);
        if (WetTurfMaterial) WetTurfMID = UMaterialInstanceDynamic::Create(WetTurfMaterial, this);
        if (IsValid(TurfMaskTex))
        {
            if (TurfInkMID) TurfInkMID->SetTextureParameterValue(TEXT("InkMaskTex"), TurfMaskTex);
            if (WetTurfMID) WetTurfMID->SetTextureParameterValue(TEXT("InkMaskTex"), TurfMaskTex);
        }
        UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(Owner);
        MeshComp->SetStaticMesh(PlaneMesh);
        TurfOverlayMesh = MeshComp;
        SelectTurfMaterial();
        MeshComp->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        MeshComp->SetGenerateOverlapEvents(false);
        MeshComp->SetCanEverAffectNavigation(false);
        MeshComp->SetCastShadow(false);
        MeshComp->SetAffectDistanceFieldLighting(false);
        MeshComp->SetAffectDynamicIndirectLighting(false);
        MeshComp->SetVisibleInRayTracing(false);
        MeshComp->SetAbsolute(true, true, true);
        MeshComp->SetVisibility(false);
        MeshComp->SetupAttachment(Owner->GetRootComponent());
        MeshComp->RegisterComponent();
    }

    if (!IsValid(SlashArcISM) && IsValid(PlaneMesh) && (IsValid(SlashArc3cMaterial) || IsValid(SlashArcMaterial)))
    {
        UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Owner);
        ISM->SetStaticMesh(PlaneMesh);
        ISM->SetNumCustomDataFloats(6);
        ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ISM->SetGenerateOverlapEvents(false);
        ISM->SetCanEverAffectNavigation(false);
        ISM->SetCastShadow(false);
        ISM->SetAffectDistanceFieldLighting(false);
        ISM->SetAffectDynamicIndirectLighting(false);
        ISM->SetVisibleInRayTracing(false);
        ISM->SetAbsolute(true, true, true);
        ISM->SetupAttachment(Owner->GetRootComponent());
        ISM->SetVisibility(false);
        ISM->RegisterComponent();
        SlashArcISM = ISM;
        SelectSlashArcMaterial();
    }

    if (!ShockRingISM && PlaneMesh && ShockRingMaterial)
    {
        UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Owner);
        ISM->SetStaticMesh(PlaneMesh);
        ISM->SetMaterial(0, ShockRingMaterial);
        ISM->SetNumCustomDataFloats(4);
        ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ISM->SetGenerateOverlapEvents(false);
        ISM->SetCanEverAffectNavigation(false);
        ISM->SetCastShadow(false);
        ISM->SetAffectDistanceFieldLighting(false);
        ISM->SetAffectDynamicIndirectLighting(false);
        ISM->SetVisibleInRayTracing(false);
        ISM->SetAbsolute(true, true, true);
        ISM->SetupAttachment(Owner->GetRootComponent());
        ISM->RegisterComponent();
        ShockRingISM = ISM;
    }

    if (!ArcBoltISM && CylinderMesh && (ArcBoltMaterial || DropletMaterial))
    {
        UMaterialInterface* BoltMatToUse = ArcBoltMaterial ? ArcBoltMaterial.Get() : DropletMaterial.Get();
        ArcBoltMID = UMaterialInstanceDynamic::Create(BoltMatToUse, this);
        if (ArcBoltMID && !ArcBoltMaterial)
        {
            ArcBoltMID->SetVectorParameterValue(TEXT("GelColor"), FLinearColor(0.28f, 0.85f, 1.00f, 1.f));
            ArcBoltMID->SetVectorParameterValue(TEXT("CoreGlowColor"), FLinearColor(0.82f, 0.96f, 1.00f, 1.f));
        }
        UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Owner);
        ISM->SetStaticMesh(CylinderMesh);
        if (ArcBoltMID) ISM->SetMaterial(0, ArcBoltMID);
        ISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ISM->SetGenerateOverlapEvents(false);
        ISM->SetCanEverAffectNavigation(false);
        ISM->SetCastShadow(false);
        ISM->SetAffectDistanceFieldLighting(false);
        ISM->SetAffectDynamicIndirectLighting(false);
        ISM->SetVisibleInRayTracing(false);
        ISM->SetAbsolute(true, true, true);
        ISM->SetupAttachment(Owner->GetRootComponent());
        ISM->RegisterComponent();
        ArcBoltISM = ISM;
    }
}

int32 USlimeCombatVfxComponent::GetAcidTrailInstanceCount() const
{
    return IsValid(AcidTrailISM) ? AcidTrailISM->GetInstanceCount() : 0;
}

int32 USlimeCombatVfxComponent::GetTurfInstanceCount() const
{
    if (bTurfOverlayActive && IsValid(TurfOverlayMesh)) return 1;
    return IsValid(TurfPatchISM) ? TurfPatchISM->GetInstanceCount() : 0;
}

bool USlimeCombatVfxComponent::HasTurfOverlay() const
{
    if (!bTurfOverlayActive || !IsValid(TurfOverlayMesh) || !TurfOverlayMesh->IsRegistered() ||
        !TurfOverlayMesh->IsVisible() || !TurfOverlayMesh->GetStaticMesh() ||
        !IsValid(TurfMaskTex) || !TurfMaskTex->GetResource() ||
        !TurfMaskTex->GetResource()->GetTexture2DResource() || !TurfInkMID)
    {
        return false;
    }
    const UMaterialInterface* ActiveMaterial = TurfOverlayMesh->GetMaterial(0);
    return ActiveMaterial && (ActiveMaterial == TurfInkMID.Get() || ActiveMaterial == WetTurfMID.Get());
}

void USlimeCombatVfxComponent::HideTurfOverlay()
{
    bTurfOverlayActive = false;
    if (IsValid(TurfOverlayMesh) && TurfOverlayMesh->IsVisible()) TurfOverlayMesh->SetVisibility(false);
}

void USlimeCombatVfxComponent::ResetTurfPulses()
{
    for (int32 I = 0; I < UE_ARRAY_COUNT(TurfPulses); ++I)
    {
        if (WetTurfMID && TurfPulses[I].Start >= 0.f)
            WetTurfMID->SetVectorParameterValue(TurfHitNames[I], FLinearColor::Black);
        TurfPulses[I] = {};
    }
}

void USlimeCombatVfxComponent::SelectTurfMaterial()
{
    const bool bWet = WetTurfMID && CVarWetTurf.GetValueOnGameThread() != 0;
    UMaterialInstanceDynamic* Desired = bWet ? WetTurfMID.Get() : TurfInkMID.Get();
    if (!Desired || TurfOverlayMesh->GetMaterial(0) == Desired) return;
    // Both wet film and ray-marched slime render BeforeDOF. Distance sorting a room-sized
    // plane against the moving player is unstable. Draw below mist (-1) and the body (0).
    TurfOverlayMesh->SetTranslucentSortPriority(bWet ? -2 : 0);
    TurfOverlayMesh->SetMaterial(0, Desired);
}

void USlimeCombatVfxComponent::ShowTurfImpact(const FVector& RelativePosition, const FVector& Direction, float RadiusCm)
{
    if (!WetTurfMID || !GetWorld() || !CVarWetTurf.GetValueOnGameThread()) return;
    const float Now = GetWorld()->GetTimeSeconds();
    const FVector2D Pos(RelativePosition);
    int32 Slot = 0;
    for (int32 I = 0; I < UE_ARRAY_COUNT(TurfPulses); ++I)
    {
        const FTurfPulse& Pulse = TurfPulses[I];
        if (Now - Pulse.Start < 0.14f && FVector2D::DistSquared(Pos, Pulse.Center) < FMath::Square(0.35f * RadiusCm))
        {
            Slot = I;
            break;
        }
        if (Pulse.Start < TurfPulses[Slot].Start) Slot = I;
    }
    TurfPulses[Slot] = {Pos, Now};
    WetTurfMID->SetVectorParameterValue(TurfHitNames[Slot], FLinearColor(Pos.X, Pos.Y, RadiusCm));
    WetTurfMID->SetVectorParameterValue(TurfFlowNames[Slot], FLinearColor(Direction.X, Direction.Y, Now));
}

bool USlimeCombatVfxComponent::UpdateTurfInkTexture(const FVector& GridOrigin, float WorldWidthCm, float WorldHeightCm,
    float FloorZ, int32 TexW, int32 TexH, const TArray<uint8>& MaskBytes, bool bAnyActive, bool bRebindEmpty)
{
    EnsureComponents();
    const auto Fail = [this]()
    {
        // A stale mask may contain moved/recalled globs. Never draw it alongside the fallback.
        HideTurfOverlay();
        return false;
    };
    if (!IsValid(TurfOverlayMesh) || !TurfOverlayMesh->IsRegistered() || !TurfOverlayMesh->GetStaticMesh() ||
        !TurfInkMID || TexW <= 0 || TexH <= 0 || MaskBytes.Num() != TexW * TexH ||
        !FMath::IsFinite(WorldWidthCm) || !FMath::IsFinite(WorldHeightCm) ||
        WorldWidthCm <= 0.f || WorldHeightCm <= 0.f || !FMath::IsFinite(FloorZ))
    {
        return Fail();
    }

    if (!bAnyActive && !bRebindEmpty)
    {
        ResetTurfPulses();
        HideTurfOverlay();
        return true;
    }

    if (!IsValid(TurfMaskTex) || TurfTexW != TexW || TurfTexH != TexH)
    {
        TurfMaskTex = UTexture2D::CreateTransient(TexW, TexH, PF_G8);
        if (!TurfMaskTex) return Fail();
        TurfMaskTex->NeverStream = true;
        TurfMaskTex->SRGB = false;
        TurfMaskTex->Filter = TF_Bilinear;
        TurfMaskTex->AddressX = TA_Clamp;
        TurfMaskTex->AddressY = TA_Clamp;
        TurfMaskTex->CompressionSettings = TC_Grayscale;
        TurfMaskTex->UpdateResource();
        TurfInkMID->SetTextureParameterValue(TEXT("InkMaskTex"), TurfMaskTex);
        if (WetTurfMID) WetTurfMID->SetTextureParameterValue(TEXT("InkMaskTex"), TurfMaskTex);
        TurfTexW = TexW;
        TurfTexH = TexH;
        for (auto& Upload : TurfUploads)
        {
            Upload = MakeShared<FTurfUpload, ESPMode::ThreadSafe>(TexW, TexH);
        }
        TurfUploadSlot = 0;
    }

    // This is a transient, non-streaming 2D texture. UTexture::UpdateResource queues InitResource
    // before UpdateTextureRegions queues the upload. Do not read render-thread-owned
    // FRenderResource::IsInitialized/ListIndex on the game thread or wait on a render fence.
    // Check the same game-thread preconditions as UpdateTextureRegions so a rejected upload
    // cannot silently suppress the 3D fallback or leave an upload-ring slot in flight.
    if (!TurfMaskTex->GetResource() || !TurfMaskTex->GetResource()->GetTexture2DResource() ||
        TurfMaskTex->IsCurrentlyVirtualTextured() || TurfMaskTex->IsStreamable()) return Fail();
    SelectTurfMaterial();
    const UMaterialInterface* ActiveMaterial = TurfOverlayMesh->GetMaterial(0);
    if (!ActiveMaterial || (ActiveMaterial != TurfInkMID.Get() && ActiveMaterial != WetTurfMID.Get())) return Fail();
    // Only the game thread acquires a slot. Cleanup can run after resize or EndPlay.
    int32 Tried = 0;
    while (!TurfUploads[TurfUploadSlot].IsValid() ||
        TurfUploads[TurfUploadSlot]->bInFlight.load(std::memory_order_acquire))
    {
        if (++Tried == TurfUploadRingSize) return Fail();
        TurfUploadSlot = (TurfUploadSlot + 1) % TurfUploadRingSize;
    }
    const auto Upload = TurfUploads[TurfUploadSlot];
    TurfUploadSlot = (TurfUploadSlot + 1) % TurfUploadRingSize;
    FMemory::Memcpy(Upload->Bytes.GetData(), MaskBytes.GetData(), MaskBytes.Num());
    Upload->bInFlight.store(true, std::memory_order_release);
    TurfMaskTex->UpdateTextureRegions(0, 1, &Upload->Region, TexW, 1, Upload->Bytes.GetData(),
        [Upload](uint8*, const FUpdateTextureRegion2D*)
        {
            Upload->bInFlight.store(false, std::memory_order_release);
        });
    // UpdateTextureRegions enqueues the upload before visibility/instance updates on the render queue.
    // The caller may omit the fallback only after this successful submission.
    const FVector Center(
        GridOrigin.X + static_cast<double>(WorldWidthCm) * 0.5,
        GridOrigin.Y + static_cast<double>(WorldHeightCm) * 0.5,
        static_cast<double>(FloorZ) + 1.8);
    // Engine BasicShapes/Plane is 100x100 cm with UV.x along +X and UV.y along +Y.
    TurfOverlayMesh->SetWorldLocationAndRotation(Center, FRotator::ZeroRotator);
    TurfOverlayMesh->SetWorldScale3D(FVector(WorldWidthCm / 100.f, WorldHeightCm / 100.f, 1.f));
    if (TurfOverlayMesh->IsVisible() != bAnyActive) TurfOverlayMesh->SetVisibility(bAnyActive);
    bTurfOverlayActive = bAnyActive;
    if (IsValid(TurfPatchISM) && TurfPatchISM->GetInstanceCount() > 0) TurfPatchISM->ClearInstances();
    return true;
}

void USlimeCombatVfxComponent::UpdateTurfVisuals(const TArray<FSlimeVisualTurfPatch>& InPatches)
{
    // Legacy cylinder-disc fallback only used if TurfOverlayMesh failed to initialize.
    if (IsValid(TurfOverlayMesh)) return;
    EnsureComponents();
    if (!IsValid(TurfPatchISM)) return;

    TurfTransforms.Reset(InPatches.Num());
    for (int32 I = 0; I < InPatches.Num(); ++I)
    {
        const FSlimeVisualTurfPatch& P = InPatches[I];
        const float Alpha = FMath::Clamp(P.Alpha, 0.08f, 1.f);
        const float SmoothFade = FMath::SmoothStep(0.f, 0.28f, Alpha);
        const float DiamScale = (P.RadiusCm * 2.18f * (0.62f + 0.38f * SmoothFade)) / 100.f;
        const float SquashX = DiamScale * (0.94f + 0.14f * FMath::Abs(FMath::Sin(P.YawDeg * 0.01745f)));
        const float SquashY = DiamScale * (0.94f + 0.14f * FMath::Abs(FMath::Cos(P.YawDeg * 0.01745f)));
        const float HeightScale = 0.028f * (0.45f + 0.55f * SmoothFade);
        const double ZLift = 1.6 + static_cast<double>(I % 7) * 0.14;
        const FQuat Rot(FVector::UpVector, FMath::DegreesToRadians(P.YawDeg));
        TurfTransforms.Emplace(Rot, P.Location + FVector(0.0, 0.0, ZLift), FVector(SquashX, SquashY, HeightScale));
    }
    SubmitInstances(TurfPatchISM, TurfTransforms);
}

SlimeWhipVisualMode::EMode USlimeCombatVfxComponent::ResolveSlashArcMode() const
{
    return SlimeWhipVisualMode::Resolve(CVarWhipVfx.GetValueOnGameThread(), IsValid(PlaneMesh),
        IsValid(SlashArcMaterial), IsValid(SlashArc3cMaterial));
}

bool USlimeCombatVfxComponent::UseWhip3c() const
{
    return ResolveSlashArcMode() == SlimeWhipVisualMode::EMode::Whip3c;
}

void USlimeCombatVfxComponent::ClearSlashArcInstances()
{
    SlashArcs.Reset();
    SlashArcTransforms.Reset();
    SlashArcData.Reset();
    if (IsValid(SlashArcISM) && SlashArcISM->GetInstanceCount() > 0) SlashArcISM->ClearInstances();
}

void USlimeCombatVfxComponent::SelectSlashArcMaterial()
{
    using SlimeWhipVisualMode::EMode;
    if (!IsValid(SlashArcISM) || !SlashArcISM->IsRegistered() || !SlashArcISM->GetStaticMesh())
    {
        ClearSlashArcInstances();
        EffectiveSlashArcMode = EMode::Hidden;
        if (IsValid(SlashArcISM) && SlashArcISM->IsVisible()) SlashArcISM->SetVisibility(false);
        return;
    }

    const EMode Mode = ResolveSlashArcMode();
    UMaterialInterface* Desired = Mode == EMode::Whip3c ? SlashArc3cMaterial.Get()
        : (Mode == EMode::Legacy ? SlashArcMaterial.Get() : nullptr);
    const bool bMaterialChanged = Desired && SlashArcISM->GetMaterial(0) != Desired;
    if (SlimeWhipVisualMode::MustClear(EffectiveSlashArcMode, Mode, bMaterialChanged))
    {
        // Existing arcs have mode-specific origin, nominal radius, angle and color.
        // Do not reinterpret a live arc using the other material/scale, or revive a hidden arc.
        ClearSlashArcInstances();
    }
    EffectiveSlashArcMode = Mode;
    if (!Desired)
    {
        if (SlashArcISM->IsVisible()) SlashArcISM->SetVisibility(false);
        return;
    }
    if (bMaterialChanged) SlashArcISM->SetMaterial(0, Desired);
    if (!SlashArcISM->IsVisible()) SlashArcISM->SetVisibility(true);
}

void USlimeCombatVfxComponent::SpawnWhipCleaveVisual(const FVector& Origin, const FVector& Direction, float RadiusCm, float HalfAngleDeg,
    const FLinearColor& GelColor, const FLinearColor& CoreGlowColor, float SweepSign, bool bDidHit)
{
    EnsureComponents();
    SelectSlashArcMaterial();
    const bool bUse3c = EffectiveSlashArcMode == SlimeWhipVisualMode::EMode::Whip3c;
    if (!bUse3c)
    {
        SyncFluidColors(GelColor, CoreGlowColor);
    }
    const FVector Dir = Direction.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) return;

    // V0.20.2 / V0.21.3c Sweeping HLSL liquid crescent arc (or dual-jaw 360 Chomp when SweepSign == 0).
    if (IsValid(SlashArcISM) && EffectiveSlashArcMode != SlimeWhipVisualMode::EMode::Hidden && SlashArcISM->IsVisible())
    {
        if (SlashArcs.Num() >= 18) SlashArcs.RemoveAt(0);
        FSlashArcVfx S;
#if WITH_EDITOR
        static const bool bWhipBenchAudit = FParse::Param(FCommandLine::Get(), TEXT("ZMWhipBench"));
        if (bWhipBenchAudit) S.AuditSerial = ++SlashArcSerialCounter;
#endif
        S.Origin = Origin + FVector(0.0, 0.0, bUse3c ? 6.0 : 32.0);
        S.Direction = Dir;
        S.RadiusCm = RadiusCm;
        S.HalfAngleRad = FMath::DegreesToRadians(FMath::Clamp(HalfAngleDeg, 25.f, 180.f));
        S.SweepSign = SweepSign;
        S.Color = bUse3c ? GelColor : FLinearColor::LerpUsingHSV(GelColor, CoreGlowColor, 0.42f);
        S.Age = 0.f;
        S.Lifetime = FMath::Abs(SweepSign) < 0.25f ? 0.26f : 0.18f;
        SlashArcs.Add(S);
    }
    if (!bUse3c)
    {
        if (FMath::Abs(SweepSign) < 0.25f)
        {
            SpawnShockRing(Origin, RadiusCm * 1.05f, CoreGlowColor, 0.28f);
        }
        SpawnImpactSplash(Origin + Dir * (RadiusCm * 0.42), Dir, RadiusCm * 0.78f, 8, FMath::Abs(SweepSign) < 0.25f, GelColor, CoreGlowColor);
    }
    // Under V0.21.3c: whiff leaves ONLY the sweeping liquid arc trajectory (zero splash, zero shock ring).
    // Localized hit splashes are spawned explicitly at confirmed target hit positions via SpawnWhipHitSplashes().
}

void USlimeCombatVfxComponent::SpawnWhipHitSplashes(TConstArrayView<FVector> HitPositions, const FVector& Origin)
{
    EnsureComponents();
    if (!DropletISM || HitPositions.IsEmpty()) return;

    // Cap per-swing target splash bursts to keep 200/500-mob swings crisp and within droplet pool budget.
    const int32 MaxTargets = FMath::Min(HitPositions.Num(), 5);
    const int32 PerTarget = MaxTargets <= 2 ? 4 : 3;
    for (int32 TIdx = 0; TIdx < MaxTargets; ++TIdx)
    {
        const FVector HitPos = HitPositions[TIdx];
        const FVector OutAxis = (HitPos - Origin).GetSafeNormal2D();
        const FVector Dir = OutAxis.IsNearlyZero() ? FVector::ForwardVector : OutAxis;
        const float BaseYaw = static_cast<float>(Dir.Rotation().Yaw);

        for (int32 I = 0; I < PerTarget; ++I)
        {
            if (Droplets.Num() >= 84) Droplets.RemoveAt(0);
            const float Frac = PerTarget > 1 ? static_cast<float>(I) / static_cast<float>(PerTarget - 1) : 0.5f;
            const float YawDeg = BaseYaw + FMath::Lerp(-48.f, 48.f, Frac) + Rng.FRandRange(-8.f, 8.f);
            const FVector SprayDir = FRotator(0.f, YawDeg, 0.f).Vector();

            FDroplet D;
            D.FloorZ = static_cast<float>(Origin.Z);
            D.Pos = HitPos + SprayDir * Rng.FRandRange(6.f, 16.f) + FVector(0.0, 0.0, 18.0);
            D.Vel = SprayDir * Rng.FRandRange(240.f, 480.f) + FVector(0.0, 0.0, Rng.FRandRange(110.f, 220.f));
            D.Age = 0.f;
            D.Lifetime = Rng.FRandRange(0.14f, 0.22f);
            D.BaseScale = Rng.FRandRange(0.065f, 0.115f);
            D.bSplat = false;
            D.bInwardRecall = false;
            Droplets.Add(D);
        }
    }
}

void USlimeCombatVfxComponent::SpawnDevourAbsorption(const FVector& DevourLoc)
{
    EnsureComponents();
    if (!DropletISM) return;
    // Snapshot world position only (never holds recycled pool slot refs); plump gel droplets arc inward to slime in 150-240ms.
    const FVector OwnerCenter = GetOwner() ? GetOwner()->GetActorLocation() : DevourLoc;
    const FVector ToOwner = (OwnerCenter - DevourLoc).GetSafeNormal2D();
    const FVector Side(-ToOwner.Y, ToOwner.X, 0.0);
    constexpr int32 Count = 6;
    for (int32 I = 0; I < Count; ++I)
    {
        if (Droplets.Num() >= 84) Droplets.RemoveAt(0);
        const float Frac = (static_cast<float>(I) - 2.5f) / 2.5f; // -1..+1
        const float SideSpread = Frac * 32.f;
        const float BackOffset = -FMath::Abs(Frac) * 18.f;
        FDroplet D;
        D.FloorZ = static_cast<float>(DevourLoc.Z);
        D.Pos = DevourLoc + Side * SideSpread + ToOwner * BackOffset + FVector(0.0, 0.0, 18.0 + FMath::Abs(Frac) * 8.0);
        D.TargetPos = OwnerCenter + FVector(0.0, 0.0, 20.0);
        D.Vel = ToOwner * (540.0 + (1.0 - FMath::Abs(Frac)) * 180.0) + Side * (SideSpread * 5.5) + FVector(0.0, 0.0, 110.0);
        D.Age = 0.f;
        D.Lifetime = 0.15f + 0.018f * static_cast<float>(I);
        D.BaseScale = 0.095f + 0.035f * (1.0f - FMath::Abs(Frac));
        D.bSplat = false;
        D.bInwardRecall = true;
        Droplets.Add(D);
    }
}

void USlimeCombatVfxComponent::SpawnShockRing(const FVector& Center, float RadiusCm, const FLinearColor& Color, float DurationSeconds)
{
    EnsureComponents();
    if (!IsValid(ShockRingISM) || RadiusCm <= 10.f) return;
    if (ShockRings.Num() >= 24) ShockRings.RemoveAt(0);
    FShockRingVfx R;
    R.Center = Center + FVector(0.0, 0.0, 12.0);
    R.RadiusCm = RadiusCm;
    R.Color = Color;
    R.Age = 0.f;
    R.Lifetime = FMath::Max(0.12f, DurationSeconds);
    ShockRings.Add(R);
}

void USlimeCombatVfxComponent::SpawnArcBolt(const FVector& Start, const FVector& End, float DurationSeconds)
{
    EnsureComponents();
    if (!IsValid(ArcBoltISM)) return;
    if (FVector::DistSquared(Start, End) < 64.0) return;
    if (ArcBolts.Num() >= 36)
    {
        ArcBolts.RemoveAt(0);
    }
    FArcBoltVfx B;
    B.Start = Start + FVector(0.0, 0.0, 32.0);
    B.End = End + FVector(0.0, 0.0, 32.0);
    B.Age = 0.f;
    B.Lifetime = FMath::Max(0.08f, DurationSeconds);
    B.Seed = Rng.FRandRange(0.f, 6.28f);
    ArcBolts.Add(B);
}

int32 USlimeCombatVfxComponent::GetArcBoltInstanceCount() const
{
    return IsValid(ArcBoltISM) ? ArcBoltISM->GetInstanceCount() : 0;
}

#if WITH_EDITOR
void USlimeCombatVfxComponent::GetSlashArcAuditList(TArray<FSlashArcAuditInfo>& OutList) const
{
    OutList.Reset(SlashArcs.Num());
    for (const FSlashArcVfx& S : SlashArcs)
    {
        FSlashArcAuditInfo Info;
        Info.Serial = S.AuditSerial;
        Info.Origin = S.Origin;
        Info.Direction = S.Direction;
        Info.RadiusCm = S.RadiusCm;
        Info.HalfAngleRad = S.HalfAngleRad;
        Info.SweepSign = S.SweepSign;
        Info.Age = S.Age;
        Info.Lifetime = S.Lifetime;
        Info.Color = S.Color;
        OutList.Add(Info);
    }
}

FString USlimeCombatVfxComponent::GetSlashArcActiveMaterialName() const
{
    if (!IsValid(SlashArcISM)) return TEXT("None");
    if (!IsSlashArcVisible()) return TEXT("Hidden");
    UMaterialInterface* Mat = SlashArcISM->GetMaterial(0);
    return Mat ? Mat->GetPathName() : TEXT("NullMaterial");
}
int32 USlimeCombatVfxComponent::GetSlashArcRequestedMode() const
{
    return CVarWhipVfx.GetValueOnGameThread();
}

bool USlimeCombatVfxComponent::IsSlashArcVisible() const
{
    return IsValid(SlashArcISM) && SlashArcISM->IsVisible() &&
        EffectiveSlashArcMode != SlimeWhipVisualMode::EMode::Hidden;
}

int32 USlimeCombatVfxComponent::GetSlashArcVisibleInstanceCount() const
{
    return IsSlashArcVisible() ? SlashArcISM->GetInstanceCount() : 0;
}
#endif

void USlimeCombatVfxComponent::UpdateAcidTrailVisuals(const TArray<FSlimeVisualAcidSegment>& InSegments)
{
    EnsureComponents();
    if (!IsValid(AcidTrailISM)) return;

    AcidTransforms.Reset(InSegments.Num() * 2);
    for (const FSlimeVisualAcidSegment& Seg : InSegments)
    {
        const float Alpha = FMath::Clamp(Seg.Alpha, 0.05f, 1.f);
        const FVector Delta = Seg.End - Seg.Start;
        const float Len = FMath::Max(24.f, static_cast<float>(Delta.Size2D()));
        const FVector Dir = Delta.IsNearlyZero() ? FVector::ForwardVector : Delta.GetSafeNormal2D();
        const FVector Mid = (Seg.Start + Seg.End) * 0.5 + FVector(0.0, 0.0, 2.5);
        const FQuat Rot = Dir.ToOrientationQuat();
        const float WidthScale = (Seg.RadiusCm * 1.45f * (0.55f + 0.45f * Alpha)) / 100.f;
        const float LengthScale = (Len + Seg.RadiusCm * 0.85f) / 100.f;
        const float HeightScale = (0.042f * Alpha);

        // Smooth flattened elliptical acid pool strip hugging the arena floor
        AcidTransforms.Emplace(Rot, Mid, FVector(LengthScale, WidthScale, HeightScale));
    }
    SubmitInstances(AcidTrailISM, AcidTransforms);
}

void USlimeCombatVfxComponent::SyncFluidColors(const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    EnsureComponents();
    if (!SharedFluidMID) return;
    if (bColorsSynced && LastGelColor.Equals(GelColor, 1e-3f) && LastCoreGlowColor.Equals(CoreGlowColor, 1e-3f))
    {
        return;
    }
    LastGelColor = GelColor;
    LastCoreGlowColor = CoreGlowColor;
    bColorsSynced = true;
    if (GelMID)
    {
        GelMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
        GelMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);
    }
    if (BarrageMID)
    {
        BarrageMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
        BarrageMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);
    }
    if (LiquidMID)
    {
        LiquidMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
        LiquidMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);
    }
    // Preserve M_SlimeTurfInkWet's exact jewel-like luminance profile (deep translucent Core ~0.135,
    // 2.2x brighter wet Edge/lip ~0.30, crisp Spec ~0.85) while adapting cleanly to any slime hue (red/green/aqua).
    const float GelPeak = FMath::Max(0.05f, FMath::Max3(GelColor.R, GelColor.G, GelColor.B));
    const FLinearColor NormGel(GelColor.R / GelPeak, GelColor.G / GelPeak, GelColor.B / GelPeak, 1.f);
    const float CorePeak = FMath::Max(0.05f, FMath::Max3(CoreGlowColor.R, CoreGlowColor.G, CoreGlowColor.B));
    const FLinearColor NormCore(CoreGlowColor.R / CorePeak, CoreGlowColor.G / CorePeak, CoreGlowColor.B / CorePeak, 1.f);
    const FLinearColor InkCore(
        NormGel.R * NormGel.R * 0.140f,
        NormGel.G * NormGel.G * 0.140f,
        NormGel.B * NormGel.B * 0.140f,
        1.f);
    const FLinearColor InkEdge(
        NormGel.R * 0.300f,
        NormGel.G * 0.300f,
        NormGel.B * 0.300f,
        1.f);
    const FLinearColor InkSpec(
        FMath::Lerp(1.f, NormCore.R, 0.55f) * 0.86f,
        FMath::Lerp(1.f, NormCore.G, 0.55f) * 0.86f,
        FMath::Lerp(1.f, NormCore.B, 0.55f) * 0.86f,
        1.f);
    if (WetTurfMID)
    {
        WetTurfMID->SetVectorParameterValue(TEXT("InkCoreColor"), InkCore);
        WetTurfMID->SetVectorParameterValue(TEXT("InkEdgeColor"), InkEdge);
        WetTurfMID->SetVectorParameterValue(TEXT("InkSpecColor"), InkSpec);
    }
    if (TurfInkMID)
    {
        TurfInkMID->SetVectorParameterValue(TEXT("InkCoreColor"), InkCore);
        TurfInkMID->SetVectorParameterValue(TEXT("InkEdgeColor"), InkEdge);
        TurfInkMID->SetVectorParameterValue(TEXT("InkSpecColor"), InkSpec);
    }
    SharedFluidMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
    SharedFluidMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);
}

// Dense prefix stays live. Only add or retire the changing suffix.
void USlimeCombatVfxComponent::SubmitInstances(UInstancedStaticMeshComponent* Pool,
    const TArray<FTransform>& Poses, TConstArrayView<float> Custom)
{
    if (!Pool) return;
    const int32 Old = Pool->GetInstanceCount();
    const int32 Count = Poses.Num();
    if (Count == 0)
    {
        if (Old) Pool->ClearInstances();
        return;
    }
    if (Old > Count)
    {
        TArray<int32> Retire;
        Retire.Reserve(Old - Count);
        for (int32 I = Old - 1; I >= Count; --I) Retire.Add(I);
        Pool->RemoveInstances(Retire, true);
    }
    else if (Old < Count)
    {
        TArray<FTransform> Added(Poses.GetData() + Old, Count - Old);
        Pool->AddInstances(Added, false, true, false);
    }
    if (!Custom.IsEmpty())
    {
        Pool->SetCustomData(0, Count - 1, Custom, false);
    }
    if (Pool == GelISM && !GelPrevious.IsEmpty())
    {
        Pool->BatchUpdateInstancesTransforms(0, Poses, GelPrevious, true, false, true);
    }
    else if (Old)
    {
        // UE 5.8 notifies the instance data manager for changed transforms and
        // custom data. Avoid rebuilding the entire scene proxy on every tick.
        Pool->BatchUpdateInstancesTransforms(0, MakeArrayView(Poses).Left(FMath::Min(Old, Count)), true, false, true);
    }
}

void USlimeCombatVfxComponent::PushGel(const FSlimeVisualBlob& B, bool bWithMotion)
{
    GelTransforms.Emplace(B.Rotation, B.Location, B.Scale3D);
    // Beads split and merge. The last occupant of this slot can be unrelated.
    if (bWithMotion) GelPrevious.Emplace(B.Rotation, B.Location - B.FrameTravel, B.Scale3D);
    const FVector3f Axis(B.Rotation.GetAxisX() * (B.Scale3D.Y * 50.0));
    const FVector3f Tail(B.TailOffset);
    GelData.Append({Axis.X, Axis.Y, Axis.Z, Tail.X, Tail.Y, Tail.Z, B.Pull, B.Pulse});
}

void USlimeCombatVfxComponent::UpdateFieldVisuals(const TArray<FSlimeVisualBlob>& InBlobs, const TArray<FSlimeVisualThread>& InThreads,
    const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    SyncFluidColors(GelColor, CoreGlowColor);

    Transforms.Reset();
    GelTransforms.Reset();
    GelPrevious.Reset();
    GelData.Reset();
    const bool bLiquid = UseLiquid();
    if (GelISM) GelISM->SetHasPerInstancePrevTransforms(bLiquid);
    for (const FSlimeVisualBlob& B : InBlobs)
    {
        if (B.bGel && GelISM)
        {
            PushGel(B, bLiquid);
        }
        else
        {
            Transforms.Emplace(B.Rotation, B.Location, B.Scale3D);
        }
    }
    const bool bBarrage = UseBarrage();
    if (InBlobs.IsEmpty()) BarrageDetail = 1.f;
    UMaterialInstanceDynamic* Skin = bLiquid ? LiquidMID.Get() : bBarrage ? BarrageMID.Get() : GelMID.Get();
    if (GelISM && GelISM->GetMaterial(0) != Skin) GelISM->SetMaterial(0, Skin);
    if (!bBarrage) GelContacts.Reset();
    if (!GelContacts.IsEmpty())
    {
        // Render-only. The projectile can already be removed and its mass recalled.
        const double Now = GetWorld()->GetTimeSeconds();
        const bool bActive = UseActiveGel();
        for (int32 I = GelContacts.Num() - 1; I >= 0; --I)
        {
            const FGelContact& Hit = GelContacts[I];
            const float T = float((Now - Hit.Start) / (bActive ? 0.14 : 0.072));
            if (T >= 1.f)
            {
                GelContacts.RemoveAtSwap(I, 1, EAllowShrinking::No);
                continue;
            }
            if (bActive)
            {
                AppendBloom(Hit, T);
                continue;
            }
            const float Spread = FMath::Lerp(0.92f, 1.38f, FMath::SmoothStep(0.f, 0.42f, T));
            const float Thickness = FMath::Lerp(0.54f, 0.12f, FMath::SmoothStep(0.f, 0.55f, T));
            const float Size = (1.f - FMath::SmoothStep(0.42f, 1.f, T)) * Hit.Radius;
            if (Size < 0.25f) continue;
            GelTransforms.Emplace(Hit.Rotation, Hit.Point + Hit.Rotation.GetAxisX() * (Thickness * Size),
                FVector(Thickness, Spread, Spread) * (Size / 50.f));
            if (bLiquid) GelPrevious.Add(GelTransforms.Last());
            GelData.Append({0.f,0.f,0.f,0.f,0.f,0.f,0.f,bLiquid
                ? float(EZMGelProfile::Burst) + 0.32f * T : float(EZMGelProfile::Contact)});
        }
    }
    SubmitInstances(GelISM, GelTransforms, GelData);
    SubmitInstances(BlobISM, Transforms);

    Transforms.Reset();
    for (const FSlimeVisualThread& T : InThreads)
    {
        const FVector Delta = T.End - T.Start;
        const double Len = Delta.Size();
        if (Len < 6.0) continue;
        const FQuat Rot = FRotationMatrix::MakeFromZ(Delta / Len).ToQuat();
        const double Width = FMath::Max(0.015, T.ThicknessCm / 100.0);
        Transforms.Emplace(Rot, (T.Start + T.End) * 0.5, FVector(Width, Width, Len / 100.0));
    }
    SubmitInstances(ThreadISM, Transforms);
}

void USlimeCombatVfxComponent::ClearRoomEffects()
{
    ResetGelContacts();
    ResetTurfPulses();
    HideTurfOverlay();
    Droplets.Reset();
    Spikes.Reset();
    SlashArcs.Reset();
    ShockRings.Reset();
    ArcBolts.Reset();
    GelPrevious.Reset();
    for (auto* Pool : {DropletISM.Get(), SpikeISM.Get(), SlashArcISM.Get(), ShockRingISM.Get(),
        ArcBoltISM.Get(), GelISM.Get(), ThreadISM.Get(), BlobISM.Get(), AcidTrailISM.Get(), TurfPatchISM.Get()})
    {
        if (IsValid(Pool)) Pool->ClearInstances();
    }
}

void USlimeCombatVfxComponent::ResetGelContacts()
{
    GelContacts.Reset();
    BarrageDetail = 1.f;
}

void USlimeCombatVfxComponent::ShowGelContact(const FVector& Point, const FVector& Normal, float Radius,
    EZMGelProfile Profile)
{
    if (!UseBarrage() || GelContacts.Num() >= 16 || Normal.IsNearlyZero()) return;
    // The last moving shot may disappear this frame. Keep its chosen LOD
    // through the burst, even if the next frame has no moving shots.
    const bool bPetals = UseActiveGel() && GelContacts.Num() < 6 && ShowGelDetail(Point);
    GelContacts.Add(FGelContact{Point, Normal.ToOrientationQuat(), Radius, GetWorld()->GetTimeSeconds(),
        Profile, bPetals});
}

void USlimeCombatVfxComponent::ShapeBarrage(FSlimeVisualBlob& Drop, EZMGelProfile Profile, float Radius,
    const FVector& Velocity, const FVector& TailDirection, float Age, float Phase, float FlightLeft, float Rate) const
{
    const bool bHeavy = Profile == EZMGelProfile::Heavy;
    const bool bInk = Profile == EZMGelProfile::Ink;
    const bool bPrism = Profile == EZMGelProfile::Prism;
    const float Distance = float(FVector::Distance(ViewOrigin, Drop.Location));
    const float Limit = UseLiquid() ? LiquidDetailDistance : DetailDistance;
    const float Near = 1.f - FMath::SmoothStep(0.82f * Limit, Limit, Distance);
    const float Detail = CVarGelQuality.GetValueOnGameThread() >= 2 ? BarrageDetail * Near : 0.f;
    const float Sparse = Detail * (1.f - FMath::SmoothStep(1.6f, 4.5f, Rate));
    const float Speed = FMath::Clamp(float(Velocity.Size()) / 1550.f, 0.25f, 1.25f);
    const float Wave = Phase + Age * (bHeavy ? 18.f : 29.f);
    const float Pulse = FMath::Sin(Wave);
    const float Rise = FMath::SmoothStep(0.f, 0.056f, Age);
    const float Release = FMath::SmoothStep(0.f, 0.035f, FlightLeft);
    const FVector Axis = Drop.Rotation.GetAxisX();
    const FVector Lag = FVector::VectorPlaneProject(-TailDirection, Axis);
    // At a head-on bounce transverse lag vanishes. Fold the tail in and
    // release it along the reflected path instead of flipping a long spike.
    const float Turn = FMath::Clamp(float(FVector::DotProduct(Axis,TailDirection)), 0.f, 1.f);
    const float Length = (bPrism ? 0.65f : bHeavy ? 0.83f : 1.f) * (1.f + 0.075f * Pulse);
    Drop.bGel = true;
    Drop.Scale3D = FVector((Radius / 50.f) * (bPrism ? 0.88f : 0.96f));
    Drop.Pull = FMath::Clamp(TailStretch * Speed * Length * Rise * Release *
        FMath::Lerp(0.70f, 1.f, Sparse) * FMath::Lerp(0.12f, 1.f, Turn), 0.f, 1.25f);
    Drop.Pulse = float(Profile) + 0.068f * Pulse * (0.4f + 0.6f * Detail);
    const float Sway = (bPrism ? 0.04f : bHeavy ? 0.18f : 0.36f) * FMath::Cos(Wave);
    const float Sag = bInk ? 0.66f : bPrism ? 0.f : 0.15f;
    Drop.TailOffset = (Lag * 1.68 + Drop.Rotation.GetAxisY() * Sway - FVector::UpVector * Sag)
        * (Radius * TailInertia * Rise * Release * FMath::Lerp(0.58f, 1.f, Sparse));
}

void USlimeCombatVfxComponent::AppendLiquidDetails(TArray<FSlimeVisualBlob>& Out, FSlimeVisualBlob& Drop,
    EZMGelProfile Profile, float Radius, float Age, float Phase, const FVector& TailDirection, bool bSplit) const
{
    const bool Heavy = Profile == EZMGelProfile::Heavy;
    const bool Ink = Profile == EZMGelProfile::Ink;
    const bool Prism = Profile == EZMGelProfile::Prism;
    const EZMGelProfile Kind = Prism ? EZMGelProfile::Crystal : Ink ? EZMGelProfile::Paint :
        Heavy ? EZMGelProfile::DoubleCore : bSplit ? EZMGelProfile::Split : EZMGelProfile::Liquid;
    const FVector Forward = Drop.Rotation.GetAxisX();
    const FVector Side = Drop.Rotation.GetAxisY();
    // At launch the core lags. After reflection it continues towards the old contact.
    const float Turn = FMath::Clamp(float(FVector::DotProduct(Forward, TailDirection)), 0.f, 1.f);
    const float Wave = Phase + Age * (Heavy ? 13.f : 19.f);
    const float Slosh = FMath::Sin(Wave) * 0.61f - 0.38f * (1.f - FMath::SmoothStep(0.f, 0.12f, Age));
    Drop.Pulse = float(Kind) + 0.36f * FMath::Lerp(-1.f, Slosh, Turn);
    Drop.Pull *= bSplit ? 0.82f : 1.f;
    Drop.TailOffset += Side * (Radius * Drop.Pull * 0.44f * FMath::Cos(Wave));
    if (Prism || SatelliteDetail <= 0.f || CVarGelQuality.GetValueOnGameThread() < 2 ||
        FVector::DistSquared(ViewOrigin, Drop.Location) > FMath::Square(LiquidDetailDistance)) return;

    // Evaluate the small drops directly from flight time. No actors, simulation,
    // collision or extra RNG. Their necks pinch off before the droplets separate.
    const float Open = Turn * FMath::SmoothStep(0.04f, 0.1f, Age) * FMath::SmoothStep(0.f, 0.42f, Drop.Pull);
    const float Fade = Open * SatelliteDetail;
    if (Fade < 0.08f) return;
    const int32 Count = !bFullDetail ? 1 : Heavy ? 3 : Ink ? 2 : 1;
    for (int32 I = 0; I < Count; ++I)
    {
        const float Sign = (FMath::Cos(Phase) < 0.f) != (I == 1) ? -1.f : 1.f;
        const float Cycle = Wave + 2.18f * I;
        const float Separate = 0.5f + 0.5f * FMath::Sin(Cycle);
        const float Drift = (0.78f + 0.65f * Separate + 0.15f * FMath::Cos(Cycle * 1.4f)) * Sign;
        const float Back = 1.34f + I * 0.65f + Separate * 1.34f;
        const float Size = (0.36f - I * 0.069f) * Fade * (bSplit ? 0.84f : 1.f);
        const FVector Offset = Side * Drift - Forward * Back +
            FVector::UpVector * (Ink ? -0.45f - 0.55f * Separate : 0.21f * FMath::Cos(Cycle));
        const FVector Pos = Drop.Location + Offset * (Radius * Open) + Drop.TailOffset * (0.65f * Open);
        const float Join = 1.f - FMath::SmoothStep(0.46f, 0.89f, Separate);
        if (Join > 0.05f && I < 2 && bFullDetail)
        {
            const FVector Root = Drop.Location - Forward * (Radius * 0.44f);
            AppendFilament(Out, Root, Pos, Radius * Size * 0.72f * Join, 0.40f + 0.46f * Separate);
        }
        FSlimeVisualBlob& Bead = Out.AddDefaulted_GetRef();
        Bead.bGel = true;
        Bead.Location = Pos;
        Bead.FrameTravel = Drop.FrameTravel;
        Bead.Rotation = (-Offset).ToOrientationQuat();
        Bead.Scale3D = FVector(Radius / 50.f * Size);
        Bead.Pull = 0.42f * Join;
        Bead.Pulse = float(EZMGelProfile::Bead) + 0.2f * Separate;
    }
}

void USlimeCombatVfxComponent::ShedGelDrops(const FVector& Origin, const FVector& Velocity)
{
    if (!ShowGelDetail(Origin) || Droplets.Num() > 68) return;
    const FVector Side = FVector::CrossProduct(Velocity.GetSafeNormal2D(), FVector::UpVector);
    for (const float Sign : {-1.f, 1.f})
    {
        FDroplet& D = Droplets.AddDefaulted_GetRef();
        D.Pos = Origin + Side * (4.f * Sign);
        D.Vel = Velocity * (Sign * 0.12f) + Side * (62.f * Sign) + FVector::UpVector * 45.f;
        D.FloorZ = static_cast<float>(Origin.Z) - 50.f;
        D.BaseScale = Sign < 0.f ? 0.07f : 0.1f;
        D.Lifetime = 0.16f;
        D.bShed = true;
    }
}

void USlimeCombatVfxComponent::AppendFilament(TArray<FSlimeVisualBlob>& Out,
    const FVector& A, const FVector& B, float Radius, float Neck) const
{
    const FVector Delta = B - A;
    const double Len = Delta.Length();
    if (Len < 8.0 || Radius < 0.65f) return;
    FSlimeVisualBlob& Stem = Out.AddDefaulted_GetRef();
    Stem.bGel = true;
    Stem.Location = (A + B) * 0.5;
    Stem.Rotation = Delta.ToOrientationQuat();
    const double Width = FMath::Min(Radius * FilamentWidth / 50.0, Len * 0.004);
    Stem.Scale3D = FVector(Len * 0.01, Width, Width);
    Stem.Pull = -Neck;
    if (UseLiquid()) Stem.Pulse = float(UseActiveGel() ? EZMGelProfile::Stream : EZMGelProfile::Strand);
    if (ShowGelDetail(A))
    {
        Stem.TailOffset = FVector::DownVector * FMath::Min(9.0, Len * 0.049);
    }
}

void USlimeCombatVfxComponent::AppendImpact(TArray<FSlimeVisualBlob>& Out, const FVector& Position,
    float Radius, float Age, bool bAttached, const FVector& Normal) const
{
    FSlimeVisualBlob& Blob = Out.AddDefaulted_GetRef();
    Blob.bGel = true;
    Blob.Location = Position;
    if (UseLiquid()) Blob.Pulse = float(UseActiveGel() ? EZMGelProfile::Pool : EZMGelProfile::Settled) + 0.3f * FMath::Min(1.f, Age * 4.f);
    // A wall hit still settles on the traced floor. Its normal only drives the initial squash.
    const float Settle = FMath::SmoothStep(0.f, 0.115f, Age);
    const FVector Up = bAttached ? Normal : FVector::UpVector;
    Blob.Rotation = FQuat::Slerp(FRotationMatrix::MakeFromZ(Normal).ToQuat(),
        FRotationMatrix::MakeFromZ(Up).ToQuat(), Settle);
    const float Bounce = Age < 0.28f ? FMath::Exp(-17.f * Age) * FMath::Sin(47.f * Age) : 0.f;
    const float Spread = (bAttached ? 0.96f : 1.2f) + 0.48f * Bounce;
    const float Height = (bAttached ? 0.75f : 0.24f) * (1.f - 0.68f * Bounce);
    Blob.Scale3D = FVector(Spread, Spread, Height) * (Radius / 50.f);
    if (bAttached) Blob.Location += Normal * (Radius * Height * 0.35f);
}

void USlimeCombatVfxComponent::AppendReturn(TArray<FSlimeVisualBlob>& Out, const FVector& Position,
    const FVector& OwnerCenter, float Radius, float Lift, bool bAttached, const FVector& Velocity) const
{
    const FVector Delta = OwnerCenter - Position;
    const FVector Axis = Delta.GetSafeNormal(UE_SMALL_NUMBER, FVector::ForwardVector);
    const float Rise = FMath::SmoothStep(0.f, 1.f, Lift);
    const float Distance = static_cast<float>(Delta.Length());
    const float Size = 0.24f + 0.76f * FMath::SmoothStep(42.f, 126.f, Distance);
    const float Base = Size * Radius / 50.f;
    const float Flying = FMath::Clamp(static_cast<float>(Velocity.Size()) / 2100.f, 0.f, 1.18f);
    FSlimeVisualBlob& Drop = Out.AddDefaulted_GetRef();
    Drop.bGel = true;
    Drop.Location = Position + (Axis * 0.38 + FVector::UpVector * (bAttached ? 0.0 : 0.49)) * (Radius * Rise * Size);
    Drop.Rotation = FQuat::Slerp(FQuat::Identity, Axis.ToOrientationQuat(), Rise);
    const FVector Rest = bAttached ? FVector(0.96, 0.96, 0.75) : FVector(1.2, 1.2, 0.24);
    Drop.Scale3D = FMath::Lerp(Rest, FVector(0.84), Rise) * Base;
    Drop.Pull = FMath::Clamp((Rise * 0.39f + Flying * 0.6f) * TailStretch, 0.f, 1.24f);
    if (UseLiquid())
    {
        Drop.FrameTravel = Velocity * FMath::Clamp(GetWorld()->GetDeltaSeconds(), 0.f, 0.05f);
        if (UseActiveGel())
        {
            Drop.Pulse = float(EZMGelProfile::Gather) + 0.34f * Rise;
            if (ShowGelDetail(Position) && Rise > 0.25f && Distance > 45.f)
            {
                const FVector Side = Drop.Rotation.GetAxisY();
                const FVector Join = Drop.Location - Axis * (Radius * Size * 0.37f);
                const FVector Travel = Drop.FrameTravel;
                const float Reach = Radius * Size * Rise * FMath::SmoothStep(45.f, 228.f, Distance);
                for (float Sign : {-1.f, 1.f})
                {
                    const FVector End = Join + (Side * (0.84 * Sign) - Axis * (Sign < 0 ? 2.7 : 1.8)) * Reach;
                    AppendFilament(Out, Join, End, 0.26f * Reach, 0.22f);
                    if (Reach < 3.f) continue;
                    FSlimeVisualBlob& Bead = Out.AddDefaulted_GetRef();
                    Bead.bGel = true;
                    Bead.Location = End;
                    Bead.Scale3D = FVector(Reach * 0.006f);
                    Bead.FrameTravel = Travel;
                    Bead.Pulse = float(EZMGelProfile::Dew);
                }
            }
            return;
        }
        Drop.Pulse = float(EZMGelProfile::Recall) + 0.32f * Rise;
        // Two filaments gather into one as the drop reaches the player.
        if (ShowGelDetail(Position) && Distance > 70.f && Rise > 0.35f)
        {
            const FVector Side = Drop.Rotation.GetAxisY();
            const FVector Join = Drop.Location - Axis * (Radius * Size * 0.6f);
            const float Width = Radius * Size * Rise;
            for (float Sign : {-1.f, 1.f})
            {
                AppendFilament(Out, Join, Join + (Side * (0.62 * Sign) - Axis * (Sign < 0 ? 2.4 : 1.7)) * Width,
                    Width * 0.16f, 0.3f);
            }
            return;
        }
    }
    if (ShowGelDetail(Position))
    {
        Drop.TailOffset = FVector::DownVector * (Radius * Size * Rise * 0.52f);
    }
}

void USlimeCombatVfxComponent::SpawnCrystalSpike(const FVector& Origin, const FVector& Direction, float LengthCm, float WidthCm,
    float DurationSeconds, const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    SyncFluidColors(GelColor, CoreGlowColor);
    const FVector Dir = Direction.GetSafeNormal2D();
    if (Dir.IsNearlyZero() || LengthCm <= 1.f) return;

    if (Spikes.Num() >= 24)
    {
        Spikes.RemoveAt(0);
    }
    FSpikeVfx S;
    S.Origin = Origin;
    S.Direction = Dir;
    S.LengthCm = LengthCm;
    S.WidthCm = FMath::Max(8.f, WidthCm);
    S.Age = 0.f;
    S.Lifetime = FMath::Max(0.08f, DurationSeconds);
    Spikes.Add(S);
}

void USlimeCombatVfxComponent::SpawnImpactSplash(const FVector& Origin, const FVector& Direction, float RadiusCm, int32 Count,
    bool bCrown360, const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    SyncFluidColors(GelColor, CoreGlowColor);
    if (!DropletISM || Count <= 0) return;

    const FVector Dir = Direction.GetSafeNormal2D();
    // Reserve room for the first splash on each target and for recall.
    if (UseGel() && (Droplets.Num() >= 40 || CVarGelQuality.GetValueOnGameThread() == 1))
    {
        Count = FMath::DivideAndRoundUp(Count, 2);
    }
    const float BaseYaw = Dir.IsNearlyZero() ? 0.f : static_cast<float>(Dir.Rotation().Yaw);
    const float ScaleRatio = FMath::Clamp(RadiusCm / 100.f, 0.65f, 1.85f);

    for (int32 I = 0; I < Count; ++I)
    {
        if (Droplets.Num() >= 84)
        {
            Droplets.RemoveAt(0);
        }

        const float T = Count > 1 ? static_cast<float>(I) / static_cast<float>(Count - 1) : 0.5f;
        const float YawDeg = bCrown360
            ? (360.f * T + Rng.FRandRange(-12.f, 12.f))
            : (BaseYaw + FMath::Lerp(-55.f, 55.f, T) + Rng.FRandRange(-10.f, 10.f));
        const FVector OutDir = FRotator(0.f, YawDeg, 0.f).Vector();

        FDroplet D;
        D.FloorZ = static_cast<float>(Origin.Z);
        D.Pos = Origin + OutDir * Rng.FRandRange(6.f, 22.f) + FVector(0.0, 0.0, Rng.FRandRange(8.f, 24.f));
        const float Speed = Rng.FRandRange(240.f, 640.f) * ScaleRatio;
        const float UpSpeed = Rng.FRandRange(bCrown360 ? 180.f : 110.f, bCrown360 ? 360.f : 260.f) * ScaleRatio;
        D.Vel = OutDir * Speed + FVector(0.0, 0.0, UpSpeed);
        D.Age = 0.f;
        D.Lifetime = Rng.FRandRange(0.42f, 0.72f);
        D.BaseScale = Rng.FRandRange(0.06f, 0.135f) * ScaleRatio;
        D.bSplat = false;
        D.bInwardRecall = false;
        Droplets.Add(D);
    }
}

void USlimeCombatVfxComponent::SpawnRecallDroplets(const FVector& Origin, float RadiusCm, int32 Count,
    const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    SyncFluidColors(GelColor, CoreGlowColor);
    if (!DropletISM || Count <= 0) return;

    for (int32 I = 0; I < Count; ++I)
    {
        if (Droplets.Num() >= 84)
        {
            Droplets.RemoveAt(0);
        }
        const float Angle = (2.f * PI * static_cast<float>(I)) / static_cast<float>(FMath::Max(1, Count)) + Rng.FRandRange(-0.15f, 0.15f);
        const FVector Dir(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
        const float Dist = RadiusCm * Rng.FRandRange(0.65f, 1.05f);

        FDroplet D;
        D.FloorZ = static_cast<float>(Origin.Z);
        D.Pos = Origin + Dir * Dist + FVector(0.0, 0.0, 10.0);
        D.TargetPos = Origin + FVector(0.0, 0.0, 18.0);
        D.Vel = -Dir * Rng.FRandRange(520.f, 820.f) + FVector(-Dir.Y, Dir.X, 0.0) * 120.0 + FVector(0.0, 0.0, 80.0);
        D.Age = 0.f;
        D.Lifetime = 0.32f;
        D.BaseScale = Rng.FRandRange(0.075f, 0.13f);
        D.bSplat = false;
        D.bInwardRecall = true;
        Droplets.Add(D);
    }
}

void USlimeCombatVfxComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(Dt, TickType, TickFunction);
    if (bTurfOverlayActive && IsValid(TurfOverlayMesh)) SelectTurfMaterial();
    const float SafeDt = FMath::Clamp(Dt, 0.f, 0.05f);
    UpdateDroplets(SafeDt);
    UpdateSpikes(SafeDt);
    UpdateArcBolts(SafeDt);
    UpdateSlashArcs(SafeDt);
    UpdateShockRings(SafeDt);
}

void USlimeCombatVfxComponent::UpdateSlashArcs(float Dt)
{
    SelectSlashArcMaterial();
    if (!IsValid(SlashArcISM) || EffectiveSlashArcMode == SlimeWhipVisualMode::EMode::Hidden) return;
    if (SlashArcs.IsEmpty())
    {
        if (SlashArcISM->GetInstanceCount() > 0) SlashArcISM->ClearInstances();
        return;
    }

    const bool bUse3c = EffectiveSlashArcMode == SlimeWhipVisualMode::EMode::Whip3c;
    const float PlaneScaleFactor = bUse3c ? 2.04f : 2.15f;
    SlashArcTransforms.Reset(SlashArcs.Num());
    SlashArcData.Reset(SlashArcs.Num() * 6);
    for (int32 I = SlashArcs.Num() - 1; I >= 0; --I)
    {
        FSlashArcVfx& S = SlashArcs[I];
        S.Age += Dt;
        if (S.Age >= S.Lifetime)
        {
            SlashArcs.RemoveAtSwap(I);
            continue;
        }
        const float AgeNorm = FMath::Clamp(S.Age / S.Lifetime, 0.f, 1.f);
        const float DiamScale = (S.RadiusCm * PlaneScaleFactor) / 100.f;
        const FQuat Rot(FVector::UpVector, FMath::DegreesToRadians(S.Direction.Rotation().Yaw));
        SlashArcTransforms.Emplace(Rot, S.Origin, FVector(DiamScale, DiamScale, 1.f));
        SlashArcData.Add(AgeNorm);
        SlashArcData.Add(S.HalfAngleRad);
        SlashArcData.Add(S.SweepSign);
        SlashArcData.Add(S.Color.R);
        SlashArcData.Add(S.Color.G);
        SlashArcData.Add(S.Color.B);
    }
    SubmitInstances(SlashArcISM, SlashArcTransforms, SlashArcData);
}

void USlimeCombatVfxComponent::UpdateShockRings(float Dt)
{
    if (!IsValid(ShockRingISM)) return;
    if (ShockRings.IsEmpty())
    {
        if (ShockRingISM->GetInstanceCount() > 0) ShockRingISM->ClearInstances();
        return;
    }

    ShockRingTransforms.Reset(ShockRings.Num());
    ShockRingData.Reset(ShockRings.Num() * 4);
    for (int32 I = ShockRings.Num() - 1; I >= 0; --I)
    {
        FShockRingVfx& R = ShockRings[I];
        R.Age += Dt;
        if (R.Age >= R.Lifetime)
        {
            ShockRings.RemoveAtSwap(I);
            continue;
        }
        const float AgeNorm = FMath::Clamp(R.Age / R.Lifetime, 0.f, 1.f);
        const float DiamScale = (R.RadiusCm * 2.10f) / 100.f;
        ShockRingTransforms.Emplace(FQuat::Identity, R.Center, FVector(DiamScale, DiamScale, 1.f));
        ShockRingData.Add(AgeNorm);
        ShockRingData.Add(R.Color.R);
        ShockRingData.Add(R.Color.G);
        ShockRingData.Add(R.Color.B);
    }
    SubmitInstances(ShockRingISM, ShockRingTransforms, ShockRingData);
}

void USlimeCombatVfxComponent::UpdateArcBolts(float Dt)
{
    if (!IsValid(ArcBoltISM)) return;
    if (ArcBolts.IsEmpty())
    {
        if (ArcBoltISM->GetInstanceCount() > 0) ArcBoltISM->ClearInstances();
        return;
    }

    ArcBoltTransforms.Reset(ArcBolts.Num() * 3);
    for (int32 I = ArcBolts.Num() - 1; I >= 0; --I)
    {
        FArcBoltVfx& B = ArcBolts[I];
        B.Age += Dt;
        if (B.Age >= B.Lifetime)
        {
            ArcBolts.RemoveAtSwap(I);
            continue;
        }
        const float Fade = FMath::Clamp(1.f - B.Age / B.Lifetime, 0.1f, 1.f);
        const FVector Delta = B.End - B.Start;
        const FVector Right = FVector::CrossProduct(Delta.GetSafeNormal(), FVector::UpVector).GetSafeNormal();
        const float Jitter = 22.f * Fade;
        const FVector P0 = B.Start;
        const FVector P1 = FMath::Lerp(B.Start, B.End, 0.34) + Right * (FMath::Sin(B.Seed + B.Age * 55.f) * Jitter) + FVector(0.0, 0.0, 8.0);
        const FVector P2 = FMath::Lerp(B.Start, B.End, 0.67) - Right * (FMath::Cos(B.Seed * 1.7f + B.Age * 48.f) * Jitter) + FVector(0.0, 0.0, 4.0);
        const FVector P3 = B.End;
        const FVector Pts[4] = { P0, P1, P2, P3 };
        const float Thick = (5.5f * Fade) / 100.f;
        for (int32 K = 0; K < 3; ++K)
        {
            const FVector Seg = Pts[K + 1] - Pts[K];
            const float Len = static_cast<float>(Seg.Size());
            if (Len < 2.f) continue;
            const FQuat Rot = FRotationMatrix::MakeFromZ(Seg / Len).ToQuat();
            ArcBoltTransforms.Emplace(Rot, (Pts[K] + Pts[K + 1]) * 0.5, FVector(Thick, Thick, Len / 100.f));
        }
    }
    SubmitInstances(ArcBoltISM, ArcBoltTransforms);
}

void USlimeCombatVfxComponent::UpdateSpikes(float Dt)
{
    if (!SpikeISM) return;
    if (Spikes.IsEmpty())
    {
        if (SpikeISM->GetInstanceCount() > 0)
        {
            SpikeISM->ClearInstances();
        }
        return;
    }

    Transforms.Reset(Spikes.Num());

    for (int32 I = Spikes.Num() - 1; I >= 0; --I)
    {
        FSpikeVfx& S = Spikes[I];
        S.Age += Dt;
        if (S.Age >= S.Lifetime)
        {
            Spikes.RemoveAtSwap(I);
            continue;
        }
        const float T = FMath::Clamp(S.Age / S.Lifetime, 0.f, 1.f);
        // Fast pierce out -> taper thin as it dissolves.
        const float ReachFrac = FMath::Sin(FMath::Min(1.f, T * 2.8f) * (PI * 0.5f));
        const float WidthFrac = 1.f - FMath::Square(T);
        const float CurLen = FMath::Max(10.f, S.LengthCm * ReachFrac);
        const float CurWidth = FMath::Max(2.f, S.WidthCm * WidthFrac);

        const FQuat Rot = FRotationMatrix::MakeFromZ(S.Direction).ToQuat();
        const FVector Center = S.Origin + S.Direction * (static_cast<double>(CurLen) * 0.5) + FVector(0.0, 0.0, 18.0);
        Transforms.Add(FTransform(Rot, Center, FVector(CurWidth / 100.f, CurWidth / 100.f, CurLen / 100.f)));
    }

    SubmitInstances(SpikeISM, Transforms);
}

void USlimeCombatVfxComponent::UpdateDroplets(float Dt)
{
    if (!DropletISM) return;
    if (Droplets.IsEmpty())
    {
        if (DropletISM->GetInstanceCount() > 0)
        {
            DropletISM->ClearInstances();
        }
        return;
    }

    const FVector OwnerCenter = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
    Transforms.Reset(Droplets.Num());

    for (int32 I = Droplets.Num() - 1; I >= 0; --I)
    {
        FDroplet& D = Droplets[I];
        D.Age += Dt;
        if (D.Age >= D.Lifetime)
        {
            Droplets.RemoveAtSwap(I);
            continue;
        }

        const float LifeAlpha = D.Age / D.Lifetime;
        FQuat Rot = FQuat::Identity;
        FVector Scale(D.BaseScale);

        if (D.bInwardRecall)
        {
            const FVector ToCenter = (OwnerCenter - D.Pos);
            const double Dist = ToCenter.Size();
            if (Dist < 30.0)
            {
                Droplets.RemoveAtSwap(I);
                continue;
            }
            D.Vel = FMath::VInterpTo(D.Vel, ToCenter.GetSafeNormal() * 1100.0, Dt, 13.f);
            D.Pos += D.Vel * Dt;
            Rot = D.Vel.ToOrientationQuat();
            const float Fade = 1.f - FMath::Clamp((LifeAlpha - 0.65f) / 0.35f, 0.f, 1.f);
            Scale = FVector(D.BaseScale * 2.2f, D.BaseScale * 0.62f, D.BaseScale * 0.62f) * Fade;
        }
        else if (!D.bSplat)
        {
            D.Vel.Z -= 1480.0 * static_cast<double>(Dt);
            D.Pos += D.Vel * Dt;
            if (D.Pos.Z <= static_cast<double>(D.FloorZ) + 2.5)
            {
                D.Pos.Z = static_cast<double>(D.FloorZ) + 2.0;
                D.Vel = FVector::ZeroVector;
                D.bSplat = true;
            }
            else
            {
                const float Spd = static_cast<float>(D.Vel.Size());
                Rot = D.Vel.ToOrientationQuat();
                const float Stretch = FMath::Clamp(1.f + Spd / 440.f, 1.f, 2.8f);
                const float Thin = FMath::InvSqrt(Stretch);
                Scale = FVector(D.BaseScale * Stretch, D.BaseScale * Thin, D.BaseScale * Thin);
            }
        }

        if (D.bShed)
        {
            Scale *= 1.f - FMath::SmoothStep(0.32f, 1.f, LifeAlpha);
        }
        if (D.bSplat)
        {
            const float Shrink = 1.f - FMath::Clamp((LifeAlpha - 0.35f) / 0.65f, 0.f, 1.f);
            Scale = FVector(D.BaseScale * 1.75f * Shrink, D.BaseScale * 1.75f * Shrink, D.BaseScale * 0.22f * Shrink);
        }

        Transforms.Add(FTransform(Rot, D.Pos, Scale));
    }

    SubmitInstances(DropletISM, Transforms);
}
