#include "SZMRogueOverlay.h"

#include "Engine/World.h"
#include "SlimeBuildStats.h"
#include "SlimeCombatComponent.h"
#include "SlimeVolumeComponent.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/Layout/SSpacer.h"
#include "Widgets/Notifications/SProgressBar.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueEnemy.h"
#include "ZMRogueGameMode.h"

namespace
{
    static const FSlateBrush* WhiteBrush()
    {
        return FCoreStyle::Get().GetBrush("WhiteBrush");
    }

    static FSlateFontInfo UiFont(int32 Size, bool bBold = false)
    {
        return FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
    }

    static FLinearColor PanelBg(float Alpha = 0.80f)
    {
        return FLinearColor(0.04f, 0.06f, 0.10f, Alpha);
    }
}

AZMPlayerCharacter* SZMRogueOverlay::GetPlayer() const
{
    AZMRogueGameMode* GM = GetGM();
    return GM ? GM->GetSlimePlayer() : nullptr;
}

void SZMRogueOverlay::Construct(const FArguments& InArgs)
{
    GameModePtr = InArgs._GameMode;
    SetVisibility(EVisibility::SelfHitTestInvisible);

    ChildSlot
    [
        SNew(SOverlay)
        .Visibility(EVisibility::SelfHitTestInvisible)

        // 1. Top-Left Status HUD
        + SOverlay::Slot()
        .HAlign(HAlign_Left)
        .VAlign(VAlign_Top)
        .Padding(FMargin(16.f, 16.f, 0.f, 0.f))
        [
            BuildTopLeftHud()
        ]

        // 2. Top-Center Boss HUD + Recall Burst Banner
        + SOverlay::Slot()
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Top)
        .Padding(FMargin(0.f, 16.f, 0.f, 0.f))
        [
            SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight()
            [
                BuildBossHud()
            ]
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 8.f, 0.f, 0.f)
            [
                SNew(SBorder)
                .Visibility(this, &SZMRogueOverlay::GetRecallBannerVisibility)
                .BorderImage(WhiteBrush())
                .BorderBackgroundColor(FLinearColor(0.32f, 0.05f, 0.12f, 0.88f))
                .Padding(FMargin(14.f, 5.f))
                [
                    SNew(STextBlock)
                    .Text(this, &SZMRogueOverlay::GetRecallBannerText)
                    .Font(UiFont(13, true))
                    .ColorAndOpacity(FLinearColor(1.0f, 0.65f, 0.72f))
                ]
            ]
        ]

        // 3. Bottom-Center Action Skill Dock
        + SOverlay::Slot()
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Bottom)
        .Padding(FMargin(0.f, 0.f, 0.f, 16.f))
        [
            BuildBottomSkillDock()
        ]

        // 4. 3-Choice Upgrade Draft Modal
        + SOverlay::Slot()
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        [
            BuildDraftModal()
        ]

        // 5. Shared Run Summary / Game Over Modal
        + SOverlay::Slot()
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        [
            BuildSummaryModal()
        ]
    ];
}

TSharedRef<SWidget> SZMRogueOverlay::BuildTopLeftHud()
{
    auto MakeQuickBtn = [this](const FText& Label, FOnClicked OnClick) -> TSharedRef<SWidget>
    {
        return SNew(SButton)
            .OnClicked(OnClick)
            .ButtonColorAndOpacity(FLinearColor(0.14f, 0.20f, 0.30f, 0.90f))
            .ContentPadding(FMargin(7.f, 3.f))
            [
                SNew(STextBlock)
                .Text(Label)
                .Font(UiFont(9, true))
                .ColorAndOpacity(FLinearColor(0.88f, 0.94f, 1.0f))
            ];
    };

    return SNew(SBorder)
        .BorderImage(WhiteBrush())
        .BorderBackgroundColor(PanelBg(0.78f))
        .Padding(FMargin(12.f, 10.f))
        [
            SNew(SBox)
            .WidthOverride(290.f)
            [
                SNew(SVerticalBox)

                // Room / Enemies / Gold header
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
                [
                    SNew(STextBlock)
                    .Text(this, &SZMRogueOverlay::GetRoomHeaderText)
                    .Font(UiFont(12, true))
                    .ColorAndOpacity(FLinearColor(0.99f, 0.88f, 0.45f))
                ]

                // HP + Shield bar
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
                [
                    SNew(STextBlock)
                    .Text(this, &SZMRogueOverlay::GetHpLabelText)
                    .Font(UiFont(10, true))
                    .ColorAndOpacity(FLinearColor(0.95f, 0.96f, 0.98f))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 4.f)
                [
                    SNew(SOverlay)
                    + SOverlay::Slot()
                    [
                        SNew(SBox).HeightOverride(11.f)
                        [
                            SNew(SProgressBar)
                            .Percent(this, &SZMRogueOverlay::GetHpPercent)
                            .FillColorAndOpacity(FLinearColor(0.92f, 0.22f, 0.34f))
                            .BackgroundImage(WhiteBrush())
                        ]
                    ]
                    + SOverlay::Slot()
                    [
                        SNew(SBox).HeightOverride(4.f)
                        [
                            SNew(SProgressBar)
                            .Percent(this, &SZMRogueOverlay::GetShieldPercent)
                            .FillColorAndOpacity(FLinearColor(0.38f, 0.82f, 1.0f))
                            .BackgroundImage(FCoreStyle::Get().GetBrush("NoBrush"))
                        ]
                    ]
                ]

                // Volume bar
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 1.f)
                [
                    SNew(STextBlock)
                    .Text(this, &SZMRogueOverlay::GetVolumeLabelText)
                    .Font(UiFont(10))
                    .ColorAndOpacity(FLinearColor(0.55f, 0.94f, 0.86f))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 1.f, 0.f, 4.f)
                [
                    SNew(SBox).HeightOverride(7.f)
                    [
                        SNew(SProgressBar)
                        .Percent(this, &SZMRogueOverlay::GetVolumePercent)
                        .FillColorAndOpacity(FLinearColor(0.18f, 0.86f, 0.78f))
                    ]
                ]

                // Blobs bar
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 1.f)
                [
                    SNew(STextBlock)
                    .Text(this, &SZMRogueOverlay::GetBlobsLabelText)
                    .Font(UiFont(10))
                    .ColorAndOpacity(FLinearColor(0.99f, 0.78f, 0.42f))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 1.f, 0.f, 6.f)
                [
                    SNew(SBox).HeightOverride(7.f)
                    [
                        SNew(SProgressBar)
                        .Percent(this, &SZMRogueOverlay::GetBlobsPercent)
                        .FillColorAndOpacity(FLinearColor(0.96f, 0.56f, 0.16f))
                    ]
                ]

                // State + Best Recall line
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 6.f)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetStatePillText)
                        .Font(UiFont(10, true))
                        .ColorAndOpacity(FLinearColor(0.65f, 0.90f, 1.0f))
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SSpacer) ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetBestRecallText)
                        .Font(UiFont(10))
                        .ColorAndOpacity(FLinearColor(0.98f, 0.52f, 0.60f))
                    ]
                ]

                // Quick buttons row
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
                    [
                        MakeQuickBtn(FText::FromString(TEXT("[Tab] 结算")), FOnClicked::CreateLambda([this]()
                        {
                            if (AZMRogueGameMode* GM = GetGM()) GM->OpenSummaryModal(true);
                            return FReply::Handled();
                        }))
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
                    [
                        MakeQuickBtn(FText::FromString(TEXT("[M] 内核")), FOnClicked::CreateLambda([this]()
                        {
                            if (AZMRogueGameMode* GM = GetGM()) GM->CycleMimicCore();
                            return FReply::Handled();
                        }))
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
                    [
                        MakeQuickBtn(FText::FromString(TEXT("[F6] 抽卡")), FOnClicked::CreateLambda([this]()
                        {
                            if (AZMRogueGameMode* GM = GetGM()) GM->TriggerTestDraft();
                            return FReply::Handled();
                        }))
                    ]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        MakeQuickBtn(FText::FromString(TEXT("[F7] Boss")), FOnClicked::CreateLambda([this]()
                        {
                            if (AZMRogueGameMode* GM = GetGM())
                            {
                                const int32 NextBoss = ((GM->GetCurrentRoom() / 5) + 1) * 5;
                                GM->JumpToRoom(NextBoss);
                            }
                            return FReply::Handled();
                        }))
                    ]
                ]
            ]
        ];
}

TSharedRef<SWidget> SZMRogueOverlay::BuildBossHud()
{
    return SNew(SBorder)
        .Visibility(this, &SZMRogueOverlay::GetBossHudVisibility)
        .BorderImage(WhiteBrush())
        .BorderBackgroundColor(FLinearColor(0.08f, 0.03f, 0.06f, 0.88f))
        .Padding(FMargin(16.f, 10.f))
        [
            SNew(SBox)
            .WidthOverride(540.f)
            [
                SNew(SVerticalBox)

                // Top header: Badge + Boss Name + Numeric HP
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 5.f)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
                    [
                        SNew(SBorder)
                        .BorderImage(WhiteBrush())
                        .BorderBackgroundColor(FLinearColor(0.65f, 0.12f, 0.24f, 0.92f))
                        .Padding(FMargin(7.f, 2.f))
                        [
                            SNew(STextBlock)
                            .Text(this, &SZMRogueOverlay::GetBossBadgeText)
                            .Font(UiFont(10, true))
                            .ColorAndOpacity(FLinearColor::White)
                        ]
                    ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetBossNameText)
                        .Font(UiFont(13, true))
                        .ColorAndOpacity(FLinearColor(1.0f, 0.92f, 0.94f))
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SSpacer) ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetBossHpText)
                        .Font(UiFont(11, true))
                        .ColorAndOpacity(FLinearColor(0.98f, 0.72f, 0.76f))
                    ]
                ]

                // Lagged HP trail + actual Boss HP fill
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
                [
                    SNew(SOverlay)
                    + SOverlay::Slot()
                    [
                        SNew(SBox).HeightOverride(14.f)
                        [
                            SNew(SProgressBar)
                            .Percent(this, &SZMRogueOverlay::GetBossHpTrailPercent)
                            .FillColorAndOpacity(FLinearColor(0.98f, 0.75f, 0.32f, 0.80f))
                        ]
                    ]
                    + SOverlay::Slot()
                    [
                        SNew(SBox).HeightOverride(14.f)
                        [
                            SNew(SProgressBar)
                            .Percent(this, &SZMRogueOverlay::GetBossHpPercent)
                            .FillColorAndOpacity(this, &SZMRogueOverlay::GetBossBarColor)
                            .BackgroundImage(FCoreStyle::Get().GetBrush("NoBrush"))
                        ]
                    ]
                ]

                // Sub-bar (Shield / Shred / Eggs / Vortex)
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 3.f, 0.f, 4.f)
                [
                    SNew(SBox).HeightOverride(5.f)
                    [
                        SNew(SProgressBar)
                        .Percent(this, &SZMRogueOverlay::GetBossSubPercent)
                        .FillColorAndOpacity(FLinearColor(0.22f, 0.74f, 0.97f))
                    ]
                ]

                // Mechanism hint line
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock)
                    .Text(this, &SZMRogueOverlay::GetBossStatusText)
                    .Font(UiFont(10, true))
                    .ColorAndOpacity(FLinearColor(0.99f, 0.90f, 0.56f))
                ]
            ]
        ];
}

TSharedRef<SWidget> SZMRogueOverlay::BuildBottomSkillDock()
{
    auto MakeSlotCard = [](const FText& KeyLabel, TAttribute<FText> NameAttr, TAttribute<FText> SubAttr, FLinearColor Accent) -> TSharedRef<SWidget>
    {
        return SNew(SBorder)
            .BorderImage(WhiteBrush())
            .BorderBackgroundColor(PanelBg(0.84f))
            .Padding(FMargin(10.f, 7.f))
            [
                SNew(SBox)
                .WidthOverride(92.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(KeyLabel)
                        .Font(UiFont(9, true))
                        .ColorAndOpacity(Accent)
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 3.f, 0.f, 2.f)
                    [
                        SNew(STextBlock)
                        .Text(NameAttr)
                        .Font(UiFont(11, true))
                        .ColorAndOpacity(FLinearColor::White)
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(SubAttr)
                        .Font(UiFont(9, true))
                        .ColorAndOpacity(FLinearColor(0.82f, 0.88f, 0.96f))
                    ]
                ]
            ];
    };

    return SNew(SHorizontalBox)
        + SHorizontalBox::Slot().AutoWidth().Padding(3.f, 0.f)
        [
            MakeSlotCard(
                FText::FromString(TEXT("LMB")),
                TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetCastLabelText)),
                TAttribute<FText>::CreateLambda([this]()
                {
                    const AZMPlayerCharacter* P = GetPlayer();
                    const int32 Step = (P && P->GetCombatSystem()) ? P->GetCombatSystem()->GetNextComboStep() : 0;
                    return FText::FromString(FString::Printf(TEXT("连段 %d/3"), Step + 1));
                }),
                FLinearColor(0.99f, 0.80f, 0.35f))
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(3.f, 0.f)
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush())
            .BorderBackgroundColor(PanelBg(0.84f))
            .Padding(FMargin(10.f, 7.f))
            [
                SNew(SBox).WidthOverride(96.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock).Text(FText::FromString(TEXT("Q / 右键"))).Font(UiFont(9, true)).ColorAndOpacity(FLinearColor(0.98f, 0.57f, 0.24f))
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 3.f, 0.f, 2.f)
                    [
                        SNew(STextBlock).Text(FText::FromString(TEXT("蓄压扑砸"))).Font(UiFont(11, true)).ColorAndOpacity(FLinearColor::White)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 1.f)
                    [
                        SNew(SBox).HeightOverride(4.f)
                        [
                            SNew(SProgressBar)
                            .Percent(this, &SZMRogueOverlay::GetLungeChargePercent)
                            .FillColorAndOpacity(FLinearColor(0.99f, 0.82f, 0.25f))
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetLungeCdText)
                        .Font(UiFont(9, true))
                        .ColorAndOpacity(FLinearColor(0.85f, 0.90f, 0.96f))
                    ]
                ]
            ]
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(3.f, 0.f)
        [
            MakeSlotCard(
                FText::FromString(TEXT("Shift")),
                FText::FromString(TEXT("化滩滑行")),
                TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetPuddleCdText)),
                FLinearColor(0.38f, 0.92f, 0.88f))
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(3.f, 0.f)
        [
            MakeSlotCard(
                FText::FromString(TEXT("E")),
                TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetRecallBlobBadgeText)),
                TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetRecallCdText)),
                FLinearColor(0.98f, 0.44f, 0.52f))
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(3.f, 0.f)
        [
            MakeSlotCard(
                FText::FromString(TEXT("Space")),
                FText::FromString(TEXT("跃起躲波")),
                FText::FromString(TEXT("可越过岩波")),
                FLinearColor(0.74f, 0.86f, 1.0f))
        ]
        + SHorizontalBox::Slot().AutoWidth().Padding(3.f, 0.f)
        [
            MakeSlotCard(
                FText::FromString(TEXT("M")),
                TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetMimicLabelText)),
                FText::FromString(TEXT("半拟态内核")),
                FLinearColor(0.50f, 0.94f, 0.64f))
        ];
}

TSharedRef<SWidget> SZMRogueOverlay::BuildDraftModal()
{
    return SNew(SBorder)
        .Visibility(this, &SZMRogueOverlay::GetDraftVisibility)
        .BorderImage(WhiteBrush())
        .BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.06f, 0.78f))
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush())
            .BorderBackgroundColor(FLinearColor(0.06f, 0.08f, 0.14f, 0.96f))
            .Padding(FMargin(24.f, 20.f))
            [
                SNew(SBox)
                .WidthOverride(920.f)
                [
                    SNew(SVerticalBox)

                    // Title
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetDraftTitleText)
                        .Font(UiFont(18, true))
                        .ColorAndOpacity(FLinearColor(0.99f, 0.88f, 0.42f))
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 4.f, 0.f, 10.f)
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetDraftSubText)
                        .Font(UiFont(11))
                        .ColorAndOpacity(FLinearColor(0.78f, 0.84f, 0.92f))
                    ]

                    // Next-Room Boss warning banner
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)
                    [
                        SNew(SBorder)
                        .Visibility(this, &SZMRogueOverlay::GetNextBossWarnVisibility)
                        .BorderImage(WhiteBrush())
                        .BorderBackgroundColor(FLinearColor(0.42f, 0.08f, 0.14f, 0.92f))
                        .Padding(FMargin(12.f, 6.f))
                        .HAlign(HAlign_Center)
                        [
                            SNew(STextBlock)
                            .Text(this, &SZMRogueOverlay::GetNextBossWarnText)
                            .Font(UiFont(11, true))
                            .ColorAndOpacity(FLinearColor(1.0f, 0.88f, 0.56f))
                        ]
                    ]

                    // Top controls: Brief/Detailed toggle + Gold + Paid Reroll
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 14.f)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
                        [
                            SNew(SButton)
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM())
                                {
                                    GM->SetDetailedCardsEnabled(!GM->IsDetailedCardsEnabled());
                                    LastDraftHash = 0;
                                    RebuildDraftCards();
                                }
                                return FReply::Handled();
                            })
                            .ButtonColorAndOpacity(FLinearColor(0.16f, 0.22f, 0.34f, 0.95f))
                            .ContentPadding(FMargin(10.f, 5.f))
                            [
                                SNew(STextBlock)
                                .Text_Lambda([this]()
                                {
                                    const bool bDet = GetGM() && GetGM()->IsDetailedCardsEnabled();
                                    return FText::FromString(bDet ? TEXT("当前：详细说明（点击切简洁）") : TEXT("当前：简洁词条（点击看详情）"));
                                })
                                .Font(UiFont(10, true))
                                .ColorAndOpacity(FLinearColor::White)
                            ]
                        ]
                        + SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SSpacer) ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 12.f, 0.f)
                        [
                            SNew(STextBlock)
                            .Text_Lambda([this]()
                            {
                                const int32 G = GetGM() ? GetGM()->GetGold() : 0;
                                return FText::FromString(FString::Printf(TEXT("持有金币: %d"), G));
                            })
                            .Font(UiFont(12, true))
                            .ColorAndOpacity(FLinearColor(0.99f, 0.88f, 0.28f))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                        [
                            SNew(SButton)
                            .IsEnabled(this, &SZMRogueOverlay::IsRerollEnabled)
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM())
                                {
                                    if (GM->RerollDraftChoices())
                                    {
                                        LastDraftHash = 0;
                                        RebuildDraftCards();
                                    }
                                }
                                return FReply::Handled();
                            })
                            .ButtonColorAndOpacity(FLinearColor(0.24f, 0.34f, 0.56f, 0.95f))
                            .ContentPadding(FMargin(12.f, 6.f))
                            [
                                SNew(STextBlock)
                                .Text(this, &SZMRogueOverlay::GetRerollButtonText)
                                .Font(UiFont(11, true))
                                .ColorAndOpacity(FLinearColor::White)
                            ]
                        ]
                    ]

                    // 3 Upgrade Cards container
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SAssignNew(DraftCardContainer, SHorizontalBox)
                    ]
                ]
            ]
        ];
}

void SZMRogueOverlay::RebuildDraftCards()
{
    if (!DraftCardContainer.IsValid()) return;
    DraftCardContainer->ClearChildren();

    AZMRogueGameMode* GM = GetGM();
    if (!GM) return;

    const TArray<FZMRogueDraftChoice>& Choices = GM->GetCurrentDraftChoices();
    const bool bDetailed = GM->IsDetailedCardsEnabled();

    for (int32 Idx = 0; Idx < Choices.Num(); ++Idx)
    {
        const FZMRogueDraftChoice& C = Choices[Idx];
        const bool bSynergy = !C.SynergySourceName.IsEmpty();

        FLinearColor FrameCol = FLinearColor(0.28f, 0.35f, 0.46f, 0.95f);
        FString TierBadge = TEXT("常规");
        FLinearColor BadgeBg = FLinearColor(0.20f, 0.26f, 0.36f, 0.95f);

        if (bSynergy)
        {
            FrameCol = FLinearColor(0.18f, 0.88f, 0.62f, 0.98f);
            TierBadge = TEXT("⚡ 协同推荐");
            BadgeBg = FLinearColor(0.08f, 0.48f, 0.34f, 0.95f);
        }
        else if (C.Def.Tier == EZMRogueUpgradeTier::Epic || C.Def.bIsCurse)
        {
            FrameCol = FLinearColor(0.72f, 0.32f, 0.96f, 0.98f);
            TierBadge = TEXT("✦ 排异史诗");
            BadgeBg = FLinearColor(0.42f, 0.14f, 0.60f, 0.95f);
        }
        else if (C.Def.Tier == EZMRogueUpgradeTier::Rare)
        {
            FrameCol = FLinearColor(0.22f, 0.66f, 0.98f, 0.98f);
            TierBadge = TEXT("★ 稀有质变");
            BadgeBg = FLinearColor(0.10f, 0.36f, 0.62f, 0.95f);
        }

        const FString FootText = (C.NextStackLevel > 1)
            ? FString::Printf(TEXT("按 %d 选择 · 升至 Lv.%d"), Idx + 1, C.NextStackLevel)
            : FString::Printf(TEXT("按 %d 或点击选择"), Idx + 1);

        TSharedRef<SVerticalBox> CardBody = SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush())
                    .BorderBackgroundColor(FLinearColor(0.15f, 0.20f, 0.30f, 0.95f))
                    .Padding(FMargin(6.f, 2.f))
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(C.Def.CategoryLabel))
                        .Font(UiFont(9, true))
                        .ColorAndOpacity(FLinearColor(0.80f, 0.88f, 0.98f))
                    ]
                ]
                + SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SSpacer) ]
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush())
                    .BorderBackgroundColor(BadgeBg)
                    .Padding(FMargin(6.f, 2.f))
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(TierBadge))
                        .Font(UiFont(9, true))
                        .ColorAndOpacity(FLinearColor::White)
                    ]
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(C.Def.Name))
                .Font(UiFont(15, true))
                .ColorAndOpacity(FLinearColor::White)
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(C.Def.ShortDesc))
                .Font(UiFont(11, true))
                .ColorAndOpacity(FLinearColor(0.65f, 0.95f, 0.82f))
                .AutoWrapText(true)
            ];

        if (!C.Def.ShortNegDesc.IsEmpty())
        {
            CardBody->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(C.Def.ShortNegDesc))
                .Font(UiFont(10, true))
                .ColorAndOpacity(FLinearColor(0.98f, 0.52f, 0.60f))
                .AutoWrapText(true)
            ];
        }

        if (bSynergy)
        {
            CardBody->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(FString::Printf(TEXT("⚡ 与「%s」强力联动"), *C.SynergySourceName)))
                .Font(UiFont(10, true))
                .ColorAndOpacity(FLinearColor(0.32f, 0.96f, 0.68f))
                .AutoWrapText(true)
            ];
        }

        if (bDetailed)
        {
            CardBody->AddSlot().AutoHeight().Padding(0.f, 4.f, 0.f, 4.f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(C.Def.DetailedPosDesc))
                .Font(UiFont(10))
                .ColorAndOpacity(FLinearColor(0.84f, 0.88f, 0.94f))
                .AutoWrapText(true)
            ];
            if (!C.Def.DetailedNegDesc.IsEmpty())
            {
                CardBody->AddSlot().AutoHeight().Padding(0.f, 2.f, 0.f, 4.f)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(C.Def.DetailedNegDesc))
                    .Font(UiFont(10))
                    .ColorAndOpacity(FLinearColor(0.96f, 0.64f, 0.70f))
                    .AutoWrapText(true)
                ];
            }
        }

        CardBody->AddSlot().FillHeight(1.f) [ SNew(SSpacer) ];
        CardBody->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
        [
            SNew(STextBlock)
            .Text(FText::FromString(FootText))
            .Font(UiFont(10, true))
            .ColorAndOpacity(FLinearColor(0.99f, 0.88f, 0.42f))
        ];

        DraftCardContainer->AddSlot()
        .FillWidth(1.f)
        .Padding(FMargin(6.f, 0.f))
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush())
            .BorderBackgroundColor(FrameCol)
            .Padding(2.5f)
            [
                SNew(SButton)
                .OnClicked_Lambda([this, Idx]()
                {
                    if (AZMRogueGameMode* Mode = GetGM()) Mode->SelectDraftChoice(Idx);
                    return FReply::Handled();
                })
                .ButtonColorAndOpacity(FLinearColor(0.09f, 0.12f, 0.19f, 0.98f))
                .ContentPadding(FMargin(14.f, 12.f))
                [
                    SNew(SBox)
                    .MinDesiredHeight(bDetailed ? 280.f : 210.f)
                    [
                        CardBody
                    ]
                ]
            ]
        ];
    }
}

TSharedRef<SWidget> SZMRogueOverlay::BuildSummaryModal()
{
    auto MakeKpiBox = [](const FText& Title, TAttribute<FText> ValueAttr, FLinearColor ValCol) -> TSharedRef<SWidget>
    {
        return SNew(SBorder)
            .BorderImage(WhiteBrush())
            .BorderBackgroundColor(FLinearColor(0.10f, 0.14f, 0.22f, 0.95f))
            .Padding(FMargin(12.f, 8.f))
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(STextBlock).Text(Title).Font(UiFont(9)).ColorAndOpacity(FLinearColor(0.72f, 0.78f, 0.88f))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 3.f, 0.f, 0.f)
                [
                    SNew(STextBlock).Text(ValueAttr).Font(UiFont(14, true)).ColorAndOpacity(ValCol)
                ]
            ];
    };

    return SNew(SBorder)
        .Visibility(this, &SZMRogueOverlay::GetSummaryVisibility)
        .BorderImage(WhiteBrush())
        .BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.06f, 0.82f))
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush())
            .BorderBackgroundColor(FLinearColor(0.06f, 0.08f, 0.14f, 0.97f))
            .Padding(FMargin(24.f, 20.f))
            [
                SNew(SBox)
                .WidthOverride(780.f)
                [
                    SNew(SVerticalBox)

                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetSummaryTitleText)
                        .Font(UiFont(18, true))
                        .ColorAndOpacity(FLinearColor(0.99f, 0.84f, 0.42f))
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 4.f, 0.f, 14.f)
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetSummarySubText)
                        .Font(UiFont(10))
                        .ColorAndOpacity(FLinearColor(0.76f, 0.82f, 0.90f))
                    ]

                    // 4 KPI Cards
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 14.f)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(1.f).Padding(0.f, 0.f, 6.f, 0.f)
                        [
                            MakeKpiBox(FText::FromString(TEXT("到达房号")), TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetSummaryKpiRoom)), FLinearColor(0.99f, 0.88f, 0.35f))
                        ]
                        + SHorizontalBox::Slot().FillWidth(1.f).Padding(3.f, 0.f)
                        [
                            MakeKpiBox(FText::FromString(TEXT("本局击杀")), TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetSummaryKpiKills)), FLinearColor(0.45f, 0.92f, 0.98f))
                        ]
                        + SHorizontalBox::Slot().FillWidth(1.f).Padding(3.f, 0.f)
                        [
                            MakeKpiBox(FText::FromString(TEXT("最高单次回抽")), TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetSummaryKpiBestRecall)), FLinearColor(0.98f, 0.44f, 0.52f))
                        ]
                        + SHorizontalBox::Slot().FillWidth(1.f).Padding(6.f, 0.f, 0.f, 0.f)
                        [
                            MakeKpiBox(FText::FromString(TEXT("金币 · 体积")), TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetSummaryKpiGoldVol)), FLinearColor(0.42f, 0.92f, 0.62f))
                        ]
                    ]

                    // Attributes + Owned Affixes columns
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 16.f)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().FillWidth(0.46f).Padding(0.f, 0.f, 8.f, 0.f)
                        [
                            SNew(SBorder)
                            .BorderImage(WhiteBrush())
                            .BorderBackgroundColor(FLinearColor(0.08f, 0.11f, 0.18f, 0.95f))
                            .Padding(10.f)
                            [
                                SAssignNew(SummaryAttrsContainer, SVerticalBox)
                            ]
                        ]
                        + SHorizontalBox::Slot().FillWidth(0.54f).Padding(8.f, 0.f, 0.f, 0.f)
                        [
                            SNew(SBorder)
                            .BorderImage(WhiteBrush())
                            .BorderBackgroundColor(FLinearColor(0.08f, 0.11f, 0.18f, 0.95f))
                            .Padding(10.f)
                            [
                                SNew(SBox).MaxDesiredHeight(240.f)
                                [
                                    SAssignNew(SummaryAffixesContainer, SScrollBox)
                                ]
                            ]
                        ]
                    ]

                    // Action buttons
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f)
                        [
                            SNew(SButton)
                            .Visibility(this, &SZMRogueOverlay::GetManualResumeVisibility)
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM()) GM->CloseSummaryModal();
                                return FReply::Handled();
                            })
                            .ButtonColorAndOpacity(FLinearColor(0.16f, 0.64f, 0.44f, 0.96f))
                            .ContentPadding(FMargin(18.f, 8.f))
                            [
                                SNew(STextBlock).Text(FText::FromString(TEXT("继续战斗 (Esc / Tab)"))).Font(UiFont(12, true)).ColorAndOpacity(FLinearColor::White)
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f)
                        [
                            SNew(SButton)
                            .Visibility(this, &SZMRogueOverlay::GetDeathReviveVisibility)
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM()) GM->ReviveCurrentRoom();
                                return FReply::Handled();
                            })
                            .ButtonColorAndOpacity(FLinearColor(0.16f, 0.62f, 0.48f, 0.96f))
                            .ContentPadding(FMargin(18.f, 8.f))
                            [
                                SNew(STextBlock).Text(FText::FromString(TEXT("保留构筑 · 复活重打本房"))).Font(UiFont(12, true)).ColorAndOpacity(FLinearColor::White)
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f)
                        [
                            SNew(SButton)
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM()) GM->StartNewRun();
                                return FReply::Handled();
                            })
                            .ButtonColorAndOpacity(FLinearColor(0.76f, 0.24f, 0.30f, 0.96f))
                            .ContentPadding(FMargin(18.f, 8.f))
                            [
                                SNew(STextBlock).Text(FText::FromString(TEXT("重新开局 (R)"))).Font(UiFont(12, true)).ColorAndOpacity(FLinearColor::White)
                            ]
                        ]
                    ]
                ]
            ]
        ];
}

void SZMRogueOverlay::RebuildSummaryDetails()
{
    AZMRogueGameMode* GM = GetGM();
    AZMPlayerCharacter* Player = GetPlayer();
    if (!GM || !SummaryAttrsContainer.IsValid() || !SummaryAffixesContainer.IsValid()) return;

    SummaryAttrsContainer->ClearChildren();
    SummaryAffixesContainer->ClearChildren();

    const FSlimeBuildStats B = (Player && Player->GetCombatSystem()) ? Player->GetCombatSystem()->BuildStats : FSlimeBuildStats();
    const USlimeCombatComponent* Combat = Player ? Player->GetCombatSystem() : nullptr;
    const float LightDmg = Combat ? B.GetEffectiveCastDamage(Combat->LightCastDamage, false, 0) : 16.f;
    const float HeavyDmg = Combat ? B.GetEffectiveCastDamage(Combat->HeavyCastDamage, true, 0) : 28.f;
    const float EffFire = B.GetEffectiveFireRateMultiplier();
    const TCHAR* MimicStr = (!Combat || Combat->MimicCore == ESlimeMimicCore::PureFluid)
        ? TEXT("裸态纯流体")
        : ((Combat->MimicCore == ESlimeMimicCore::PickaxeScythe) ? TEXT("矿镐锁镰") : TEXT("晶虫海胆"));

    auto AddAttrRow = [this](const TCHAR* Key, const FString& Val)
    {
        SummaryAttrsContainer->AddSlot().AutoHeight().Padding(0.f, 2.f)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth()
            [
                SNew(STextBlock).Text(FText::FromString(Key)).Font(UiFont(10)).ColorAndOpacity(FLinearColor(0.74f, 0.80f, 0.88f))
            ]
            + SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SSpacer) ]
            + SHorizontalBox::Slot().AutoWidth()
            [
                SNew(STextBlock).Text(FText::FromString(Val)).Font(UiFont(10, true)).ColorAndOpacity(FLinearColor(0.95f, 0.96f, 0.98f))
            ]
        ];
    };

    SummaryAttrsContainer->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
    [
        SNew(STextBlock).Text(FText::FromString(TEXT("当前完整战斗属性"))).Font(UiFont(11, true)).ColorAndOpacity(FLinearColor(0.45f, 0.90f, 0.98f))
    ];
    AddAttrRow(TEXT("子弹直伤"), FString::Printf(TEXT("%.0f ~ %.0f"), LightDmg, HeavyDmg));
    AddAttrRow(TEXT("暴击率 / 暴伤"), FString::Printf(TEXT("%.0f%% / %.0f%%"), B.CritChance * 100.f, B.CritDamageMultiplier * 100.f));
    AddAttrRow(TEXT("甩胶射速"), FString::Printf(TEXT("%.2fx%s"), EffFire, EffFire >= 4.499f ? TEXT(" MAX") : TEXT("")));
    AddAttrRow(TEXT("黏液上限"), FString::Printf(TEXT("%d 团"), B.MaxActiveBlobs));
    AddAttrRow(TEXT("分裂 / 弹跳"), FString::Printf(TEXT("%d 团 / %d 跳"), B.HeavySplitCount, B.ProjectileBounces));
    AddAttrRow(TEXT("回抽倍率 / 速"), FString::Printf(TEXT("%.2fx / %.2fx"), B.RecallDamageMultiplier, B.RecallSpeedMultiplier));
    AddAttrRow(TEXT("绞杀 / 回抽CD"), FString::Printf(TEXT("≥%d条 / -%.0f%%"), B.ShredThreshold, (1.f - B.RecallCooldownMultiplier) * 100.f));
    AddAttrRow(TEXT("全局增伤 / 承伤"), FString::Printf(TEXT("%.2fx / %.0f%%"), Combat ? Combat->GetGlobalDamageMult() : 1.f, B.DamageTakenMultiplier * 100.f));
    if (Combat) AddAttrRow(TEXT("养分 / 成长增伤"), FString::Printf(TEXT("%.1f / +%.1f%%"), Combat->GetNutrition(), Combat->GetGrowthDamageBonus() * 100.f));
    AddAttrRow(TEXT("半拟态内核"), MimicStr);

    const TArray<FZMRogueOwnedUpgrade>& Owned = GM->GetOwnedUpgrades();
    int32 TotalStacks = 0;
    for (const FZMRogueOwnedUpgrade& O : Owned) TotalStacks += O.Stacks;

    SummaryAffixesContainer->AddSlot().Padding(0.f, 0.f, 0.f, 6.f)
    [
        SNew(STextBlock)
        .Text(FText::FromString(FString::Printf(TEXT("已获词条（%d 项 · %d 层）"), Owned.Num(), TotalStacks)))
        .Font(UiFont(11, true))
        .ColorAndOpacity(FLinearColor(0.99f, 0.86f, 0.42f))
    ];

    if (Owned.IsEmpty())
    {
        SummaryAffixesContainer->AddSlot().Padding(0.f, 6.f)
        [
            SNew(STextBlock)
            .Text(FText::FromString(TEXT("本局尚未获取词条（清空房间或按 F6 测试抽卡）")))
            .Font(UiFont(10))
            .ColorAndOpacity(FLinearColor(0.65f, 0.72f, 0.80f))
            .AutoWrapText(true)
        ];
    }
    else
    {
        for (const FZMRogueOwnedUpgrade& O : Owned)
        {
            const FLinearColor NameCol = O.bIsCurse
                ? FLinearColor(0.88f, 0.70f, 1.0f)
                : ((O.Tier == EZMRogueUpgradeTier::Rare) ? FLinearColor(0.45f, 0.84f, 1.0f) : FLinearColor::White);
            SummaryAffixesContainer->AddSlot().Padding(0.f, 3.f)
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush())
                .BorderBackgroundColor(FLinearColor(0.12f, 0.16f, 0.24f, 0.92f))
                .Padding(FMargin(8.f, 5.f))
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(FString::Printf(TEXT("%s  ×%d"), *O.Name, O.Stacks)))
                        .Font(UiFont(10, true))
                        .ColorAndOpacity(NameCol)
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 0.f)
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(O.SummaryDesc))
                        .Font(UiFont(9))
                        .ColorAndOpacity(FLinearColor(0.76f, 0.82f, 0.90f))
                        .AutoWrapText(true)
                    ]
                ]
            ];
        }
    }
}

void SZMRogueOverlay::Tick(const FGeometry& AllottedGeometry, const double InCurrentTime, const float InDeltaTime)
{
    SCompoundWidget::Tick(AllottedGeometry, InCurrentTime, InDeltaTime);

    AZMRogueGameMode* GM = GetGM();
    if (!GM) return;

    if (AZMRogueEnemy* Boss = GM->GetActiveBoss())
    {
        const float TargetPct = FMath::Clamp(Boss->GetCurrentHealth() / FMath::Max(1.f, Boss->GetMaxHealth()), 0.f, 1.f);
        BossHpTrailRatio = FMath::Lerp(BossHpTrailRatio, TargetPct, FMath::Min(1.f, InDeltaTime * 4.5f));
        if (BossHpTrailRatio < TargetPct) BossHpTrailRatio = TargetPct;
    }
    else
    {
        BossHpTrailRatio = 1.f;
    }

    if (GM->GetRunState() == EZMRogueRunState::Drafting)
    {
        uint32 H = GetTypeHash(GM->GetCurrentRoom()) ^ (GetTypeHash(GM->GetDraftRerollsUsed()) << 3) ^ (GM->IsDetailedCardsEnabled() ? 0x5555u : 0u);
        for (const FZMRogueDraftChoice& C : GM->GetCurrentDraftChoices())
        {
            H = HashCombine(H, GetTypeHash(C.Def.Id));
        }
        if (H != LastDraftHash)
        {
            LastDraftHash = H;
            RebuildDraftCards();
        }
    }
    else
    {
        LastDraftHash = 0;
    }

    if (GM->GetRunState() == EZMRogueRunState::SummaryPaused || GM->GetRunState() == EZMRogueRunState::Dead)
    {
        uint32 H = GetTypeHash(GM->GetCurrentRoom()) ^ (GetTypeHash(GM->GetRunKills()) << 5) ^ (GetTypeHash(GM->GetOwnedUpgrades().Num()) << 9) ^ (GetTypeHash(GM->GetGold()) << 13);
        if (H != LastSummaryHash)
        {
            LastSummaryHash = H;
            RebuildSummaryDetails();
        }
    }
    else
    {
        LastSummaryHash = 0;
    }
}

// ============================================================================
// Bindings
// ============================================================================

FText SZMRogueOverlay::GetRoomHeaderText() const
{
    const AZMRogueGameMode* GM = GetGM();
    if (!GM) return FText::GetEmpty();
    const int32 Alive = GM->GetAliveEnemyCount();
    const FString Status = (Alive <= 0) ? TEXT("✦ 已清空") : FString::Printf(TEXT("剩余 %d 敌"), Alive);
    return FText::FromString(FString::Printf(TEXT("第 %d 房 · %s · %d 金币"), GM->GetCurrentRoom(), *Status, GM->GetGold()));
}

FText SZMRogueOverlay::GetHpLabelText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    if (!P) return FText::FromString(TEXT("生命 100 / 100"));
    if (P->GetCurrentShield() > 0.5f)
    {
        return FText::FromString(FString::Printf(TEXT("生命 %.0f / %.0f  (+%.0f 盾)"), P->GetCurrentHealth(), P->GetMaxHealth(), P->GetCurrentShield()));
    }
    return FText::FromString(FString::Printf(TEXT("生命 %.0f / %.0f"), P->GetCurrentHealth(), P->GetMaxHealth()));
}

FText SZMRogueOverlay::GetVolumeLabelText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const float Vol = (P && P->GetSlimeVolumeControl()) ? P->GetSlimeVolumeControl()->GetCurrentVolume() : 1.f;
    const float Food = (P && P->GetCombatSystem()) ? P->GetCombatSystem()->GetNutrition() : 0.f;
    return FText::FromString(FString::Printf(TEXT("体积 %.2f  养分 %.0f"), Vol, Food));
}

FText SZMRogueOverlay::GetBlobsLabelText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
    const int32 Cur = C ? C->GetActiveBlobCount() : 0;
    const int32 MaxB = C ? C->BuildStats.MaxActiveBlobs : 8;
    return FText::FromString(FString::Printf(TEXT("场上黏液: %d / %d"), Cur, MaxB));
}

FText SZMRogueOverlay::GetStatePillText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const AZMRogueGameMode* GM = GetGM();
    if (!P || !GM) return FText::FromString(TEXT("常态"));
    if (P->IsDead()) return FText::FromString(TEXT("状态: 凝胶溃散"));
    if (GM->GetRunState() == EZMRogueRunState::Drafting) return FText::FromString(TEXT("状态: 三选一构筑"));
    if (GM->GetRunState() == EZMRogueRunState::SummaryPaused) return FText::FromString(TEXT("状态: 本局结算"));
    if (P->IsPuddleSliding()) return FText::FromString(TEXT("状态: 化滩无敌"));
    if (P->IsHydroLunging()) return FText::FromString(TEXT("状态: 蓄压扑砸"));
    if (P->IsChargingLunge()) return FText::FromString(P->GetLungeChargeAlpha() >= 0.75f ? TEXT("状态: 蓄满待发") : TEXT("状态: 蓄压中"));
    return FText::FromString(TEXT("状态: 战斗中"));
}

FText SZMRogueOverlay::GetBestRecallText() const
{
    const AZMRogueGameMode* GM = GetGM();
    return FText::FromString(FString::Printf(TEXT("最高回流: %d"), GM ? GM->GetBestRecallDamage() : 0));
}

FText SZMRogueOverlay::GetRecallBannerText() const
{
    const AZMRogueGameMode* GM = GetGM();
    return FText::FromString(FString::Printf(TEXT("暴力回抽爆发 %d 伤害!"), GM ? GM->GetLastRecallDamage() : 0));
}

FText SZMRogueOverlay::GetMimicLabelText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
    if (!C) return FText::FromString(TEXT("纯流体"));
    if (C->MimicCore == ESlimeMimicCore::PickaxeScythe) return FText::FromString(C->IsPickaxeOutOnField() ? TEXT("外放·按E") : TEXT("矿镐锁镰"));
    if (C->MimicCore == ESlimeMimicCore::CrystalSpines) return FText::FromString(TEXT("晶虫海胆"));
    return FText::FromString(TEXT("纯流体"));
}

FText SZMRogueOverlay::GetCastLabelText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    return FText::FromString((P && P->IsPuddleSliding()) ? TEXT("破滩突刺!") : TEXT("甩胶连射"));
}

FText SZMRogueOverlay::GetLungeCdText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const float Cd = P ? P->GetLungeCooldownRemaining() : 0.f;
    return (Cd > 0.05f) ? FText::FromString(FString::Printf(TEXT("CD %.1fs"), Cd)) : FText::FromString(TEXT("就绪"));
}

FText SZMRogueOverlay::GetPuddleCdText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const float Cd = P ? P->GetPuddleCooldownRemaining() : 0.f;
    return (Cd > 0.05f) ? FText::FromString(FString::Printf(TEXT("CD %.1fs"), Cd)) : FText::FromString(TEXT("就绪"));
}

FText SZMRogueOverlay::GetRecallCdText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const USlimeCombatComponent* Combat = P ? P->GetCombatSystem() : nullptr;
    if (Combat && Combat->HasRecallInFlight()) return FText::FromString(TEXT("回收中"));
    const float Cd = P ? P->GetRecallCooldownRemaining() : 0.f;
    if (Cd <= 0.05f && (!Combat || Combat->GetReadyRecallBlobCount() == 0))
        return FText::FromString(TEXT("待挂胶"));
    return (Cd > 0.05f) ? FText::FromString(FString::Printf(TEXT("CD %.1fs"), Cd)) : FText::FromString(TEXT("就绪"));
}

FText SZMRogueOverlay::GetRecallBlobBadgeText() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const int32 Ready = (P && P->GetCombatSystem()) ? P->GetCombatSystem()->GetReadyRecallBlobCount() : 0;
    return FText::FromString(FString::Printf(TEXT("回抽 (%d团)"), Ready));
}

TOptional<float> SZMRogueOverlay::GetHpPercent() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    if (!P) return 1.f;
    return FMath::Clamp(P->GetCurrentHealth() / FMath::Max(1.f, P->GetMaxHealth()), 0.f, 1.f);
}

TOptional<float> SZMRogueOverlay::GetShieldPercent() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    if (!P) return 0.f;
    return FMath::Clamp(P->GetCurrentShield() / FMath::Max(1.f, P->GetMaxHealth()), 0.f, 0.5f);
}

TOptional<float> SZMRogueOverlay::GetVolumePercent() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const float Vol = (P && P->GetSlimeVolumeControl()) ? P->GetSlimeVolumeControl()->GetCurrentVolume() : 1.f;
    return FMath::Clamp(Vol / 3.0f, 0.f, 1.f);
}

TOptional<float> SZMRogueOverlay::GetBlobsPercent() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
    if (!C) return 0.f;
    return FMath::Clamp(static_cast<float>(C->GetActiveBlobCount()) / FMath::Max(1.f, static_cast<float>(C->BuildStats.MaxActiveBlobs)), 0.f, 1.f);
}

TOptional<float> SZMRogueOverlay::GetLungeChargePercent() const
{
    const AZMPlayerCharacter* P = GetPlayer();
    return P ? P->GetLungeChargeAlpha() : 0.f;
}

EVisibility SZMRogueOverlay::GetBossHudVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && GM->GetActiveBoss() != nullptr) ? EVisibility::Visible : EVisibility::Collapsed;
}

FText SZMRogueOverlay::GetBossBadgeText() const
{
    const AZMRogueGameMode* GM = GetGM();
    const AZMRogueEnemy* Boss = GM ? GM->GetActiveBoss() : nullptr;
    if (!Boss) return FText::GetEmpty();
    if (Boss->IsBossExecuteReady()) return FText::FromString(TEXT("可终结吞噬"));
    return FText::FromString(Boss->GetBossPhase() == 2
        ? FString::Printf(TEXT("二阶段 · %dF"), GM->GetCurrentRoom())
        : FString::Printf(TEXT("BOSS · %dF"), GM->GetCurrentRoom()));
}

FText SZMRogueOverlay::GetBossNameText() const
{
    const AZMRogueGameMode* GM = GetGM();
    const AZMRogueEnemy* Boss = GM ? GM->GetActiveBoss() : nullptr;
    return Boss ? FText::FromString(Boss->GetDisplayName()) : FText::GetEmpty();
}

FText SZMRogueOverlay::GetBossHpText() const
{
    const AZMRogueGameMode* GM = GetGM();
    const AZMRogueEnemy* Boss = GM ? GM->GetActiveBoss() : nullptr;
    if (!Boss) return FText::GetEmpty();
    return FText::FromString(FString::Printf(TEXT("%.0f / %.0f"), FMath::Max(0.f, Boss->GetCurrentHealth()), Boss->GetMaxHealth()));
}

FText SZMRogueOverlay::GetBossStatusText() const
{
    const AZMRogueGameMode* GM = GetGM();
    AZMRogueEnemy* Boss = GM ? GM->GetActiveBoss() : nullptr;
    if (!Boss) return FText::GetEmpty();

    if (Boss->IsBossExecuteReady())
    {
        return FText::FromString(TEXT("★ 核心裸露！按 Q 扑砸直接终结吞噬 BOSS！"));
    }
    const USlimeCombatComponent* Combat = GetPlayer() ? GetPlayer()->GetCombatSystem() : nullptr;
    if (Boss->IsVortexWarningOrActive() && Combat && Combat->GetReadyRecallBlobCount() == 0)
        return FText::FromString(TEXT("吸胶预警 · 先射出黏液，再按 E 打断"));
    if (!Boss->GetBossCastLabel().IsEmpty())
    {
        return FText::FromString(Boss->GetBossCastLabel());
    }
    if (Boss->GetShredRemaining() > 0.f)
    {
        return FText::FromString(FString::Printf(TEXT("绞杀破甲虚弱中（+32%% 伤害 · 剩 %.1fs）"), Boss->GetShredRemaining()));
    }
    if (Combat && Boss->GetCoatCount() > 0)
    {
        const int32 Need = Combat->GetShredRequirement(Boss);
        return FText::FromString(FString::Printf(TEXT("挂胶 %d/%d · %s"), Boss->GetCoatCount(), Need,
            Boss->GetCoatCount() >= Need ? TEXT("按 E 绞杀破甲") : TEXT("继续射击，或化滩穿过降低门槛")));
    }
    if (Boss->GetEnemyType() == EZMRogueEnemyType::BossJuggernaut && Boss->GetBossShield() > 0.f)
    {
        return FText::FromString(FString::Printf(TEXT("晶壳护盾 %.0f%%（挂黏液按 E 绞杀碎盾）"), Boss->GetBossShield()));
    }
    if (Boss->GetEnemyType() == EZMRogueEnemyType::BossPrismQueen)
    {
        const int32 Eggs = GM->GetAliveBossEggCount();
        return FText::FromString(Eggs > 0
            ? FString::Printf(TEXT("场上有 %d 颗晶卵回血中 · 按 Q 扑砸吞噬反噬！"), Eggs)
            : TEXT("母巢织晶者 · 注意躲避螺旋弹幕与十字激光"));
    }
    return FText::FromString(TEXT("机制：吸胶预警时按 [E] 回抽黏液，可阻止回血并打断"));
}

TOptional<float> SZMRogueOverlay::GetBossHpPercent() const
{
    const AZMRogueGameMode* GM = GetGM();
    const AZMRogueEnemy* Boss = GM ? GM->GetActiveBoss() : nullptr;
    if (!Boss) return 0.f;
    return FMath::Clamp(Boss->GetCurrentHealth() / FMath::Max(1.f, Boss->GetMaxHealth()), 0.f, 1.f);
}

TOptional<float> SZMRogueOverlay::GetBossHpTrailPercent() const
{
    return BossHpTrailRatio;
}

TOptional<float> SZMRogueOverlay::GetBossSubPercent() const
{
    const AZMRogueGameMode* GM = GetGM();
    const AZMRogueEnemy* Boss = GM ? GM->GetActiveBoss() : nullptr;
    if (!Boss) return 0.f;
    if (Boss->IsBossExecuteReady()) return 1.f;
    if (Boss->GetShredRemaining() > 0.f) return FMath::Clamp(Boss->GetShredRemaining() / 4.8f, 0.f, 1.f);
    if (Boss->GetEnemyType() == EZMRogueEnemyType::BossJuggernaut && Boss->GetBossShield() > 0.f)
    {
        return FMath::Clamp(Boss->GetBossShield() / FMath::Max(1.f, Boss->GetBossShieldMax()), 0.f, 1.f);
    }
    if (Boss->GetEnemyType() == EZMRogueEnemyType::BossPrismQueen)
    {
        return FMath::Clamp(static_cast<float>(GM->GetAliveBossEggCount()) / 3.f, 0.f, 1.f);
    }
    if (Boss->GetBossActionName() == TEXT("vortex_windup")) return FMath::Clamp(Boss->GetWindupRemaining() / 1.25f, 0.f, 1.f);
    if (Boss->GetVortexTimer() > 0.f) return FMath::Clamp(Boss->GetVortexTimer() / 2.0f, 0.f, 1.f);
    return 0.f;
}

FSlateColor SZMRogueOverlay::GetBossBarColor() const
{
    const AZMRogueGameMode* GM = GetGM();
    const AZMRogueEnemy* Boss = GM ? GM->GetActiveBoss() : nullptr;
    if (Boss && Boss->IsBossExecuteReady()) return FSlateColor(FLinearColor(0.26f, 0.88f, 0.48f));
    if (Boss && Boss->GetBossPhase() == 2) return FSlateColor(FLinearColor(0.96f, 0.42f, 0.16f));
    return FSlateColor(FLinearColor(0.88f, 0.16f, 0.30f));
}

EVisibility SZMRogueOverlay::GetDraftVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && GM->GetRunState() == EZMRogueRunState::Drafting) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SZMRogueOverlay::GetSummaryVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    if (!GM) return EVisibility::Collapsed;
    const EZMRogueRunState S = GM->GetRunState();
    return (S == EZMRogueRunState::SummaryPaused || S == EZMRogueRunState::Dead) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SZMRogueOverlay::GetRecallBannerVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && GM->IsRecallBannerActive()) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SZMRogueOverlay::GetNextBossWarnVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    if (!GM) return EVisibility::Collapsed;
    const bool bNextBoss = GM->IsDraftRoomClear() && GM->IsBossRoom(GM->GetCurrentRoom() + 1);
    return bNextBoss ? EVisibility::Visible : EVisibility::Collapsed;
}

FText SZMRogueOverlay::GetDraftTitleText() const
{
    const AZMRogueGameMode* GM = GetGM();
    if (!GM) return FText::GetEmpty();
    if (GM->IsDraftRoomClear() && GM->IsLastClearedBoss())
    {
        return FText::FromString(FString::Printf(TEXT("☠ 第 %d 房 BOSS 击破 · 领主遗物三选一"), GM->GetCurrentRoom()));
    }
    if (GM->IsDraftRoomClear())
    {
        return FText::FromString(FString::Printf(TEXT("第 %d 房清空 · 选择吞噬进化晶核"), GM->GetCurrentRoom()));
    }
    return FText::FromString(TEXT("测试抽卡 · 选择肉鸽 Build 词条"));
}

FText SZMRogueOverlay::GetDraftSubText() const
{
    const AZMRogueGameMode* GM = GetGM();
    if (GM && GM->IsDraftRoomClear() && GM->IsLastClearedBoss())
    {
        return FText::FromString(TEXT("已自动回复 35% 生命 · 本次高概率出现稀有 / 史诗 / 构筑协同词条"));
    }
    return FText::FromString(TEXT("按 1 / 2 / 3 或点击卡片选择（彩色高亮边框 = 稀有 / 史诗 / 构筑协同）"));
}

FText SZMRogueOverlay::GetNextBossWarnText() const
{
    const AZMRogueGameMode* GM = GetGM();
    const int32 NextRoom = GM ? (GM->GetCurrentRoom() + 1) : 5;
    return FText::FromString(FString::Printf(TEXT("⚠ 警告：下一房（第 %d 房）为领主 BOSS 战 · 建议优先选择破甲 / 生存强化"), NextRoom));
}

FText SZMRogueOverlay::GetRerollButtonText() const
{
    const AZMRogueGameMode* GM = GetGM();
    if (!GM) return FText::GetEmpty();
    const int32 Left = AZMRogueGameMode::MaxDraftRerolls - GM->GetDraftRerollsUsed();
    const int32 Cost = GM->GetRerollCost();
    if (Left <= 0)
    {
        return FText::FromString(FString::Printf(TEXT("刷新已达上限 (0/%d)"), AZMRogueGameMode::MaxDraftRerolls));
    }
    if (GM->GetGold() < Cost)
    {
        return FText::FromString(FString::Printf(TEXT("刷新词条 (%d 金币 · 剩 %d/%d · 金币不足)"), Cost, Left, AZMRogueGameMode::MaxDraftRerolls));
    }
    return FText::FromString(FString::Printf(TEXT("[R] 刷新词条 (-%d 金币 · 剩 %d/%d)"), Cost, Left, AZMRogueGameMode::MaxDraftRerolls));
}

bool SZMRogueOverlay::IsRerollEnabled() const
{
    const AZMRogueGameMode* GM = GetGM();
    if (!GM) return false;
    return (GM->GetDraftRerollsUsed() < AZMRogueGameMode::MaxDraftRerolls) && (GM->GetGold() >= GM->GetRerollCost());
}

FText SZMRogueOverlay::GetSummaryTitleText() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && GM->IsSummaryManualMode())
        ? FText::FromString(TEXT("本局结算 · 构筑与属性总览"))
        : FText::FromString(TEXT("凝胶溃散 · 挑战结束"));
}

FText SZMRogueOverlay::GetSummarySubText() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && GM->IsSummaryManualMode())
        ? FText::FromString(TEXT("随时查看当前完整属性与全部已获取词条（按 Esc/Tab 继续战斗 · R 重新开局）"))
        : FText::FromString(TEXT("按 Enter / R 快速重新开局，或保留当前构筑复活重打本房"));
}

EVisibility SZMRogueOverlay::GetManualResumeVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && GM->IsSummaryManualMode()) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SZMRogueOverlay::GetDeathReviveVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && !GM->IsSummaryManualMode()) ? EVisibility::Visible : EVisibility::Collapsed;
}

FText SZMRogueOverlay::GetSummaryKpiRoom() const
{
    const AZMRogueGameMode* GM = GetGM();
    return FText::FromString(FString::Printf(TEXT("第 %d 房"), GM ? GM->GetCurrentRoom() : 1));
}

FText SZMRogueOverlay::GetSummaryKpiKills() const
{
    const AZMRogueGameMode* GM = GetGM();
    return FText::FromString(FString::Printf(TEXT("%d"), GM ? GM->GetRunKills() : 0));
}

FText SZMRogueOverlay::GetSummaryKpiBestRecall() const
{
    const AZMRogueGameMode* GM = GetGM();
    return FText::FromString(FString::Printf(TEXT("%d"), GM ? GM->GetBestRecallDamage() : 0));
}

FText SZMRogueOverlay::GetSummaryKpiGoldVol() const
{
    const AZMRogueGameMode* GM = GetGM();
    const AZMPlayerCharacter* P = GetPlayer();
    const float BaseVol = (P && P->GetSlimeVolumeControl()) ? P->GetSlimeVolumeControl()->GetBaseVolume() : 1.f;
    return FText::FromString(FString::Printf(TEXT("%d 金 · %.2f"), GM ? GM->GetGold() : 0, BaseVol));
}
