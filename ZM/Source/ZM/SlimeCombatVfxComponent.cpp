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
}

bool USlimeCombatVfxComponent::UseGel() const
{
    return GelISM && CVarGelQuality.GetValueOnGameThread() > 0;
}

void USlimeCombatVfxComponent::PrepareGelDetail(int32 MovingCount)
{
    bFullDetail = MovingCount > 0 && MovingCount <= DetailCount && GelISM && CVarGelQuality.GetValueOnGameThread() >= 2;
    if (!bFullDetail) return;
    const APlayerController* PC = GetWorld()->GetFirstPlayerController();
    ViewOrigin = PC && PC->PlayerCameraManager ? PC->PlayerCameraManager->GetCameraLocation() : GetOwner()->GetActorLocation();
}

bool USlimeCombatVfxComponent::ShowGelDetail(const FVector& Position) const
{
    return bFullDetail && FVector::DistSquared(ViewOrigin, Position) <= FMath::Square(DetailDistance);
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
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> TurfMat(TEXT("/Game/ZM/Combat/M_SlimeTurfInk.M_SlimeTurfInk"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> SlashMat(TEXT("/Game/ZM/Combat/M_SlimeSlashArc.M_SlimeSlashArc"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> RingMat(TEXT("/Game/ZM/Combat/M_SlimeShockRing.M_SlimeShockRing"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> BoltMat(TEXT("/Game/ZM/Combat/M_SlimeArcBolt.M_SlimeArcBolt"));
    GelMesh = DropMesh.Object;
    GelMaterial = Skin.Object;
    TurfInkMaterial = TurfMat.Object;
    SlashArcMaterial = SlashMat.Object;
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
    AcidTrailISM = nullptr;
    AcidTrailMID = nullptr;
    AcidTransforms.Reset();
    TurfPatchISM = nullptr;
    TurfPatchMID = nullptr;
    TurfTransforms.Reset();
    TurfOverlayMesh = nullptr;
    TurfInkMID = nullptr;
    TurfMaskTex = nullptr;
    for (auto& Upload : TurfUploads) Upload.Reset();
    TurfTexW = TurfTexH = 0;
    bTurfOverlayActive = false;
    SlashArcISM = nullptr;
    SlashArcTransforms.Reset();
    SlashArcData.Reset();
    SlashArcs.Reset();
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
        UStaticMeshComponent* MeshComp = NewObject<UStaticMeshComponent>(Owner);
        MeshComp->SetStaticMesh(PlaneMesh);
        if (TurfInkMID) MeshComp->SetMaterial(0, TurfInkMID);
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
        TurfOverlayMesh = MeshComp;
    }

    if (!SlashArcISM && PlaneMesh && SlashArcMaterial)
    {
        UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Owner);
        ISM->SetStaticMesh(PlaneMesh);
        ISM->SetMaterial(0, SlashArcMaterial);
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
        ISM->RegisterComponent();
        SlashArcISM = ISM;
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

bool USlimeCombatVfxComponent::UpdateTurfInkTexture(const FVector& GridOrigin, float WorldWidthCm, float WorldHeightCm,
    float FloorZ, int32 TexW, int32 TexH, const TArray<uint8>& MaskBytes, bool bAnyActive)
{
    EnsureComponents();
    if (!IsValid(TurfOverlayMesh) || !TurfInkMID || TexW <= 0 || TexH <= 0 || MaskBytes.Num() != TexW * TexH)
    {
        return false;
    }

    if (!bAnyActive)
    {
        bTurfOverlayActive = false;
        if (TurfOverlayMesh->IsVisible()) TurfOverlayMesh->SetVisibility(false);
        return true;
    }

    if (!TurfMaskTex || TurfTexW != TexW || TurfTexH != TexH)
    {
        TurfMaskTex = UTexture2D::CreateTransient(TexW, TexH, PF_G8);
        if (!TurfMaskTex) return false;
        TurfMaskTex->NeverStream = true;
        TurfMaskTex->SRGB = false;
        TurfMaskTex->Filter = TF_Bilinear;
        TurfMaskTex->AddressX = TA_Clamp;
        TurfMaskTex->AddressY = TA_Clamp;
        TurfMaskTex->CompressionSettings = TC_Grayscale;
        TurfMaskTex->UpdateResource();
        TurfInkMID->SetTextureParameterValue(TEXT("InkMaskTex"), TurfMaskTex);
        TurfTexW = TexW;
        TurfTexH = TexH;
        for (auto& Upload : TurfUploads)
        {
            Upload = MakeShared<FTurfUpload, ESPMode::ThreadSafe>(TexW, TexH);
        }
        TurfUploadSlot = 0;
    }

    if (!TurfMaskTex->GetResource() || !TurfMaskTex->GetResource()->GetTexture2DResource()) return false;
    // Only the game thread acquires a slot. Cleanup can run after resize or EndPlay.
    int32 Tried = 0;
    while (TurfUploads[TurfUploadSlot]->bInFlight.load(std::memory_order_acquire))
    {
        if (++Tried == TurfUploadRingSize) return false;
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
    bTurfOverlayActive = true;

    const FVector Center(
        GridOrigin.X + static_cast<double>(WorldWidthCm) * 0.5,
        GridOrigin.Y + static_cast<double>(WorldHeightCm) * 0.5,
        static_cast<double>(FloorZ) + 1.8);
    // Engine BasicShapes/Plane is 100x100 cm with UV.x along +X and UV.y along +Y.
    TurfOverlayMesh->SetWorldLocationAndRotation(Center, FRotator::ZeroRotator);
    TurfOverlayMesh->SetWorldScale3D(FVector(WorldWidthCm / 100.f, WorldHeightCm / 100.f, 1.f));
    if (!TurfOverlayMesh->IsVisible()) TurfOverlayMesh->SetVisibility(true);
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

void USlimeCombatVfxComponent::SpawnWhipCleaveVisual(const FVector& Origin, const FVector& Direction, float RadiusCm, float HalfAngleDeg,
    const FLinearColor& GelColor, const FLinearColor& CoreGlowColor, float SweepSign)
{
    EnsureComponents();
    SyncFluidColors(GelColor, CoreGlowColor);
    const FVector Dir = Direction.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) return;

    // V0.20.2 True sweeping HLSL liquid crescent arc (or 360-degree serrated Chomp ring when SweepSign == 0)!
    if (IsValid(SlashArcISM))
    {
        if (SlashArcs.Num() >= 18) SlashArcs.RemoveAt(0);
        FSlashArcVfx S;
        S.Origin = Origin + FVector(0.0, 0.0, 32.0);
        S.Direction = Dir;
        S.RadiusCm = RadiusCm;
        S.HalfAngleRad = FMath::DegreesToRadians(FMath::Clamp(HalfAngleDeg, 25.f, 180.f));
        S.SweepSign = SweepSign;
        S.Color = FLinearColor::LerpUsingHSV(GelColor, CoreGlowColor, 0.42f);
        S.Age = 0.f;
        S.Lifetime = FMath::Abs(SweepSign) < 0.25f ? 0.26f : 0.18f;
        SlashArcs.Add(S);
    }
    if (FMath::Abs(SweepSign) < 0.25f)
    {
        SpawnShockRing(Origin, RadiusCm * 1.05f, CoreGlowColor, 0.28f);
    }
    SpawnImpactSplash(Origin + Dir * (RadiusCm * 0.42), Dir, RadiusCm * 0.78f, 8, FMath::Abs(SweepSign) < 0.25f, GelColor, CoreGlowColor);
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
    if (Old)
    {
        // UE 5.8 notifies the instance data manager for changed transforms and
        // custom data. Avoid rebuilding the entire scene proxy on every tick.
        Pool->BatchUpdateInstancesTransforms(0, MakeArrayView(Poses).Left(FMath::Min(Old, Count)), true, false, true);
    }
}

void USlimeCombatVfxComponent::UpdateFieldVisuals(const TArray<FSlimeVisualBlob>& InBlobs, const TArray<FSlimeVisualThread>& InThreads,
    const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    SyncFluidColors(GelColor, CoreGlowColor);

    Transforms.Reset();
    GelTransforms.Reset();
    GelData.Reset();
    for (const FSlimeVisualBlob& B : InBlobs)
    {
        if (B.bGel && GelISM)
        {
            GelTransforms.Emplace(B.Rotation, B.Location, B.Scale3D);
            // M_GelDrop vertex inputs: axial radius, delayed tip displacement, pull, ripple.
            const FVector3f Axis(B.Rotation.GetAxisX() * (B.Scale3D.Y * 50.0));
            const FVector3f Tail(B.TailOffset);
            GelData.Append({Axis.X, Axis.Y, Axis.Z, Tail.X, Tail.Y, Tail.Z, B.Pull, B.Pulse});
        }
        else
        {
            Transforms.Emplace(B.Rotation, B.Location, B.Scale3D);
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
    const float SafeDt = FMath::Clamp(Dt, 0.f, 0.05f);
    UpdateDroplets(SafeDt);
    UpdateSpikes(SafeDt);
    UpdateArcBolts(SafeDt);
    UpdateSlashArcs(SafeDt);
    UpdateShockRings(SafeDt);
}

void USlimeCombatVfxComponent::UpdateSlashArcs(float Dt)
{
    if (!IsValid(SlashArcISM)) return;
    if (SlashArcs.IsEmpty())
    {
        if (SlashArcISM->GetInstanceCount() > 0) SlashArcISM->ClearInstances();
        return;
    }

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
        const float DiamScale = (S.RadiusCm * 2.15f) / 100.f;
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
