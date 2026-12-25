#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SlimeBuildStats.h"
#include "SlimeCombatComponent.generated.h"

class USlimeCombatVfxComponent;
class USlimeVolumeComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnSlimeCastFired, FVector, Origin, FVector, Direction, int32, ComboStep);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnSlimeRecallCompleted, int32, RecalledBlobs, float, TotalRecallDamage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnSlimeEnemyDevoured, AActor*, DevouredActor, float, VolumeGained);

/**
 * Plan A ("Agile Mass-Cast & Violent Recall") fluid combat engine for AZMPlayerCharacter.
 * Owns 3-step axial viscous glob projectiles, grounded/attached slime blobs with mass conservation,
 * puddle pass-through coating, puddle-break crystal spear thrusts, Hydro-Lunge slam & devour,
 * violent thread recall with Armor Shred, and Roguelite FSlimeBuildStats modifiers.
 */
UCLASS(ClassGroup=(Slime), meta=(BlueprintSpawnableComponent))
class ZM_API USlimeCombatComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    USlimeCombatComponent();

    /** Active Roguelite build modifiers (editable in Details for live tuning & driven by future run upgrades). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Build")
    FSlimeBuildStats BuildStats;

    /** Currently suspended semi-mimicry core inside the translucent body. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Build")
    ESlimeMimicCore MimicCore = ESlimeMimicCore::PureFluid;

    // --- Base Tuning (cm / cm/s / s) ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="400", ClampMax="3000", Units="cm/s"))
    float BaseProjectileSpeed = 1450.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="120", ClampMax="1200", Units="cm"))
    float BaseCastRangeCm = 460.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="120", ClampMax="1400", Units="cm"))
    float HeavyCastRangeCm = 540.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="0.05", ClampMax="1.0", Units="s"))
    float LightCastCooldownSeconds = 0.175f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="0.08", ClampMax="1.5", Units="s"))
    float HeavyCastCooldownSeconds = 0.30f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="0.2", ClampMax="3.0", Units="s"))
    float ComboResetSeconds = 0.78f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="1", ClampMax="200"))
    float LightCastDamage = 16.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="1", ClampMax="300"))
    float HeavyCastDamage = 28.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="0.0", ClampMax="0.35"))
    float LightBlobMass = 0.055f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="0.0", ClampMax="0.45"))
    float HeavyBlobMass = 0.095f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Spike", meta=(ClampMin="100", ClampMax="600", Units="cm"))
    float PuddleBreakSpikeLengthCm = 260.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Spike", meta=(ClampMin="20", ClampMax="120", Units="cm"))
    float PuddleBreakSpikeWidthCm = 48.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Spike", meta=(ClampMin="1", ClampMax="300"))
    float PuddleBreakSpikeDamage = 38.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="800", ClampMax="4500", Units="cm/s"))
    float BaseRecallSpeed = 2200.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="0.0", ClampMax="0.3", Units="s"))
    float RecallTensionSeconds = 0.072f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="1", ClampMax="250"))
    float RecallRipDamage = 26.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="1", ClampMax="250"))
    float RecallSliceDamage = 24.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="1", ClampMax="300"))
    float PickaxeRecallBonusDamage = 18.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="2.0", ClampMax="30.0", Units="s"))
    float GroundBlobLifetimeSeconds = 12.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="2.0", ClampMax="30.0", Units="s"))
    float AttachedBlobLifetimeSeconds = 9.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="60", ClampMax="350", Units="cm"))
    float BaseLungeSlamRadiusCm = 135.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="80", ClampMax="450", Units="cm"))
    float MaxChargeLungeSlamRadiusCm = 195.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="1", ClampMax="200"))
    float MinLungeDamage = 24.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="1", ClampMax="300"))
    float MaxLungeDamage = 44.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="5", ClampMax="200"))
    float BaseDevourHpThreshold = 42.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0.04", ClampMax="0.5", Units="s"))
    float PuddleTrailIntervalSeconds = 0.14f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="1", ClampMax="100"))
    float PuddleContactDamage = 10.f;

    // --- Runtime Actions (called by AZMPlayerCharacter) ---

    /** Zero-latency axial viscous cast (3-step rhythm: light -> light -> heavy/split). Returns true if fired. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    bool TryFireViscousCast(const FVector& AimDir, int32& OutComboStepFired, bool& bOutWasHeavy);

    /** Narrow 3D crystal fluid spear thrust triggered by attacking during Puddle Slide. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    bool ExecutePuddleBreakSpike(const FVector& AimDir);

    /** Called every tick during Puddle Slide to drop ground trail blobs and coat passed-through enemies. */
    void TickPuddleCombat(float Dt, const FVector& SlideDir, bool bResetHitList);

    /** Executes radial Hydro-Lunge slam damage, coating, devour, and optional aftershock ring blobs. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    bool ExecuteHydroLungeImpact(float ChargePower, float& OutVolumeGained, float& OutHealGained);

    /** Violently recalls all active grounded & attached slime blobs along taut cutting threads. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    int32 TriggerViolentRecall();

    /** Clears all field projectiles and blobs (e.g. level reset). */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    void ClearAllFieldFluid();

    UFUNCTION(BlueprintCallable, Category="Slime|Build")
    void SetMimicCore(ESlimeMimicCore NewCore);

    // --- Queries ---
    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetActiveBlobCount() const { return FieldBlobs.Num(); }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetReadyRecallBlobCount() const;

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetNextComboStep() const { return ComboResetRemaining > 0.f ? NextComboStep : 0; }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetCastCooldownRemaining() const { return FMath::Max(0.f, CastCooldownRemaining); }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetOutMassVolume() const;

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    bool IsPickaxeOutOnField() const { return bPickaxeOut; }

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimeCastFired OnCastFired;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimeRecallCompleted OnRecallCompleted;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimeEnemyDevoured OnEnemyDevoured;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
    struct FSlimeProjectile
    {
        FVector Pos = FVector::ZeroVector;
        FVector Vel = FVector::ZeroVector;
        float RadiusCm = 18.f;
        float Mass = 0.055f;
        float Damage = 16.f;
        float TraveledCm = 0.f;
        float MaxRangeCm = 460.f;
        int32 BouncesLeft = 0;
        bool bIsHeavy = false;
        bool bHasPickaxe = false;
        bool bTetherAlive = true;
        TSet<TWeakObjectPtr<AActor>> HitActors;
    };

    struct FSlimeFieldBlob
    {
        FVector Pos = FVector::ZeroVector;
        FVector Vel = FVector::ZeroVector;
        FVector AttachLocalOffset = FVector::ZeroVector;
        TWeakObjectPtr<AActor> AttachedTarget;
        float RadiusCm = 22.f;
        float Mass = 0.055f;
        float Age = 0.f;
        float Lifetime = 12.f;
        float RecallTensionRemaining = 0.f;
        bool bRecalling = false;
        bool bHasPickaxe = false;
        TSet<TWeakObjectPtr<AActor>> RecallHitActors;
    };

    TArray<FSlimeProjectile> Projectiles;
    TArray<FSlimeFieldBlob> FieldBlobs;
    TSet<TWeakObjectPtr<AActor>> PuddleSlideHitActors;
    TMap<TWeakObjectPtr<AActor>, int32> TargetRecallHitsThisCast;
    TMap<TWeakObjectPtr<AActor>, int32> TargetCoatCounts;

    float CastCooldownRemaining = 0.f;
    float ComboResetRemaining = 0.f;
    int32 NextComboStep = 0;
    float PuddleTrailTimer = 0.f;
    float CurrentRecallDamageAccum = 0.f;
    int32 CurrentRecallCountAccum = 0;
    bool bPickaxeOut = false;
    bool bRecallShredHitstopUsed = false;

    USlimeVolumeComponent* GetVolumeComponent() const;
    USlimeCombatVfxComponent* GetVfxComponent() const;
    FVector GetOwnerFootLocation() const;
    FVector GetOwnerBodyCenter() const;
    float GetActiveVolumeSafe() const;
    float GetGlobalDamageMult() const;
    void GetFluidColors(FLinearColor& OutGel, FLinearColor& OutCore) const;

    void EnforceBlobCap();
    void SpawnFieldBlob(const FVector& WorldPos, float RadiusCm, float Mass, AActor* AttachTarget, bool bHasPickaxe);
    void DecrementTargetCoat(AActor* Target);
    bool IsValidCombatTarget(AActor* Actor) const;
    float ApplyCombatDamage(AActor* Target, float BaseDamage, const FVector& HitDir, float KnockbackSpeed,
        const FVector& HitLoc, bool bIsCrit, bool bIsRecall, bool bTriggeredShred, float StunSec, float BurnDps);
    void TriggerRipNova(const FVector& Center, AActor* IgnoredActor);
    void FireCrystalSpineBurst();
    void NotifyNearbyGroundMist(const FVector& WorldPos, float StrengthScale);
    void SyncMassAndVisuals();
    bool TraceGroundZ(const FVector& QueryPos, float& OutGroundZ) const;

    void UpdateProjectiles(float Dt);
    void UpdateFieldBlobs(float Dt);
};
