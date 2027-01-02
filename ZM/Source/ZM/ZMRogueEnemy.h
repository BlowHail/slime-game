#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ZMDamageable.h"
#include "ZMRogueTypes.h"
#include "ZMRogueEnemy.generated.h"

class UCapsuleComponent;
class UStaticMeshComponent;
class USkeletalMeshComponent;
class UAnimSequence;
class UMaterialInstanceDynamic;
class AZMRogueGameMode;

/**
 * Complete V8.0 Roguelike Enemy & Boss actor implementing IZMDamageable.
 * Covers Crawler, Spitter, Golem, BossEgg, BossClone, and all 3 5-room Bosses:
 * - Boss 1: Crystal Juggernaut (shield, lock-on wall charge, jumpable shockwave ring)
 * - Boss 2: Prism Queen (healing/DR eggs, spiral bolts, cross prism lasers)
 * - Boss 3: Abyssal Dragonblood Core (blob-eating vortex with E-key interrupt, pools, triple slam, P2 clone)
 */
UCLASS(Blueprintable)
class ZM_API AZMRogueEnemy : public AActor, public IZMDamageable
{
    GENERATED_BODY()

public:
    AZMRogueEnemy();
    virtual void Tick(float DeltaSeconds) override;

    static FVector2D BodySize(EZMRogueEnemyType Type);
    void InitEnemy(EZMRogueEnemyType InType, float InHpScale, float InGroundZ, int32 InBossTier = 1, AZMRogueEnemy* InOwnerBoss = nullptr);

    /** Called by AZMRogueGameMode when the player presses E to recall blobs (interrupts Boss 3 Vortex!). */
    bool TryInterruptBossVortex();

    /** Instant kill cleanup (e.g. Boss death clearing leftover eggs/clones). */
    void ForceSilentKill();

    // --- Queries for HUD / GameMode ---
    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    EZMRogueEnemyType GetEnemyType() const { return EnemyType; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    bool IsBoss() const
    {
        return EnemyType == EZMRogueEnemyType::BossJuggernaut ||
               EnemyType == EZMRogueEnemyType::BossPrismQueen ||
               EnemyType == EZMRogueEnemyType::BossDragonCore;
    }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    FString GetDisplayName() const { return DisplayName; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetCurrentHealth() const { return CurrentHealth; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetMaxHealth() const { return MaxHealth; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    int32 GetBossPhase() const { return BossPhase; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetBossShield() const { return BossShield; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetBossShieldMax() const { return BossShieldMax; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetShredRemaining() const { return ShredRemaining; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetStunRemaining() const { return StunRemaining; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetBurnRemaining() const { return BurnRemaining; }

    /** V0.20.4 Per-enemy Ink Detonator cooldown timestamp (O(1), never cleared by crowd cap). */
    float InkDetonateReadyTime = 0.f;

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    int32 GetCoatCount() const { return ActiveCoatCount; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetWindupRemaining() const { return WindupRemaining; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    FVector GetChargeDirection() const { return ChargeDir; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    FString GetBossCastLabel() const { return BossCastLabel; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    FName GetBossActionName() const { return BossAction; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetVortexTimer() const { return VortexRemaining; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    float GetHatchTimer() const { return HatchRemaining; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    bool IsBossExecuteReady() const { return IsBoss() && !bDead && PhaseInvulnRemaining <= 0.f && CurrentHealth > 0.f && CurrentHealth <= MaxHealth * 0.10f; }

    UFUNCTION(BlueprintPure, Category="Rogue|Enemy")
    bool IsVortexWarningOrActive() const
    {
        return EnemyType == EZMRogueEnemyType::BossDragonCore &&
               (BossAction == TEXT("vortex_windup") || BossAction == TEXT("vortex"));
    }


    // --- IZMDamageable ---
    virtual bool IsTargetAlive_Implementation() const override { return !bDead && CurrentHealth > 0.f; }
    virtual float GetTargetRadiusCm_Implementation() const override { return BodyRadiusCm; }
    virtual float GetTargetMaxHealth_Implementation() const override { return MaxHealth; }
    virtual float ReceiveSlimeDamage_Implementation(const FSlimeDamageInfo& DamageInfo) override;
    virtual void OnSlimeCoated_Implementation(int32 NewCoatCount) override;
    virtual void OnSlimeCoatRemoved_Implementation(int32 NewCoatCount) override;
    virtual bool CanBeDevoured_Implementation(float DevourHpThreshold, bool bCanEatHeavy) const override;
    virtual float ConsumeByDevour_Implementation(AActor* Devourer) override;

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy")
    TObjectPtr<UCapsuleComponent> CollisionCapsule;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy")
    TObjectPtr<UStaticMeshComponent> BodyMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy")
    TObjectPtr<UStaticMeshComponent> CoreEyeMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy")
    TObjectPtr<UStaticMeshComponent> AccentLeftMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy")
    TObjectPtr<UStaticMeshComponent> AccentRightMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy")
    TObjectPtr<UStaticMeshComponent> CrownOrShieldMesh;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Enemy")
    TObjectPtr<USkeletalMeshComponent> BalkMesh;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UMaterialInstanceDynamic>> BalkMIDs;

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> BalkAnimIdle;

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> BalkAnimMove;

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> BalkAnimChargeWindup;

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> BalkAnimCharge;

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> BalkAnimRingWindup;

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> BalkAnimRingRecover;

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> BalkAnimHit;

    UPROPERTY(Transient)
    TObjectPtr<UAnimSequence> BalkAnimDeath;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> BodyMID;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> EyeMID;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> AccentMID;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> CrownMID;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Meshes")
    TObjectPtr<UStaticMesh> MeshCrawler;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Meshes")
    TObjectPtr<UStaticMesh> MeshPrism;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Meshes")
    TObjectPtr<UStaticMesh> MeshFang;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Meshes")
    TObjectPtr<UStaticMesh> MeshDragonScale;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Meshes")
    TObjectPtr<UStaticMesh> MeshObsidian;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Meshes")
    TObjectPtr<UStaticMesh> MeshDrakeRib;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Meshes")
    TObjectPtr<UStaticMesh> FallbackCylinder;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy|Meshes")
    TObjectPtr<UMaterialInterface> SharedBaseMaterial;

private:
    EZMRogueEnemyType EnemyType = EZMRogueEnemyType::Crawler;
    FString DisplayName = TEXT("Crawler");
    TWeakObjectPtr<AZMRogueEnemy> OwnerBoss;

    float MaxHealth = 85.f;
    float CurrentHealth = 85.f;
    float BodyRadiusCm = 36.f;
    float MoveSpeedCmPerSec = 260.f;
    float KnockbackResistance = 0.f;
    float DevourVolumeReward = 0.20f;
    bool bIsHeavyEnemy = false;
    bool bDead = false;

    FVector HorizontalVelocity = FVector::ZeroVector;
    FVector ChargeDir = FVector::ForwardVector;
    float GroundZ = 0.f;

    // Status effects
    int32 ActiveCoatCount = 0;
    float StunRemaining = 0.f;
    float ShredRemaining = 0.f;
    float BurnRemaining = 0.f;
    float BurnDps = 0.f;
    float BurnTickAccum = 0.f;
    float HitFlashRemaining = 0.f;
    float VisualAnimTime = 0.f;
    FVector BaseMeshScale = FVector::OneVector;
    float BaseBodyZ = -4.f;

    // V8.0 point-blank split-shot attenuation
    float SplitHitWindowRemaining = 0.f;
    int32 SplitHitsRecent = 0;

    // AI timers
    float AiTimer = 1.0f;
    float WindupRemaining = 0.f;
    float ChargingRemaining = 0.f;

    // Boss state
    int32 BossTier = 1;
    int32 BossPhase = 1;
    float PhaseInvulnRemaining = 0.f;
    float BossStunImmuneRemaining = 0.f;
    float BossShield = 0.f;
    float BossShieldMax = 100.f;
    FName BossAction = TEXT("idle");
    int32 BossActionStep = 0;
    float BossSubTimer = 0.f;
    FString BossCastLabel;
    float SpiralAngleRad = 0.f;
    float VortexRemaining = 0.f;
    int32 VortexEatenCount = 0;
    int32 DashChargesLeft = 0;
    int32 SlamChargesLeft = 0;
    bool bCloneSpawned = false;
    float HatchRemaining = 7.2f;

    // MON04 Balk visual-only state (Play01B Room 5 Boss)
    bool bUseBalkVisual = false;
    FName BalkAnimState = NAME_None;
    float BalkStateDuration = 0.f;
    float BalkRingRecoverRemaining = 0.f;
    float BalkHitAnimRemaining = 0.f;

    void ApplyBossPhase2Transition(AZMRogueGameMode* GM);
    void TickRegularAI(float Dt, float SlowMult, AZMRogueGameMode* GM, class AZMPlayerCharacter* Player);
    void TickBossAI(float Dt, float SlowMult, AZMRogueGameMode* GM, class AZMPlayerCharacter* Player);
    void HandleDeath(bool bDevoured);
    void UpdateVisualAppearance(float Dt);
    void UpdateBalkVisual(float Dt);
    void TryEnableBalkVisual(float HalfHeight);
};
