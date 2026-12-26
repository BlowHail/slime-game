#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ZMDamageable.h"
#include "ZMEnemyDummy.generated.h"

class UCapsuleComponent;
class UStaticMeshComponent;

/**
 * Lightweight C++ prototype enemy / combat dummy implementing IZMDamageable.
 * Drop directly into LVL_SlimeTest or LVL_Prologue to test viscous cast, puddle coat,
 * violent thread recall, armor shred, knockback, stun, and Hydro-Lunge devour.
 */
UCLASS(Blueprintable)
class ZM_API AZMEnemyDummy : public AActor, public IZMDamageable
{
    GENERATED_BODY()

public:
    AZMEnemyDummy();
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy")
    TObjectPtr<UCapsuleComponent> CollisionCapsule;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy")
    TObjectPtr<UStaticMeshComponent> BodyMesh;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy|Stats", meta=(ClampMin="1"))
    float MaxHealth = 120.f;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Enemy|Stats")
    float CurrentHealth = 120.f;

    /** Heavy enemies require bDevourCanEatHeavy to be devoured while alive. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy|Stats")
    bool bIsHeavyEnemy = false;

    /** Volume rewarded to the slime when devoured directly. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy|Stats", meta=(ClampMin="0.02", ClampMax="1.0"))
    float DevourVolumeReward = 0.18f;

    /** Knockback resistance [0..1] (0 = full knockback, 0.7 = heavy golem). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy|Stats", meta=(ClampMin="0", ClampMax="0.95"))
    float KnockbackResistance = 0.15f;

    /** Optional basic chase AI toward the player pawn (disabled by default for dummy testing). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy|AI")
    bool bEnableChaseAI = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy|AI", meta=(ClampMin="50", ClampMax="800", Units="cm/s"))
    float ChaseSpeed = 240.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy|AI", meta=(ClampMin="100", ClampMax="2500", Units="cm"))
    float AggroRadiusCm = 900.f;

    /** When true, respawns at initial location after death (useful on test maps). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy|Test")
    bool bAutoRespawn = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy|Test", meta=(ClampMin="0.5", ClampMax="15.0", Units="s"))
    float RespawnDelaySeconds = 3.0f;

    // IZMDamageable
    virtual bool IsTargetAlive_Implementation() const override { return !bDead && CurrentHealth > 0.f; }
    virtual float GetTargetRadiusCm_Implementation() const override;
    virtual float ReceiveSlimeDamage_Implementation(const FSlimeDamageInfo& DamageInfo) override;
    virtual void OnSlimeCoated_Implementation(int32 NewCoatCount) override;
    virtual void OnSlimeCoatRemoved_Implementation(int32 NewCoatCount) override;
    virtual bool CanBeDevoured_Implementation(float DevourHpThreshold, bool bCanEatHeavy) const override;
    virtual float GetTargetMaxHealth_Implementation() const override { return MaxHealth; }
    virtual float ConsumeByDevour_Implementation(AActor* Devourer) override;

protected:
    virtual void BeginPlay() override;

private:
    FVector SpawnLocation = FVector::ZeroVector;
    FVector HorizontalVelocity = FVector::ZeroVector;
    int32 ActiveCoatCount = 0;
    float StunRemaining = 0.f;
    float ShredRemaining = 0.f;
    float BurnRemaining = 0.f;
    float BurnDps = 0.f;
    float BurnTickAccum = 0.f;
    float HitFlashRemaining = 0.f;
    float RespawnRemaining = 0.f;
    bool bDead = false;

    void HandleDeath(bool bDevoured);
    void RespawnSelf();
};
