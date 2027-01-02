#include "ZMRogueHazard.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "UObject/ConstructorHelpers.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueGameMode.h"

namespace
{
    static float GetPlayerFootHeightAboveGround(const AZMPlayerCharacter* Player, float GroundZ)
    {
        if (!Player || !Player->GetCapsuleComponent()) return 0.f;
        const float FootZ = static_cast<float>(Player->GetActorLocation().Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
        return FootZ - GroundZ;
    }
}

// ============================================================================
// AZMRogueEnemyProjectile
// ============================================================================

AZMRogueEnemyProjectile::AZMRogueEnemyProjectile()
{
    PrimaryActorTick.bCanEverTick = true;

    OrbMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("OrbMesh"));
    RootComponent = OrbMesh;
    OrbMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    OrbMesh->SetCastShadow(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereObj(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (SphereObj.Succeeded())
    {
        OrbMesh->SetStaticMesh(SphereObj.Object);
    }

    static ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseMatObj(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (BaseMatObj.Succeeded())
    {
        OrbMesh->SetMaterial(0, BaseMatObj.Object);
    }
}

void AZMRogueEnemyProjectile::InitProjectile(const FVector& InDir, float InSpeedCmPerSec, float InDamage, float InRadiusCm)
{
    MoveDir = InDir.GetSafeNormal2D();
    if (MoveDir.IsNearlyZero()) MoveDir = FVector::ForwardVector;
    Speed = FMath::Max(120.f, InSpeedCmPerSec);
    Damage = FMath::Max(1.f, InDamage);
    RadiusCm = FMath::Clamp(InRadiusCm, 10.f, 60.f);
    Age = 0.f;

    if (OrbMesh)
    {
        const float S = (RadiusCm * 2.f) / 100.f;
        OrbMesh->SetWorldScale3D(FVector(S));
        if (!OrbMID && OrbMesh->GetMaterial(0))
        {
            OrbMID = OrbMesh->CreateAndSetMaterialInstanceDynamic(0);
        }
        if (OrbMID)
        {
            OrbMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.75f, 0.36f, 1.0f, 1.0f));
        }
    }
}

void AZMRogueEnemyProjectile::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.05f);
    Age += Dt;

    FVector Pos = GetActorLocation() + MoveDir * (Speed * Dt);
    SetActorLocation(Pos);

    UWorld* World = GetWorld();
    AZMRogueGameMode* GM = World ? Cast<AZMRogueGameMode>(World->GetAuthGameMode()) : nullptr;

    if (Age >= MaxLifetime || (GM && GM->bFirstZone && !GM->IsInsideArenaBounds(Pos,RadiusCm)) || (GM && (FMath::Abs(Pos.X - GM->ArenaCenter.X) > GM->ArenaHalfExtentX + 40.f ||
                                      FMath::Abs(Pos.Y - GM->ArenaCenter.Y) > GM->ArenaHalfExtentY + 40.f)))
    {
        Destroy();
        return;
    }

    if (AZMPlayerCharacter* Player = GM ? GM->GetSlimePlayer() : nullptr)
    {
        if (!Player->IsDead())
        {
            const float PlayerZAbove = GetPlayerFootHeightAboveGround(Player, GM->ArenaCenter.Z);
            if (PlayerZAbove < 32.f && FVector::Dist2D(Pos, Player->GetActorLocation()) < static_cast<double>(RadiusCm + 32.f))
            {
                Player->ApplySlimePlayerDamage(Damage, MoveDir * 320.f);
                Destroy();
            }
        }
    }
}

// ============================================================================
// AZMRogueHazard
// ============================================================================

AZMRogueHazard::AZMRogueHazard()
{
    PrimaryActorTick.bCanEverTick = true;

    AreaMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("AreaMesh"));
    RootComponent = AreaMesh;
    AreaMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    AreaMesh->SetCastShadow(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylObj(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    if (CylObj.Succeeded())
    {
        AreaMesh->SetStaticMesh(CylObj.Object);
    }

    static ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseMatObj(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (BaseMatObj.Succeeded())
    {
        AreaMesh->SetMaterial(0, BaseMatObj.Object);
    }
}

void AZMRogueHazard::InitHazard(
    EZMRogueHazardKind InKind,
    float InRadiusCm,
    float InDamage,
    float InTelegraphSec,
    float InActiveSec,
    float InExtraParam)
{
    Kind = InKind;
    TargetRadiusCm = FMath::Max(24.f, InRadiusCm);
    CurrentRadiusCm = (Kind == EZMRogueHazardKind::ShockwaveRing) ? InRadiusCm : TargetRadiusCm;
    Damage = FMath::Max(1.f, InDamage);
    TelegraphSeconds = FMath::Max(0.f, InTelegraphSec);
    ActiveSeconds = FMath::Max(0.1f, InActiveSec);
    Age = 0.f;
    DamageTickAccum = 0.f;
    bTriggeredOnce = false;
    GroundZ = static_cast<float>(GetActorLocation().Z);

    if (Kind == EZMRogueHazardKind::ShockwaveRing)
    {
        ExpandSpeedCmPerSec = (InExtraParam > 10.f) ? InExtraParam : 480.f;
        MaxRadiusCm = 940.f;
        RingThicknessCm = 42.f;
    }
    else if (Kind == EZMRogueHazardKind::PrismLaser)
    {
        BeamAngleRad = InExtraParam;
        BeamWidthCm = FMath::Max(24.f, InRadiusCm);
    }

    if (AreaMesh && !AreaMID && AreaMesh->GetMaterial(0))
    {
        AreaMID = AreaMesh->CreateAndSetMaterialInstanceDynamic(0);
    }

    UpdateVisuals();
}

void AZMRogueHazard::UpdateVisuals()
{
    if (!AreaMesh) return;

    const bool bActive = Age >= TelegraphSeconds;
    if (Kind == EZMRogueHazardKind::ShockwaveRing)
    {
        // The HUD draws the moving collision band in all configurations.
        AreaMesh->SetVisibility(false);
    }
    else if (Kind == EZMRogueHazardKind::PrismLaser)
    {
        AreaMesh->SetVisibility(bActive);
        const float YawDeg = FMath::RadiansToDegrees(BeamAngleRad);
        SetActorRotation(FRotator(0.f, YawDeg, 0.f));
        const float LenScale = 24.f; // 2400 cm long
        const float WScale = (BeamWidthCm * 1.1f) / 100.f;
        AreaMesh->SetWorldScale3D(FVector(LenScale, WScale, 0.08f));
        if (AreaMID)
        {
            AreaMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(1.0f, 0.18f, 0.42f, 1.0f));
        }
    }
    else if (Kind == EZMRogueHazardKind::DragonPool)
    {
        const float S = (TargetRadiusCm * 2.f) / 100.f;
        AreaMesh->SetVisibility(bActive);
        AreaMesh->SetWorldScale3D(FVector(S, S, 0.04f));
        if (AreaMID)
        {
            AreaMID->SetVectorParameterValue(TEXT("Color"), FLinearColor(0.95f, 0.24f, 0.08f, 1.0f));
        }
    }
    else if (Kind == EZMRogueHazardKind::GroundSlam)
    {
        const float P = TelegraphSeconds > 0.01f ? FMath::Clamp(Age / TelegraphSeconds, 0.05f, 1.f) : 1.f;
        const float S = (TargetRadiusCm * 2.f * (bActive ? 1.05f : P)) / 100.f;
        AreaMesh->SetVisibility(true);
        AreaMesh->SetWorldScale3D(FVector(S, S, bActive ? 0.12f : 0.03f));
        if (AreaMID)
        {
            AreaMID->SetVectorParameterValue(TEXT("Color"), bActive
                ? FLinearColor(1.0f, 0.48f, 0.16f, 1.0f)
                : FLinearColor(0.96f, 0.22f, 0.36f, 1.0f));
        }
    }
}

void AZMRogueHazard::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.05f);
    Age += Dt;

    UWorld* World = GetWorld();
    AZMRogueGameMode* GM = World ? Cast<AZMRogueGameMode>(World->GetAuthGameMode()) : nullptr;
    AZMPlayerCharacter* Player = GM ? GM->GetSlimePlayer() : nullptr;

    const FVector Origin = GetActorLocation();

    if (Kind == EZMRogueHazardKind::ShockwaveRing)
    {
        CurrentRadiusCm += ExpandSpeedCmPerSec * Dt;
        if (!bTriggeredOnce && IsValid(Player) && !Player->IsDead())
        {
            const float ZAbove = GetPlayerFootHeightAboveGround(Player, GroundZ);
            const double Dist2D = FVector::Dist2D(Origin, Player->GetActorLocation());
            if (ZAbove < 28.f && FMath::Abs(Dist2D - static_cast<double>(CurrentRadiusCm)) < static_cast<double>(GetDangerExtent()))
            {
                bTriggeredOnce = true;
                const FVector KnockDir = (Player->GetActorLocation() - Origin).GetSafeNormal2D();
                Player->ApplySlimePlayerDamage(Damage, KnockDir * 420.f);
            }
        }

        if (CurrentRadiusCm >= MaxRadiusCm)
        {
            Destroy();
        }
        return;
    }

    UpdateVisuals();

    if (Kind == EZMRogueHazardKind::PrismLaser)
    {
        const FVector Dir(FMath::Cos(BeamAngleRad), FMath::Sin(BeamAngleRad), 0.0);
        const FVector Right(-Dir.Y, Dir.X, 0.0);

        if (Age >= TelegraphSeconds && Age < TelegraphSeconds + ActiveSeconds)
        {
            if (IsValid(Player) && !Player->IsDead())
            {
                const FVector Rel = Player->GetActorLocation() - Origin;
                const double Across = FMath::Abs(FVector::DotProduct(FVector(Rel.X, Rel.Y, 0.0), Right));
                if (Across < static_cast<double>(GetDangerExtent()))
                {
                    Player->ApplySlimePlayerDamage(Damage, Right * 380.f);
                }
            }
        }
        if (Age >= TelegraphSeconds + ActiveSeconds)
        {
            Destroy();
        }
        return;
    }

    if (Kind == EZMRogueHazardKind::DragonPool)
    {
        if (Age >= TelegraphSeconds && Age < TelegraphSeconds + ActiveSeconds)
        {
            if (IsValid(Player) && !Player->IsDead())
            {
                const float ZAbove = GetPlayerFootHeightAboveGround(Player, GroundZ);
                if (ZAbove < 24.f && FVector::Dist2D(Origin, Player->GetActorLocation()) < static_cast<double>(GetDangerExtent()))
                {
                    DamageTickAccum += Dt;
                    if (DamageTickAccum >= 0.45f)
                    {
                        DamageTickAccum = 0.f;
                        Player->ApplySlimePlayerDamage(Damage, FVector::ZeroVector);
                    }
                }
            }
        }
        if (Age >= TelegraphSeconds + ActiveSeconds)
        {
            Destroy();
        }
        return;
    }

    if (Kind == EZMRogueHazardKind::GroundSlam)
    {
        if (!bTriggeredOnce && Age >= TelegraphSeconds)
        {
            bTriggeredOnce = true;
            if (IsValid(Player) && !Player->IsDead())
            {
                const float ZAbove = GetPlayerFootHeightAboveGround(Player, GroundZ);
                if (ZAbove < 36.f && FVector::Dist2D(Origin, Player->GetActorLocation()) < static_cast<double>(GetDangerExtent()))
                {
                    const FVector KnockDir = (Player->GetActorLocation() - Origin).GetSafeNormal2D();
                    Player->ApplySlimePlayerDamage(Damage, KnockDir * 440.f);
                }
                Player->AddCameraPunch(FVector(0.0, 0.0, -14.0));
            }
        }
        if (Age >= TelegraphSeconds + ActiveSeconds)
        {
            Destroy();
        }
    }
}
