#pragma once

#include "CoreMinimal.h"
#include "SlimeBuildStats.generated.h"

/** Active suspended semi-mimicry core inside the translucent slime body. */
UENUM(BlueprintType)
enum class ESlimeMimicCore : uint8
{
    PureFluid UMETA(DisplayName="Pure Fluid (裸态纯流体)"),
    PickaxeScythe UMETA(DisplayName="Pickaxe Scythe (矿镐断刃锁镰)"),
    CrystalSpines UMETA(DisplayName="Crystal Spines (晶虫刺壳海胆)")
};

/** Structured combat hit payload passed to IZMDamageable targets. */
USTRUCT(BlueprintType)
struct ZM_API FSlimeDamageInfo
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    float Damage = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    FVector Impulse = FVector::ZeroVector;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    FVector HitLocation = FVector::ZeroVector;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    float StunSeconds = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    float BurnDamagePerSecond = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    float BurnDurationSeconds = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    bool bIsCrit = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    bool bIsRecallHit = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    bool bTriggeredArmorShred = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat")
    TWeakObjectPtr<AActor> InstigatorActor;
};

/**
 * Aggregated Roguelite build modifiers for Plan A (Agile Mass-Cast + Violent Recall) combat.
 * Kept as a single Blueprint-visible struct so future DataAssets / room-clear choices can
 * mutate or compose stats cleanly, and numeric balance caps live in one place.
 */
USTRUCT(BlueprintType)
struct ZM_API FSlimeBuildStats
{
    GENERATED_BODY()

    // --- Cast & Blob Capacity ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.25", ClampMax="4.0"))
    float FireRateMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.5", ClampMax="3.0"))
    float ProjectileSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.5", ClampMax="3.0"))
    float ProjectileRangeMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="2", ClampMax="32"))
    int32 MaxActiveBlobs = 8;

    /** Number of globs fired on the 3rd heavy combo cast (1 = single heavy glob, 3 = 3-way split, etc.). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="1", ClampMax="7"))
    int32 HeavySplitCount = 1;

    /** Extra ricochet jumps to nearby targets after initial glob impact. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0", ClampMax="4"))
    int32 ProjectileBounces = 0;

    /** Multiplier on body mass temporarily lent out per cast blob. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.25", ClampMax="3.0"))
    float MassCostMultiplier = 1.0f;

    // --- Violent Recall ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.5", ClampMax="3.0"))
    float RecallSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.5", ClampMax="5.0"))
    float RecallDamageMultiplier = 1.0f;

    /** Recall hits on a single target in one cast required to trigger Armor Shred. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="2", ClampMax="5"))
    int32 ShredThreshold = 3;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="1.0", ClampMax="3.0"))
    float ShredBonusMultiplier = 1.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="4.0", Units="s"))
    float RecallStunSeconds = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="25.0"))
    float RecallHealPerBlob = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.25", ClampMax="2.0"))
    float RecallCooldownMultiplier = 1.0f;

    /** When > 0, ripping an attached blob off an enemy triggers a splash nova of this radius (cm). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="400.0", Units="cm"))
    float RipExplodeRadiusCm = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="100.0"))
    float RecallBurnDps = 0.0f;

    // --- Hydro-Lunge & Devour ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="3.0"))
    float LungeChargeSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.25", ClampMax="2.0"))
    float LungeCooldownMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="2.5"))
    float LungeRadiusMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="200.0"))
    float DevourThresholdBonus = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge")
    bool bDevourCanEatHeavy = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="50.0"))
    float DevourHealBonus = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="3.0"))
    float DevourVolumeMultiplier = 1.0f;

    /** Extra ground puddles spawned in a ring around Hydro-Lunge impact. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0", ClampMax="8"))
    int32 LungeRingBlobCount = 0;

    // --- Puddle Slide ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0.25", ClampMax="2.0"))
    float PuddleCooldownMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0.5", ClampMax="5.0"))
    float PuddleDamageMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle")
    bool bPuddleDoubleCoat = false;

    // --- Volume & Rejection Trade-offs ---
    /** Additive damage bonus per 1.0 active slime volume (soft-capped in GetGlobalDamageMultiplier). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.0", ClampMax="1.5"))
    float VolumeDamagePerUnit = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.5", ClampMax="1.6"))
    float MoveSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.3", ClampMax="3.0"))
    float MaxHealthMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.5", ClampMax="2.5"))
    float DamageTakenMultiplier = 1.0f;

    /** Soft-capped global damage multiplier to prevent runaway late-game one-shots. */
    float GetGlobalDamageMultiplier(float ActiveVolume) const
    {
        const float SafeVol = FMath::Max(0.f, ActiveVolume);
        const float RawBonus = SafeVol * FMath::Max(0.f, VolumeDamagePerUnit);
        // Diminishing returns above +100% bonus so volume scaling stays impactful without trivializing rooms.
        const float SoftBonus = RawBonus <= 1.0f ? RawBonus : (1.0f + FMath::Loge(1.0f + (RawBonus - 1.0f)));
        return 1.0f + SoftBonus;
    }

    /** Computes per-hit recall multiplier with soft diminishing returns on multi-thread stacking. */
    float GetRecallHitMultiplier(int32 HitIndexInCast) const
    {
        // First 2 hits deal full damage; subsequent threads in the same recall decay gently to prevent instant map wipes.
        const float Decay = HitIndexInCast <= 2 ? 1.0f : FMath::Max(0.35f, FMath::Pow(0.75f, static_cast<float>(HitIndexInCast - 2)));
        return FMath::Clamp(RecallDamageMultiplier, 0.5f, 4.0f) * Decay;
    }
};
