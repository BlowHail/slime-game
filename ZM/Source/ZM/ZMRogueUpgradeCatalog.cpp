#include "ZMRogueUpgradeCatalog.h"
#include "ZMBal01V01.h"

#include "SlimeVolumeComponent.h"
#include "ZMPlayerCharacter.h"

namespace
{
    static int32 GetOwnedStacks(const TArray<FZMRogueOwnedUpgrade>& Owned, FName Id)
    {
        for (const FZMRogueOwnedUpgrade& O : Owned)
        {
            if (O.Id == Id)
            {
                return O.Stacks;
            }
        }
        return 0;
    }

    static void AddFireRateWithOverflow(FSlimeBuildStats& Build, float Delta)
    {
        Build.FireRateMultiplier = FMath::Clamp(Build.FireRateMultiplier + Delta, 0.5f, 8.0f);
    }

    static void ClampBuildStats(FSlimeBuildStats& B)
    {
        B.CastFlatDamageBonus = FMath::Clamp(B.CastFlatDamageBonus, 0.f, 120.f);
        B.CastDamageBonusPct = FMath::Clamp(B.CastDamageBonusPct, 0.f, 6.0f);
        B.HeavyDamageBonusPct = FMath::Clamp(B.HeavyDamageBonusPct, 0.f, 3.0f);
        B.BounceDamageBonusPct = FMath::Clamp(B.BounceDamageBonusPct, 0.f, 1.5f);
        B.CritChance = FMath::Clamp(B.CritChance, 0.f, 0.85f);
        B.CritDamageMultiplier = FMath::Clamp(B.CritDamageMultiplier, 1.25f, 3.4f);

        B.FireRateMultiplier = FMath::Clamp(B.FireRateMultiplier, 0.5f, 8.0f);
        B.ProjectileSpeedMultiplier = FMath::Clamp(B.ProjectileSpeedMultiplier, 0.5f, 2.8f);
        B.ProjectileRangeMultiplier = FMath::Clamp(B.ProjectileRangeMultiplier, 0.5f, 2.3f);
        B.MaxActiveBlobs = FMath::Clamp(B.MaxActiveBlobs, 2, 36);
        B.AllStepSplitCount = FMath::Clamp(B.AllStepSplitCount, 1, 11);
        B.HeavySplitCount = FMath::Clamp(B.HeavySplitCount, 1, 11);
        B.ProjectilePierceCount = FMath::Clamp(B.ProjectilePierceCount, 0, 6);
        B.ProjectileBounces = FMath::Clamp(B.ProjectileBounces, 0, 5);
        B.WallBounces = FMath::Clamp(B.WallBounces, 0, 4);
        B.KillExplodeRadiusCm = FMath::Clamp(B.KillExplodeRadiusCm, 0.f, 360.f);
        B.KillExplodeDamage = FMath::Clamp(B.KillExplodeDamage, 0.f, 250.f);
        B.KillSplitShardCount = FMath::Clamp(B.KillSplitShardCount, 0, 6);
        B.MassCostMultiplier = FMath::Clamp(B.MassCostMultiplier, 0.25f, 2.8f);

        B.RecallSpeedMultiplier = FMath::Clamp(B.RecallSpeedMultiplier, 0.5f, 2.8f);
        B.RecallDamageMultiplier = FMath::Clamp(B.RecallDamageMultiplier, 0.5f, 6.5f);
        B.ShredThreshold = FMath::Clamp(B.ShredThreshold, 2, 5);
        B.ShredBonusMultiplier = FMath::Clamp(B.ShredBonusMultiplier, 1.0f, 3.2f);
        B.RecallStunSeconds = FMath::Clamp(B.RecallStunSeconds, 0.f, 2.5f);
        B.RecallHealPerBlob = FMath::Clamp(B.RecallHealPerBlob, 0.f, 16.f);
        B.RecallCooldownMultiplier = FMath::Clamp(B.RecallCooldownMultiplier, 0.35f, 2.0f);
        B.RipExplodeRadiusCm = FMath::Clamp(B.RipExplodeRadiusCm, 0.f, 400.f);
        B.RecallBurnDps = FMath::Clamp(B.RecallBurnDps, 0.f, 120.f);
        B.RecallSliceWidthBonusCm = FMath::Clamp(B.RecallSliceWidthBonusCm, 0.f, 90.f);
        B.RecallPullImpulse = FMath::Clamp(B.RecallPullImpulse, 0.f, 600.f);

        B.LungeChargeSpeedMultiplier = FMath::Clamp(B.LungeChargeSpeedMultiplier, 0.5f, 3.2f);
        B.LungeCooldownMultiplier = FMath::Clamp(B.LungeCooldownMultiplier, 0.35f, 2.0f);
        B.LungeRadiusMultiplier = FMath::Clamp(B.LungeRadiusMultiplier, 0.5f, 2.1f);
        B.LungeDamageBonusPct = FMath::Clamp(B.LungeDamageBonusPct, 0.f, 3.0f);
        B.DevourThresholdBonus = FMath::Clamp(B.DevourThresholdBonus, 0.f, 150.f);
        B.DevourHealthPctBonus = FMath::Clamp(B.DevourHealthPctBonus, 0.f, 0.45f);
        B.DevourHealBonus = FMath::Clamp(B.DevourHealBonus, 0.f, 50.f);
        B.DevourVolumeMultiplier = FMath::Clamp(B.DevourVolumeMultiplier, 0.5f, 2.8f);
        B.LungeRingBlobCount = FMath::Clamp(B.LungeRingBlobCount, 0, 12);
        B.AutoDevourRadiusCm = FMath::Clamp(B.AutoDevourRadiusCm, 0.f, 220.f);
        B.DevourShockwaveRadiusCm = FMath::Clamp(B.DevourShockwaveRadiusCm, 0.f, 420.f);
        B.DevourShockwaveDamage = FMath::Clamp(B.DevourShockwaveDamage, 0.f, 220.f);

        B.PuddleCooldownMultiplier = FMath::Clamp(B.PuddleCooldownMultiplier, 0.35f, 2.0f);
        B.PuddleDamageMultiplier = FMath::Clamp(B.PuddleDamageMultiplier, 0.5f, 5.0f);
        B.SlideAcidDurationSeconds = FMath::Clamp(B.SlideAcidDurationSeconds, 0.f, 4.0f);
        B.SlideAcidDamagePerTick = FMath::Clamp(B.SlideAcidDamagePerTick, 0.f, 160.f);
        B.SlideAcidWidthCm = FMath::Clamp(B.SlideAcidWidthCm, 40.f, 180.f);
        B.SlideWaveBladePairs = FMath::Clamp(B.SlideWaveBladePairs, 0, 4);
        B.TurfRadiusMultiplier = FMath::Clamp(B.TurfRadiusMultiplier, 0.6f, 2.4f);
        B.TurfDamageMultiplier = FMath::Clamp(B.TurfDamageMultiplier, 0.5f, 4.0f);
        B.TurfDurationBonusSeconds = FMath::Clamp(B.TurfDurationBonusSeconds, 0.f, 10.f);
        B.MaxDashCharges = FMath::Clamp(B.MaxDashCharges, 1, 4);

        B.ArcGelStacks = FMath::Clamp(B.ArcGelStacks, 0, 5);
        B.SporePopStacks = FMath::Clamp(B.SporePopStacks, 0, 5);
        B.PrismShrapnelStacks = FMath::Clamp(B.PrismShrapnelStacks, 0, 5);
        B.PlagueCoatStacks = FMath::Clamp(B.PlagueCoatStacks, 0, 5);
        B.MawBarrageStacks = FMath::Clamp(B.MawBarrageStacks, 0, 5);
        B.InkDetonatorStacks = FMath::Clamp(B.InkDetonatorStacks, 0, 5);
        B.WhipWaveStacks = FMath::Clamp(B.WhipWaveStacks, 0, 5);
        B.TurfGluttonStacks = FMath::Clamp(B.TurfGluttonStacks, 0, 5);
        B.DashNovaStacks = FMath::Clamp(B.DashNovaStacks, 0, 5);
        B.CritDashStacks = FMath::Clamp(B.CritDashStacks, 0, 5);
        B.FrenzyKillStacks = FMath::Clamp(B.FrenzyKillStacks, 0, 5);
        B.OverhealShieldStacks = FMath::Clamp(B.OverhealShieldStacks, 0, 5);

        B.VolumeDamagePerUnit = FMath::Clamp(B.VolumeDamagePerUnit, 0.f, 1.6f);
        B.MoveSpeedMultiplier = FMath::Clamp(B.MoveSpeedMultiplier, 0.72f, 1.6f);
        B.MaxHealthMultiplier = FMath::Clamp(B.MaxHealthMultiplier, 0.55f, 3.0f);
        B.DamageTakenMultiplier = FMath::Clamp(B.DamageTakenMultiplier, 0.5f, 2.5f);
        B.BonusMaxHealth = FMath::Clamp(B.BonusMaxHealth, 0.f, 500.f);
        B.InvulnBonusSeconds = FMath::Clamp(B.InvulnBonusSeconds, 0.f, 2.0f);
        B.ShieldPerTrigger = FMath::Clamp(B.ShieldPerTrigger, 0.f, 200.f);
    }

    static FZMRogueUpgradeDef MakeDef(
        FName Id,
        EZMRogueUpgradeCategory Cat,
        const TCHAR* CatLabel,
        EZMRogueUpgradeTier Tier,
        bool bCurse,
        bool bFallback,
        const TCHAR* Name,
        const TCHAR* ShortDesc,
        const TCHAR* ShortNeg,
        const TCHAR* DetailPos,
        const TCHAR* DetailNeg,
        std::initializer_list<const TCHAR*> Synergies,
        int32 MaxStacks,
        EZMRogueArchetype Archetype = EZMRogueArchetype::None,
        bool bOpening = false,
        bool bEvolution = false,
        std::initializer_list<const TCHAR*> Reqs = {})
    {
        FZMRogueUpgradeDef D;
        D.Id = Id;
        D.Category = Cat;
        D.CategoryLabel = CatLabel;
        D.Tier = Tier;
        D.bIsCurse = bCurse;
        D.bIsFallback = bFallback;
        D.bIsOpeningResonance = bOpening;
        D.bIsEvolution = bEvolution;
        D.Archetype = Archetype;
        D.Name = Name;
        D.ShortDesc = ShortDesc;
        D.ShortNegDesc = ShortNeg;
        D.DetailedPosDesc = DetailPos;
        D.DetailedNegDesc = DetailNeg;
        for (const TCHAR* Tag : Synergies) D.SynergyTags.Add(FName(Tag));
        for (const TCHAR* Req : Reqs) D.RequiredIds.Add(FName(Req));
        D.MaxStacks = MaxStacks;
        return D;
    }

    static bool HasAnyId(const TArray<FZMRogueOwnedUpgrade>& Owned, FName OpeningId, std::initializer_list<const TCHAR*> Ids)
    {
        for (const TCHAR* Candidate : Ids)
        {
            const FName NameId(Candidate);
            if (OpeningId == NameId) return true;
            for (const FZMRogueOwnedUpgrade& O : Owned)
            {
                if (O.Id == NameId) return true;
            }
        }
        return false;
    }
}

const TCHAR* FZMRogueUpgradeCatalog::GetArchetypeDisplayName(EZMRogueArchetype Archetype)
{
    switch (Archetype)
    {
    case EZMRogueArchetype::Barrage: return TEXT("弹幕连射");
    case EZMRogueArchetype::Devour:  return TEXT("黏液鞭噬");
    case EZMRogueArchetype::Recall:  return TEXT("回抽流");
    case EZMRogueArchetype::Slide:   return TEXT("喷射涂地");
    default:                         return TEXT("自由流");
    }
}

const TArray<FZMRogueUpgradeDef>& FZMRogueUpgradeCatalog::GetOpeningPool()
{
    static TArray<FZMRogueUpgradeDef> Opening;
    if (Opening.IsEmpty())
    {
        // --- V0.20.0.1 Stage 1: 3 Core Combat Forms (always offered 1-to-1 on Opening Draft) ---
        Opening.Add(MakeDef(
            TEXT("form_barrage"), EZMRogueUpgradeCategory::Cast, TEXT("核心形态 · 弹幕"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("弹幕连射 · 裂腺速射"),
            TEXT("全三段 3 股扇射 · 射速 +20% · [Shift] 冲刺触发 3 连甩射"), TEXT(""),
            TEXT("【弹幕连射形态】左键高频三连扇射走位倾泻火力，[Shift] 双充能化滩冲刺结束瞬间向准星甩出 3 发冲刺连射，[E] 随时回抽收束。"), TEXT(""),
            {TEXT("all_split"), TEXT("kill_burst"), TEXT("acid_pierce"), TEXT("rapid_gland")}, 1, EZMRogueArchetype::Barrage, true));

        Opening.Add(MakeDef(
            TEXT("form_ink_turf"), EZMRogueUpgradeCategory::Slide, TEXT("核心形态 · 涂地"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("喷射涂地 · 酸墨领地"),
            TEXT("耗体墨弹涂地（停火站墨回补）· 敌减速35%/易伤15% · [Shift] 冲刺铺墨"), TEXT(""),
            TEXT("【喷射涂地形态】左键喷射不可回抽墨弹并涂染粘液领地，持续射击会明显缩小体积（停火 0.75s 站墨高速回满，低体切吸能酸鞭保底）。敌人踩墨减速 35%、易伤 15% 并受持续酸蚀；[Shift] 冲刺免费整段铺墨！"), TEXT(""),
            {TEXT("acid_wide"), TEXT("wave_surge"), TEXT("evo_acid_storm"), TEXT("dense_gel")}, 1, EZMRogueArchetype::Slide, true));

        Opening.Add(MakeDef(
            TEXT("form_maw_devour"), EZMRogueUpgradeCategory::Lunge, TEXT("核心形态 · 近战"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("黏液鞭噬 · 暴食狂战"),
            TEXT("三段踏步鞭斩（3段360°巨口当场吞噬）· 暴食狂热叠攻速移速 · 扑砸刷 [Shift]"), TEXT(""),
            TEXT("【黏液鞭噬形态】左键 1-2 段踏步横扫聚怪，第 3 段 360° 巨口重咬直接当场吞噬残血敌人！每次吞噬叠加「暴食狂热」（最高 5 层，攻速/移速/范围暴涨），[Q/右键] 扑砸吞噬立刻返还 1 层 [Shift] 冲刺！"), TEXT(""),
            {TEXT("maw_pulse"), TEXT("abyss_maw"), TEXT("digest_regen"), TEXT("spring_coil")}, 1, EZMRogueArchetype::Devour, true));

        // Legacy opening resonances retained for backward compatibility & Lab presets
        // Barrage (2 variants)
        Opening.Add(MakeDef(
            TEXT("res_split_gland"), EZMRogueUpgradeCategory::Cast, TEXT("开局共鸣 · 弹幕"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("裂腺共鸣"),
            TEXT("全三段变为 3 股扇射 · 中心弹直指准星"), TEXT(""),
            TEXT("【弹幕流】按住左键即可全三段齐射 3 股扇形黏液，首轮即可大面清杂。后续搭配「击杀液爆」可进化为「定向碎滴」。"), TEXT(""),
            {TEXT("all_split"), TEXT("kill_burst"), TEXT("acid_pierce"), TEXT("rapid_gland")}, 1, EZMRogueArchetype::Barrage, true));

        Opening.Add(MakeDef(
            TEXT("res_rapid_pierce"), EZMRogueUpgradeCategory::Cast, TEXT("开局共鸣 · 弹幕"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("急喷共鸣"),
            TEXT("射速 +35% · 所有子弹贯穿 +1"), TEXT(""),
            TEXT("【弹幕流】大幅缩短出手间隔且子弹可贯穿前排直击后排。后续搭配回抽增伤可进化为「贯穿绞丝」。"), TEXT(""),
            {TEXT("acid_pierce"), TEXT("all_split"), TEXT("rapid_gland"), TEXT("wall_ricochet")}, 1, EZMRogueArchetype::Barrage, true));

        // Devour (2 variants)
        Opening.Add(MakeDef(
            TEXT("res_gluttony"), EZMRogueUpgradeCategory::Lunge, TEXT("开局共鸣 · 吞噬"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("饕餮共鸣"),
            TEXT("近身自动卷入吞噬低血杂兵 · 吞噬线 +10%"), TEXT(""),
            TEXT("【吞噬流】走位贴近低于阈值的杂兵即可自动吞噬成长并回血，Q 扑砸留给精英与残血 Boss 终结。"), TEXT(""),
            {TEXT("maw_pulse"), TEXT("abyss_maw"), TEXT("digest_regen"), TEXT("spring_coil")}, 1, EZMRogueArchetype::Devour, true));

        Opening.Add(MakeDef(
            TEXT("res_quake_maw"), EZMRogueUpgradeCategory::Lunge, TEXT("开局共鸣 · 吞噬"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("震胃共鸣"),
            TEXT("吞噬触发范围震荡波 · 扑砸范围 +25%"), TEXT(""),
            TEXT("【吞噬流】每次吞噬敌人释放一圈 220cm 震荡波削弱并微晕周围敌群，压血后连环吞噬滚雪球。"), TEXT(""),
            {TEXT("maw_pulse"), TEXT("abyss_maw"), TEXT("spring_coil"), TEXT("aftershock_blobs")}, 1, EZMRogueArchetype::Devour, true));

        // Recall (2 variants)
        Opening.Add(MakeDef(
            TEXT("res_barbed_thread"), EZMRogueUpgradeCategory::Recall, TEXT("开局共鸣 · 回抽"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("倒刺共鸣"),
            TEXT("回抽切割加宽 +26cm · 轻拉杂兵 · 回抽伤 +25%"), TEXT(""),
            TEXT("【回抽流】把黏液打到后排后横移拉角度，一次 E 键宽幅切开整列敌群并聚拢杂兵。"), TEXT(""),
            {TEXT("recall_vortex"), TEXT("violent_snap"), TEXT("garrote_master"), TEXT("blob_capacity")}, 1, EZMRogueArchetype::Recall, true));

        Opening.Add(MakeDef(
            TEXT("res_tidal_recall"), EZMRogueUpgradeCategory::Recall, TEXT("开局共鸣 · 回抽"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("潮汐共鸣"),
            TEXT("外放满 4 团黏液自动周期回抽 · 上限 +4"), TEXT(""),
            TEXT("【回抽流】专注走位铺胶，每 2.4 秒自动触发一次全屏回抽（手动按 E 优先且重置计时，绝不重复结算）。"), TEXT(""),
            {TEXT("blob_capacity"), TEXT("siphon_recall"), TEXT("violent_snap"), TEXT("recall_vortex")}, 1, EZMRogueArchetype::Recall, true));

        // Slide (2 variants — V0.17.0 Independent Slide Archetype)
        Opening.Add(MakeDef(
            TEXT("res_acid_tide"), EZMRogueUpgradeCategory::Slide, TEXT("开局共鸣 · 滑行"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("酸潮共鸣"),
            TEXT("滑行留下 1.5s 腐蚀酸带 · 滑行伤 +50% · CD -18%"), TEXT(""),
            TEXT("【滑行流】关闭左键与 E 也可独立清杂：规划滑行路线绕敌群，身后 1.5 秒 CPU 腐蚀带持续灼融追兵（零粒子额外消耗）。"), TEXT(""),
            {TEXT("acid_wide"), TEXT("wave_surge"), TEXT("evo_acid_storm")}, 1, EZMRogueArchetype::Slide, true));

        Opening.Add(MakeDef(
            TEXT("res_wave_cutter"), EZMRogueUpgradeCategory::Slide, TEXT("开局共鸣 · 滑行"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("裂浪共鸣"),
            TEXT("急转或出滩向两侧甩出贯穿浪刃 · CD -20%"), TEXT(""),
            TEXT("【滑行流】切过怪群后急转或结束化滩，立刻向左右两侧甩出贯穿浪刃收割，搭配「酸潮」可进化为「腐蚀浪潮」。"), TEXT(""),
            {TEXT("wave_surge"), TEXT("acid_wide"), TEXT("evo_acid_storm")}, 1, EZMRogueArchetype::Slide, true));
    }
    return Opening;
}

const TArray<FZMRogueUpgradeDef>& FZMRogueUpgradeCatalog::GetMainPool()
{
    static TArray<FZMRogueUpgradeDef> Pool;
    if (Pool.IsEmpty())
    {
        // --- V0.15.3-V0.17.0 New Mechanism Cards (8 cards) ---
        Pool.Add(MakeDef(
            TEXT("all_split"), EZMRogueUpgradeCategory::Cast, TEXT("弹幕机制"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("全段裂腺"),
            TEXT("全三段额外 +2 股扇射（上限 7 股）"), TEXT(""),
            TEXT("轻、轻、重全部三段连射同步增加 2 股扇形弹幕，总扇角受控，中距离覆盖面质变！"), TEXT(""),
            {TEXT("kill_burst"), TEXT("acid_pierce"), TEXT("rapid_gland"), TEXT("dense_gel")}, 3, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("acid_pierce"), EZMRogueUpgradeCategory::Cast, TEXT("弹幕机制"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("贯穿酸针"),
            TEXT("子弹贯穿 +1 目标 · 子弹伤 +14%"), TEXT(""),
            TEXT("子弹穿过前排杂兵继续飞行并沿途结算伤害，仅末端命中落地留胶，清大群效率翻倍。"), TEXT(""),
            {TEXT("all_split"), TEXT("kill_burst"), TEXT("wall_ricochet"), TEXT("violent_snap")}, 4, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("kill_burst"), EZMRogueUpgradeCategory::Cast, TEXT("弹幕机制"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("击杀液爆"),
            TEXT("子弹击杀触发 180cm 范围液爆（单代）"), TEXT(""),
            TEXT("主弹击杀目标时在原地炸开高伤酸液波，可瞬间带走周围杂兵（单代不递归，稳定流畅）。"), TEXT(""),
            {TEXT("all_split"), TEXT("acid_pierce"), TEXT("dense_gel"), TEXT("crystal_crit")}, 4, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("wall_ricochet"), EZMRogueUpgradeCategory::Cast, TEXT("弹幕机制"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("折壁弹射"),
            TEXT("墙面反弹 +1 次 · 射程 +18%"), TEXT(""),
            TEXT("黏液撞击墙体或石柱后沿法线折射继续飞行补刀，并延长 18% 射程。"), TEXT(""),
            {TEXT("acid_pierce"), TEXT("ricochet_glob"), TEXT("all_split")}, 3, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("acid_wide"), EZMRogueUpgradeCategory::Slide, TEXT("滑行机制"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("酸带扩容"),
            TEXT("滑行酸带 +0.5s · 腐蚀伤 +12 · 宽 +22cm"), TEXT(""),
            TEXT("大幅强化滑行路径留下的 CPU 腐蚀酸带（若未拥有酸潮则直接激活 1.5s 基础酸带）。"), TEXT(""),
            {TEXT("wave_surge"), TEXT("evo_acid_storm"), TEXT("dense_gel")}, 4, EZMRogueArchetype::Slide));

        Pool.Add(MakeDef(
            TEXT("wave_surge"), EZMRogueUpgradeCategory::Slide, TEXT("滑行机制"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("浪刃激涌"),
            TEXT("急转/出滩浪刃 +1 对 · 滑行伤 +40% · CD -15%"), TEXT(""),
            TEXT("滑行急转与结束时向两侧甩出更多贯穿浪刃，同时缩短滑行冷却并提高接触与浪刃伤害。"), TEXT(""),
            {TEXT("acid_wide"), TEXT("evo_acid_storm"), TEXT("spring_coil")}, 3, EZMRogueArchetype::Slide));

        Pool.Add(MakeDef(
            TEXT("maw_pulse"), EZMRogueUpgradeCategory::Lunge, TEXT("吞噬机制"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("吞噬扩圈"),
            TEXT("自动吞噬圈 +30cm · 吞噬震荡波 +45cm / +18 伤"), TEXT(""),
            TEXT("扩大近身自动吞噬范围（未激活饕餮时自动开启）并强化吞噬后的范围震荡波。"), TEXT(""),
            {TEXT("abyss_maw"), TEXT("digest_regen"), TEXT("evo_glutton_nova")}, 3, EZMRogueArchetype::Devour));

        Pool.Add(MakeDef(
            TEXT("recall_vortex"), EZMRogueUpgradeCategory::Recall, TEXT("回抽机制"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("绞丝牵引"),
            TEXT("回抽宽度 +24cm · 牵引聚怪 · 回抽伤 +22%"), TEXT(""),
            TEXT("大幅拓宽回抽穿体切割判定并把沿途杂兵向回拉扯，极易触发多段绞杀破甲。"), TEXT(""),
            {TEXT("garrote_master"), TEXT("violent_snap"), TEXT("blob_capacity")}, 3, EZMRogueArchetype::Recall));

        // --- V0.16.0 Build Evolutions (4 cards, MaxStacks = 1, unlocked by prerequisites) ---
        Pool.Add(MakeDef(
            TEXT("evo_directed_shards"), EZMRogueUpgradeCategory::Evolution, TEXT("✦ 流派进化"), EZMRogueUpgradeTier::Epic, false, false,
            TEXT("进化 · 定向碎滴"),
            TEXT("击杀液爆额外发射定向追踪碎滴 · 首杀 +2 碎滴"), TEXT(""),
            TEXT("【分裂 + 液爆进化】每次击杀液爆额外向周围残血目标射出 2 枚定向酸液碎滴，同时每次齐射首次击杀追加碎滴补刀！"), TEXT(""),
            {TEXT("all_split"), TEXT("kill_burst")}, 1, EZMRogueArchetype::Barrage, false, true, {TEXT("kill_burst")}));

        Pool.Add(MakeDef(
            TEXT("evo_pierce_garrote"), EZMRogueUpgradeCategory::Evolution, TEXT("✦ 流派进化"), EZMRogueUpgradeTier::Epic, false, false,
            TEXT("进化 · 贯穿绞丝"),
            TEXT("回抽宽度 +28cm · 回抽伤 +40% · 贯穿 +1"), TEXT(""),
            TEXT("【贯穿 + 回抽进化】穿体弹幕与暴力回抽彻底融合：子弹穿透更深，E 键回程切割宽幅收割并暴增伤害！"), TEXT(""),
            {TEXT("acid_pierce"), TEXT("violent_snap"), TEXT("garrote_master")}, 1, EZMRogueArchetype::Recall, false, true, {TEXT("violent_snap")}));

        Pool.Add(MakeDef(
            TEXT("evo_glutton_nova"), EZMRogueUpgradeCategory::Evolution, TEXT("✦ 流派进化"), EZMRogueUpgradeTier::Epic, false, false,
            TEXT("进化 · 饕餮震爆"),
            TEXT("强化自动吞噬 · 280cm 超大震荡波 · 吞噬线 +10%"), TEXT(""),
            TEXT("【吞噬流进化】开启超大自动吞噬光环与 280cm 吞噬震爆，吃一只炸一圈、炸残继续吃，滚雪球碾压全场！"), TEXT(""),
            {TEXT("abyss_maw"), TEXT("maw_pulse"), TEXT("digest_regen")}, 1, EZMRogueArchetype::Devour, false, true, {TEXT("abyss_maw")}));

        Pool.Add(MakeDef(
            TEXT("evo_acid_storm"), EZMRogueUpgradeCategory::Evolution, TEXT("✦ 流派进化"), EZMRogueUpgradeTier::Epic, false, false,
            TEXT("进化 · 腐蚀浪潮"),
            TEXT("酸带 +0.8s / +24 伤 · 浪刃 +1 对 · 滑行 CD -20%"), TEXT(""),
            TEXT("【滑行流进化】酸带持续时间与腐蚀伤害质变，滑行急转与出滩同步狂甩多对贯穿浪刃，纯靠滑行统治全场！"), TEXT(""),
            {TEXT("acid_wide"), TEXT("wave_surge")}, 1, EZMRogueArchetype::Slide, false, true, {TEXT("acid_wide")}));

        // --- Original V8.0 Core Catalog (22 cards, curse_parasite omitted per user instruction) ---
        Pool.Add(MakeDef(
            TEXT("dense_gel"), EZMRogueUpgradeCategory::Cast, TEXT("子弹直伤"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("致密酸胶"),
            TEXT("子弹基础伤 +5 · 子弹伤 +16%"), TEXT(""),
            TEXT("甩胶子弹基础伤害 +5，且所有甩胶直伤 +16%（同步惠及扑砸、酸带与破滩突刺）。"), TEXT(""),
            {TEXT("rapid_gland"), TEXT("crystal_crit"), TEXT("heavy_split"), TEXT("curse_acid_core")}, 7, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("hyper_pressure"), EZMRogueUpgradeCategory::Cast, TEXT("子弹直伤"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("超压喷射"),
            TEXT("子弹伤 +38% · 弹速 +22% · 射程 +16%"), TEXT(""),
            TEXT("甩胶子弹伤害 +38%（加算），同时提升 22% 弹速与 16% 射程，中远距高压狙杀核心。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("crystal_crit"), TEXT("ricochet_glob")}, 4, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("crystal_crit"), EZMRogueUpgradeCategory::Cast, TEXT("暴击专精"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("晶核穿刺"),
            TEXT("暴击率 +16% · 暴击伤 +30%"), TEXT(""),
            TEXT("所有甩胶子弹与回抽切割获得 +16% 暴击率（上限 85%）与 +30% 暴击伤害倍率（上限 340%）。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("hyper_pressure"), TEXT("rapid_gland"), TEXT("curse_acid_core")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("rapid_gland"), EZMRogueUpgradeCategory::Cast, TEXT("射速 / 弹幕"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("高压喷腺"),
            TEXT("射速 +25%（上限 4.5x）"), TEXT(""),
            TEXT("甩胶射速 +25%（加算，最高 4.5x；溢出部分自动转为子弹增伤），手感丝滑不鬼畜。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("heavy_split"), TEXT("all_split"), TEXT("curse_overdrive")}, 6, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("heavy_split"), EZMRogueUpgradeCategory::Cast, TEXT("射速 / 弹幕"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("三段裂变"),
            TEXT("第3段 +2 分裂弹 · 重甩伤 +18%"), TEXT(""),
            TEXT("连射第 3 段重甩额外分裂出 +2 团黏液（上限 11 团）且重甩伤害 +18%，爆发与铺胶兼得。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("blob_capacity"), TEXT("rapid_gland"), TEXT("garrote_master")}, 5, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("ricochet_glob"), EZMRogueUpgradeCategory::Cast, TEXT("射速 / 弹幕"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("弹射胶核"),
            TEXT("命中弹跳 +1 次 · 弹跳伤 +18%"), TEXT(""),
            TEXT("子弹命中敌人后向附近目标弹跳 +1 次（上限 5 跳），且每次弹跳后伤害提升 +18%。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("hyper_pressure"), TEXT("rip_nova"), TEXT("rapid_gland")}, 5, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("blob_capacity"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("扩容质囊"),
            TEXT("黏液上限 +4（最高 36）"), TEXT(""),
            TEXT("场上最大外放黏液数 +4 团（上限 36 团），可铺设更密集的地面回抽丝网。"), TEXT(""),
            {TEXT("heavy_split"), TEXT("garrote_master"), TEXT("siphon_recall"), TEXT("aftershock_blobs")}, 6, EZMRogueArchetype::Recall));

        Pool.Add(MakeDef(
            TEXT("garrote_master"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("绝命绞丝"),
            TEXT("绞杀 3→2 条 · 爆发 +35%"), TEXT(""),
            TEXT("「绞杀破甲」所需穿过条数降为 2 条（原 3 条），绞杀爆发倍率 +35%。"), TEXT(""),
            {TEXT("heavy_split"), TEXT("blob_capacity"), TEXT("violent_snap"), TEXT("mimic:pickaxe")}, 3, EZMRogueArchetype::Recall));

        Pool.Add(MakeDef(
            TEXT("violent_snap"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("暴力抽吸"),
            TEXT("回抽伤 +30% · 回抽速 +22%"), TEXT(""),
            TEXT("所有回抽穿体切割与撕脱伤害 +30%（加算），回抽速度 +22%（上限 2.8x）。"), TEXT(""),
            {TEXT("garrote_master"), TEXT("curse_dragonblood"), TEXT("mimic:pickaxe"), TEXT("mimic:spines")}, 6, EZMRogueArchetype::Recall));

        Pool.Add(MakeDef(
            TEXT("sticky_stun"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("黏滞冻锁"),
            TEXT("回抽眩晕 +0.65s"), TEXT(""),
            TEXT("被回抽丝线穿透的敌人眩晕 0.65 秒（最多叠 3 层），可直接打断魔像蓄力冲撞。"), TEXT(""),
            {TEXT("siphon_recall"), TEXT("garrote_master"), TEXT("aftershock_blobs")}, 3, EZMRogueArchetype::Recall));

        Pool.Add(MakeDef(
            TEXT("siphon_recall"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("回流虹吸"),
            TEXT("每团 +2 血 · 回抽 CD -15%"), TEXT(""),
            TEXT("每次按 E 抽回每团黏液额外回复 2 点生命，且回抽冷却 -15%（上限 -65%）。"), TEXT(""),
            {TEXT("blob_capacity"), TEXT("curse_overdrive"), TEXT("curse_dragonblood"), TEXT("mimic:spines")}, 4, EZMRogueArchetype::Recall));

        Pool.Add(MakeDef(
            TEXT("rip_nova"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("过载丝爆"),
            TEXT("撕脱触发范围液爆"), TEXT(""),
            TEXT("从敌人身上硬撕下黏液时，在目标位置触发范围液爆（伤害随回抽倍率成长）。"), TEXT(""),
            {TEXT("ricochet_glob"), TEXT("curse_dragonblood"), TEXT("garrote_master")}, 4, EZMRogueArchetype::Recall));

        Pool.Add(MakeDef(
            TEXT("spring_coil"), EZMRogueUpgradeCategory::Lunge, TEXT("扑砸 / 吞噬"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("瞬压弹簧"),
            TEXT("蓄力 +45% · 扑砸伤 +28% · CD -16%"), TEXT(""),
            TEXT("Q/右键扑砸蓄力速度 +45%、砸地伤害 +28%、冷却 -16%，高频贴脸重砸与位移。"), TEXT(""),
            {TEXT("abyss_maw"), TEXT("aftershock_blobs"), TEXT("curse_titan")}, 4, EZMRogueArchetype::Devour));

        Pool.Add(MakeDef(
            TEXT("abyss_maw"), EZMRogueUpgradeCategory::Lunge, TEXT("扑砸 / 吞噬"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("巨口吞噬"),
            TEXT("范围 +25% · 吞噬线 +8%最大血 · 可吞魔像"), TEXT(""),
            TEXT("扑砸范围 +25%、直接吞噬斩杀线额外 +8% 目标最大生命（+25 固定值），可吞重甲魔像，后期依然强力！"), TEXT(""),
            {TEXT("digest_regen"), TEXT("curse_titan"), TEXT("spring_coil"), TEXT("maw_pulse")}, 3, EZMRogueArchetype::Devour));

        Pool.Add(MakeDef(
            TEXT("digest_regen"), EZMRogueUpgradeCategory::Lunge, TEXT("扑砸 / 吞噬"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("消化再生"),
            TEXT("吞噬 +8 血 · 成长 +35%"), TEXT(""),
            TEXT("每次吞噬敌人或晶核额外回复 +8 生命，且体积成长幅度提升 35%（加算）。"), TEXT(""),
            {TEXT("abyss_maw"), TEXT("curse_titan"), TEXT("maw_pulse")}, 4, EZMRogueArchetype::Devour));

        Pool.Add(MakeDef(
            TEXT("aftershock_blobs"), EZMRogueUpgradeCategory::Lunge, TEXT("扑砸 / 吞噬"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("余震液环"),
            TEXT("落地炸出 4 团黏液"), TEXT(""),
            TEXT("扑砸落地瞬间向四周震出 4 团地面黏液，落地秒按 E 直接全场爆抽！"), TEXT(""),
            {TEXT("blob_capacity"), TEXT("garrote_master"), TEXT("spring_coil"), TEXT("mimic:spines")}, 3, EZMRogueArchetype::Devour));

        Pool.Add(MakeDef(
            TEXT("gel_carapace"), EZMRogueUpgradeCategory::Lunge, TEXT("生存 / 韧性"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("弹韧胶甲"),
            TEXT("生命上限 +25 · 立刻回 25 血 · 无敌帧 +0.18s"), TEXT(""),
            TEXT("凝胶外壳增厚：最大生命 +25 并立刻回复 25 生命，受击无敌时间延长 0.18 秒，对抗 Boss 高压连招核心生存卡。"), TEXT(""),
            {TEXT("viscous_barrier"), TEXT("curse_dragonblood"), TEXT("curse_acid_core")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("viscous_barrier"), EZMRogueUpgradeCategory::Recall, TEXT("生存 / 护盾"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("粘性护膜"),
            TEXT("开房与回抽≥5团获得 +18 护盾"), TEXT(""),
            TEXT("进入新房或单次 E 键回抽至少 5 团黏液时，生成 18 点凝胶护盾（上限 50% 最大生命），优先抵消致命伤害。"), TEXT(""),
            {TEXT("gel_carapace"), TEXT("blob_capacity"), TEXT("siphon_recall"), TEXT("curse_dragonblood")}, 3, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("curse_acid_core"), EZMRogueUpgradeCategory::Reject, TEXT("直伤 · 排异"), EZMRogueUpgradeTier::Epic, true, false,
            TEXT("强酸蚀核"),
            TEXT("子弹基础伤 +10 · 暴击率 +14%"), TEXT("代价：受伤 +18%"),
            TEXT("甩胶子弹获得强酸腐蚀质核：基础伤害 +10、暴击率 +14%，直伤射流终极质变！"),
            TEXT("排异代价：凝胶外壳变脆，受到敌人攻击时承受伤害 +18%。"),
            {TEXT("dense_gel"), TEXT("crystal_crit"), TEXT("hyper_pressure"), TEXT("rapid_gland")}, 3, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("curse_titan"), EZMRogueUpgradeCategory::Reject, TEXT("体积 · 排异"), EZMRogueUpgradeTier::Epic, true, false,
            TEXT("巨兽质核"),
            TEXT("每 1 活跃体积 +28% 全局伤害 · 基础体积 +0.35"),
            TEXT("代价：承伤 +10%"),
            TEXT("每层立即增加 0.35 基础体积。每 1.0 活跃体积额外提供 28% 全局伤害，总加成超过 180% 后收益递减，最高 +260%。"),
            TEXT("排异代价：每层使承伤倍率增加 0.10。第一层将默认承伤从 100% 提高到 110%。"),
            {TEXT("digest_regen"), TEXT("abyss_maw"), TEXT("spring_coil")}, 3, EZMRogueArchetype::Devour));

        Pool.Add(MakeDef(
            TEXT("curse_overdrive"), EZMRogueUpgradeCategory::Reject, TEXT("弹幕 · 排异"), EZMRogueUpgradeTier::Epic, true, false,
            TEXT("狂暴分泌"),
            TEXT("射速 +45% · 子弹伤 +25% · 上限 +4"), TEXT("代价：外放耗质 +45%"),
            TEXT("甩胶射速 +45%（溢出转子弹伤）、子弹直伤 +25%、黏液上限 +4 团！"),
            TEXT("排异代价：外放质量消耗提高 45%，狂甩时本体会迅速缩水，必须勤按 E 回抽。"),
            {TEXT("dense_gel"), TEXT("heavy_split"), TEXT("siphon_recall"), TEXT("rapid_gland")}, 3, EZMRogueArchetype::Barrage));

        Pool.Add(MakeDef(
            TEXT("curse_dragonblood"), EZMRogueUpgradeCategory::Reject, TEXT("回抽 · 排异"), EZMRogueUpgradeTier::Epic, true, false,
            TEXT("龙血沸核"),
            TEXT("回抽 +50% 伤 · 附加 22/秒灼烧"), TEXT("代价：血上限 -18%"),
            TEXT("所有回抽伤害 +50%（加算），且回抽命中的敌人会被龙血灼烧（每秒 22 伤，持续 3 秒）。"),
            TEXT("排异代价：最大生命上限 -18%，高风险玻璃大炮构筑。"),
            {TEXT("violent_snap"), TEXT("garrote_master"), TEXT("rip_nova"), TEXT("siphon_recall")}, 3, EZMRogueArchetype::Recall));

        // --- V0.20.1 Stage 2: Risk of Rain 2-style Proc-Chain & Cross-Synergy Item Pool (12 universal items) ---
        Pool.Add(MakeDef(
            TEXT("item_arc_gel"), EZMRogueUpgradeCategory::Cast, TEXT("连锁道具 · 传染"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("电弧酸丝"),
            TEXT("命中概率触发腐蚀电弧，弹射 3 名附近敌人（每层 +2 目标）"), TEXT(""),
            TEXT("【连锁传染】任何攻击命中都有概率（受触发系数缩放）向周围敌人跳出腐蚀电弧，可与孢子爆裂形成链式清场！"), TEXT(""),
            {TEXT("item_spore_pop"), TEXT("item_prism_shrapnel"), TEXT("item_plague_coat")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("item_spore_pop"), EZMRogueUpgradeCategory::Cast, TEXT("连锁道具 · 爆破"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("孢子爆裂"),
            TEXT("任意击杀引发 225cm 酸雾爆破并涂染粘液（叠层增半径与伤害）"), TEXT(""),
            TEXT("【连锁传染】不论通过子弹、鞭扫、墨滩还是吞噬击杀敌人，都会在原地炸开高伤毒雾并涂染一小滩粘液！"), TEXT(""),
            {TEXT("item_arc_gel"), TEXT("item_plague_coat"), TEXT("core_ink_detonator")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("item_prism_shrapnel"), EZMRogueUpgradeCategory::Cast, TEXT("连锁道具 · 暴击"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("晶刺迸射"),
            TEXT("暴击率 +8% · 暴击时向附近弹射 3 根贯穿晶刺"), TEXT(""),
            TEXT("【暴击连锁】提升暴击率，且每次暴击从受击目标处炸出追踪贯穿晶刺补刀周围敌人。"), TEXT(""),
            {TEXT("crystal_crit"), TEXT("item_crit_dash"), TEXT("item_arc_gel")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("item_plague_coat"), EZMRogueUpgradeCategory::Recall, TEXT("连锁道具 · 传染"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("疫胶传染"),
            TEXT("击杀时将强酸灼烧（24/秒）传染给周围 2 名敌人"), TEXT(""),
            TEXT("【连锁传染】敌人死亡时向 260cm 内最近敌人扩散持续酸蚀灼烧，与孢子爆裂/电弧酸丝配合极佳。"), TEXT(""),
            {TEXT("item_spore_pop"), TEXT("item_arc_gel"), TEXT("core_ink_detonator")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("core_maw_barrage"), EZMRogueUpgradeCategory::Lunge, TEXT("跨流派协同 · 吞噬×弹幕"), EZMRogueUpgradeTier::Epic, false, false,
            TEXT("吞噬弹仓"),
            TEXT("每次吞噬敌人立刻向周围齐射 6 发追踪酸弹"), TEXT(""),
            TEXT("【跨流派混搭】无论是 3 段巨口、走位吞噬还是 Q 扑砸吞噬，都会瞬间齐射追踪酸弹并吃满弹幕词条加成！"), TEXT(""),
            {TEXT("core_turf_glutton"), TEXT("item_arc_gel"), TEXT("all_split")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("core_ink_detonator"), EZMRogueUpgradeCategory::Slide, TEXT("跨流派协同 · 弹幕×涂地"), EZMRogueUpgradeTier::Epic, false, false,
            TEXT("墨爆共鸣"),
            TEXT("攻击命中踩墨敌人引爆 155cm 粘液爆破并扩大墨滩"), TEXT(""),
            TEXT("【跨流派混搭】任何攻击命中站在粘液领地上的敌人都会引爆其脚下酸墨（单目标 0.55s 内置 CD），输出与控场双爆发！"), TEXT(""),
            {TEXT("item_spore_pop"), TEXT("acid_wide"), TEXT("core_dash_nova")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("core_whip_waves"), EZMRogueUpgradeCategory::Cast, TEXT("跨流派协同 · 鞭扫×弹幕"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("鞭刃齐发"),
            TEXT("鞭扫/扑砸向前甩出 3 道穿透液刃 · 远程近身受压自动脉冲击退"), TEXT(""),
            TEXT("【跨流派混搭】近战鞭扫与 Q 扑砸额外放出穿透液刃远程清杂；远程形态被怪贴脸时开火自动脉冲震退护身！"), TEXT(""),
            {TEXT("acid_pierce"), TEXT("item_arc_gel"), TEXT("core_maw_barrage")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("core_turf_glutton"), EZMRogueUpgradeCategory::Lunge, TEXT("跨流派协同 · 涂地×吞噬"), EZMRogueUpgradeTier::Epic, false, false,
            TEXT("吸墨鲸吞"),
            TEXT("站墨激活/扩大 +65% 走位吞噬范围 · 吞噬原地铺大墨滩并回墨"), TEXT(""),
            TEXT("【跨流派混搭】任何形态站在己方粘液领地上即可自动走位吞噬残血怪，且每次吞噬原地炸出大片新墨滩并回补墨量！"), TEXT(""),
            {TEXT("core_ink_detonator"), TEXT("core_maw_barrage"), TEXT("item_spore_pop")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("core_dash_nova"), EZMRogueUpgradeCategory::Slide, TEXT("跨流派协同 · 冲刺爆核"), EZMRogueUpgradeTier::Epic, false, false,
            TEXT("冲刺爆核"),
            TEXT("Shift 冲刺充能上限 +1 · 冲刺起点与终点各引爆酸爆并涂地"), TEXT(""),
            TEXT("【跨流派混搭】首次拾取使 Shift 冲刺增至 3 层充能，每次冲刺起止位置都会引爆 190cm 高伤酸爆并留下粘液！"), TEXT(""),
            {TEXT("item_crit_dash"), TEXT("core_ink_detonator"), TEXT("item_spore_pop")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("item_crit_dash"), EZMRogueUpgradeCategory::Slide, TEXT("通用道具 · 机动"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("疾影暴走"),
            TEXT("暴击减 0.18s 冲刺充能 · 冲刺后 1.5s 内暴击率 +15%"), TEXT(""),
            TEXT("【节奏闭环】暴击加速回复 Shift 冲刺，冲刺后又获得高额暴击增益，越冲越快越暴击！"), TEXT(""),
            {TEXT("crystal_crit"), TEXT("item_prism_shrapnel"), TEXT("core_dash_nova")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("item_frenzy_kill"), EZMRogueUpgradeCategory::Cast, TEXT("通用道具 · 狂潮"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("狩猎狂潮"),
            TEXT("击杀叠层（上限 5）：每层移速 +4% · 射速/攻速 +6%"), TEXT(""),
            TEXT("【节奏闭环】持续击杀敌人叠加 3.2 秒狩猎狂潮，越杀跑得越快、打得越快！"), TEXT(""),
            {TEXT("rapid_gland"), TEXT("item_arc_gel"), TEXT("item_spore_pop")}, 5, EZMRogueArchetype::None));

        Pool.Add(MakeDef(
            TEXT("item_gel_capacitor"), EZMRogueUpgradeCategory::Lunge, TEXT("通用道具 · 生存"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("过量晶盾"),
            TEXT("满血溢出的治疗按 75%（叠满 100%）自动转化为凝胶护盾"), TEXT(""),
            TEXT("【生存闭环】站墨回血、吞噬回血与吸血词条在满血时不再浪费，全部攒成厚实凝胶护盾！"), TEXT(""),
            {TEXT("viscous_barrier"), TEXT("digest_regen"), TEXT("core_turf_glutton")}, 5, EZMRogueArchetype::None));
    }
    return Pool;
}

const TArray<FZMRogueUpgradeDef>& FZMRogueUpgradeCatalog::GetFallbackPool()
{
    static TArray<FZMRogueUpgradeDef> Fallbacks;
    if (Fallbacks.IsEmpty())
    {
        Fallbacks.Add(MakeDef(
            TEXT("endless_gel_dmg"), EZMRogueUpgradeCategory::Cast, TEXT("无尽精炼"), EZMRogueUpgradeTier::Common, false, true,
            TEXT("浓缩凝胶"),
            TEXT("子弹基础伤 +5 · 子弹伤 +15%"), TEXT(""),
            TEXT("基础池已满时的无尽成长：稳定提升甩胶子弹基础伤害 +5 与 +15% 直伤。"), TEXT(""),
            {}, 0));

        Fallbacks.Add(MakeDef(
            TEXT("endless_recall_dmg"), EZMRogueUpgradeCategory::Recall, TEXT("无尽精炼"), EZMRogueUpgradeTier::Common, false, true,
            TEXT("高频抽丝"),
            TEXT("回抽伤 +25% · 回复 25 生命"), TEXT(""),
            TEXT("基础池已满时的无尽成长：回抽伤害 +25% 并立刻回复 25 点生命。"), TEXT(""),
            {}, 0));

        Fallbacks.Add(MakeDef(
            TEXT("endless_vitality"), EZMRogueUpgradeCategory::Lunge, TEXT("无尽精炼"), EZMRogueUpgradeTier::Common, false, true,
            TEXT("韧性扩核"),
            TEXT("生命上限 +18 · 立刻回血 35"), TEXT(""),
            TEXT("基础池已满时的无尽成长：永久提高最大生命 +18 并立刻回复 35 生命。"), TEXT(""),
            {}, 0));
    }
    return Fallbacks;
}

const FZMRogueUpgradeDef* FZMRogueUpgradeCatalog::FindById(FName UpgradeId)
{
    for (const FZMRogueUpgradeDef& D : GetOpeningPool()) if (D.Id == UpgradeId) return &D;
    for (const FZMRogueUpgradeDef& D : GetMainPool()) if (D.Id == UpgradeId) return &D;
    for (const FZMRogueUpgradeDef& D : GetFallbackPool()) if (D.Id == UpgradeId) return &D;
    return nullptr;
}

TArray<FZMRogueDraftChoice> FZMRogueUpgradeCatalog::RollOpeningResonances(FRandomStream& Rng)
{
    // V0.20.0 Stage 1: Always present the 3 distinct Core Combat Forms side-by-side on Opening Draft.
    static const FName CoreFormIds[3] = {
        TEXT("form_barrage"),
        TEXT("form_ink_turf"),
        TEXT("form_maw_devour")
    };

    TArray<FZMRogueDraftChoice> Picks;
    Picks.Reserve(3);
    for (const FName& Id : CoreFormIds)
    {
        if (const FZMRogueUpgradeDef* Def = FindById(Id))
        {
            FZMRogueDraftChoice C;
            C.Def = *Def;
            C.NextStackLevel = 1;
            C.bIsRoomClear = false;
            Picks.Add(MoveTemp(C));
        }
    }
    return Picks;
}

bool FZMRogueUpgradeCatalog::ArePrerequisitesMet(
    const FZMRogueUpgradeDef& Def,
    const TArray<FZMRogueOwnedUpgrade>& Owned,
    FName OpeningResonanceId)
{
    if (!Def.bIsEvolution && Def.RequiredIds.IsEmpty()) return true;

    // Evolution prerequisites check natural combo pairs (including matching opening forms/resonances)
    if (Def.Id == TEXT("evo_directed_shards"))
    {
        return HasAnyId(Owned, OpeningResonanceId, {TEXT("form_barrage"), TEXT("all_split"), TEXT("res_split_gland"), TEXT("heavy_split")})
            && HasAnyId(Owned, OpeningResonanceId, {TEXT("kill_burst")});
    }
    if (Def.Id == TEXT("evo_pierce_garrote"))
    {
        return HasAnyId(Owned, OpeningResonanceId, {TEXT("acid_pierce"), TEXT("res_rapid_pierce")})
            && HasAnyId(Owned, OpeningResonanceId, {TEXT("violent_snap"), TEXT("garrote_master"), TEXT("res_barbed_thread"), TEXT("res_tidal_recall")});
    }
    if (Def.Id == TEXT("evo_glutton_nova"))
    {
        return HasAnyId(Owned, OpeningResonanceId, {TEXT("form_maw_devour"), TEXT("res_gluttony"), TEXT("res_quake_maw"), TEXT("abyss_maw"), TEXT("maw_pulse")})
            && Owned.Num() >= 2;
    }
    if (Def.Id == TEXT("evo_acid_storm"))
    {
        return HasAnyId(Owned, OpeningResonanceId, {TEXT("form_ink_turf"), TEXT("res_acid_tide"), TEXT("acid_wide")})
            && HasAnyId(Owned, OpeningResonanceId, {TEXT("res_wave_cutter"), TEXT("wave_surge")});
    }

    for (const FName& Req : Def.RequiredIds)
    {
        if (OpeningResonanceId == Req) continue;
        bool bFound = false;
        for (const FZMRogueOwnedUpgrade& O : Owned)
        {
            if (O.Id == Req) { bFound = true; break; }
        }
        if (!bFound) return false;
    }
    return true;
}

FString FZMRogueUpgradeCatalog::FindSynergySource(
    const FZMRogueUpgradeDef& Def,
    const TArray<FZMRogueOwnedUpgrade>& Owned,
    ESlimeMimicCore ActiveCore)
{
    for (const FName& Tag : Def.SynergyTags)
    {
        const FString TagStr = Tag.ToString();
        if (TagStr.StartsWith(TEXT("mimic:")))
        {
            const FString CoreKey = TagStr.Mid(6);
            if (CoreKey == TEXT("pickaxe") && ActiveCore == ESlimeMimicCore::PickaxeScythe) return TEXT("矿镐断刃");
            if (CoreKey == TEXT("spines") && ActiveCore == ESlimeMimicCore::CrystalSpines) return TEXT("晶虫刺壳");
        }
        else
        {
            for (const FZMRogueOwnedUpgrade& O : Owned)
            {
                if (O.Id == Tag) return O.Name;
            }
        }
    }
    return FString();
}

FZMRogueUpgradeDef FZMRogueUpgradeCatalog::DescribeForBal01(const FZMRogueUpgradeDef& Def, int32 ExistingStacks)
{
    FZMRogueUpgradeDef D=Def;
    const float W=ZMBal01::StackWeight(ExistingStacks);
    const FName I=Def.Id;
    if(I==TEXT("all_split")) D.ShortDesc=TEXT("全段弹数 +1（最多7）");
    else if(I==TEXT("dense_gel")) D.ShortDesc=FString::Printf(TEXT("基础伤 +%.2f · 子弹伤 +%.1f%%"),2.f*W,10.f*W);
    else if(I==TEXT("hyper_pressure")) D.ShortDesc=FString::Printf(TEXT("子弹伤 +%.1f%% · 弹速 +%.1f%% · 射程 +%.1f%%"),26.f*W,22.f*W,16.f*W);
    else if(I==TEXT("crystal_crit")) D.ShortDesc=FString::Printf(TEXT("暴击率 +%.1f%% · 暴伤 +%.2f倍"),10.f*W,.20f*W);
    else if(I==TEXT("rapid_gland")) D.ShortDesc=FString::Printf(TEXT("射速 +%.1f%%（超过2.6倍转伤害）"),18.f*W);
    else if(I==TEXT("heavy_split")) D.ShortDesc=FString::Printf(TEXT("重击弹数 +1 · 重击伤 +%.1f%%"),13.f*W);
    else if(I==TEXT("curse_acid_core")) D.ShortDesc=FString::Printf(TEXT("基础伤 +%.2f · 暴击率 +%.1f%%"),4.f*W,10.f*W);
    else if(I==TEXT("curse_titan")) D.ShortDesc=FString::Printf(TEXT("每1体积伤害 +%.1f%%（总帽80%%）· 体积 +%.3f"),10.f*W,.35f*W);
    else if(I==TEXT("curse_overdrive")) D.ShortDesc=FString::Printf(TEXT("射速 +%.1f%% · 子弹伤 +%.1f%% · 黏液上限 +4"),30.f*W,25.f*W);
    else return D;
    D.DetailedPosDesc=FString::Printf(TEXT("BAL-01 V0.1 第%d层：%s。数值为当前层增量（受总帽限制），机制与排异负面不稀释。"),ExistingStacks+1,*D.ShortDesc);
    return D;
}

TArray<FZMRogueDraftChoice> FZMRogueUpgradeCatalog::RollDraftChoices(
    int32 Count,
    int32 CurrentRoom,
    bool bIsBossReward,
    bool bIsRoomClear,
    const TArray<FZMRogueOwnedUpgrade>& Owned,
    ESlimeMimicCore ActiveCore,
    FRandomStream& Rng,
    EZMRogueArchetype PrimaryArchetype,
    FName OpeningResonanceId, const FSlimeBuildStats* CurrentStats)
{
    const bool bBal = CurrentStats && CurrentStats->bBal01V01Active;
    struct FWeightedCandidate
    {
        const FZMRogueUpgradeDef* Def = nullptr;
        float Weight = 1.f;
        FString SynergySource;
        int32 ExistingStacks = 0;
    };

    TArray<FWeightedCandidate> Pool;
    TArray<int32> EligibleEvolutionIndices;

    for (const FZMRogueUpgradeDef& Def : GetMainPool())
    {
        int32 Stacks = 0;
        for (const FZMRogueOwnedUpgrade& O : Owned)
        {
            if (O.Id == Def.Id) { Stacks = O.Stacks; break; }
        }
        if (Def.MaxStacks > 0 && Stacks >= Def.MaxStacks) continue;
        if (bBal && !CanApplyUpgrade(Def.Id,Owned,CurrentStats)) continue;
        if (!ArePrerequisitesMet(Def, Owned, OpeningResonanceId)) continue;

        FWeightedCandidate Cand;
        Cand.Def = &Def;
        Cand.ExistingStacks = Stacks;
        Cand.SynergySource = FindSynergySource(Def, Owned, ActiveCore);
        const bool bHasSyn = !Cand.SynergySource.IsEmpty();

        float W = 1.0f;
        if (bIsBossReward)
        {
            if (Def.Tier == EZMRogueUpgradeTier::Epic) W = bBal ? 2.2f : 2.6f;
            else if (Def.Tier == EZMRogueUpgradeTier::Rare) W = bBal ? 2.f : 2.2f;
            else W = bBal ? .55f : .35f;
        }
        else
        {
            if (CurrentRoom <= 2 && Def.bIsCurse) W = 0.32f;
            else if (CurrentRoom <= 2 && Def.Tier == EZMRogueUpgradeTier::Common) W = 1.45f;
        }

        // Doc 26 §05 weighting: primary archetype x3, active synergy x1.5 (take highest multiplier)
        float DirMult = 1.0f;
        if (PrimaryArchetype != EZMRogueArchetype::None && Def.Archetype == PrimaryArchetype) DirMult = FMath::Max(DirMult, bBal ? 2.5f : 3.0f);
        if (bHasSyn) DirMult = FMath::Max(DirMult, 1.5f);
        if (Def.bIsEvolution) DirMult = FMath::Max(DirMult, 3.5f);
        Cand.Weight = W * DirMult * (bBal ? ZMBal01::RepeatWeight(Stacks) : 1.f);

        if (Def.bIsEvolution) EligibleEvolutionIndices.Add(Pool.Num());
        Pool.Add(MoveTemp(Cand));
    }

    TArray<FZMRogueDraftChoice> Picks;
    int32 CursesPicked = 0;
    const int32 MaxCurses = bIsBossReward ? 2 : 1;

    // Pre-Boss guarantee: if next room is a Boss room (4/9/14...) and an evolution is eligible, offer 1!
    const bool bPreBoss = bIsRoomClear && ((CurrentRoom + 1) % 5 == 0);
    if (bPreBoss && !EligibleEvolutionIndices.IsEmpty() && Picks.Num() < Count)
    {
        const int32 EvoPoolIdx = EligibleEvolutionIndices[Rng.RandRange(0, EligibleEvolutionIndices.Num() - 1)];
        const FWeightedCandidate Picked = Pool[EvoPoolIdx];
        Pool.RemoveAt(EvoPoolIdx);

        FZMRogueDraftChoice Choice;
        Choice.Def = bBal ? DescribeForBal01(*Picked.Def,Picked.ExistingStacks) : *Picked.Def;
        Choice.SynergySourceName = Picked.SynergySource;
        Choice.NextStackLevel = Picked.ExistingStacks + 1;
        Choice.bIsRoomClear = bIsRoomClear;
        Picks.Add(MoveTemp(Choice));
        if (bBal && Picked.Def->bIsCurse) ++CursesPicked;
    }

    while (Picks.Num() < Count && !Pool.IsEmpty())
    {
        // Reserve the final slot for a universal/cross-archetype card ONLY when drawing >= 2 cards
        // and earlier slots already include the primary archetype (fixes Count == 1 bug).
        bool bHasPrimaryAlready = false;
        for (const FZMRogueDraftChoice& Prev : Picks)
        {
            if (Prev.Def.Archetype == PrimaryArchetype) { bHasPrimaryAlready = true; break; }
        }
        const bool bPreferCrossSlot = (Count >= 2 && Picks.Num() == Count - 1 && PrimaryArchetype != EZMRogueArchetype::None && bHasPrimaryAlready);
        bool bForcePrimary = false;
        if (bBal && !bHasPrimaryAlready && PrimaryArchetype != EZMRogueArchetype::None)
        {
            for (const auto& C : Pool)
                if (C.Def->Archetype == PrimaryArchetype && (!C.Def->bIsCurse || CursesPicked < MaxCurses)) { bForcePrimary = true; break; }
        }
        auto ShouldSkip = [&](const FWeightedCandidate& C, bool bStrictCross)
        {
            if (C.Def->bIsCurse && CursesPicked >= MaxCurses && Pool.Num() > (Count - Picks.Num() + 1)) return true;
            if (bForcePrimary && C.Def->Archetype != PrimaryArchetype) return true;
            if (bStrictCross && C.Def->Archetype == PrimaryArchetype) return true;
            return false;
        };

        float TotalW = 0.f;
        bool bUseCross = bPreferCrossSlot;
        for (const FWeightedCandidate& C : Pool) if (!ShouldSkip(C, bUseCross)) TotalW += C.Weight;
        if (TotalW <= 0.f && bUseCross)
        {
            bUseCross = false;
            for (const FWeightedCandidate& C : Pool) if (!ShouldSkip(C, false)) TotalW += C.Weight;
        }
        const bool bIgnoreFilters = (TotalW <= 0.f);
        if (bIgnoreFilters)
        {
            for (const FWeightedCandidate& C : Pool) TotalW += C.Weight;
        }

        float Roll = Rng.FRandRange(0.f, TotalW);
        int32 ChosenIdx = 0;
        for (int32 I = 0; I < Pool.Num(); ++I)
        {
            if (!bIgnoreFilters && ShouldSkip(Pool[I], bUseCross)) continue;
            Roll -= Pool[I].Weight;
            if (Roll <= 0.f) { ChosenIdx = I; break; }
        }

        const FWeightedCandidate Picked = Pool[ChosenIdx];
        Pool.RemoveAt(ChosenIdx);

        FZMRogueDraftChoice Choice;
        Choice.Def = bBal ? DescribeForBal01(*Picked.Def,Picked.ExistingStacks) : *Picked.Def;
        Choice.SynergySourceName = Picked.SynergySource;
        Choice.NextStackLevel = Picked.ExistingStacks + 1;
        Choice.bIsRoomClear = bIsRoomClear;
        Picks.Add(MoveTemp(Choice));

        if (Picked.Def->bIsCurse) ++CursesPicked;
    }

    for (const FZMRogueUpgradeDef& FB : GetFallbackPool())
    {
        if (Picks.Num() >= Count) break;
        bool bAlreadyIn = false;
        for (const FZMRogueDraftChoice& P : Picks) if (P.Def.Id == FB.Id) { bAlreadyIn = true; break; }
        if (!bAlreadyIn)
        {
            int32 Stacks = 0;
            for (const FZMRogueOwnedUpgrade& O : Owned) if (O.Id == FB.Id) { Stacks = O.Stacks; break; }
            FZMRogueDraftChoice Choice;
            Choice.Def = FB;
            Choice.NextStackLevel = Stacks + 1;
            Choice.bIsRoomClear = bIsRoomClear;
            Picks.Add(MoveTemp(Choice));
        }
    }
    return Picks;
}

bool FZMRogueUpgradeCatalog::CanApplyUpgrade(FName UpgradeId, const TArray<FZMRogueOwnedUpgrade>& Owned, const FSlimeBuildStats* CurrentStats)
{
    const FZMRogueUpgradeDef* Def = FindById(UpgradeId);
    if (!Def) return false;
    if (Def->MaxStacks > 0)
    {
        const int32 Existing = GetOwnedStacks(Owned, Def->Id);
        if (Existing >= Def->MaxStacks) return false;
    }
    if (CurrentStats && CurrentStats->bBal01V01Active)
    {
        const auto& B = *CurrentStats;
        if (UpgradeId==TEXT("all_split") && B.AllStepSplitCount>=7) return false;
        if (UpgradeId==TEXT("rapid_gland") && B.FireRateMultiplier>=8.f) return false;
        if (UpgradeId==TEXT("dense_gel") && B.CastFlatDamageBonus>=120.f && B.CastDamageBonusPct>=6.f) return false;
        if (UpgradeId==TEXT("hyper_pressure") && B.CastDamageBonusPct>=6.f && B.ProjectileSpeedMultiplier>=2.8f && B.ProjectileRangeMultiplier>=2.3f) return false;
        if (UpgradeId==TEXT("crystal_crit") && B.CritChance>=.70f && B.CritDamageMultiplier>=2.5f) return false;
        if (UpgradeId==TEXT("heavy_split") && B.GetShotCountForStep(true)>=11 && B.HeavyDamageBonusPct>=3.f) return false;
    }
    return true;
}

TOptional<FZMRogueDraftChoice> FZMRogueUpgradeCatalog::RollShopCard(
    int32 CurrentRoom,
    const TArray<FZMRogueOwnedUpgrade>& Owned,
    ESlimeMimicCore ActiveCore,
    FRandomStream& Rng,
    EZMRogueArchetype PrimaryArchetype,
    FName OpeningResonanceId, const FSlimeBuildStats* CurrentStats)
{
    const bool bBal = CurrentStats && CurrentStats->bBal01V01Active;
    struct FShopCand
    {
        const FZMRogueUpgradeDef* Def = nullptr;
        FString SynergySource;
        int32 ExistingStacks = 0;
        float Weight = 1.f;
    };

    TArray<FShopCand> PrimaryBucket;
    TArray<FShopCand> UniversalBucket;
    TArray<FShopCand> CrossBucket;

    for (const FZMRogueUpgradeDef& Def : GetMainPool())
    {
        const int32 Existing = GetOwnedStacks(Owned, Def.Id);
        if (Def.MaxStacks > 0 && Existing >= Def.MaxStacks) continue;
        if (bBal && !CanApplyUpgrade(Def.Id,Owned,CurrentStats)) continue;
        if (!ArePrerequisitesMet(Def, Owned, OpeningResonanceId)) continue;

        FShopCand C;
        C.Def = &Def;
        C.ExistingStacks = Existing;
        C.SynergySource = FindSynergySource(Def, Owned, ActiveCore);

        float W = (Def.Tier == EZMRogueUpgradeTier::Rare) ? 1.35f
            : ((Def.Tier == EZMRogueUpgradeTier::Epic) ? 0.95f : 1.0f);
        if (Def.bIsEvolution) W = 2.2f;
        if (!C.SynergySource.IsEmpty()) W *= 1.4f;
        if (Existing > 0) W *= bBal ? ZMBal01::RepeatWeight(Existing) : .72f;
        C.Weight = FMath::Max(0.1f, W);

        if (PrimaryArchetype != EZMRogueArchetype::None && Def.Archetype == PrimaryArchetype)
        {
            PrimaryBucket.Add(MoveTemp(C));
        }
        else if (Def.Archetype == EZMRogueArchetype::None)
        {
            UniversalBucket.Add(MoveTemp(C));
        }
        else
        {
            CrossBucket.Add(MoveTemp(C));
        }
    }

    auto PickFromBucket = [&Rng,bBal](const TArray<FShopCand>& Bucket) -> TOptional<FZMRogueDraftChoice>
    {
        if (Bucket.IsEmpty()) return {};
        float TotalW = 0.f;
        for (const FShopCand& C : Bucket) TotalW += C.Weight;
        float Roll = Rng.FRandRange(0.f, TotalW);
        int32 Idx = 0;
        for (int32 I = 0; I < Bucket.Num(); ++I)
        {
            Roll -= Bucket[I].Weight;
            if (Roll <= 0.f) { Idx = I; break; }
        }
        const FShopCand& Picked = Bucket[Idx];
        FZMRogueDraftChoice Choice;
        Choice.Def = bBal ? DescribeForBal01(*Picked.Def,Picked.ExistingStacks) : *Picked.Def;
        Choice.SynergySourceName = Picked.SynergySource;
        Choice.NextStackLevel = Picked.ExistingStacks + 1;
        Choice.bIsRoomClear = false;
        return Choice;
    };

    // Dedicated shop strategy: 70% Primary / 20% Universal / 10% Cross-Archetype
    const float R = Rng.FRand();
    const TArray<FShopCand>* Order[3];
    if (PrimaryArchetype == EZMRogueArchetype::None)
    {
        Order[0] = &UniversalBucket;
        Order[1] = &CrossBucket;
        Order[2] = &PrimaryBucket;
    }
    else if (R < 0.70f)
    {
        Order[0] = &PrimaryBucket;
        Order[1] = &UniversalBucket;
        Order[2] = &CrossBucket;
    }
    else if (R < 0.90f)
    {
        Order[0] = &UniversalBucket;
        Order[1] = &PrimaryBucket;
        Order[2] = &CrossBucket;
    }
    else
    {
        Order[0] = &CrossBucket;
        Order[1] = &PrimaryBucket;
        Order[2] = &UniversalBucket;
    }

    for (const TArray<FShopCand>* B : Order)
    {
        if (TOptional<FZMRogueDraftChoice> Res = PickFromBucket(*B))
        {
            return Res;
        }
    }

    // Fallback pool if every main-pool card is maxed
    const TArray<FZMRogueUpgradeDef>& Fallbacks = GetFallbackPool();
    if (!Fallbacks.IsEmpty())
    {
        const FZMRogueUpgradeDef& Fb = Fallbacks[Rng.RandRange(0, Fallbacks.Num() - 1)];
        FZMRogueDraftChoice Choice;
        Choice.Def = Fb;
        Choice.NextStackLevel = GetOwnedStacks(Owned, Fb.Id) + 1;
        Choice.bIsRoomClear = false;
        return Choice;
    }
    return {};
}

bool FZMRogueUpgradeCatalog::ApplyUpgrade(
    FName UpgradeId,
    FSlimeBuildStats& B,
    AZMPlayerCharacter* Player,
    TArray<FZMRogueOwnedUpgrade>& InOutOwned)
{
    if (!CanApplyUpgrade(UpgradeId, InOutOwned, &B)) return false;
    const bool bBal = B.bBal01V01Active;
    const float W = bBal ? ZMBal01::StackWeight(GetOwnedStacks(InOutOwned,UpgradeId)) : 1.f;
    const FZMRogueUpgradeDef* Def = FindById(UpgradeId);
    if (!Def) return false;

    // --- V0.20.0 Core Combat Forms ---
    if (UpgradeId == TEXT("form_barrage"))
    {
        B.AttackForm = ESlimeAttackForm::BarrageShot;
        B.AllStepSplitCount = FMath::Max(B.AllStepSplitCount, 3);
        B.SplitFanAngleDeg = 28.f;
        AddFireRateWithOverflow(B, 0.20f);
    }
    else if (UpgradeId == TEXT("form_ink_turf"))
    {
        B.AttackForm = ESlimeAttackForm::InkSplatter;
        B.TurfRadiusMultiplier += 0.15f;
    }
    else if (UpgradeId == TEXT("form_maw_devour"))
    {
        B.AttackForm = ESlimeAttackForm::MawDevour;
        B.bAutoDevourAura = true;
        B.AutoDevourRadiusCm = FMath::Max(B.AutoDevourRadiusCm, 125.f);
        B.DevourHealthPctBonus += 0.10f;
        B.LungeChargeSpeedMultiplier += 0.35f;
        B.LungeCooldownMultiplier = FMath::Max(0.35f, B.LungeCooldownMultiplier - 0.30f);
        B.LungeRadiusMultiplier += 0.25f;
    }
    // --- Opening Core Resonances ---
    else if (UpgradeId == TEXT("res_split_gland"))
    {
        B.AllStepSplitCount = FMath::Max(B.AllStepSplitCount, 3);
        B.SplitFanAngleDeg = 28.f;
    }
    else if (UpgradeId == TEXT("res_rapid_pierce"))
    {
        AddFireRateWithOverflow(B, 0.35f);
        B.ProjectilePierceCount += 1;
    }
    else if (UpgradeId == TEXT("res_gluttony"))
    {
        B.bAutoDevourAura = true;
        B.AutoDevourRadiusCm = FMath::Max(B.AutoDevourRadiusCm, 118.f);
        B.DevourHealthPctBonus += 0.10f;
    }
    else if (UpgradeId == TEXT("res_quake_maw"))
    {
        B.DevourShockwaveRadiusCm = FMath::Max(B.DevourShockwaveRadiusCm, 220.f);
        B.DevourShockwaveDamage = FMath::Max(B.DevourShockwaveDamage, 28.f);
        B.LungeRadiusMultiplier += 0.25f;
    }
    else if (UpgradeId == TEXT("res_barbed_thread"))
    {
        B.RecallSliceWidthBonusCm += 26.f;
        B.RecallPullImpulse += 220.f;
        B.RecallDamageMultiplier += 0.25f;
    }
    else if (UpgradeId == TEXT("res_tidal_recall"))
    {
        B.AutoRecallIntervalSeconds = 2.4f;
        B.AutoRecallBlobThreshold = 4;
        B.MaxActiveBlobs += 4;
    }
    else if (UpgradeId == TEXT("res_acid_tide"))
    {
        B.SlideAcidDurationSeconds = FMath::Max(B.SlideAcidDurationSeconds, 1.5f);
        B.SlideAcidDamagePerTick = FMath::Max(B.SlideAcidDamagePerTick, 16.f);
        B.SlideAcidWidthCm = FMath::Max(B.SlideAcidWidthCm, 84.f);
        B.PuddleDamageMultiplier += 0.50f;
        B.PuddleCooldownMultiplier = FMath::Max(0.35f, B.PuddleCooldownMultiplier - 0.18f);
    }
    else if (UpgradeId == TEXT("res_wave_cutter"))
    {
        B.SlideWaveBladePairs += 1;
        B.SlideWaveBladeDamage = FMath::Max(B.SlideWaveBladeDamage, 28.f);
        B.PuddleCooldownMultiplier = FMath::Max(0.35f, B.PuddleCooldownMultiplier - 0.20f);
    }
    // --- New Mechanism Cards ---
    else if (UpgradeId == TEXT("all_split"))
    {
        B.AllStepSplitCount = FMath::Min(7, B.AllStepSplitCount + (bBal ? 1 : 2));
        B.SplitFanAngleDeg = 36.f;
    }
    else if (UpgradeId == TEXT("acid_pierce"))
    {
        B.ProjectilePierceCount += 1;
        B.CastDamageBonusPct += 0.14f;
    }
    else if (UpgradeId == TEXT("kill_burst"))
    {
        B.KillExplodeRadiusCm = (B.KillExplodeRadiusCm <= 1.f) ? 180.f : (B.KillExplodeRadiusCm + 35.f);
        B.KillExplodeDamage = (B.KillExplodeDamage <= 1.f) ? 22.f : (B.KillExplodeDamage + 14.f);
    }
    else if (UpgradeId == TEXT("wall_ricochet"))
    {
        B.WallBounces += 1;
        B.ProjectileRangeMultiplier += 0.18f;
    }
    else if (UpgradeId == TEXT("acid_wide"))
    {
        B.SlideAcidDurationSeconds = (B.SlideAcidDurationSeconds <= 0.1f) ? 1.5f : (B.SlideAcidDurationSeconds + 0.5f);
        B.SlideAcidDamagePerTick = (B.SlideAcidDamagePerTick <= 0.1f) ? 16.f : (B.SlideAcidDamagePerTick + 12.f);
        B.SlideAcidWidthCm += 22.f;
        B.TurfRadiusMultiplier += 0.22f;
        B.TurfDamageMultiplier += 0.28f;
        B.TurfDurationBonusSeconds += 2.0f;
    }
    else if (UpgradeId == TEXT("wave_surge"))
    {
        B.SlideWaveBladePairs += 1;
        B.PuddleDamageMultiplier += 0.40f;
        B.PuddleCooldownMultiplier = FMath::Max(0.35f, B.PuddleCooldownMultiplier - 0.15f);
    }
    else if (UpgradeId == TEXT("maw_pulse"))
    {
        B.bAutoDevourAura = true;
        B.AutoDevourRadiusCm = (B.AutoDevourRadiusCm <= 1.f) ? 110.f : (B.AutoDevourRadiusCm + 30.f);
        B.DevourShockwaveRadiusCm = (B.DevourShockwaveRadiusCm <= 1.f) ? 200.f : (B.DevourShockwaveRadiusCm + 45.f);
        B.DevourShockwaveDamage = (B.DevourShockwaveDamage <= 1.f) ? 24.f : (B.DevourShockwaveDamage + 18.f);
    }
    else if (UpgradeId == TEXT("recall_vortex"))
    {
        B.RecallSliceWidthBonusCm += 24.f;
        B.RecallPullImpulse += 180.f;
        B.RecallDamageMultiplier += 0.22f;
    }
    // --- Evolutions ---
    else if (UpgradeId == TEXT("evo_directed_shards"))
    {
        B.bEvoDirectedShards = true;
        B.KillSplitShardCount = FMath::Max(B.KillSplitShardCount, 2);
        B.KillExplodeDamage += 16.f;
    }
    else if (UpgradeId == TEXT("evo_pierce_garrote"))
    {
        B.bEvoPierceGarrote = true;
        B.RecallDamageMultiplier += 0.40f;
        B.ProjectilePierceCount += 1;
    }
    else if (UpgradeId == TEXT("evo_glutton_nova"))
    {
        B.bAutoDevourAura = true;
        B.AutoDevourRadiusCm = FMath::Max(B.AutoDevourRadiusCm, 155.f);
        B.DevourShockwaveRadiusCm = FMath::Max(B.DevourShockwaveRadiusCm, 280.f);
        B.DevourShockwaveDamage = FMath::Max(B.DevourShockwaveDamage, 44.f);
        B.DevourHealthPctBonus += 0.10f;
    }
    else if (UpgradeId == TEXT("evo_acid_storm"))
    {
        B.SlideAcidDurationSeconds += 0.8f;
        B.SlideAcidDamagePerTick += 24.f;
        B.SlideWaveBladePairs += 1;
        B.PuddleCooldownMultiplier = FMath::Max(0.35f, B.PuddleCooldownMultiplier - 0.20f);
    }
    // --- V8.0 Existing Cards ---
    else if (UpgradeId == TEXT("dense_gel"))        { B.CastFlatDamageBonus += (bBal ? 2.f*W : 5.f); B.CastDamageBonusPct += (bBal ? .10f*W : .16f); }
    else if (UpgradeId == TEXT("hyper_pressure"))   { B.CastDamageBonusPct += (bBal ? .26f*W : .38f); B.ProjectileSpeedMultiplier += .22f*W; B.ProjectileRangeMultiplier += .16f*W; }
    else if (UpgradeId == TEXT("crystal_crit"))     { B.CritChance += (bBal ? .10f*W : .16f); B.CritDamageMultiplier += (bBal ? .20f*W : .30f); }
    else if (UpgradeId == TEXT("rapid_gland"))      { AddFireRateWithOverflow(B, bBal ? .18f*W : .25f); }
    else if (UpgradeId == TEXT("heavy_split"))      { B.HeavySplitCount += bBal ? 1 : 2; B.HeavyDamageBonusPct += (bBal ? .13f*W : .18f); }
    else if (UpgradeId == TEXT("ricochet_glob"))    { B.ProjectileBounces += 1; B.BounceDamageBonusPct += 0.18f; }
    else if (UpgradeId == TEXT("blob_capacity"))    { B.MaxActiveBlobs += 4; }
    else if (UpgradeId == TEXT("garrote_master"))   { B.ShredThreshold = FMath::Max(2, B.ShredThreshold - 1); B.ShredBonusMultiplier += 0.35f; }
    else if (UpgradeId == TEXT("violent_snap"))     { B.RecallDamageMultiplier += 0.30f; B.RecallSpeedMultiplier += 0.22f; }
    else if (UpgradeId == TEXT("sticky_stun"))      { B.RecallStunSeconds += 0.65f; }
    else if (UpgradeId == TEXT("siphon_recall"))    { B.RecallHealPerBlob += 2.f; B.RecallCooldownMultiplier = FMath::Max(0.35f, B.RecallCooldownMultiplier - 0.15f); }
    else if (UpgradeId == TEXT("rip_nova"))         { B.RipExplodeRadiusCm = (B.RipExplodeRadiusCm <= 1.f) ? 140.f : (B.RipExplodeRadiusCm + 45.f); }
    else if (UpgradeId == TEXT("spring_coil"))      { B.LungeChargeSpeedMultiplier += 0.45f; B.LungeDamageBonusPct += 0.28f; B.LungeCooldownMultiplier = FMath::Max(0.35f, B.LungeCooldownMultiplier - 0.16f); }
    else if (UpgradeId == TEXT("abyss_maw"))        { B.LungeRadiusMultiplier += 0.25f; B.DevourHealthPctBonus += 0.08f; B.DevourThresholdBonus += 25.f; B.bDevourCanEatHeavy = true; }
    else if (UpgradeId == TEXT("digest_regen"))     { B.DevourHealBonus += 8.f; B.DevourVolumeMultiplier += 0.35f; }
    else if (UpgradeId == TEXT("aftershock_blobs")) { B.LungeRingBlobCount += 4; }
    else if (UpgradeId == TEXT("gel_carapace"))
    {
        B.BonusMaxHealth += 25.f;
        B.InvulnBonusSeconds += 0.18f;
        if (Player) { Player->SyncHealthBounds(); Player->HealPlayer(25.f); }
    }
    else if (UpgradeId == TEXT("viscous_barrier"))
    {
        B.ShieldPerTrigger += 18.f;
        if (Player) Player->AddShield(18.f);
    }
    else if (UpgradeId == TEXT("curse_acid_core"))  { B.CastFlatDamageBonus += (bBal ? 4.f*W : 10.f); B.CritChance += (bBal ? .10f*W : .14f); B.DamageTakenMultiplier += 0.18f; B.CurseCount += 1; }
    else if (UpgradeId == TEXT("curse_titan"))
    {
        B.VolumeDamagePerUnit += (bBal ? .10f*W : .28f);
        B.DamageTakenMultiplier += 0.10f;
        B.CurseCount += 1;
        if (Player && Player->GetSlimeVolumeControl())
        {
            Player->GetSlimeVolumeControl()->AddPermanentVolume(.35f*W);
        }
    }
    else if (UpgradeId == TEXT("curse_overdrive"))  { AddFireRateWithOverflow(B, bBal ? .30f*W : .45f); B.CastDamageBonusPct += .25f*W; B.MaxActiveBlobs += 4; B.MassCostMultiplier += 0.45f; B.CurseCount += 1; }
    else if (UpgradeId == TEXT("curse_dragonblood"))
    {
        B.RecallDamageMultiplier += 0.50f;
        B.RecallBurnDps += 22.f;
        B.MaxHealthMultiplier = FMath::Max(0.55f, B.MaxHealthMultiplier - 0.18f);
        B.CurseCount += 1;
        if (Player) Player->SyncHealthBounds();
    }
    else if (UpgradeId == TEXT("item_arc_gel"))         { B.ArcGelStacks += 1; }
    else if (UpgradeId == TEXT("item_spore_pop"))       { B.SporePopStacks += 1; }
    else if (UpgradeId == TEXT("item_prism_shrapnel"))  { B.PrismShrapnelStacks += 1; B.CritChance += 0.08f; }
    else if (UpgradeId == TEXT("item_plague_coat"))     { B.PlagueCoatStacks += 1; }
    else if (UpgradeId == TEXT("core_maw_barrage"))     { B.MawBarrageStacks += 1; }
    else if (UpgradeId == TEXT("core_ink_detonator"))   { B.InkDetonatorStacks += 1; }
    else if (UpgradeId == TEXT("core_whip_waves"))      { B.WhipWaveStacks += 1; }
    else if (UpgradeId == TEXT("core_turf_glutton"))    { B.TurfGluttonStacks += 1; }
    else if (UpgradeId == TEXT("core_dash_nova"))
    {
        if (B.DashNovaStacks == 0) B.MaxDashCharges = FMath::Min(4, B.MaxDashCharges + 1);
        B.DashNovaStacks += 1;
        if (Player) Player->GrantDashCharge(1);
    }
    else if (UpgradeId == TEXT("item_crit_dash"))       { B.CritDashStacks += 1; }
    else if (UpgradeId == TEXT("item_frenzy_kill"))     { B.FrenzyKillStacks += 1; }
    else if (UpgradeId == TEXT("item_gel_capacitor"))   { B.OverhealShieldStacks += 1; }
    else if (UpgradeId == TEXT("endless_gel_dmg"))    { B.CastFlatDamageBonus += 5.f; B.CastDamageBonusPct += 0.15f; }
    else if (UpgradeId == TEXT("endless_recall_dmg")) { B.RecallDamageMultiplier += 0.25f; if (Player) Player->HealPlayer(25.f); }
    else if (UpgradeId == TEXT("endless_vitality"))   { B.BonusMaxHealth += 18.f; if (Player) { Player->SyncHealthBounds(); Player->HealPlayer(35.f); } }
    else return false;

    ClampBuildStats(B);
    if (Player) Player->SyncHealthBounds();

    const auto AppliedDef = bBal ? DescribeForBal01(*Def,GetOwnedStacks(InOutOwned,UpgradeId)) : *Def;
    const auto AppliedSummary = AppliedDef.ShortNegDesc.IsEmpty() ? AppliedDef.ShortDesc
        : FString::Printf(TEXT("%s · %s"),*AppliedDef.ShortDesc,*AppliedDef.ShortNegDesc);
    for (FZMRogueOwnedUpgrade& O : InOutOwned)
    {
        if (O.Id == Def->Id)
        {
            O.Stacks += 1;
            if (bBal && AppliedDef.ShortDesc != Def->ShortDesc)
                O.SummaryDesc=FString::Printf(TEXT("最近实验层：%s"),*AppliedSummary);
            else if (O.SummaryDesc.StartsWith(TEXT("最近实验层：")))
                O.SummaryDesc=FString::Printf(TEXT("最近层：%s"),*AppliedSummary);
            return true;
        }
    }

    FZMRogueOwnedUpgrade NewEntry;
    NewEntry.Id = Def->Id;
    NewEntry.Name = Def->Name;
    NewEntry.Tier = Def->Tier;
    NewEntry.bIsCurse = Def->bIsCurse;
    NewEntry.Stacks = 1;
    NewEntry.SummaryDesc = bBal && AppliedDef.ShortDesc != Def->ShortDesc
        ? FString::Printf(TEXT("最近实验层：%s"),*AppliedSummary) : AppliedSummary;
    InOutOwned.Add(MoveTemp(NewEntry));
    return true;
}
