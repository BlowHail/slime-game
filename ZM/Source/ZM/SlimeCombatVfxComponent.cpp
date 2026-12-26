#include "SlimeCombatVfxComponent.h"

#include "Camera/PlayerCameraManager.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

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
    GelMesh = DropMesh.Object;
    GelMaterial = Skin.Object;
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
    GelISM = nullptr;
    GelMID = nullptr;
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
