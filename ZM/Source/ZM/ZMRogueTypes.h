#pragma once

#include "CoreMinimal.h"
#include "ZMCombatTarget.h"
#include "ZMRogueTypes.generated.h"

UENUM(BlueprintType)
enum class EZMRogueArchetype : uint8
{
    None UMETA(DisplayName="通用 / 未选流派"),
    Barrage UMETA(DisplayName="弹幕流 (左键扫射)"),
    Devour UMETA(DisplayName="吞噬流 (近身/Q吞)"),
    Recall UMETA(DisplayName="回抽流 (布胶收束)"),
    Slide UMETA(DisplayName="滑行流 (路线清杂)")
};

UENUM(BlueprintType)
enum class EZMRogueUpgradeCategory : uint8
{
    Cast UMETA(DisplayName="Cast / Direct DPS"),
    Recall UMETA(DisplayName="Recall / Garrote"),
    Lunge UMETA(DisplayName="Lunge / Survival"),
    Slide UMETA(DisplayName="Slide / Trail"),
    Reject UMETA(DisplayName="Rejection Curse"),
    Evolution UMETA(DisplayName="Build Evolution")
};

UENUM(BlueprintType)
enum class EZMRogueUpgradeTier : uint8
{
    Common UMETA(DisplayName="Common"),
    Rare UMETA(DisplayName="Rare"),
    Epic UMETA(DisplayName="Epic")
};

UENUM(BlueprintType)
enum class EZMRogueEnemyType : uint8
{
    Crawler UMETA(DisplayName="Crawler (爬行者)"),
    Spitter UMETA(DisplayName="Spitter (晶刺吐手)"),
    Golem UMETA(DisplayName="Golem (重甲魔像)"),
    BossEgg UMETA(DisplayName="Boss Egg (母巢晶卵)"),
    BossClone UMETA(DisplayName="Boss Clone (龙血镜像)"),
    BossJuggernaut UMETA(DisplayName="Boss 1: Juggernaut (晶甲掘岩者·巴尔克)"),
    BossPrismQueen UMETA(DisplayName="Boss 2: Prism Queen (母巢织晶者·赛拉)"),
    BossDragonCore UMETA(DisplayName="Boss 3: Dragon Core (深渊龙血噬核·尼德)")
};

UENUM(BlueprintType)
enum class EZMRogueRoomKind : uint8
{
    Standard UMETA(DisplayName="标准怪潮"),
    Elite UMETA(DisplayName="精英晶阵"),
    BountySwarm UMETA(DisplayName="割草赏金潮"),
    Boss UMETA(DisplayName="领主 Boss")
};

UENUM(BlueprintType)
enum class EZMRogueShopItemKind : uint8
{
    HealAndShield UMETA(DisplayName="凝胶修复补给"),
    UpgradeCard UMETA(DisplayName="精选流派晶核"),
    UpgradeOwned UMETA(DisplayName="已有词条升星"),
    VolumeInfusion UMETA(DisplayName="浓缩体积晶核"),
    PurifyCurse UMETA(DisplayName="排异稳定净化"),
    FortifyVitality UMETA(DisplayName="晶壳壁垒强化")
};

UENUM(BlueprintType)
enum class EZMRogueRunState : uint8
{
    OpeningDraft UMETA(DisplayName="Opening Core Resonance"),
    Combat UMETA(DisplayName="Combat"),
    RoomClearDelay UMETA(DisplayName="Room Clear Delay"),
    Drafting UMETA(DisplayName="Drafting 3-Choice"),
    RouteChoice UMETA(DisplayName="Next Room Route Choice"),
    Shop UMETA(DisplayName="Supply Shop"),
    Victory UMETA(DisplayName="15F Victory"),
    SummaryPaused UMETA(DisplayName="Manual Summary"),
    DeathDelay UMETA(DisplayName="Death Dissolve"),
    Dead UMETA(DisplayName="Game Over"),
    RoomExitReady UMETA(DisplayName="Walk to Exit"),
    RoomTransition UMETA(DisplayName="Entering Room")
};

UENUM(BlueprintType)
enum class EZMRogueHazardKind : uint8
{
    ShockwaveRing UMETA(DisplayName="Jumpable Shockwave Ring"),
    PrismLaser UMETA(DisplayName="Cross Prism Laser"),
    DragonPool UMETA(DisplayName="Dragonblood Burning Pool"),
    GroundSlam UMETA(DisplayName="Delayed Ground Slam")
};

UENUM(BlueprintType)
enum class EZMRoguePickupKind : uint8
{
    Coin UMETA(DisplayName="Gold Coin"),
    CrystalCore UMETA(DisplayName="Evolution Crystal Core")
};

USTRUCT(BlueprintType)
struct ZM_API FZMRogueUpgradeDef
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    FName Id = NAME_None;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    EZMRogueUpgradeCategory Category = EZMRogueUpgradeCategory::Cast;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    FString CategoryLabel;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    EZMRogueUpgradeTier Tier = EZMRogueUpgradeTier::Common;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    bool bIsCurse = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    bool bIsFallback = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    bool bIsOpeningResonance = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    bool bIsEvolution = false;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    EZMRogueArchetype Archetype = EZMRogueArchetype::None;

    /** All listed upgrade IDs must already be owned before an evolution/advanced card can roll. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    TArray<FName> RequiredIds;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    FString Name;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    FString ShortDesc;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    FString ShortNegDesc;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    FString DetailedPosDesc;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    FString DetailedNegDesc;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    TArray<FName> SynergyTags;

    UPROPERTY(EditAnywhere, BlueprintReadOnly)
    int32 MaxStacks = 0; // 0 = unlimited (fallback)
};

USTRUCT(BlueprintType)
struct ZM_API FZMRogueOwnedUpgrade
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FName Id = NAME_None;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString Name;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    EZMRogueUpgradeTier Tier = EZMRogueUpgradeTier::Common;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    bool bIsCurse = false;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    int32 Stacks = 1;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString SummaryDesc;
};

USTRUCT(BlueprintType)
struct ZM_API FZMRogueDraftChoice
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FZMRogueUpgradeDef Def;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString SynergySourceName;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    int32 NextStackLevel = 1;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    bool bIsRoomClear = true;
};

USTRUCT(BlueprintType)
struct ZM_API FZMRogueShopOffer
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    EZMRogueShopItemKind Kind = EZMRogueShopItemKind::HealAndShield;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FName UpgradeId = NAME_None;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString Title;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString Description;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString NegDescription;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString Tag;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    int32 Cost = 20;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    bool bIsCurse = false;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    bool bPurchased = false;
};

USTRUCT(BlueprintType)
struct ZM_API FZMRogueRouteOption
{
    GENERATED_BODY()

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    EZMRogueRoomKind RoomKind = EZMRogueRoomKind::Standard;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    bool bEnterShopFirst = false;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString Title;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString Subtitle;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly)
    FString RewardTag;
};

struct FZMRogueFloatingText
{
    FZMCombatTarget DamageTarget;
    float DamageTotal = 0.f;
    bool bRecall = false;
    bool bCrit = false;
    bool bBreak = false;
    FVector WorldPos = FVector::ZeroVector;
    FVector Velocity = FVector(0.0, 0.0, 95.0);
    FString Text;
    FLinearColor Color = FLinearColor::White;
    float Scale = 1.0f;
    float Age = 0.f;
    float Lifetime = 0.85f;
};
