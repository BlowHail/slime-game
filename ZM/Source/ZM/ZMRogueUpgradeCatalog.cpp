#include "ZMRogueUpgradeCatalog.h"

#include "SlimeVolumeComponent.h"
#include "ZMPlayerCharacter.h"

namespace
{
    static void AddFireRateWithOverflow(FSlimeBuildStats& Build, float Delta)
    {
        // FireRateMultiplier starts at 1.0 and hard-caps effectively at 4.5x in GetEffectiveFireRateMultiplier;
        // excess automatically converts via GetFireRateOverflowDamagePct() in FSlimeBuildStats!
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
        B.HeavySplitCount = FMath::Clamp(B.HeavySplitCount, 1, 11);
        B.ProjectileBounces = FMath::Clamp(B.ProjectileBounces, 0, 5);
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

        B.LungeChargeSpeedMultiplier = FMath::Clamp(B.LungeChargeSpeedMultiplier, 0.5f, 3.2f);
        B.LungeCooldownMultiplier = FMath::Clamp(B.LungeCooldownMultiplier, 0.35f, 2.0f);
        B.LungeRadiusMultiplier = FMath::Clamp(B.LungeRadiusMultiplier, 0.5f, 2.1f);
        B.LungeDamageBonusPct = FMath::Clamp(B.LungeDamageBonusPct, 0.f, 3.0f);
        B.DevourThresholdBonus = FMath::Clamp(B.DevourThresholdBonus, 0.f, 150.f);
        B.DevourHealthPctBonus = FMath::Clamp(B.DevourHealthPctBonus, 0.f, 0.45f);
        B.DevourHealBonus = FMath::Clamp(B.DevourHealBonus, 0.f, 50.f);
        B.DevourVolumeMultiplier = FMath::Clamp(B.DevourVolumeMultiplier, 0.5f, 2.8f);
        B.LungeRingBlobCount = FMath::Clamp(B.LungeRingBlobCount, 0, 12);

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
        int32 MaxStacks)
    {
        FZMRogueUpgradeDef D;
        D.Id = Id;
        D.Category = Cat;
        D.CategoryLabel = CatLabel;
        D.Tier = Tier;
        D.bIsCurse = bCurse;
        D.bIsFallback = bFallback;
        D.Name = Name;
        D.ShortDesc = ShortDesc;
        D.ShortNegDesc = ShortNeg;
        D.DetailedPosDesc = DetailPos;
        D.DetailedNegDesc = DetailNeg;
        for (const TCHAR* Tag : Synergies)
        {
            D.SynergyTags.Add(FName(Tag));
        }
        D.MaxStacks = MaxStacks;
        return D;
    }
}

const TArray<FZMRogueUpgradeDef>& FZMRogueUpgradeCatalog::GetMainPool()
{
    static TArray<FZMRogueUpgradeDef> Pool;
    if (Pool.IsEmpty())
    {
        // 1. Direct Cast / Crit / Barrage (6 cards)
        Pool.Add(MakeDef(
            TEXT("dense_gel"), EZMRogueUpgradeCategory::Cast, TEXT("子弹直伤"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("致密酸胶"),
            TEXT("子弹基础伤 +5 · 子弹伤 +16%"), TEXT(""),
            TEXT("甩胶子弹基础伤害 +5，且所有甩胶直伤 +16%（同步惠及扑砸与破滩突刺）。"), TEXT(""),
            {TEXT("rapid_gland"), TEXT("crystal_crit"), TEXT("heavy_split"), TEXT("curse_acid_core")}, 7));

        Pool.Add(MakeDef(
            TEXT("hyper_pressure"), EZMRogueUpgradeCategory::Cast, TEXT("子弹直伤"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("超压喷射"),
            TEXT("子弹伤 +38% · 弹速 +22% · 射程 +16%"), TEXT(""),
            TEXT("甩胶子弹伤害 +38%（加算），同时提升 22% 弹速与 16% 射程，中远距高压狙杀核心。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("crystal_crit"), TEXT("ricochet_glob")}, 4));

        Pool.Add(MakeDef(
            TEXT("crystal_crit"), EZMRogueUpgradeCategory::Cast, TEXT("暴击专精"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("晶核穿刺"),
            TEXT("暴击率 +16% · 暴击伤 +30%"), TEXT(""),
            TEXT("所有甩胶子弹与回抽切割获得 +16% 暴击率（上限 85%）与 +30% 暴击伤害倍率（上限 340%）。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("hyper_pressure"), TEXT("rapid_gland"), TEXT("curse_acid_core")}, 5));

        Pool.Add(MakeDef(
            TEXT("rapid_gland"), EZMRogueUpgradeCategory::Cast, TEXT("射速 / 弹幕"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("高压喷腺"),
            TEXT("射速 +25%（上限 4.5x）"), TEXT(""),
            TEXT("甩胶射速 +25%（加算，最高 4.5x；溢出部分自动转为子弹增伤），手感丝滑不鬼畜。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("heavy_split"), TEXT("curse_overdrive"), TEXT("ricochet_glob")}, 6));

        Pool.Add(MakeDef(
            TEXT("heavy_split"), EZMRogueUpgradeCategory::Cast, TEXT("射速 / 弹幕"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("三段裂变"),
            TEXT("第3段 +2 分裂弹 · 重甩伤 +18%"), TEXT(""),
            TEXT("连射第 3 段重甩额外分裂出 +2 团黏液（上限 11 团）且重甩伤害 +18%，爆发与铺胶兼得。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("blob_capacity"), TEXT("rapid_gland"), TEXT("garrote_master")}, 5));

        Pool.Add(MakeDef(
            TEXT("ricochet_glob"), EZMRogueUpgradeCategory::Cast, TEXT("射速 / 弹幕"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("弹射胶核"),
            TEXT("命中弹跳 +1 次 · 弹跳伤 +18%"), TEXT(""),
            TEXT("子弹命中敌人后向附近目标弹跳 +1 次（上限 5 跳），且每次弹跳后伤害提升 +18%。"), TEXT(""),
            {TEXT("dense_gel"), TEXT("hyper_pressure"), TEXT("rip_nova"), TEXT("rapid_gland")}, 5));

        // 2. Violent Recall / Garrote (6 cards)
        Pool.Add(MakeDef(
            TEXT("blob_capacity"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("扩容质囊"),
            TEXT("黏液上限 +4（最高 36）"), TEXT(""),
            TEXT("场上最大外放黏液数 +4 团（上限 36 团），可铺设更密集的地面回抽丝网。"), TEXT(""),
            {TEXT("heavy_split"), TEXT("garrote_master"), TEXT("siphon_recall"), TEXT("aftershock_blobs")}, 6));

        Pool.Add(MakeDef(
            TEXT("garrote_master"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("绝命绞丝"),
            TEXT("绞杀 3→2 条 · 爆发 +35%"), TEXT(""),
            TEXT("「绞杀破甲」所需穿过条数降为 2 条（原 3 条），绞杀爆发倍率 +35%。"), TEXT(""),
            {TEXT("heavy_split"), TEXT("blob_capacity"), TEXT("violent_snap"), TEXT("mimic:pickaxe")}, 3));

        Pool.Add(MakeDef(
            TEXT("violent_snap"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("暴力抽吸"),
            TEXT("回抽伤 +30% · 回抽速 +22%"), TEXT(""),
            TEXT("所有回抽穿体切割与撕脱伤害 +30%（加算），回抽速度 +22%（上限 2.8x）。"), TEXT(""),
            {TEXT("garrote_master"), TEXT("curse_dragonblood"), TEXT("mimic:pickaxe"), TEXT("mimic:spines")}, 6));

        Pool.Add(MakeDef(
            TEXT("sticky_stun"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("黏滞冻锁"),
            TEXT("回抽眩晕 +0.65s"), TEXT(""),
            TEXT("被回抽丝线穿透的敌人眩晕 0.65 秒（最多叠 3 层），可直接打断魔像蓄力冲撞。"), TEXT(""),
            {TEXT("siphon_recall"), TEXT("garrote_master"), TEXT("aftershock_blobs")}, 3));

        Pool.Add(MakeDef(
            TEXT("siphon_recall"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("回流虹吸"),
            TEXT("每团 +2 血 · 回抽 CD -15%"), TEXT(""),
            TEXT("每次按 E 抽回每团黏液额外回复 2 点生命，且回抽冷却 -15%（上限 -65%）。"), TEXT(""),
            {TEXT("blob_capacity"), TEXT("curse_overdrive"), TEXT("curse_dragonblood"), TEXT("mimic:spines")}, 4));

        Pool.Add(MakeDef(
            TEXT("rip_nova"), EZMRogueUpgradeCategory::Recall, TEXT("回抽收割"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("过载丝爆"),
            TEXT("撕脱触发范围液爆"), TEXT(""),
            TEXT("从敌人身上硬撕下黏液时，在目标位置触发范围液爆（伤害随回抽倍率成长）。"), TEXT(""),
            {TEXT("ricochet_glob"), TEXT("curse_dragonblood"), TEXT("garrote_master")}, 4));

        // 3. Hydro-Lunge / Devour / Survival (6 cards)
        Pool.Add(MakeDef(
            TEXT("spring_coil"), EZMRogueUpgradeCategory::Lunge, TEXT("扑砸 / 吞噬"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("瞬压弹簧"),
            TEXT("蓄力 +45% · 扑砸伤 +28% · CD -16%"), TEXT(""),
            TEXT("Q/右键扑砸蓄力速度 +45%、砸地伤害 +28%、冷却 -16%，高频贴脸重砸与位移。"), TEXT(""),
            {TEXT("abyss_maw"), TEXT("aftershock_blobs"), TEXT("curse_titan")}, 4));

        Pool.Add(MakeDef(
            TEXT("abyss_maw"), EZMRogueUpgradeCategory::Lunge, TEXT("扑砸 / 吞噬"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("巨口吞噬"),
            TEXT("范围 +25% · 吞噬线 +8%最大血 · 可吞魔像"), TEXT(""),
            TEXT("扑砸范围 +25%、直接吞噬斩杀线额外 +8% 目标最大生命（+25 固定值），可吞重甲魔像，后期依然强力！"), TEXT(""),
            {TEXT("digest_regen"), TEXT("curse_titan"), TEXT("spring_coil")}, 3));

        Pool.Add(MakeDef(
            TEXT("digest_regen"), EZMRogueUpgradeCategory::Lunge, TEXT("扑砸 / 吞噬"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("消化再生"),
            TEXT("吞噬 +8 血 · 晶核 +2 血 · 养分 +35%"), TEXT(""),
            TEXT("每次主动吞噬额外回复 8 生命，拾取晶核额外回复 2 生命。两者获得的养分均增加 35%（加算）。"), TEXT(""),
            {TEXT("abyss_maw"), TEXT("curse_titan")}, 4));

        Pool.Add(MakeDef(
            TEXT("aftershock_blobs"), EZMRogueUpgradeCategory::Lunge, TEXT("扑砸 / 吞噬"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("余震液环"),
            TEXT("落地炸出 4 团黏液"), TEXT(""),
            TEXT("扑砸落地瞬间向四周震出 4 团地面黏液，落地秒按 E 直接全场爆抽！"), TEXT(""),
            {TEXT("blob_capacity"), TEXT("garrote_master"), TEXT("spring_coil"), TEXT("mimic:spines")}, 3));

        Pool.Add(MakeDef(
            TEXT("gel_carapace"), EZMRogueUpgradeCategory::Lunge, TEXT("生存 / 韧性"), EZMRogueUpgradeTier::Common, false, false,
            TEXT("弹韧胶甲"),
            TEXT("生命上限 +25 · 立刻回 25 血 · 无敌帧 +0.18s"), TEXT(""),
            TEXT("凝胶外壳增厚：最大生命 +25 并立刻回复 25 生命，受击无敌时间延长 0.18 秒，对抗 Boss 高压连招核心生存卡。"), TEXT(""),
            {TEXT("viscous_barrier"), TEXT("curse_dragonblood"), TEXT("curse_acid_core")}, 5));

        Pool.Add(MakeDef(
            TEXT("viscous_barrier"), EZMRogueUpgradeCategory::Recall, TEXT("生存 / 护盾"), EZMRogueUpgradeTier::Rare, false, false,
            TEXT("粘性护膜"),
            TEXT("开房与回抽≥5团获得 +18 护盾"), TEXT(""),
            TEXT("进入新房或单次 E 键回抽至少 5 团黏液时，生成 18 点凝胶护盾（上限 50% 最大生命），优先抵消致命伤害。"), TEXT(""),
            {TEXT("gel_carapace"), TEXT("blob_capacity"), TEXT("siphon_recall"), TEXT("curse_dragonblood")}, 3));

        // 4. Epic Rejection Curses (4 cards — curse_parasite omitted per user instruction)
        Pool.Add(MakeDef(
            TEXT("curse_acid_core"), EZMRogueUpgradeCategory::Reject, TEXT("直伤 · 排异"), EZMRogueUpgradeTier::Epic, true, false,
            TEXT("强酸蚀核"),
            TEXT("子弹基础伤 +10 · 暴击率 +14%"), TEXT("代价：受伤 +18%"),
            TEXT("甩胶子弹获得强酸腐蚀质核：基础伤害 +10、暴击率 +14%，直伤射流终极质变！"),
            TEXT("排异代价：凝胶外壳变脆，受到敌人攻击时承受伤害 +18%。"),
            {TEXT("dense_gel"), TEXT("crystal_crit"), TEXT("hyper_pressure"), TEXT("rapid_gland")}, 3));

        Pool.Add(MakeDef(
            TEXT("curse_titan"), EZMRogueUpgradeCategory::Reject, TEXT("体积 · 排异"), EZMRogueUpgradeTier::Epic, true, false,
            TEXT("巨兽质核"),
            TEXT("每1体积 +28% 全局伤 · 体积 +0.35"), TEXT("代价：移速 -10%"),
            TEXT("当前每 1.0 活跃体积提供 +28% 全局伤害（软上限 +260%），且立刻获得 +0.35 体积。"),
            TEXT("排异代价：基础移动速度 -10%，更依赖 Shift 化滩与 Q 键扑砸走位。"),
            {TEXT("digest_regen"), TEXT("abyss_maw"), TEXT("spring_coil")}, 3));

        Pool.Add(MakeDef(
            TEXT("curse_overdrive"), EZMRogueUpgradeCategory::Reject, TEXT("弹幕 · 排异"), EZMRogueUpgradeTier::Epic, true, false,
            TEXT("狂暴分泌"),
            TEXT("射速 +45% · 子弹伤 +25% · 上限 +4"), TEXT("代价：外放耗质 +45%"),
            TEXT("甩胶射速 +45%（溢出转子弹伤）、子弹直伤 +25%、黏液上限 +4 团！"),
            TEXT("排异代价：外放质量消耗提高 45%，狂甩时本体会迅速缩水，必须勤按 E 回抽。"),
            {TEXT("dense_gel"), TEXT("heavy_split"), TEXT("siphon_recall"), TEXT("rapid_gland")}, 3));

        Pool.Add(MakeDef(
            TEXT("curse_dragonblood"), EZMRogueUpgradeCategory::Reject, TEXT("回抽 · 排异"), EZMRogueUpgradeTier::Epic, true, false,
            TEXT("龙血沸核"),
            TEXT("回抽 +50% 伤 · 附加 22/秒灼烧"), TEXT("代价：血上限 -18%"),
            TEXT("所有回抽伤害 +50%（加算），且回抽命中的敌人会被龙血灼烧（每秒 22 伤，持续 3 秒）。"),
            TEXT("排异代价：最大生命上限 -18%，高风险玻璃大炮构筑。"),
            {TEXT("violent_snap"), TEXT("garrote_master"), TEXT("rip_nova"), TEXT("siphon_recall")}, 3));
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
    for (const FZMRogueUpgradeDef& D : GetMainPool())
    {
        if (D.Id == UpgradeId) return &D;
    }
    for (const FZMRogueUpgradeDef& D : GetFallbackPool())
    {
        if (D.Id == UpgradeId) return &D;
    }
    return nullptr;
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
            if (CoreKey == TEXT("pickaxe") && ActiveCore == ESlimeMimicCore::PickaxeScythe)
            {
                return TEXT("矿镐断刃");
            }
            if (CoreKey == TEXT("spines") && ActiveCore == ESlimeMimicCore::CrystalSpines)
            {
                return TEXT("晶虫刺壳");
            }
        }
        else
        {
            for (const FZMRogueOwnedUpgrade& O : Owned)
            {
                if (O.Id == Tag)
                {
                    return O.Name;
                }
            }
        }
    }
    return FString();
}

TArray<FZMRogueDraftChoice> FZMRogueUpgradeCatalog::RollDraftChoices(
    int32 Count,
    int32 CurrentRoom,
    bool bIsBossReward,
    bool bIsRoomClear,
    const TArray<FZMRogueOwnedUpgrade>& Owned,
    ESlimeMimicCore ActiveCore,
    FRandomStream& Rng)
{
    struct FWeightedCandidate
    {
        const FZMRogueUpgradeDef* Def = nullptr;
        float Weight = 1.f;
        FString SynergySource;
        int32 ExistingStacks = 0;
    };

    TArray<FWeightedCandidate> Pool;
    for (const FZMRogueUpgradeDef& Def : GetMainPool())
    {
        int32 Stacks = 0;
        for (const FZMRogueOwnedUpgrade& O : Owned)
        {
            if (O.Id == Def.Id)
            {
                Stacks = O.Stacks;
                break;
            }
        }
        if (Def.MaxStacks > 0 && Stacks >= Def.MaxStacks) continue;

        FWeightedCandidate Cand;
        Cand.Def = &Def;
        Cand.ExistingStacks = Stacks;
        Cand.SynergySource = FindSynergySource(Def, Owned, ActiveCore);
        const bool bHasSyn = !Cand.SynergySource.IsEmpty();

        float W = 1.0f;
        if (bIsBossReward)
        {
            if (Def.Tier == EZMRogueUpgradeTier::Epic) W = 2.6f;
            else if (Def.Tier == EZMRogueUpgradeTier::Rare) W = 2.2f;
            else W = 0.35f;
            if (bHasSyn) W *= 1.6f;
        }
        else
        {
            if (CurrentRoom <= 2 && Def.Tier == EZMRogueUpgradeTier::Epic) W = 0.32f;
            else if (CurrentRoom <= 2 && Def.Tier == EZMRogueUpgradeTier::Common) W = 1.45f;
            if (bHasSyn) W *= 1.35f;
        }
        Cand.Weight = W;
        Pool.Add(MoveTemp(Cand));
    }

    TArray<FZMRogueDraftChoice> Picks;
    int32 CursesPicked = 0;
    const int32 MaxCurses = bIsBossReward ? 2 : 1;

    while (Picks.Num() < Count && !Pool.IsEmpty())
    {
        auto ShouldSkipCurse = [&](const FWeightedCandidate& C)
        {
            return C.Def->bIsCurse && CursesPicked >= MaxCurses && Pool.Num() > (Count - Picks.Num() + 1);
        };

        float TotalW = 0.f;
        for (const FWeightedCandidate& C : Pool)
        {
            if (!ShouldSkipCurse(C)) TotalW += C.Weight;
        }
        const bool bIgnoreCurseLimit = (TotalW <= 0.f);
        if (bIgnoreCurseLimit)
        {
            for (const FWeightedCandidate& C : Pool) TotalW += C.Weight;
        }

        float Roll = Rng.FRandRange(0.f, TotalW);
        int32 ChosenIdx = 0;
        for (int32 I = 0; I < Pool.Num(); ++I)
        {
            if (!bIgnoreCurseLimit && ShouldSkipCurse(Pool[I])) continue;
            Roll -= Pool[I].Weight;
            if (Roll <= 0.f)
            {
                ChosenIdx = I;
                break;
            }
        }

        const FWeightedCandidate Picked = Pool[ChosenIdx];
        Pool.RemoveAt(ChosenIdx);

        FZMRogueDraftChoice Choice;
        Choice.Def = *Picked.Def;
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
        for (const FZMRogueDraftChoice& P : Picks)
        {
            if (P.Def.Id == FB.Id) { bAlreadyIn = true; break; }
        }
        if (!bAlreadyIn)
        {
            int32 Stacks = 0;
            for (const FZMRogueOwnedUpgrade& O : Owned)
            {
                if (O.Id == FB.Id) { Stacks = O.Stacks; break; }
            }
            FZMRogueDraftChoice Choice;
            Choice.Def = FB;
            Choice.NextStackLevel = Stacks + 1;
            Choice.bIsRoomClear = bIsRoomClear;
            Picks.Add(MoveTemp(Choice));
        }
    }

    return Picks;
}

bool FZMRogueUpgradeCatalog::ApplyUpgrade(
    FName UpgradeId,
    FSlimeBuildStats& B,
    AZMPlayerCharacter* Player,
    TArray<FZMRogueOwnedUpgrade>& InOutOwned)
{
    const FZMRogueUpgradeDef* Def = FindById(UpgradeId);
    if (!Def) return false;

    if (UpgradeId == TEXT("dense_gel"))
    {
        B.CastFlatDamageBonus += 5.f;
        B.CastDamageBonusPct += 0.16f;
    }
    else if (UpgradeId == TEXT("hyper_pressure"))
    {
        B.CastDamageBonusPct += 0.38f;
        B.ProjectileSpeedMultiplier += 0.22f;
        B.ProjectileRangeMultiplier += 0.16f;
    }
    else if (UpgradeId == TEXT("crystal_crit"))
    {
        B.CritChance += 0.16f;
        B.CritDamageMultiplier += 0.30f;
    }
    else if (UpgradeId == TEXT("rapid_gland"))
    {
        AddFireRateWithOverflow(B, 0.25f);
    }
    else if (UpgradeId == TEXT("heavy_split"))
    {
        B.HeavySplitCount += 2;
        B.HeavyDamageBonusPct += 0.18f;
    }
    else if (UpgradeId == TEXT("ricochet_glob"))
    {
        B.ProjectileBounces += 1;
        B.BounceDamageBonusPct += 0.18f;
    }
    else if (UpgradeId == TEXT("blob_capacity"))
    {
        B.MaxActiveBlobs += 4;
    }
    else if (UpgradeId == TEXT("garrote_master"))
    {
        B.ShredThreshold = FMath::Max(2, B.ShredThreshold - 1);
        B.ShredBonusMultiplier += 0.35f;
    }
    else if (UpgradeId == TEXT("violent_snap"))
    {
        B.RecallDamageMultiplier += 0.30f;
        B.RecallSpeedMultiplier += 0.22f;
    }
    else if (UpgradeId == TEXT("sticky_stun"))
    {
        B.RecallStunSeconds += 0.65f;
    }
    else if (UpgradeId == TEXT("siphon_recall"))
    {
        B.RecallHealPerBlob += 2.f;
        B.RecallCooldownMultiplier = FMath::Max(0.35f, B.RecallCooldownMultiplier - 0.15f);
    }
    else if (UpgradeId == TEXT("rip_nova"))
    {
        // Scaled from web 78px (+24px) to UE cm (140 cm + 45 cm)
        B.RipExplodeRadiusCm = (B.RipExplodeRadiusCm <= 1.f) ? 140.f : (B.RipExplodeRadiusCm + 45.f);
    }
    else if (UpgradeId == TEXT("spring_coil"))
    {
        B.LungeChargeSpeedMultiplier += 0.45f;
        B.LungeDamageBonusPct += 0.28f;
        B.LungeCooldownMultiplier = FMath::Max(0.35f, B.LungeCooldownMultiplier - 0.16f);
    }
    else if (UpgradeId == TEXT("abyss_maw"))
    {
        B.LungeRadiusMultiplier += 0.25f;
        B.DevourHealthPctBonus += 0.08f;
        B.DevourThresholdBonus += 25.f;
        B.bDevourCanEatHeavy = true;
    }
    else if (UpgradeId == TEXT("digest_regen"))
    {
        B.DevourHealBonus += 8.f;
        B.DevourVolumeMultiplier += 0.35f;
    }
    else if (UpgradeId == TEXT("aftershock_blobs"))
    {
        B.LungeRingBlobCount += 4;
    }
    else if (UpgradeId == TEXT("gel_carapace"))
    {
        B.BonusMaxHealth += 25.f;
        B.InvulnBonusSeconds += 0.18f;
        if (Player)
        {
            Player->SyncHealthBounds();
            Player->HealPlayer(25.f);
        }
    }
    else if (UpgradeId == TEXT("viscous_barrier"))
    {
        B.ShieldPerTrigger += 18.f;
        if (Player)
        {
            Player->AddShield(18.f);
        }
    }
    else if (UpgradeId == TEXT("curse_acid_core"))
    {
        B.CastFlatDamageBonus += 10.f;
        B.CritChance += 0.14f;
        B.DamageTakenMultiplier += 0.18f;
        B.CurseCount += 1;
    }
    else if (UpgradeId == TEXT("curse_titan"))
    {
        B.VolumeDamagePerUnit += 0.28f;
        B.MoveSpeedMultiplier = FMath::Max(0.72f, B.MoveSpeedMultiplier - 0.10f);
        B.CurseCount += 1;
        if (Player && Player->GetSlimeVolumeControl())
        {
            Player->GetSlimeVolumeControl()->AddPermanentVolume(0.35f);
        }
    }
    else if (UpgradeId == TEXT("curse_overdrive"))
    {
        AddFireRateWithOverflow(B, 0.45f);
        B.CastDamageBonusPct += 0.25f;
        B.MaxActiveBlobs += 4;
        B.MassCostMultiplier += 0.45f;
        B.CurseCount += 1;
    }
    else if (UpgradeId == TEXT("curse_dragonblood"))
    {
        B.RecallDamageMultiplier += 0.50f;
        B.RecallBurnDps += 22.f;
        B.MaxHealthMultiplier = FMath::Max(0.55f, B.MaxHealthMultiplier - 0.18f);
        B.CurseCount += 1;
        if (Player)
        {
            Player->SyncHealthBounds();
        }
    }
    else if (UpgradeId == TEXT("endless_gel_dmg"))
    {
        B.CastFlatDamageBonus += 5.f;
        B.CastDamageBonusPct += 0.15f;
    }
    else if (UpgradeId == TEXT("endless_recall_dmg"))
    {
        B.RecallDamageMultiplier += 0.25f;
        if (Player)
        {
            Player->HealPlayer(25.f);
        }
    }
    else if (UpgradeId == TEXT("endless_vitality"))
    {
        B.BonusMaxHealth += 18.f;
        if (Player)
        {
            Player->SyncHealthBounds();
            Player->HealPlayer(35.f);
        }
    }
    else
    {
        return false;
    }

    ClampBuildStats(B);
    if (Player)
    {
        Player->SyncHealthBounds();
    }

    // Record owned upgrade stack
    for (FZMRogueOwnedUpgrade& O : InOutOwned)
    {
        if (O.Id == Def->Id)
        {
            O.Stacks += 1;
            return true;
        }
    }

    FZMRogueOwnedUpgrade NewEntry;
    NewEntry.Id = Def->Id;
    NewEntry.Name = Def->Name;
    NewEntry.Tier = Def->Tier;
    NewEntry.bIsCurse = Def->bIsCurse;
    NewEntry.Stacks = 1;
    NewEntry.SummaryDesc = Def->ShortNegDesc.IsEmpty()
        ? Def->ShortDesc
        : FString::Printf(TEXT("%s · %s"), *Def->ShortDesc, *Def->ShortNegDesc);
    InOutOwned.Add(MoveTemp(NewEntry));
    return true;
}
