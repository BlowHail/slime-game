#include "ZMEnemyDummy.h"

#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "UObject/ConstructorHelpers.h"

AZMEnemyDummy::AZMEnemyDummy()
{
    PrimaryActorTick.bCanEverTick = true;

    CollisionCapsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("CollisionCapsule"));
    CollisionCapsule->InitCapsuleSize(38.f, 64.f);
    CollisionCapsule->SetCollisionObjectType(ECC_Pawn);
    CollisionCapsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    CollisionCapsule->SetCollisionResponseToAllChannels(ECR_Block);
    CollisionCapsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    RootComponent = CollisionCapsule;

    BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
    BodyMesh->SetupAttachment(CollisionCapsule);
    BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BodyMesh->SetRelativeLocation(FVector(0.0, 0.0, -10.0));
    BodyMesh->SetRelativeScale3D(FVector(0.75, 0.75, 1.1));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylObj(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    if (CylObj.Succeeded())
    {
        BodyMesh->SetStaticMesh(CylObj.Object);
    }
}

void AZMEnemyDummy::BeginPlay()
{
    Super::BeginPlay();
    SpawnLocation = GetActorLocation();
    CurrentHealth = FMath::Max(1.f, MaxHealth);
    bDead = false;
}

float AZMEnemyDummy::GetTargetRadiusCm_Implementation() const
{
    return CollisionCapsule ? CollisionCapsule->GetScaledCapsuleRadius() : 38.f;
}

float AZMEnemyDummy::ReceiveSlimeDamage_Implementation(const FSlimeDamageInfo& DamageInfo)
{
    if (bDead || DamageInfo.Damage <= 0.f) return 0.f;

    if (DamageInfo.bTriggeredArmorShred)
    {
        ShredRemaining = FMath::Max(ShredRemaining, 3.2f);
    }
    const float ShredMult = ShredRemaining > 0.f ? 1.32f : 1.0f;
    const float AppliedDamage = DamageInfo.Damage * ShredMult;
    CurrentHealth = FMath::Max(0.f, CurrentHealth - AppliedDamage);
    HitFlashRemaining = 0.14f;

    if (DamageInfo.StunSeconds > 0.f)
    {
        StunRemaining = FMath::Max(StunRemaining, DamageInfo.StunSeconds);
    }
    if (DamageInfo.BurnDamagePerSecond > 0.f && DamageInfo.BurnDurationSeconds > 0.f)
    {
        BurnDps = FMath::Max(BurnDps, DamageInfo.BurnDamagePerSecond);
        BurnRemaining = FMath::Max(BurnRemaining, DamageInfo.BurnDurationSeconds);
    }

    const float Resist = FMath::Clamp(KnockbackResistance, 0.f, 0.95f);
    FVector HorizImpulse = DamageInfo.Impulse;
    HorizImpulse.Z = 0.0;
    HorizontalVelocity += HorizImpulse * (1.f - Resist);

    if (CurrentHealth <= 0.f)
    {
        HandleDeath(false);
    }
    return AppliedDamage;
}

void AZMEnemyDummy::OnSlimeCoated_Implementation(int32 NewCoatCount)
{
    ActiveCoatCount = FMath::Max(0, NewCoatCount);
}

void AZMEnemyDummy::OnSlimeCoatRemoved_Implementation(int32 NewCoatCount)
{
    ActiveCoatCount = FMath::Max(0, NewCoatCount);
}

bool AZMEnemyDummy::CanBeDevoured_Implementation(float DevourHpThreshold, bool bCanEatHeavy) const
{
    if (bDead || CurrentHealth <= 0.f) return false;
    if (bIsHeavyEnemy && !bCanEatHeavy) return false;
    return CurrentHealth <= DevourHpThreshold;
}

float AZMEnemyDummy::ConsumeByDevour_Implementation(AActor* Devourer)
{
    if (bDead) return 0.f;
    CurrentHealth = 0.f;
    HandleDeath(true);
    return DevourVolumeReward;
}

void AZMEnemyDummy::HandleDeath(bool bDevoured)
{
    bDead = true;
    ActiveCoatCount = 0;
    StunRemaining = 0.f;
    ShredRemaining = 0.f;
    BurnRemaining = 0.f;
    HorizontalVelocity = FVector::ZeroVector;
    if (CollisionCapsule) CollisionCapsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    if (BodyMesh) BodyMesh->SetVisibility(false);

    if (bAutoRespawn)
    {
        RespawnRemaining = FMath::Max(0.5f, RespawnDelaySeconds);
    }
    else
    {
        SetLifeSpan(0.1f);
    }
}

void AZMEnemyDummy::RespawnSelf()
{
    bDead = false;
    CurrentHealth = FMath::Max(1.f, MaxHealth);
    ActiveCoatCount = 0;
    StunRemaining = 0.f;
    ShredRemaining = 0.f;
    BurnRemaining = 0.f;
    HorizontalVelocity = FVector::ZeroVector;
    SetActorLocation(SpawnLocation, false, nullptr, ETeleportType::TeleportPhysics);
    if (CollisionCapsule) CollisionCapsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    if (BodyMesh) BodyMesh->SetVisibility(true);
}

void AZMEnemyDummy::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.05f);

    if (bDead)
    {
        if (bAutoRespawn)
        {
            RespawnRemaining -= Dt;
            if (RespawnRemaining <= 0.f) RespawnSelf();
        }
        return;
    }

    if (StunRemaining > 0.f) StunRemaining = FMath::Max(0.f, StunRemaining - Dt);
    if (ShredRemaining > 0.f) ShredRemaining = FMath::Max(0.f, ShredRemaining - Dt);
    if (HitFlashRemaining > 0.f) HitFlashRemaining = FMath::Max(0.f, HitFlashRemaining - Dt);

    if (BurnRemaining > 0.f)
    {
        BurnRemaining = FMath::Max(0.f, BurnRemaining - Dt);
        BurnTickAccum += Dt;
        if (BurnTickAccum >= 0.5f)
        {
            BurnTickAccum = 0.f;
            FSlimeDamageInfo BurnHit;
            BurnHit.Damage = BurnDps * 0.5f;
            BurnHit.HitLocation = GetActorLocation();
            ReceiveSlimeDamage_Implementation(BurnHit);
            if (bDead) return;
        }
    }

    // Optional basic chase behavior (slowed by slime coating and paused by stun).
    const float CoatSlow = ActiveCoatCount > 0 ? FMath::Max(0.42f, 1.f - ActiveCoatCount * 0.18f) : 1.f;
    if (bEnableChaseAI && StunRemaining <= 0.f && GetWorld())
    {
        if (APlayerController* PC = GetWorld()->GetFirstPlayerController())
        {
            if (APawn* TargetPawn = PC->GetPawn())
            {
                FVector ToPlayer = TargetPawn->GetActorLocation() - GetActorLocation();
                ToPlayer.Z = 0.0;
                const double DistSq = ToPlayer.SizeSquared();
                if (DistSq > FMath::Square(80.0) && DistSq < FMath::Square(static_cast<double>(AggroRadiusCm)))
                {
                    const FVector DesiredVel = ToPlayer.GetSafeNormal() * (ChaseSpeed * CoatSlow);
                    HorizontalVelocity = FMath::VInterpTo(HorizontalVelocity, DesiredVel, Dt, 5.f);
                }
                else
                {
                    HorizontalVelocity = FMath::VInterpTo(HorizontalVelocity, FVector::ZeroVector, Dt, 8.f);
                }
            }
        }
    }
    else
    {
        HorizontalVelocity *= FMath::Exp(-Dt * 7.5f);
    }

    if (!HorizontalVelocity.IsNearlyZero(1.0))
    {
        FHitResult MoveHit;
        AddActorWorldOffset(HorizontalVelocity * Dt, true, &MoveHit);
        if (MoveHit.bBlockingHit)
        {
            HorizontalVelocity = FVector::VectorPlaneProject(HorizontalVelocity, MoveHit.Normal);
        }
    }

    // Visual hit-squash feedback on mesh.
    if (BodyMesh)
    {
        const float FlashAlpha = FMath::Clamp(HitFlashRemaining / 0.14f, 0.f, 1.f);
        const double SX = 0.75 * (1.0 + 0.18 * FlashAlpha);
        const double SZ = 1.10 * (1.0 - 0.14 * FlashAlpha);
        BodyMesh->SetRelativeScale3D(FVector(SX, SX, SZ));
    }

#if !UE_BUILD_SHIPPING
    if (GetWorld())
    {
        const FVector LabelPos = GetActorLocation() + FVector(0.0, 0.0, (CollisionCapsule ? CollisionCapsule->GetScaledCapsuleHalfHeight() : 64.f) + 26.0);
        const FString Status = FString::Printf(TEXT("HP %.0f/%.0f%s%s%s"),
            CurrentHealth, MaxHealth,
            ActiveCoatCount > 0 ? *FString::Printf(TEXT(" [胶x%d]"), ActiveCoatCount) : TEXT(""),
            ShredRemaining > 0.f ? TEXT(" [破甲]") : TEXT(""),
            StunRemaining > 0.f ? TEXT(" [晕]") : TEXT(""));
        const FColor Col = ShredRemaining > 0.f ? FColor(255, 95, 130) : (ActiveCoatCount > 0 ? FColor(95, 240, 225) : FColor::White);
        DrawDebugString(GetWorld(), LabelPos, Status, nullptr, Col, 0.f, true, 1.05f);
    }
#endif
}
