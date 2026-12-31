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

/** V0.20.0 Core arena combat attack form (distinct LMB + E-Dash playstyle). */
UENUM(BlueprintType)
enum class ESlimeAttackForm : uint8
{
    BarrageShot UMETA(DisplayName="弹幕连射 (高射速/冲刺连射)"),
    InkSplatter UMETA(DisplayName="喷射涂地 (耗体高伤/领地正循环)"),
    MawDevour   UMETA(DisplayName="黏液鞭噬 (近战扇扫/走位吞噬)")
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
    bool bIsSplitProjectile = false;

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

    // Runtime-only opt-in; set by the isolated Rogue test map, not Blueprint data.
    bool bBal01V01Active = false;

    /** V0.20.0 Core arena combat attack form. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Form")
    ESlimeAttackForm AttackForm = ESlimeAttackForm::BarrageShot;

    /** V0.20.0 Splatoon-style Slime Turf modifiers. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Turf", meta=(ClampMin="0.6", ClampMax="2.4"))
    float TurfRadiusMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Turf", meta=(ClampMin="0.5", ClampMax="4.0"))
    float TurfDamageMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Turf", meta=(ClampMin="0.0", ClampMax="10.0", Units="s"))
    float TurfDurationBonusSeconds = 0.0f;

    /** V0.20.0 Hades-style E-Dash charges (default 2 in Arena mode). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="1", ClampMax="4"))
    int32 MaxDashCharges = 2;

    // --- V0.20.1 Stage 2: Risk of Rain 2-style Proc-Chain & Cross-Synergy Items ---
    /** 电弧酸丝 (Ukulele): hit proc chain lightning to nearby foes. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 ArcGelStacks = 0;

    /** 孢子爆裂 (Will-o'-the-Wisp): kill triggers acid spore nova + turf patch. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 SporePopStacks = 0;

    /** 晶刺迸射: crit fires piercing crystal shrapnel needles. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 PrismShrapnelStacks = 0;

    /** 疫胶传染: kill spreads burn & slow to nearby enemies. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 PlagueCoatStacks = 0;

    /** 吞噬弹仓: devouring fires homing/spread acid bolts at nearby foes. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 MawBarrageStacks = 0;

    /** 墨爆共鸣: hitting enemies on Slime Turf detonates ink AoE & expands turf. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 InkDetonatorStacks = 0;

    /** 鞭刃齐发: cleave/slam sends forward wave blades; ranged forms pulse defensive knockback when foes close in. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 WhipWaveStacks = 0;

    /** 吸墨鲸吞: standing on turf boosts auto-devour radius & devouring paints fresh turf + refills ink. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 TurfGluttonStacks = 0;

    /** 冲刺爆核: Shift dash detonates start & end acid novas + turf (+1 MaxDashCharges). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 DashNovaStacks = 0;

    /** 疾影暴走: crits refund Shift dash recharge; dashing grants post-dash crit burst. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 CritDashStacks = 0;

    /** 狩猎狂潮: kills stack temporary move speed & fire/attack speed frenzy. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 FrenzyKillStacks = 0;

    /** 过量晶盾: overflow healing converts into Gel Shield. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Proc", meta=(ClampMin="0", ClampMax="5"))
    int32 OverhealShieldStacks = 0;

    // --- Direct Cast / Bullet DPS & Crit (Additive Buckets + Caps) ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="120.0"))
    float CastFlatDamageBonus = 0.0f;

    /** Additive percentage bonus to all viscous cast projectile damage (e.g. 0.40 = +40%). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="6.0"))
    float CastDamageBonusPct = 0.0f;

    /** Additive percentage bonus specifically for the 3rd-combo heavy split cast. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="3.0"))
    float HeavyDamageBonusPct = 0.0f;

    /** Additive percentage damage bonus gained per ricochet bounce. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="1.5"))
    float BounceDamageBonusPct = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="0.85"))
    float CritChance = 0.05f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="1.25", ClampMax="3.4"))
    float CritDamageMultiplier = 1.65f;

    // --- Cast & Blob Capacity ---
    /** Effective fire rate multiplier (hard-capped at 4.5x in GetEffectiveFireRateMultiplier; excess converts to cast damage). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.5", ClampMax="8.0"))
    float FireRateMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.5", ClampMax="2.8"))
    float ProjectileSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.5", ClampMax="2.3"))
    float ProjectileRangeMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="2", ClampMax="36"))
    int32 MaxActiveBlobs = 8;

    /** Number of globs fired on ALL 3 combo steps (V0.15.3 all-step split; 1 = single, 3 = 3-way, 7 = full-kit). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="1", ClampMax="11"))
    int32 AllStepSplitCount = 1;

    /** Total fan angle (deg) when firing multi-glob volleys (kept bounded so mid-range density stays tight). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="8.0", ClampMax="60.0", Units="deg"))
    float SplitFanAngleDeg = 36.0f;

    /** Number of globs fired on the 3rd heavy combo cast (extra above 1 stacks onto AllStepSplitCount, clamped to 11). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="1", ClampMax="11"))
    int32 HeavySplitCount = 1;

    /** Extra targets a projectile can pierce through before terminating/bouncing (bounces do not reset pierce). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0", ClampMax="6"))
    int32 ProjectilePierceCount = 0;

    /** Ricochet redirects the last hops. Extra contacts are max(pierce, bounce), not their sum. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0", ClampMax="5"))
    int32 ProjectileBounces = 0;

    /** Number of times a flying projectile can reflect off vertical walls (V0.15.3). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0", ClampMax="4"))
    int32 WallBounces = 0;

    /** V0.15.4 Generation-1 kill explosion radius (cm, 0 = disabled). Never recursively chains. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="360.0", Units="cm"))
    float KillExplodeRadiusCm = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.0", ClampMax="250.0"))
    float KillExplodeDamage = 0.0f;

    /** V0.15.4 Secondary short-range shards spawned on first kill per volley (0 mass/coat/chain). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0", ClampMax="6"))
    int32 KillSplitShardCount = 0;

    /** V0.16.0 Evolution (Split + Explode): kill explosions fire homing short shards at nearby targets. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Evolution")
    bool bEvoDirectedShards = false;

    /** V0.16.0 Evolution (Pierce + Recall): recalled blobs gain wider slice & bonus damage. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Evolution")
    bool bEvoPierceGarrote = false;

    /** Multiplier on body mass temporarily lent out per cast blob. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Cast", meta=(ClampMin="0.25", ClampMax="2.8"))
    float MassCostMultiplier = 1.0f;

    // --- Violent Recall ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.5", ClampMax="2.8"))
    float RecallSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.5", ClampMax="6.5"))
    float RecallDamageMultiplier = 1.0f;

    /** Recall hits on a single target in one cast required to trigger Armor Shred. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="2", ClampMax="5"))
    int32 ShredThreshold = 3;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="1.0", ClampMax="3.2"))
    float ShredBonusMultiplier = 1.5f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="2.5", Units="s"))
    float RecallStunSeconds = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="16.0"))
    float RecallHealPerBlob = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.35", ClampMax="2.0"))
    float RecallCooldownMultiplier = 1.0f;

    /** When > 0, ripping an attached blob off an enemy triggers a splash nova of this radius (cm). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="400.0", Units="cm"))
    float RipExplodeRadiusCm = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="120.0"))
    float RecallBurnDps = 0.0f;

    /** V0.16.0 Barbed Recall (倒刺): extra slice width (cm) and inward pull on swarmers along recall path. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="90.0", Units="cm"))
    float RecallSliceWidthBonusCm = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="600.0"))
    float RecallPullImpulse = 0.0f;

    /** V0.16.0 Tidal Recall (潮汐): auto-triggers recall when >= AutoRecallThreshold ready blobs exist (0 = off). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="0.0", ClampMax="8.0", Units="s"))
    float AutoRecallIntervalSeconds = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Recall", meta=(ClampMin="2", ClampMax="12"))
    int32 AutoRecallBlobThreshold = 4;

    // --- Hydro-Lunge & Devour ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="3.2"))
    float LungeChargeSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.35", ClampMax="2.0"))
    float LungeCooldownMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="2.1"))
    float LungeRadiusMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="3.0"))
    float LungeDamageBonusPct = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="150.0"))
    float DevourThresholdBonus = 0.0f;

    /** Extra percentage of target MaxHP added to the base 20% Hydro-Lunge devour threshold (V8.0). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="0.45"))
    float DevourHealthPctBonus = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge")
    bool bDevourCanEatHeavy = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="50.0"))
    float DevourHealBonus = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.5", ClampMax="2.8"))
    float DevourVolumeMultiplier = 1.0f;

    /** Extra ground puddles spawned in a ring around Hydro-Lunge impact. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0", ClampMax="12"))
    int32 LungeRingBlobCount = 0;

    /** V0.16.0 Gluttony (饕餮): automatically devours nearby below-threshold swarmers while moving. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge")
    bool bAutoDevourAura = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="220.0", Units="cm"))
    float AutoDevourRadiusCm = 0.0f;

    /** V0.16.0 Quake Maw (震胃): devouring triggers a radial weakening/damage shockwave. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="420.0", Units="cm"))
    float DevourShockwaveRadiusCm = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Lunge", meta=(ClampMin="0.0", ClampMax="220.0"))
    float DevourShockwaveDamage = 0.0f;

    // --- Puddle Slide (V0.17.0 Independent Slide Archetype; zero coating / zero fluid-trail mutation) ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0.35", ClampMax="2.0"))
    float PuddleCooldownMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0.5", ClampMax="5.0"))
    float PuddleDamageMultiplier = 1.0f;

    /** V0.17.0 Acid Tide (酸潮): CPU-side recorded slide path deals DoT over 1.5s without extra particles or blobs. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0.0", ClampMax="4.0", Units="s"))
    float SlideAcidDurationSeconds = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0.0", ClampMax="160.0"))
    float SlideAcidDamagePerTick = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="40.0", ClampMax="180.0", Units="cm"))
    float SlideAcidWidthCm = 78.0f;

    /** V0.17.0 Wave Cutter (裂浪): sharp turn or exiting slide fires lateral wave blades to both sides. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0", ClampMax="4"))
    int32 SlideWaveBladePairs = 0;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Puddle", meta=(ClampMin="0.0", ClampMax="180.0"))
    float SlideWaveBladeDamage = 24.0f;

    // Retained for older serialized builds. Slides no longer apply a recallable coating.
    UPROPERTY(meta=(DeprecatedProperty, DeprecationMessage="Sliding now only applies contact damage."))
    bool bPuddleDoubleCoat = false;

    // --- Volume & Rejection Trade-offs ---
    /** Additive damage bonus per 1.0 active slime volume (soft-capped in GetGlobalDamageMultiplier). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.0", ClampMax="1.6"))
    float VolumeDamagePerUnit = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.7", ClampMax="1.6"))
    float MoveSpeedMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.55", ClampMax="3.0"))
    float MaxHealthMultiplier = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0.5", ClampMax="2.5"))
    float DamageTakenMultiplier = 1.0f;

    // --- V8.0 Survival, Shield & Curse Tracking ---
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Survival", meta=(ClampMin="0.0", ClampMax="500.0"))
    float BonusMaxHealth = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Survival", meta=(ClampMin="0.0", ClampMax="2.0", Units="s"))
    float InvulnBonusSeconds = 0.0f;

    /** Shield gained on room entry and whenever E-Recall pulls >= 5 blobs (capped at 50% MaxHP). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Survival", meta=(ClampMin="0.0", ClampMax="200.0"))
    float ShieldPerTrigger = 0.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Build|Rejection", meta=(ClampMin="0", ClampMax="30"))
    int32 CurseCount = 0;

    /** Computes projectile count for combo step (0/1=light, 2=heavy) per Doc 26 §09 merge rule. */
    int32 GetShotCountForStep(bool bIsHeavy) const
    {
        const int32 Base = FMath::Clamp(AllStepSplitCount, 1, 11);
        const int32 HeavyExtra = bIsHeavy ? FMath::Max(0, HeavySplitCount - 1) : 0;
        return FMath::Clamp(Base + HeavyExtra, 1, 11);
    }

    /** Hard-capped fire rate multiplier (<= 4.5x) so high-rate builds feel punchy without breaking feel. */
    float GetEffectiveFireRateMultiplier() const
    {
        return FMath::Clamp(FireRateMultiplier, 0.5f, bBal01V01Active ? 2.6f : 4.5f);
    }

    /** Overflow fire rate beyond 4.5x converts into additive bullet damage (V8.0 ratio 0.45). */
    float GetFireRateOverflowDamagePct() const
    {
        const float Cap = bBal01V01Active ? 2.6f : 4.5f;
        return FireRateMultiplier > Cap ? (FireRateMultiplier - Cap) * (bBal01V01Active ? .22f : .45f) : 0.f;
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

    /** Soft-capped global damage multiplier (V8.0 max +2.60 -> 3.60x) for balanced Boss encounters. */
    float GetGlobalDamageMultiplier(float ActiveVolume) const
    {
        const float SafeVol = FMath::Max(0.f, ActiveVolume);
        const float RawBonus = SafeVol * FMath::Max(0.f, VolumeDamagePerUnit);
        if (bBal01V01Active) return 1.f + FMath::Min(.8f, RawBonus);
        const float SoftBonus = RawBonus <= 1.8f
            ? RawBonus
            : (1.8f + (RawBonus - 1.8f) / (1.0f + 0.40f * (RawBonus - 1.8f)));
        return 1.0f + FMath::Min(2.6f, SoftBonus);
    }

    /** Computes per-hit recall multiplier with gentler diminishing returns on multi-thread stacking. */
    float GetRecallHitMultiplier(int32 HitIndexInCast) const
    {
        float Decay = 1.0f;
        if (HitIndexInCast > 8)
        {
            Decay = FMath::Max(0.42f, 0.55f - static_cast<float>(HitIndexInCast - 9) * 0.015f);
        }
        else if (HitIndexInCast > 4)
        {
            Decay = 0.72f;
        }
        return FMath::Clamp(RecallDamageMultiplier, 0.5f, 6.5f) * Decay;
    }
};
