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

    // --- Direct Cast / Bullet DPS & Crit (Additive Buckets + Caps) ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="80.0"))
    float CastFlatDamageBonus = 0.0f;

    /** Additive percentage bonus to all viscous cast projectile damage (e.g. 0.40 = +40%). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="4.0"))
    float CastDamageBonusPct = 0.0f;

    /** Additive percentage bonus specifically for the 3rd-combo heavy split cast. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="2.0"))
    float HeavyDamageBonusPct = 0.0f;

    /** Additive percentage damage bonus gained per ricochet bounce. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="1.0"))
    float BounceDamageBonusPct = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="0.65"))
    float CritChance = 0.05f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="1.25", ClampMax="2.8"))
    float CritDamageMultiplier = 1.65f;

    // --- Cast & Blob Capacity ---
    /** Effective fire rate multiplier (hard-capped at 3.2x in GetEffectiveFireRateMultiplier; excess converts to cast damage). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.5", ClampMax="6.0"))
    float FireRateMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.5", ClampMax="2.2"))
    float ProjectileSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.5", ClampMax="1.9"))
    float ProjectileRangeMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="2", ClampMax="24"))
    int32 MaxActiveBlobs = 8;

    /** Number of globs fired on the 3rd heavy combo cast (1 = single heavy glob, 3 = 3-way split, max 7). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="1", ClampMax="7"))
    int32 HeavySplitCount = 1;

    /** Extra ricochet jumps to nearby targets after initial glob impact (max 3). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0", ClampMax="3"))
    int32 ProjectileBounces = 0;

    /** Multiplier on body mass temporarily lent out per cast blob. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.25", ClampMax="2.5"))
    float MassCostMultiplier = 1.0f;

    // --- Violent Recall ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.5", ClampMax="2.2"))
    float RecallSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.5", ClampMax="4.5"))
    float RecallDamageMultiplier = 1.0f;

    /** Recall hits on a single target in one cast required to trigger Armor Shred. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="2", ClampMax="5"))
    int32 ShredThreshold = 3;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="1.0", ClampMax="2.6"))
    float ShredBonusMultiplier = 1.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="2.5", Units="s"))
    float RecallStunSeconds = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="12.0"))
    float RecallHealPerBlob = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.5", ClampMax="2.0"))
    float RecallCooldownMultiplier = 1.0f;

    /** When > 0, ripping an attached blob off an enemy triggers a splash nova of this radius (cm). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="320.0", Units="cm"))
    float RipExplodeRadiusCm = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="80.0"))
    float RecallBurnDps = 0.0f;

    // --- Hydro-Lunge & Devour ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="2.6"))
    float LungeChargeSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="2.0"))
    float LungeCooldownMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="1.75"))
    float LungeRadiusMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="2.0"))
    float LungeDamageBonusPct = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="120.0"))
    float DevourThresholdBonus = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge")
    bool bDevourCanEatHeavy = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="40.0"))
    float DevourHealBonus = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="2.2"))
    float DevourVolumeMultiplier = 1.0f;

    /** Extra ground puddles spawned in a ring around Hydro-Lunge impact. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0", ClampMax="8"))
    int32 LungeRingBlobCount = 0;

    // --- Puddle Slide ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0.5", ClampMax="2.0"))
    float PuddleCooldownMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0.5", ClampMax="4.0"))
    float PuddleDamageMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle")
    bool bPuddleDoubleCoat = false;

    // --- Volume & Rejection Trade-offs ---
    /** Additive damage bonus per 1.0 active slime volume (soft-capped in GetGlobalDamageMultiplier). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.0", ClampMax="1.2"))
    float VolumeDamagePerUnit = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.7", ClampMax="1.5"))
    float MoveSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.55", ClampMax="2.5"))
    float MaxHealthMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.5", ClampMax="2.2"))
    float DamageTakenMultiplier = 1.0f;

    /** Hard-capped fire rate multiplier (<= 3.2x) so high-rate builds never stutter or break feel. */
    float GetEffectiveFireRateMultiplier() const
    {
        return FMath::Clamp(FireRateMultiplier, 0.5f, 3.2f);
    }

    /** Overflow fire rate beyond 3.2x converts into additive bullet damage so no upgrade is wasted. */
    float GetFireRateOverflowDamagePct() const
    {
        return FireRateMultiplier > 3.2f ? (FireRateMultiplier - 3.2f) * 0.85f : 0.f;
    }

    /** Computes direct cast projectile damage from additive flat + percentage buckets (before global & crit). */
    float GetEffectiveCastDamage(float BaseDamage, bool bIsHeavy, int32 BounceCount = 0) const
    {
        const float FlatBonus = FMath::Max(0.f, CastFlatDamageBonus) * (bIsHeavy ? 1.35f : 1.0f);
        const float PctBonus = FMath::Max(0.f, CastDamageBonusPct)
            + GetFireRateOverflowDamagePct()
            + (bIsHeavy ? FMath::Max(0.f, HeavyDamageBonusPct) : 0.f)
            + (BounceCount > 0 ? static_cast<float>(BounceCount) * FMath::Max(0.f, BounceDamageBonusPct) : 0.f);
        return FMath::Max(1.f, (BaseDamage + FlatBonus) * (1.0f + PctBonus));
    }

    /** Soft-capped global damage multiplier to prevent runaway late-game one-shots. */
    float GetGlobalDamageMultiplier(float ActiveVolume) const
    {
        const float SafeVol = FMath::Max(0.f, ActiveVolume);
        const float RawBonus = SafeVol * FMath::Max(0.f, VolumeDamagePerUnit);
        const float SoftBonus = RawBonus <= 1.2f
            ? RawBonus
            : (1.2f + (RawBonus - 1.2f) / (1.0f + 0.55f * (RawBonus - 1.2f)));
        return 1.0f + FMath::Min(2.2f, SoftBonus);
    }

    /** Computes per-hit recall multiplier with diminishing returns on multi-thread stacking. */
    float GetRecallHitMultiplier(int32 HitIndexInCast) const
    {
        float Decay = 1.0f;
        if (HitIndexInCast > 6)
        {
            Decay = FMath::Max(0.35f, 0.48f - static_cast<float>(HitIndexInCast - 7) * 0.02f);
        }
        else if (HitIndexInCast > 3)
        {
            Decay = 0.70f;
        }
        return FMath::Clamp(RecallDamageMultiplier, 0.5f, 4.5f) * Decay;
    }
};
