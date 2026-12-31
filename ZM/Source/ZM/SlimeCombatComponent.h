#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SlimeBuildStats.h"
#include "ZMCombatTarget.h"
#include "ZMBal01V01.h"
#include "ZMBal02Telemetry.h"
#include "SlimeCombatComponent.generated.h"

class USlimeCombatVfxComponent;
class USlimeVolumeComponent;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnSlimeCastFired, FVector, Origin, FVector, Direction, int32, ComboStep);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSlimeRecallStarted, int32, ReadyBlobCount);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnSlimeRecallCompleted, int32, RecalledBlobs, float, TotalRecallDamage);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnSlimeEnemyDevoured, AActor*, DevouredActor, float, VolumeGained);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_SixParams(FOnSlimeDamageDealt, AActor*, Target, FVector, HitLocation, float, AppliedDamage, bool, bIsCrit, bool, bIsRecall, bool, bTriggeredShred);

/** V0.17.0 CPU-recorded slide acid segment (zero particles, zero recallable blobs, exact 1.5s lifetime). */
struct FSlimeAcidSegment
{
    FVector Start = FVector::ZeroVector;
    FVector End = FVector::ZeroVector;
    float RadiusCm = 78.f;
    float Age = 0.f;
    float Lifetime = 1.5f;
};

/**
 * Plan A ("Agile Mass-Cast & Violent Recall") fluid combat engine for AZMPlayerCharacter.
 * Owns 3-step axial viscous glob projectiles, grounded/attached slime blobs with mass conservation,
 * puddle pass-through coating, puddle-break crystal spear thrusts, Hydro-Lunge slam & devour,
 * violent recall with Armor Shred, and Roguelite FSlimeBuildStats modifiers.
 */
UCLASS(ClassGroup=(Slime), meta=(BlueprintSpawnableComponent))
class ZM_API USlimeCombatComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    USlimeCombatComponent();
    FVector GetOwnerBodyCenter() const;

    /** Active Roguelite build modifiers (editable in Details for live tuning & driven by future run upgrades). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Build")
    FSlimeBuildStats BuildStats;

    // Non-reflected, observation only, enabled only for isolated BAL A/B rooms.
    bool IsBal02ObservationEnabled() const { return bBal02Observation; }
    void SetBal02ObservationEnabled(bool bEnabled) { bBal02Observation=bEnabled; }
    float GetBal02ObservationVolume() const { return GetActiveVolumeSafe(); }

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
    float LightBlobMass = 0.01f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="0.0", ClampMax="0.45"))
    float HeavyBlobMass = 0.02f;

    /** Maximum share of current base volume lent to shots, including their landed blobs. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Cast", meta=(ClampMin="0", ClampMax="1"))
    float MaxShotMassFraction = 0.08f;

    /** Separate from projectile costs so lunge and spike retain their previous mass rules. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0", ClampMax="0.35"))
    float SkillBlobMass = 0.055f;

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

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="1", ClampMax="100"))
    float PuddleContactDamage = 10.f;

    // --- Runtime Actions (called by AZMPlayerCharacter) ---

    /** Zero-latency axial viscous cast (3-step rhythm: light -> light -> heavy/split). Returns true if fired. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    bool TryFireViscousCast(const FVector& AimDir, int32& OutComboStepFired, bool& bOutWasHeavy);

    /** Narrow 3D crystal fluid spear thrust triggered by attacking during Puddle Slide. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    bool ExecutePuddleBreakSpike(const FVector& AimDir);

    /** Apply contact damage once per enemy during a slide, and record V0.17.0 CPU acid trail / sharp-turn blades. */
    void TickPuddleCombat(const FVector& SlideDir, bool bResetHitList);

    /** Finalizes V0.17.0 slide acid trail and triggers Wave Cutter exit blades if equipped. */
    void OnPuddleSlideEnded(const FVector& SlideDir);

    /** Returns active CPU acid trail segments for subtle floor rendering (exact match with damage lifetime). */
    const TArray<FSlimeAcidSegment>& GetAcidSegments() const { return AcidSegments; }

    /** Shared by the execute prompt and the actual slam, including target immunity. */
    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    bool CanDevourTarget(AActor* Target, float ChargePower) const;

    bool CanDevourRef(FZMCombatTarget Target, float ChargePower) const;
    int32 ShredRequirementFor(FZMCombatTarget Target) const;
    bool HasRecallInFlight() const;

    /** Sliding through a coated enemy reduces the next recall threshold by one. */
    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetShredRequirement(AActor* Target) const;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="0", ClampMax="5"))
    float SlidePrimeSeconds = 2.5f;

    /** Executes radial Hydro-Lunge slam damage, coating, devour, and optional aftershock ring blobs. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    bool ExecuteHydroLungeImpact(float ChargePower, float& OutVolumeGained, float& OutHealGained);

    /** Violently recalls all active grounded & attached slime blobs along their slicing paths. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    int32 TriggerViolentRecall();

    /** Clears all field projectiles and blobs (e.g. level reset). */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    void ClearAllFieldFluid();
    void RebindRoomTurf();

    /** Opt in only for arena runs. Direct volume rewards in other modes stay unchanged. */
    void BeginRogueGrowth() { bRogueGrowth = true; }
    float GainNutrition(float RawReward, bool bFromCore);

    UFUNCTION(BlueprintPure, Category="Slime|Build")
    float GetNutrition() const { return Nutrition; }

    UFUNCTION(BlueprintPure, Category="Slime|Build")
    float GetGrowthDamageBonus() const { return BuildStats.bBal01V01Active ? ZMBal01::NutritionDamage(Nutrition) : Nutrition / (1500.f + Nutrition); }

    float GetGlobalDamageMult() const;

    /** Resets BuildStats to default and clears field fluid (used on New Run). */
    UFUNCTION(BlueprintCallable, Category="Slime|Build")
    void ResetBuildStats();

    UFUNCTION(BlueprintCallable, Category="Slime|Build")
    void SetMimicCore(ESlimeMimicCore NewCore);

    /** Returns world positions of all non-recalling field blobs (for Boss 3 Vortex tethers / AI). */
    void GetUnrecalledBlobPositions(TArray<FVector>& OutPositions) const;

    /** Pulls non-recalling field blobs toward TargetPos; returns count of blobs absorbed within AbsorbRadiusCm. */
    int32 PullAndConsumeUnrecalledBlobs(const FVector& TargetPos, float PullSpeedCmPerSec, float AbsorbRadiusCm, float DeltaSeconds);

    /** True if WorldPos overlaps any grounded (unattached, non-recalling) slime blob for enemy ground-slow. */
    bool IsOverlappingGroundBlob(const FVector& WorldPos, float ExtraRadiusCm) const;

    // --- V0.20.0 Splatoon-Style Spatial Slime Turf Grid (O(1) query) ---
    UFUNCTION(BlueprintCallable, Category="Slime|Turf")
    void PaintTurfCircle(const FVector& WorldPos, float RadiusCm, float DurationSec = 8.0f);

    void PaintTurfSegment(const FVector& Start, const FVector& End, float RadiusCm, float DurationSec = 8.0f);

    UFUNCTION(BlueprintPure, Category="Slime|Turf")
    float QueryTurfAlphaAt(const FVector& WorldPos) const;

    /** Enemy speed multiplier on Slime Turf (0.65x for regular enemies, 0.82x for Bosses). */
    float GetTurfSlowMultiplierAt(const FVector& WorldPos, bool bIsBoss = false) const;

    /** Enemy incoming damage multiplier on Slime Turf (1.25x vulnerability). */
    float GetTurfDamageTakenMultiplierAt(const FVector& WorldPos) const;

    UFUNCTION(BlueprintPure, Category="Slime|Turf")
    bool IsPlayerOnTurf() const;

    UFUNCTION(BlueprintPure, Category="Slime|Turf")
    int32 GetActiveTurfCellCount() const { return ActiveTurfCellCount; }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    bool IsInkReserveMode() const;

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetInkSpentMass() const { return InkSpentMass; }

    /** V0.20.0.1 Normalized usable Ink reserve (0.0 = at floor 0.35, 1.0 = full). */
    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetInkReservePercent() const;

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    bool IsInkRegenerating() const;

    /** V0.20.0.1 MawDevour Frenzy stacks (0..5; +12% atk speed, +6% move speed, +10% range per stack). */
    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetDevourFrenzyStacks() const { return DevourFrenzyStacks; }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetDevourFrenzyRemaining() const { return DevourFrenzyRemaining; }

    float GetFrenzyMoveSpeedMultiplier() const { return 1.0f + 0.06f * static_cast<float>(DevourFrenzyStacks); }
    float GetFrenzyAttackSpeedMultiplier() const { return 1.0f + (BuildStats.bBal01V01Active ? .08f : .12f) * static_cast<float>(DevourFrenzyStacks); }
    float GetFrenzyRangeMultiplier() const { return 1.0f + 0.10f * static_cast<float>(DevourFrenzyStacks); }

    /** V0.20.1 Hunting Frenzy stacks (0..5 from item_frenzy_kill) & proc telemetry. */
    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetHuntFrenzyStacks() const { return HuntFrenzyStacks; }

    float GetHuntFrenzyMoveSpeedMultiplier() const
    {
        return 1.0f + FMath::Min(0.45f, 0.04f * static_cast<float>(HuntFrenzyStacks * BuildStats.FrenzyKillStacks));
    }

    float GetHuntFrenzyAttackSpeedMultiplier() const
    {
        return 1.0f + FMath::Min(BuildStats.bBal01V01Active ? .40f : .80f, 0.06f * static_cast<float>(HuntFrenzyStacks * BuildStats.FrenzyKillStacks));
    }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetTotalProcTriggerCount() const { return TotalProcTriggerCount; }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetTotalKillProcsDispatched() const { return TotalKillProcsDispatched; }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetTotalInkDetonations() const { return TotalInkDetonations; }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetDerivedProjectileCount() const;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    static bool TestDerivedBudget();
#endif

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    ESlimeAttackForm GetAttackForm() const { return BuildStats.AttackForm; }

    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    void SetAttackForm(ESlimeAttackForm NewForm);

    void ClearTurfGrid();

    // --- Queries ---
    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetActiveBlobCount() const { return FieldBlobs.Num(); }
    int32 GetFlyingShotCount() const { return Projectiles.Num(); }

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
    FOnSlimeRecallStarted OnRecallStarted;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimeRecallCompleted OnRecallCompleted;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimeEnemyDevoured OnEnemyDevoured;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimeDamageDealt OnDamageDealt;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
    struct FSlimeProjectile
    {
        FVector Pos = FVector::ZeroVector;
        FVector Vel = FVector::ZeroVector;
        // Render-only inertia travels with the projectile even on RemoveAtSwap.
        FVector TailDirection = FVector::ZeroVector;
        float FlightAge = 0.f;
        float DetachTime = -1.f;
        float RipplePhase = 0.f;
        FVector BreakPoint = FVector::ZeroVector;
        float RadiusCm = 18.f;
        float Mass = 0.f;
        float Damage = 16.f;
        float TraveledCm = 0.f;
        float MaxRangeCm = 460.f;
        int32 BouncesLeft = 0;
        int32 PierceLeft = 0;
        int32 WallBouncesLeft = 0;
        uint32 VolleyId = 0;
        uint32 ProcMask = 0;
        float ProcCoeff = 1.0f;
        int32 ProcDepth = 0;
        bool bIsHeavy = false;
        bool bIsSplit = false;
        bool bIsSecondaryShard = false;
        bool bBal02Landed = false; // Only read/written by opt-in counters.
        bool bIsInkShot = false;
        bool bHasPickaxe = false;
        bool bTetherAlive = true;
        float NextInkDripDist = 110.f;
        TSet<FZMCombatTarget> HitActors;
    };

    struct FTurfCell
    {
        float Remaining = 0.f;
        float MaxDuration = 8.f;
    };

    static constexpr int32 TurfGridCols = 48;
    static constexpr int32 TurfGridRows = 36;
    static constexpr float TurfCellSizeCm = 48.f;
    static constexpr int32 TurfTexWidth = 192;
    static constexpr int32 TurfTexHeight = 144;
    static constexpr float InkReserveFloorVolume = 0.35f;
    static constexpr int32 MaxDerivedProjectilesActive = 48;
    static constexpr int32 MaxProcChainDepth = 2;

    struct FSlimeKillExplosion
    {
        FVector Center = FVector::ZeroVector;
        FZMCombatTarget SourceTarget;
        float RadiusCm = 180.f;
        float Damage = 20.f;
        uint32 VolleyId = 0;
    };

    struct FSlimeFieldBlob
    {
        FVector Pos = FVector::ZeroVector;
        FVector Vel = FVector::ZeroVector;
        FVector AttachLocalOffset = FVector::ZeroVector;
        FZMCombatTarget AttachedTarget;
        float RadiusCm = 22.f;
        float Mass = 0.f;
        float Age = 0.f;
        float Lifetime = 12.f;
        float RecallTensionRemaining = 0.f;
        float PrimedUntilAge = 0.f;
        bool bRecalling = false;
        bool bCastImpact = false;
        bool bLiftFromTarget = false;
        FVector ImpactNormal = FVector::UpVector;
        bool bHasPickaxe = false;
        // Visual-only bookkeeping: do not suppress a glob unless it exists in the submitted mask.
        bool bTurfGroundConfirmed = false;
        bool bVisualTurfStamped = false;
        FVector VisualTurfStampPosition = FVector::ZeroVector;
        TSet<FZMCombatTarget> RecallHitActors;
    };

    TArray<FSlimeProjectile> Projectiles;
    TArray<FSlimeProjectile> PendingShards;
    TArray<FSlimeFieldBlob> FieldBlobs;
    TArray<FSlimeKillExplosion> PendingExplosions;
    TArray<FSlimeAcidSegment> AcidSegments;
    TArray<FTurfCell> TurfCells;
    TArray<float> TurfShapeField;
    TArray<uint8> TurfRenderBytes;
    bool bTurfTextureDirty = false;
    bool bTurfStampedThisFrame = false;
    bool bHasVisualBlobTurf = false;
    int32 VisualTurfStampCount = 0;
    float TurfUploadAccum = 0.f;
    FVector TurfGridOrigin = FVector::ZeroVector;
    float TurfFloorZ = 0.f;
    bool bTurfGridInitialized = false;
    int32 ActiveTurfCellCount = 0;
    float TurfDotAccum = 0.f;
    float TurfHealAccum = 0.f;
    float InkSpentMass = 0.f;
    float InkRegenDelayRemaining = 0.f;
    int32 DevourFrenzyStacks = 0;
    float DevourFrenzyRemaining = 0.f;
    static constexpr int32 MaxDevourFrenzyStacks = 5;
    static constexpr float DevourFrenzyDurationSec = 5.0f;

    // V0.20.1 RoR2 Proc-Chain runtime state
    int32 HuntFrenzyStacks = 0;
    float HuntFrenzyRemaining = 0.f;
    float PostDashCritBuffRemaining = 0.f;
    float WhipDefenseIcd = 0.f;
    int32 FrameProcVfxBudget = 12;
    int32 TotalProcTriggerCount = 0;
    int32 TotalKillProcsDispatched = 0;
    int32 TotalInkDetonations = 0;
    TMap<FZMCombatTarget, float> InkDetonateNextTime;
    TSet<uint32> ShardsTriggeredVolleys;
    TSet<FZMCombatTarget> PuddleSlideHitActors;
    TMap<FZMCombatTarget, int32> TargetRecallHitsThisCast;
    TMap<FZMCombatTarget, int32> TargetCoatCounts;

    float CastCooldownRemaining = 0.f;
    float ComboResetRemaining = 0.f;
    int32 NextComboStep = 0;
    uint32 VolleyCounter = 0;
    float CurrentRecallDamageAccum = 0.f;
    int32 CurrentRecallCountAccum = 0;
    bool bPickaxeOut = false;
    bool bRecallShredHitstopUsed = false;
    float AutoDevourCooldown = 0.f;
    float DevourShockwaveCooldown = 0.f;
    float AutoRecallTimer = 0.f;
    float AcidTickAccum = 0.f;
    float WaveBladeCooldown = 0.f;
    FVector LastSlideSamplePos = FVector::ZeroVector;
    FVector LastSlideDir = FVector::ForwardVector;
    bool bHasSlideSample = false;
    TSet<FZMCombatTarget> PrimedThisRecall;
    void ResolveRecallHit(FSlimeFieldBlob& Blob, FZMCombatTarget Target, const FVector& Direction, const FVector& HitPos, bool bRip);

    USlimeVolumeComponent* GetVolumeComponent() const;
    USlimeCombatVfxComponent* GetVfxComponent() const;
    FVector GetOwnerFootLocation() const;
    float GetActiveVolumeSafe() const;
    bool bRogueGrowth = false;
    float Nutrition = 0.f;
    void GetFluidColors(FLinearColor& OutGel, FLinearColor& OutCore) const;

    void EnforceBlobCap();
    void SpawnFieldBlob(const FVector& WorldPos, float RadiusCm, float Mass, FZMCombatTarget AttachTarget, bool bHasPickaxe, const FVector& ImpactNormal = FVector::ZeroVector);
    void DecrementTargetCoat(FZMCombatTarget Target);
    bool IsValidCombatTarget(FZMCombatTarget Actor) const;
    bool bBal02Observation=false;
    AZMRogueGameMode* Bal02GM() const;
    void Bal02Cast(ZMBal02::Source S,int32 ProjectileCount);
    float ConsumeObserved(FZMCombatTarget Target,AActor* Devourer,ZMBal02::Source S);
    bool MeetsBal02PreChompLimit(FZMCombatTarget Target) const;
    float GainNutritionImpl(float RawReward,bool bFromCore,bool bChompTune);
    float ApplyCombatDamage(FZMCombatTarget Target, float BaseDamage, const FVector& HitDir, float KnockbackSpeed,
        const FVector& HitLoc, bool bIsCrit, bool bIsRecall, bool bTriggeredShred, float StunSec, float BurnDps,
        bool bIsSplit = false, float ProcCoeff = 1.0f, uint32 ProcMask = 0, int32 ProcDepth = 0, ZMBal02::Source Source = ZMBal02::Source::Other);
    void HandleProcOnHit(FZMCombatTarget Target, const FVector& HitLoc, float AppliedDamage, bool bWasRolledCrit,
        float ProcCoeff, uint32 ProcMask, int32 ProcDepth);
    void HandleProcOnKill(FZMCombatTarget KilledTarget, const FVector& KillLoc, uint32 ProcMask, int32 ProcDepth);
    void HandleProcOnDevour(const FVector& DevourLoc);
    void TriggerDashNova(const FVector& Center);
    void TryTriggerRangedWhipDefense(const FVector& AimDir);
    void FireForwardWhipWaves(const FVector& Dir, int32 WaveCount, float WaveDamage);
    enum class EDerivedSpawn : uint8 { Immediate, Deferred, Paired };
    TArrayView<FSlimeProjectile> AllocateDerivedProjectiles(int32 Count, EDerivedSpawn Mode, float Coeff,
        uint32 Mask = 0, int32 Depth = 1);
    void TriggerRipNova(const FVector& Center, FZMCombatTarget IgnoredActor);
    void TriggerDevourShockwave(const FVector& Center, float DamageScale = 1.0f);
    void SpawnSecondaryShards(const FVector& Origin, int32 ShardCount, float BaseDmg, bool bHomingDirected,
        FZMCombatTarget IgnoredTarget, uint32 InheritProcMask = 0, float InheritProcCoeff = 0.25f,
        int32 NextDepth = 1, int32 PierceCount = 0);
    void FireSlideWaveBlades(const FVector& SlideDir);
    void FireDashVolley(const FVector& AimDir);
    bool ExecuteInkSplatterShot(const FVector& Dir, int32 Step, bool bHeavy);
    bool ExecuteInkSiphonWhip(const FVector& Dir);
    bool ExecuteMawWhipCleave(const FVector& Dir, int32 Step, bool bHeavy);
    void TriggerInkSplashImpact(const FVector& ImpactLoc, const FVector& ShotDir, float SplashDamage, FZMCombatTarget DirectTarget);
    void TriggerDevourFrenzy();
    void EnsureTurfGridInitialized();
    void UpdateTurfGrid(float Dt);
    bool CanStampVisualTurfBlob(const FSlimeFieldBlob& Blob) const;
    void UpdateTurfRenderMask(float Dt, bool bLostCoverage, bool bAnyCellExpired);
    void ProcessPendingExplosions();
    void UpdateArchetypePassives(float Dt);
    void UpdateAcidTrail(float Dt);
    void FireCrystalSpineBurst();
    void NotifyNearbyGroundMist(const FVector& WorldPos, float StrengthScale);
    void SyncMassAndVisuals();
    bool TraceGroundZ(const FVector& QueryPos, float& OutGroundZ, FVector* OutGroundNormal = nullptr) const;

    void UpdateProjectiles(float Dt);
    void UpdateFieldBlobs(float Dt);
};
