#include "SlimeCombatVfxComponent.h"

#include "Components/InstancedStaticMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"

USlimeCombatVfxComponent::USlimeCombatVfxComponent()
{
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PlaneObj(TEXT("/Engine/BasicShapes/Plane.Plane"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereObj(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> ArcMat(TEXT("/Game/ZM/Combat/M_SlimeSlapArc.M_SlimeSlapArc"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> DropMat(TEXT("/Game/ZM/Combat/M_SlimeDroplet.M_SlimeDroplet"));
    PlaneMesh = PlaneObj.Object;
    SphereMesh = SphereObj.Object;
    SlapArcMaterial = ArcMat.Object;
    DropletMaterial = DropMat.Object;

    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
    Rng.Initialize(20261219);
}

void USlimeCombatVfxComponent::BeginPlay()
{
    Super::BeginPlay();
    EnsureComponents();
}

void USlimeCombatVfxComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (IsValid(ArcMesh)) ArcMesh->DestroyComponent();
    if (IsValid(DropletISM)) DropletISM->DestroyComponent();
    ArcMesh = nullptr;
    ArcMID = nullptr;
    DropletISM = nullptr;
    DropletMID = nullptr;
    Droplets.Reset();
    Super::EndPlay(Reason);
}

void USlimeCombatVfxComponent::EnsureComponents()
{
    AActor* Owner = GetOwner();
    if (!Owner || GetWorld()->GetNetMode() == NM_DedicatedServer) return;

    if (!ArcMesh && PlaneMesh && SlapArcMaterial)
    {
        ArcMID = UMaterialInstanceDynamic::Create(SlapArcMaterial, this);
        ArcMesh = NewObject<UStaticMeshComponent>(Owner);
        ArcMesh->SetStaticMesh(PlaneMesh);
        ArcMesh->SetMaterial(0, ArcMID);
        ArcMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        ArcMesh->SetGenerateOverlapEvents(false);
        ArcMesh->SetCanEverAffectNavigation(false);
        ArcMesh->SetCastShadow(false);
        ArcMesh->SetVisibility(false);
        ArcMesh->SetAbsolute(true, true, true);
        ArcMesh->SetupAttachment(Owner->GetRootComponent());
        ArcMesh->RegisterComponent();
    }

    if (!DropletISM && SphereMesh && DropletMaterial)
    {
        DropletMID = UMaterialInstanceDynamic::Create(DropletMaterial, this);
        DropletISM = NewObject<UInstancedStaticMeshComponent>(Owner);
        DropletISM->SetStaticMesh(SphereMesh);
        DropletISM->SetMaterial(0, DropletMID);
        DropletISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        DropletISM->SetGenerateOverlapEvents(false);
        DropletISM->SetCanEverAffectNavigation(false);
        DropletISM->SetCastShadow(false);
        DropletISM->SetAbsolute(true, true, true);
        DropletISM->SetupAttachment(Owner->GetRootComponent());
        DropletISM->RegisterComponent();
    }
}

void USlimeCombatVfxComponent::PlaySlapArc(const FVector& Origin, const FVector& Direction, float RadiusCm, float SweepSide,
    float HalfAngleDeg, float DurationSeconds, const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    EnsureComponents();
    if (!ArcMesh || !ArcMID || RadiusCm <= 1.f) return;

    const FVector Dir = Direction.GetSafeNormal2D();
    const float Yaw = Dir.IsNearlyZero() ? 0.f : Dir.Rotation().Yaw;
    // BasicShapes/Plane is 100x100 cm; scaling by RadiusCm * 2 / 100 maps polar r=1 exactly to RadiusCm.
    const float PlaneScale = FMath::Max(0.2f, (RadiusCm * 2.15f) / 100.f);
    ArcMesh->SetWorldLocationAndRotation(Origin + FVector(0.0, 0.0, 4.5), FRotator(0.f, Yaw, 0.f));
    ArcMesh->SetWorldScale3D(FVector(PlaneScale, PlaneScale, 1.f));
    ArcMesh->SetVisibility(true);

    ArcMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
    ArcMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);
    ArcMID->SetScalarParameterValue(TEXT("SweepSide"), SweepSide);
    ArcMID->SetScalarParameterValue(TEXT("HalfAngle"), FMath::DegreesToRadians(FMath::Clamp(HalfAngleDeg, 20.f, 175.f)));
    ArcMID->SetScalarParameterValue(TEXT("Progress"), 0.f);
    ArcMID->SetScalarParameterValue(TEXT("Opacity"), 0.68f);

    bArcActive = true;
    ArcElapsed = 0.f;
    ArcDuration = FMath::Max(0.08f, DurationSeconds);
}

void USlimeCombatVfxComponent::PlayRecallPulse(const FVector& Origin, float RadiusCm, float DurationSeconds,
    const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    EnsureComponents();
    if (!ArcMesh || !ArcMID || RadiusCm <= 1.f) return;

    const float PlaneScale = FMath::Max(0.5f, (RadiusCm * 2.0f) / 100.f);
    ArcMesh->SetWorldLocationAndRotation(Origin + FVector(0.0, 0.0, 4.5), FRotator::ZeroRotator);
    ArcMesh->SetWorldScale3D(FVector(PlaneScale, PlaneScale, 1.f));
    ArcMesh->SetVisibility(true);

    ArcMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
    ArcMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);
    ArcMID->SetScalarParameterValue(TEXT("SweepSide"), 2.0f);
    ArcMID->SetScalarParameterValue(TEXT("HalfAngle"), PI);
    ArcMID->SetScalarParameterValue(TEXT("Progress"), 0.f);
    ArcMID->SetScalarParameterValue(TEXT("Opacity"), 0.72f);

    bArcActive = true;
    ArcElapsed = 0.f;
    ArcDuration = FMath::Max(0.12f, DurationSeconds);
}

void USlimeCombatVfxComponent::SpawnSlapSplash(const FVector& Origin, const FVector& Direction, float RadiusCm, float SweepSide,
    float HalfAngleDeg, int32 Count, const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    EnsureComponents();
    if (!DropletISM || !DropletMID || Count <= 0) return;

    DropletMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
    DropletMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);

    const FVector Dir = Direction.GetSafeNormal2D();
    const float BaseYaw = Dir.IsNearlyZero() ? 0.f : Dir.Rotation().Yaw;
    const float HalfA = FMath::Clamp(HalfAngleDeg, 20.f, 150.f);
    const float ScaleRatio = FMath::Clamp(RadiusCm / 115.f, 0.65f, 1.75f);

    for (int32 I = 0; I < Count; ++I)
    {
        if (Droplets.Num() >= 64)
        {
            Droplets.RemoveAt(0);
        }
        const float T = Count > 1 ? static_cast<float>(I) / (Count - 1) : 0.5f;
        const float AngleOffset = FMath::Lerp(-HalfA, HalfA, T) + Rng.FRandRange(-8.f, 8.f);
        const FVector OutDir = FRotator(0.f, BaseYaw + AngleOffset, 0.f).Vector();
        const FVector Tangential = FVector(-OutDir.Y, OutDir.X, 0.0) * (FMath::Abs(SweepSide) > 0.25f ? SweepSide * 180.f : 0.f);

        FDroplet D;
        D.FloorZ = Origin.Z;
        D.Pos = Origin + OutDir * (RadiusCm * Rng.FRandRange(0.28f, 0.68f)) + FVector(0.0, 0.0, Rng.FRandRange(10.f, 26.f) * ScaleRatio);
        const float Speed = Rng.FRandRange(340.f, 760.f) * ScaleRatio;
        const float UpSpeed = Rng.FRandRange(120.f, 290.f) * ScaleRatio;
        D.Vel = OutDir * Speed + Tangential + FVector(0.0, 0.0, UpSpeed);
        D.Age = 0.f;
        D.Lifetime = Rng.FRandRange(0.55f, 0.88f);
        D.BaseScale = Rng.FRandRange(0.065f, 0.145f) * ScaleRatio;
        D.bSplat = false;
        D.bInwardRecall = false;
        Droplets.Add(D);
    }
}

void USlimeCombatVfxComponent::SpawnRecallDroplets(const FVector& Origin, float RadiusCm, int32 Count,
    const FLinearColor& GelColor, const FLinearColor& CoreGlowColor)
{
    EnsureComponents();
    if (!DropletISM || !DropletMID || Count <= 0) return;

    DropletMID->SetVectorParameterValue(TEXT("GelColor"), GelColor);
    DropletMID->SetVectorParameterValue(TEXT("CoreGlowColor"), CoreGlowColor);

    for (int32 I = 0; I < Count; ++I)
    {
        if (Droplets.Num() >= 64)
        {
            Droplets.RemoveAt(0);
        }
        const float Angle = (2.f * PI * I) / FMath::Max(1, Count) + Rng.FRandRange(-0.15f, 0.15f);
        const FVector Dir(FMath::Cos(Angle), FMath::Sin(Angle), 0.0);
        const float Dist = RadiusCm * Rng.FRandRange(0.70f, 1.05f);

        FDroplet D;
        D.FloorZ = Origin.Z;
        D.Pos = Origin + Dir * Dist + FVector(0.0, 0.0, 8.0);
        D.TargetPos = Origin + FVector(0.0, 0.0, 18.0);
        D.Vel = -Dir * Rng.FRandRange(480.f, 740.f) + FVector(-Dir.Y, Dir.X, 0.0) * 140.f + FVector(0.0, 0.0, 90.f);
        D.Age = 0.f;
        D.Lifetime = 0.34f;
        D.BaseScale = Rng.FRandRange(0.08f, 0.14f);
        D.bSplat = false;
        D.bInwardRecall = true;
        Droplets.Add(D);
    }
}

void USlimeCombatVfxComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(Dt, TickType, TickFunction);
    const float SafeDt = FMath::Clamp(Dt, 0.f, 0.05f);
    UpdateArc(SafeDt);
    UpdateDroplets(SafeDt);
}

void USlimeCombatVfxComponent::UpdateArc(float Dt)
{
    if (!bArcActive || !ArcMesh || !ArcMID) return;

    ArcElapsed += Dt;
    const float Progress = FMath::Clamp(ArcElapsed / ArcDuration, 0.f, 1.f);
    ArcMID->SetScalarParameterValue(TEXT("Progress"), Progress);

    if (ArcElapsed >= ArcDuration)
    {
        bArcActive = false;
        ArcMesh->SetVisibility(false);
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

    const FVector OwnerFoot = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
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
            const FVector ToCenter = (OwnerFoot - D.Pos);
            const float Dist = ToCenter.Size();
            if (Dist < 28.f)
            {
                Droplets.RemoveAtSwap(I);
                continue;
            }
            D.Vel = FMath::VInterpTo(D.Vel, ToCenter.GetSafeNormal() * 980.f, Dt, 12.f);
            D.Pos += D.Vel * Dt;
            Rot = D.Vel.ToOrientationQuat();
            const float Fade = 1.f - FMath::Clamp((LifeAlpha - 0.65f) / 0.35f, 0.f, 1.f);
            Scale = FVector(D.BaseScale * 2.1f, D.BaseScale * 0.65f, D.BaseScale * 0.65f) * Fade;
        }
        else if (!D.bSplat)
        {
            D.Vel.Z -= 1480.f * Dt;
            D.Pos += D.Vel * Dt;
            if (D.Pos.Z <= D.FloorZ + 2.5f)
            {
                D.Pos.Z = D.FloorZ + 2.0f;
                D.Vel = FVector::ZeroVector;
                D.bSplat = true;
            }
            else
            {
                const float Spd = D.Vel.Size();
                Rot = D.Vel.ToOrientationQuat();
                const float Stretch = FMath::Clamp(1.f + Spd / 460.f, 1.f, 2.6f);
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
