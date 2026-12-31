#pragma once

#include "CoreMinimal.h"
#include "Widgets/SCompoundWidget.h"
#include "ZMRogueTypes.h"

class AZMRogueGameMode;
class AZMPlayerCharacter;
class SVerticalBox;
class SHorizontalBox;
class SScrollBox;
class SUniformGridPanel;

/**
 * Pure C++ Slate overlay mirroring the web V8.0 Roguelike UI:
 * - Top-Left compact status bars (Room, Enemies, Gold, HP + Shield, Volume, Blobs, Quick Actions)
 * - Top-Center Boss HUD (Name, Phase/Execute badge, lagged HP trail, sub-bar, mechanism cue)
 * - Bottom-Center 6-slot Action Skill Dock (Cast/Puddle-Break, Lunge, Puddle, Recall + Blob Badge, Jump, Mimic Core)
 * - 3-Choice Upgrade Draft Modal (rarity/synergy glowing frames, brief/detail toggle, paid Reroll, next-Boss warning)
 * - Unified Run Summary & Game Over Modal (4 KPI tiles, full attribute grid, acquired upgrades list, Resume/Revive/Restart)
 */
class ZM_API SZMRogueOverlay : public SCompoundWidget
{
public:
    SLATE_BEGIN_ARGS(SZMRogueOverlay) {}
        SLATE_ARGUMENT(TWeakObjectPtr<AZMRogueGameMode>, GameMode)
    SLATE_END_ARGS()

    void Construct(const FArguments& InArgs);
    virtual void Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime) override;

private:
    TWeakObjectPtr<AZMRogueGameMode> GameModePtr;
    float BossHpTrailRatio = 1.0f;
    uint32 LastDraftHash = 0;
    uint32 LastShopHash = 0;
    uint32 LastRouteHash = 0;
    uint32 LastSummaryHash = 0;

    TSharedPtr<SHorizontalBox> DraftCardContainer;
    TSharedPtr<SHorizontalBox> RouteCardContainer;
    TSharedPtr<SHorizontalBox> ShopCardContainer;
    TSharedPtr<SVerticalBox> SummaryAttrsContainer;
    TSharedPtr<SScrollBox> SummaryAffixesContainer;
    TSharedPtr<SHorizontalBox> MetaTalentsContainer;

    AZMRogueGameMode* GetGM() const { return GameModePtr.Get(); }
    AZMPlayerCharacter* GetPlayer() const;
    FReply HandledWithViewportFocus() const;

    TSharedRef<SWidget> BuildTopLeftHud();
    TSharedRef<SWidget> BuildBossHud();
    TSharedRef<SWidget> BuildBottomSkillDock();
    TSharedRef<SWidget> BuildDraftModal();
    TSharedRef<SWidget> BuildRouteModal();
    TSharedRef<SWidget> BuildShopModal();
    TSharedRef<SWidget> BuildVictoryModal();
    TSharedRef<SWidget> BuildSummaryModal();
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    TSharedRef<SWidget> BuildLabPanel();
#endif

    void RebuildDraftCards();
    void RebuildRouteCards();
    void RebuildShopCards();
    void RebuildSummaryDetails();

    FText GetRoomHeaderText() const;
    FText GetHpLabelText() const;
    FText GetVolumeLabelText() const;
    FText GetBlobsLabelText() const;
    FText GetStatePillText() const;
    FText GetBestRecallText() const;
    FText GetRecallBannerText() const;
    FText GetMimicLabelText() const;
    FText GetCastLabelText() const;
    FText GetLungeCdText() const;
    FText GetPuddleCdText() const;
    FText GetRecallCdText() const;
    FText GetRecallBlobBadgeText() const;

    TOptional<float> GetHpPercent() const;
    TOptional<float> GetShieldPercent() const;
    TOptional<float> GetVolumePercent() const;
    TOptional<float> GetBlobsPercent() const;
    TOptional<float> GetLungeChargePercent() const;

    // Boss HUD bindings
    EVisibility GetBossHudVisibility() const;
    FText GetBossBadgeText() const;
    FText GetBossNameText() const;
    FText GetBossHpText() const;
    FText GetBossStatusText() const;
    TOptional<float> GetBossHpPercent() const;
    TOptional<float> GetBossHpTrailPercent() const;
    TOptional<float> GetBossSubPercent() const;
    FSlateColor GetBossBarColor() const;

    // Modal visibility & controls
    EVisibility GetDraftVisibility() const;
    EVisibility GetRouteVisibility() const;
    EVisibility GetShopVisibility() const;
    EVisibility GetVictoryVisibility() const;
    EVisibility GetSummaryVisibility() const;
    EVisibility GetRecallBannerVisibility() const;
    EVisibility GetNextBossWarnVisibility() const;
    FText GetDraftTitleText() const;
    FText GetDraftSubText() const;
    FText GetNextBossWarnText() const;
    FText GetRerollButtonText() const;
    bool IsRerollEnabled() const;
    FText GetSummaryTitleText() const;
    FText GetSummarySubText() const;
    EVisibility GetManualResumeVisibility() const;
    EVisibility GetDeathReviveVisibility() const;
    FText GetSummaryKpiRoom() const;
    FText GetSummaryKpiKills() const;
    FText GetSummaryKpiBestRecall() const;
    FText GetSummaryKpiGoldVol() const;
};
