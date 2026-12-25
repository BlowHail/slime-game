#include "SlimeCombatVfxComponent.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

USlimeCombatVfxComponent::USlimeCombatVfxComponent()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneObj(TEXT("/Engine/BasicShapes/Plane.Plane"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereObj(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylinderObj(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> ConeObj(TEXT("/Engine/BasicShapes/Cone.Cone"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ArcMat(TEXT("/Game/ZM/Combat/M_SlimeSlapArc.M_SlimeSlapArc"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> DropMat(TEXT("/Game/ZM/Combat/M_SlimeDroplet.M_SlimeDroplet"));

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

    auto CreatePoolISM = [&](TObjectPtr<UInstancedStaticMeshComponent>& Target, UStaticMesh* Mesh)
    {
        if (Target || !Mesh || !SharedFluidMID) return;
        UInstancedStaticMeshComponent* ISM = NewObject<UInstancedStaticMeshComponent>(Owner);
        ISM->SetStaticMesh(Mesh);
        ISM->SetMaterial(0, SharedFluidMID);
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
    SharedFluidMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
    SharedFluidMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);
}

void USlimeCombatVfxComponent::UpdateFieldVisuals(const TArray<FSlimeVisualBlob>& InBlobs, const TArray<FSlimeVisualThread>& InThreads,
    const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    SyncFluidColors(GelColor, CoreGlowColor);

    if (BlobISM)
    {
        BlobISM->ClearInstances();
        if (!InBlobs.IsEmpty())
        {
            TArray<FTransform> Transforms;
            Transforms.Reserve(InBlobs.Num());
            for (const FSlimeVisualBlob& B : InBlobs)
            {
                Transforms.Add(FTransform(B.Rotation, B.Location, B.Scale3D));
            }
            BlobISM->AddInstances(Transforms, false, true);
        }
    }

    if (ThreadISM)
    {
        ThreadISM->ClearInstances();
        if (!InThreads.IsEmpty())
        {
            TArray<FTransform> Transforms;
            Transforms.Reserve(InThreads.Num());
            for (const FSlimeVisualThread& T : InThreads)
            {
                const FVector Delta = T.End - T.Start;
                const double Len = Delta.Size();
                if (Len < 6.0) continue;
                const FVector Dir = Delta / Len;
                const FQuat Rot = FRotationMatrix::MakeFromZ(Dir).ToQuat();
                const FVector Mid = (T.Start + T.End) * 0.5;
                // BasicShapes/Cylinder is 100cm tall along Z and 100cm diameter in XY.
                const double XYScale = FMath::Max(0.015, static_cast<double>(T.ThicknessCm) / 100.0);
                const double ZScale = Len / 100.0;
                Transforms.Add(FTransform(Rot, Mid, FVector(XYScale, XYScale, ZScale)));
            }
            if (!Transforms.IsEmpty())
            {
                ThreadISM->AddInstances(Transforms, false, true);
            }
        }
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

    TArray<FTransform> Transforms;
    Transforms.Reserve(Spikes.Num());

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

    SpikeISM->ClearInstances();
    if (!Transforms.IsEmpty())
    {
        SpikeISM->AddInstances(Transforms, false, true);
    }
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
    TArray<FTransform> Transforms;
    Transforms.Reserve(Droplets.Num());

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

        if (D.bSplat)
        {
            const float Shrink = 1.f - FMath::Clamp((LifeAlpha - 0.35f) / 0.65f, 0.f, 1.f);
            Scale = FVector(D.BaseScale * 1.75f * Shrink, D.BaseScale * 1.75f * Shrink, D.BaseScale * 0.22f * Shrink);
        }

        Transforms.Add(FTransform(Rot, D.Pos, Scale));
    }

    DropletISM->ClearInstances();
    if (!Transforms.IsEmpty())
    {
        DropletISM->AddInstances(Transforms, false, true);
    }
}
