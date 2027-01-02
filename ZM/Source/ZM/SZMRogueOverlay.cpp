#include "SZMRogueOverlay.h"

#include "Brushes/SlateRoundedBoxBrush.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SViewport.h"
#include "Engine/World.h"
#include "SlimeBuildStats.h"
#include "SlimeCombatComponent.h"
#include "SlimeVolumeComponent.h"
#include "Styling/CoreStyle.h"
#include "Styling/SlateTypes.h"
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
#include "ZMRogueSaveGame.h"
#include "ZMRogueUpgradeCatalog.h"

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

    static FLinearColor PanelBg(float Alpha = 0.88f)
    {
        return FLinearColor(0.035f, 0.052f, 0.095f, Alpha);
    }

    // --- V0.20.2 Dark Crystal-Glass Slate Style System (lifetime-safe static brushes) ---
    static const FSlateBrush* GlassPanelBrush()
    {
        static const FSlateRoundedBoxBrush Brush(
            FLinearColor(0.045f, 0.068f, 0.120f, 0.90f),
            12.f,
            FLinearColor(0.28f, 0.42f, 0.62f, 0.55f),
            1.5f);
        return &Brush;
    }

    static const FSlateBrush* ModalGlassBrush()
    {
        static const FSlateRoundedBoxBrush Brush(
            FLinearColor(0.038f, 0.055f, 0.105f, 0.96f),
            16.f,
            FLinearColor(0.88f, 0.72f, 0.34f, 0.65f),
            2.0f);
        return &Brush;
    }

    static const FSlateBrush* BossGlassBrush()
    {
        static const FSlateRoundedBoxBrush Brush(
            FLinearColor(0.09f, 0.028f, 0.050f, 0.92f),
            12.f,
            FLinearColor(0.92f, 0.30f, 0.34f, 0.72f),
            1.8f);
        return &Brush;
    }

    static const FSlateBrush* SkillTileBrush()
    {
        static const FSlateRoundedBoxBrush Brush(
            FLinearColor(0.048f, 0.072f, 0.128f, 0.90f),
            10.f,
            FLinearColor(0.26f, 0.40f, 0.58f, 0.58f),
            1.4f);
        return &Brush;
    }

    static const FSlateBrush* PillBrush()
    {
        static const FSlateRoundedBoxBrush Brush(FLinearColor::White, 8.f);
        return &Brush;
    }

    static const FSlateBrush* MedallionBrush()
    {
        static const FSlateRoundedBoxBrush Brush(
            FLinearColor(0.08f, 0.12f, 0.20f, 0.96f),
            22.f,
            FLinearColor(0.95f, 0.85f, 0.50f, 0.65f),
            1.5f);
        return &Brush;
    }

    static const FSlateBrush* SoftRoundedBrush()
    {
        static const FSlateRoundedBoxBrush Brush(FLinearColor::White, 11.f);
        return &Brush;
    }

    static const FProgressBarStyle* RoundedBarStyle()
    {
        static FProgressBarStyle Style = []()
        {
            FProgressBarStyle S;
            S.SetBackgroundImage(FSlateRoundedBoxBrush(FLinearColor(0.02f, 0.03f, 0.06f, 0.92f), 5.f, FLinearColor(0.18f, 0.26f, 0.38f, 0.55f), 1.f));
            S.SetFillImage(FSlateRoundedBoxBrush(FLinearColor::White, 5.f));
            S.SetMarqueeImage(FSlateRoundedBoxBrush(FLinearColor::White, 5.f));
            return S;
        }();
        return &Style;
    }

    static const FProgressBarStyle* TransparentTrackBarStyle()
    {
        static FProgressBarStyle Style = []()
        {
            FProgressBarStyle S;
            S.SetBackgroundImage(*FCoreStyle::Get().GetBrush("NoBrush"));
            S.SetFillImage(FSlateRoundedBoxBrush(FLinearColor::White, 5.f));
            S.SetMarqueeImage(FSlateRoundedBoxBrush(FLinearColor::White, 5.f));
            return S;
        }();
        return &Style;
    }

    static const FButtonStyle* DarkCardButtonStyle()
    {
        static FButtonStyle Style = []()
        {
            FButtonStyle S = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
            S.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.065f, 0.095f, 0.165f, 0.98f), 10.f, FLinearColor(0.24f, 0.34f, 0.50f, 0.45f), 1.f));
            S.SetHovered(FSlateRoundedBoxBrush(FLinearColor(0.105f, 0.155f, 0.260f, 0.99f), 10.f, FLinearColor(0.98f, 0.86f, 0.42f, 0.92f), 1.8f));
            S.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.050f, 0.075f, 0.130f, 0.99f), 10.f, FLinearColor(0.55f, 0.92f, 0.82f, 0.95f), 1.8f));
            S.SetDisabled(FSlateRoundedBoxBrush(FLinearColor(0.045f, 0.055f, 0.085f, 0.85f), 10.f, FLinearColor(0.16f, 0.20f, 0.28f, 0.35f), 1.f));
            S.SetNormalPadding(FMargin(0.f));
            S.SetPressedPadding(FMargin(0.f, 1.f, 0.f, 0.f));
            return S;
        }();
        return &Style;
    }

    static const FButtonStyle* PillActionButtonStyle()
    {
        static FButtonStyle Style = []()
        {
            FButtonStyle S = FCoreStyle::Get().GetWidgetStyle<FButtonStyle>("Button");
            S.SetNormal(FSlateRoundedBoxBrush(FLinearColor(0.12f, 0.18f, 0.30f, 0.92f), 7.f, FLinearColor(0.36f, 0.52f, 0.74f, 0.65f), 1.2f));
            S.SetHovered(FSlateRoundedBoxBrush(FLinearColor(0.18f, 0.28f, 0.46f, 0.98f), 7.f, FLinearColor(0.65f, 0.88f, 1.0f, 0.90f), 1.4f));
            S.SetPressed(FSlateRoundedBoxBrush(FLinearColor(0.09f, 0.14f, 0.24f, 0.98f), 7.f, FLinearColor(0.45f, 0.72f, 0.95f, 0.85f), 1.4f));
            S.SetDisabled(FSlateRoundedBoxBrush(FLinearColor(0.08f, 0.10f, 0.16f, 0.70f), 7.f, FLinearColor(0.20f, 0.24f, 0.32f, 0.35f), 1.f));
            S.SetNormalPadding(FMargin(0.f));
            S.SetPressedPadding(FMargin(0.f, 1.f, 0.f, 0.f));
            return S;
        }();
        return &Style;
    }
}

AZMPlayerCharacter* SZMRogueOverlay::GetPlayer() const
{
    AZMRogueGameMode* GM = GetGM();
    return GM ? GM->GetSlimePlayer() : nullptr;
}

FReply SZMRogueOverlay::HandledWithViewportFocus() const
{
    // Buttons keep their mouse actions but must not retain keyboard focus
    // and steal the game's Tab/Enter/Space shortcuts on the next key press.
    FReply Reply = FReply::Handled();
    if (const auto* GM = GetGM(); GM && GM->GetWorld())
        if (UGameViewportClient* Viewport = GM->GetWorld()->GetGameViewport())
            if (const TSharedPtr<SViewport> Widget = Viewport->GetGameViewportWidget(); Widget.IsValid())
                Reply.SetUserFocus(Widget.ToSharedRef(), EFocusCause::SetDirectly);
    return Reply;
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

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        + SOverlay::Slot()
        .HAlign(HAlign_Right)
        .VAlign(VAlign_Fill)
        .Padding(FMargin(0.f, 14.f, 14.f, 14.f))
        [
            BuildLabPanel()
        ]
#endif

        // 4. 3-Choice Upgrade Draft Modal
        + SOverlay::Slot()
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        [
            BuildDraftModal()
        ]

        // 4b. 2-Choice Next Room Route Modal
        + SOverlay::Slot()
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        [
            BuildRouteModal()
        ]

        // 4c. 4-Offer Supply Shop Modal
        + SOverlay::Slot()
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        [
            BuildShopModal()
        ]

        // 4d. 15F Victory Celebration Modal
        + SOverlay::Slot()
        .HAlign(HAlign_Fill)
        .VAlign(VAlign_Fill)
        [
            BuildVictoryModal()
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
            .IsFocusable(false)
            .ButtonStyle(PillActionButtonStyle())
            .OnClicked(OnClick)
            .ContentPadding(FMargin(8.f, 4.f))
            [
                SNew(STextBlock)
                .Text(Label)
                .Font(UiFont(9, true))
                .ColorAndOpacity(FLinearColor(0.88f, 0.94f, 1.0f))
            ];
    };

    return SNew(SBorder)
        .BorderImage(GlassPanelBrush())
        .Padding(FMargin(14.f, 12.f))
        [
            SNew(SBox)
            .WidthOverride(306.f)
            [
                SNew(SVerticalBox)

                // Room / Enemies / Gold header
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 8.f)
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
                    .ColorAndOpacity(FLinearColor(0.96f, 0.97f, 0.99f))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 3.f, 0.f, 6.f)
                [
                    SNew(SOverlay)
                    + SOverlay::Slot()
                    [
                        SNew(SBox).HeightOverride(13.f)
                        [
                            SNew(SProgressBar)
                            .Style(RoundedBarStyle())
                            .Percent(this, &SZMRogueOverlay::GetHpPercent)
                            .FillColorAndOpacity(FLinearColor(0.94f, 0.24f, 0.36f))
                        ]
                    ]
                    + SOverlay::Slot().VAlign(VAlign_Top)
                    [
                        SNew(SBox).HeightOverride(5.f)
                        [
                            SNew(SProgressBar)
                            .Style(TransparentTrackBarStyle())
                            .Percent(this, &SZMRogueOverlay::GetShieldPercent)
                            .FillColorAndOpacity(FLinearColor(0.36f, 0.86f, 1.0f))
                        ]
                    ]
                ]

                // Volume bar
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 1.f)
                [
                    SNew(STextBlock)
                    .Text(this, &SZMRogueOverlay::GetVolumeLabelText)
                    .Font(UiFont(10))
                    .ColorAndOpacity(FLinearColor(0.55f, 0.96f, 0.86f))
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 6.f)
                [
                    SNew(SBox).HeightOverride(8.f)
                    [
                        SNew(SProgressBar)
                        .Style(RoundedBarStyle())
                        .Percent(this, &SZMRogueOverlay::GetVolumePercent)
                        .FillColorAndOpacity(FLinearColor(0.14f, 0.88f, 0.78f))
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
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 8.f)
                [
                    SNew(SBox).HeightOverride(7.f)
                    [
                        SNew(SProgressBar)
                        .Style(RoundedBarStyle())
                        .Percent(this, &SZMRogueOverlay::GetBlobsPercent)
                        .FillColorAndOpacity(FLinearColor(0.98f, 0.58f, 0.16f))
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
                            return HandledWithViewportFocus();
                        }))
                    ]
                    + SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
                    [
                        MakeQuickBtn(FText::FromString(TEXT("[M] 内核")), FOnClicked::CreateLambda([this]()
                        {
                            if (AZMRogueGameMode* GM = GetGM()) GM->CycleMimicCore();
                            return HandledWithViewportFocus();
                        }))
                    ]
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
                    + SHorizontalBox::Slot().AutoWidth().Padding(0.f, 0.f, 4.f, 0.f)
                    [
                        MakeQuickBtn(FText::FromString(TEXT("[F6] 抽卡")), FOnClicked::CreateLambda([this]()
                        {
                            if (AZMRogueGameMode* GM = GetGM()) GM->TriggerTestDraft();
                            return HandledWithViewportFocus();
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
                            return HandledWithViewportFocus();
                        }))
                    ]
#endif
                ]
            ]
        ];
}

TSharedRef<SWidget> SZMRogueOverlay::BuildBossHud()
{
    return SNew(SBorder)
        .Visibility(this, &SZMRogueOverlay::GetBossHudVisibility)
        .BorderImage(BossGlassBrush())
        .Padding(FMargin(18.f, 12.f))
        [
            SNew(SBox)
            .WidthOverride(560.f)
            [
                SNew(SVerticalBox)

                // Top header: Badge + Boss Name + Numeric HP
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 10.f, 0.f)
                    [
                        SNew(SBorder)
                        .BorderImage(PillBrush())
                        .BorderBackgroundColor(FLinearColor(0.76f, 0.14f, 0.24f, 0.96f))
                        .Padding(FMargin(9.f, 2.5f))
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
                        .Font(UiFont(14, true))
                        .ColorAndOpacity(FLinearColor(1.0f, 0.94f, 0.94f))
                    ]
                    + SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SSpacer) ]
                    + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text(this, &SZMRogueOverlay::GetBossHpText)
                        .Font(UiFont(11, true))
                        .ColorAndOpacity(FLinearColor(1.0f, 0.80f, 0.82f))
                    ]
                ]

                // Lagged HP trail + actual Boss HP fill
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
                [
                    SNew(SOverlay)
                    + SOverlay::Slot()
                    [
                        SNew(SBox).HeightOverride(15.f)
                        [
                            SNew(SProgressBar)
                            .Style(RoundedBarStyle())
                            .Percent(this, &SZMRogueOverlay::GetBossHpTrailPercent)
                            .FillColorAndOpacity(FLinearColor(0.99f, 0.78f, 0.28f, 0.88f))
                        ]
                    ]
                    + SOverlay::Slot()
                    [
                        SNew(SBox).HeightOverride(15.f)
                        [
                            SNew(SProgressBar)
                            .Style(TransparentTrackBarStyle())
                            .Percent(this, &SZMRogueOverlay::GetBossHpPercent)
                            .FillColorAndOpacity(this, &SZMRogueOverlay::GetBossBarColor)
                        ]
                    ]
                ]

                // Sub-bar (Shield / Shred / Eggs / Vortex)
                + SVerticalBox::Slot().AutoHeight().Padding(0.f, 4.f, 0.f, 5.f)
                [
                    SNew(SBox).HeightOverride(6.f)
                    [
                        SNew(SProgressBar)
                        .Style(RoundedBarStyle())
                        .Percent(this, &SZMRogueOverlay::GetBossSubPercent)
                        .FillColorAndOpacity(FLinearColor(0.24f, 0.80f, 1.0f))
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
            .BorderImage(SkillTileBrush())
            .Padding(FMargin(10.f, 8.f))
            [
                SNew(SBox)
                .WidthOverride(98.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 4.f)
                    [
                        SNew(SBorder)
                        .BorderImage(PillBrush())
                        .BorderBackgroundColor(FLinearColor(Accent.R * 0.28f, Accent.G * 0.28f, Accent.B * 0.28f, 0.92f))
                        .Padding(FMargin(8.f, 1.5f))
                        [
                            SNew(STextBlock)
                            .Text(KeyLabel)
                            .Font(UiFont(9, true))
                            .ColorAndOpacity(Accent)
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 1.f, 0.f, 3.f)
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
                        .ColorAndOpacity(FLinearColor(0.76f, 0.86f, 0.96f))
                    ]
                ]
            ];
    };

    return SNew(SVerticalBox)
        // V0.20.2 Sleek Rounded Capsule Ink Tank reserve bar (visible in InkSplatter form)
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 6.f)
        [
            SNew(SBorder)
            .Visibility_Lambda([this]()
            {
                const AZMPlayerCharacter* P = GetPlayer();
                const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                return (C && C->GetAttackForm() == ESlimeAttackForm::InkSplatter) ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .BorderImage(GlassPanelBrush())
            .Padding(FMargin(14.f, 7.f))
            [
                SNew(SBox).WidthOverride(400.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 4.f)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this]()
                        {
                            const AZMPlayerCharacter* P = GetPlayer();
                            const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                            if (!C) return FText::GetEmpty();
                            const int32 Pct = FMath::RoundToInt(C->GetInkReservePercent() * 100.f);
                            if (C->IsInkReserveMode())
                            {
                                return FText::FromString(C->IsInkRegenerating()
                                    ? TEXT("★ 墨量耗尽 · 站墨充能中（可挥吸能酸鞭）")
                                    : TEXT("[!] 墨量耗尽 · 停火站墨回补 / 左键吸能酸鞭保底"));
                            }
                            if (C->IsInkRegenerating())
                            {
                                return FText::FromString(FString::Printf(TEXT("★ 站墨充能中 · 墨量储备 %d%%"), Pct));
                            }
                            if (Pct <= 30)
                            {
                                return FText::FromString(FString::Printf(TEXT("墨量偏低 %d%% · 停火站墨可速回"), Pct));
                            }
                            return FText::FromString(FString::Printf(TEXT("◉ 墨量储备 %d%%（连续喷射消耗体积）"), Pct));
                        })
                        .Font(UiFont(10, true))
                        .ColorAndOpacity_Lambda([this]()
                        {
                            const AZMPlayerCharacter* P = GetPlayer();
                            const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                            if (!C) return FSlateColor(FLinearColor::White);
                            if (C->IsInkReserveMode()) return FSlateColor(FLinearColor(1.0f, 0.42f, 0.36f));
                            if (C->IsInkRegenerating()) return FSlateColor(FLinearColor(0.45f, 1.0f, 0.85f));
                            if (C->GetInkReservePercent() <= 0.30f) return FSlateColor(FLinearColor(1.0f, 0.78f, 0.30f));
                            return FSlateColor(FLinearColor(0.65f, 0.98f, 0.86f));
                        })
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SNew(SBox).HeightOverride(10.f)
                        [
                            SNew(SProgressBar)
                            .Style(RoundedBarStyle())
                            .Percent_Lambda([this]() -> TOptional<float>
                            {
                                const AZMPlayerCharacter* P = GetPlayer();
                                const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                                return C ? C->GetInkReservePercent() : 1.f;
                            })
                            .FillColorAndOpacity_Lambda([this]()
                            {
                                const AZMPlayerCharacter* P = GetPlayer();
                                const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                                if (!C) return FSlateColor(FLinearColor(0.08f, 0.90f, 0.72f));
                                if (C->IsInkReserveMode()) return FSlateColor(FLinearColor(0.95f, 0.25f, 0.22f));
                                if (C->GetInkReservePercent() <= 0.30f) return FSlateColor(FLinearColor(0.98f, 0.68f, 0.18f));
                                return FSlateColor(C->IsInkRegenerating() ? FLinearColor(0.32f, 1.0f, 0.86f) : FLinearColor(0.08f, 0.88f, 0.72f));
                            })
                        ]
                    ]
                ]
            ]
        ]
        // V0.20.2 Rounded MawDevour Frenzy badge
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 5.f)
        [
            SNew(SBorder)
            .Visibility_Lambda([this]()
            {
                const AZMPlayerCharacter* P = GetPlayer();
                const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                return (C && C->GetDevourFrenzyStacks() > 0) ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .BorderImage(PillBrush())
            .BorderBackgroundColor(FLinearColor(0.46f, 0.10f, 0.08f, 0.92f))
            .Padding(FMargin(16.f, 4.f))
            [
                SNew(STextBlock)
                .Text_Lambda([this]()
                {
                    const AZMPlayerCharacter* P = GetPlayer();
                    const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                    const int32 S = C ? C->GetDevourFrenzyStacks() : 0;
                    const float Rem = C ? C->GetDevourFrenzyRemaining() : 0.f;
                    return FText::FromString(FString::Printf(TEXT("✦ 暴食狂热 ×%d/5 · 攻速+%d%% 移速+%d%% 范围+%d%% (%.1fs)"),
                        S, S * 12, S * 6, S * 10, Rem));
                })
                .Font(UiFont(10, true))
                .ColorAndOpacity(FLinearColor(1.0f, 0.86f, 0.44f))
            ]
        ]
        // V0.20.2 Rounded Hunting Frenzy pill
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 4.f)
        [
            SNew(SBorder)
            .Visibility_Lambda([this]()
            {
                const AZMPlayerCharacter* P = GetPlayer();
                const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                return (C && C->GetHuntFrenzyStacks() > 0) ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .BorderImage(PillBrush())
            .BorderBackgroundColor(FLinearColor(0.36f, 0.20f, 0.05f, 0.92f))
            .Padding(FMargin(14.f, 3.5f))
            [
                SNew(STextBlock)
                .Text_Lambda([this]()
                {
                    const AZMPlayerCharacter* P = GetPlayer();
                    const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                    const int32 S = C ? C->GetHuntFrenzyStacks() : 0;
                    return FText::FromString(FString::Printf(TEXT("◈ 狩猎狂潮 ×%d/5 · 移速/攻速狂飙"), S));
                })
                .Font(UiFont(10, true))
                .ColorAndOpacity(FLinearColor(1.0f, 0.90f, 0.45f))
            ]
        ]
        // Rounded Slime Turf standing buff badge
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 6.f)
        [
            SNew(SBorder)
            .Visibility_Lambda([this]()
            {
                const AZMPlayerCharacter* P = GetPlayer();
                return (P && P->IsPlayerOnTurf()) ? EVisibility::Visible : EVisibility::Collapsed;
            })
            .BorderImage(PillBrush())
            .BorderBackgroundColor(FLinearColor(0.05f, 0.40f, 0.34f, 0.92f))
            .Padding(FMargin(14.f, 3.5f))
            [
                SNew(STextBlock)
                .Text(FText::FromString(TEXT("◉ 粘液领地 · 移速 +22% · 持续回血 · 敌减速易伤")))
                .Font(UiFont(10, true))
                .ColorAndOpacity(FLinearColor(0.58f, 1.0f, 0.88f))
            ]
        ]
        // Clean 6-slot crystal-glass skill dock
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)
            [
                MakeSlotCard(
                    FText::FromString(TEXT("LMB")),
                    TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetCastLabelText)),
                    TAttribute<FText>::CreateLambda([this]()
                    {
                        const AZMPlayerCharacter* P = GetPlayer();
                        const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
                        if (C && C->IsInkReserveMode()) return FText::FromString(TEXT("低体吸能保底"));
                        const int32 Step = C ? C->GetNextComboStep() : 0;
                        if (C && C->GetAttackForm() == ESlimeAttackForm::MawDevour && Step == 2)
                        {
                            return FText::FromString(TEXT("◆ ◆ ★ 360°巨口"));
                        }
                        return FText::FromString(Step == 0 ? TEXT("◆ ◇ ◇") : (Step == 1 ? TEXT("◆ ◆ ◇") : TEXT("◆ ◆ ★")));
                    }),
                    FLinearColor(0.99f, 0.80f, 0.35f))
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)
            [
                SNew(SBorder)
                .BorderImage(SkillTileBrush())
                .Padding(FMargin(10.f, 8.f))
                [
                    SNew(SBox).WidthOverride(102.f)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 0.f, 0.f, 4.f)
                        [
                            SNew(SBorder)
                            .BorderImage(PillBrush())
                            .BorderBackgroundColor(FLinearColor(0.30f, 0.16f, 0.06f, 0.92f))
                            .Padding(FMargin(8.f, 1.5f))
                            [
                                SNew(STextBlock).Text(FText::FromString(TEXT("Q / 右键"))).Font(UiFont(9, true)).ColorAndOpacity(FLinearColor(0.99f, 0.62f, 0.26f))
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 1.f, 0.f, 2.f)
                        [
                            SNew(STextBlock).Text(FText::FromString(TEXT("蓄压扑砸"))).Font(UiFont(11, true)).ColorAndOpacity(FLinearColor::White)
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f)
                        [
                            SNew(SBox).HeightOverride(5.f)
                            [
                                SNew(SProgressBar)
                                .Style(RoundedBarStyle())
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
            + SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)
            [
                MakeSlotCard(
                    FText::FromString(TEXT("Shift")),
                    FText::FromString(TEXT("化滩冲刺")),
                    TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetPuddleCdText)),
                    FLinearColor(0.26f, 0.96f, 0.76f))
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)
            [
                MakeSlotCard(
                    FText::FromString(TEXT("E")),
                    TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetRecallBlobBadgeText)),
                    TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetRecallCdText)),
                    FLinearColor(0.98f, 0.44f, 0.56f))
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)
            [
                MakeSlotCard(
                    FText::FromString(TEXT("Space")),
                    FText::FromString(TEXT("跃起躲波")),
                    FText::FromString(TEXT("可越过岩波")),
                    FLinearColor(0.70f, 0.86f, 1.0f))
            ]
            + SHorizontalBox::Slot().AutoWidth().Padding(4.f, 0.f)
            [
                MakeSlotCard(
                    FText::FromString(TEXT("M")),
                    TAttribute<FText>::Create(TAttribute<FText>::FGetter::CreateSP(this, &SZMRogueOverlay::GetMimicLabelText)),
                    FText::FromString(TEXT("半拟态内核")),
                    FLinearColor(0.48f, 0.96f, 0.66f))
            ]
        ];
}

TSharedRef<SWidget> SZMRogueOverlay::BuildDraftModal()
{
    return SNew(SBorder)
        .Visibility(this, &SZMRogueOverlay::GetDraftVisibility)
        .BorderImage(WhiteBrush())
        .BorderBackgroundColor(FLinearColor(0.015f, 0.022f, 0.045f, 0.82f))
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        [
            SNew(SBorder)
            .BorderImage(ModalGlassBrush())
            .Padding(FMargin(28.f, 22.f))
            [
                SNew(SBox)
                .WidthOverride(950.f)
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
                            .IsFocusable(false)
                            .ButtonStyle(PillActionButtonStyle())
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM())
                                {
                                    GM->SetDetailedCardsEnabled(!GM->IsDetailedCardsEnabled());
                                    LastDraftHash = 0;
                                    RebuildDraftCards();
                                }
                                return HandledWithViewportFocus();
                            })
                            .ContentPadding(FMargin(12.f, 5.f))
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
                            .Visibility_Lambda([this]()
                            {
                                const AZMRogueGameMode* GM = GetGM();
                                return (GM && GM->GetRunState() == EZMRogueRunState::OpeningDraft) ? EVisibility::Collapsed : EVisibility::Visible;
                            })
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
                            .IsFocusable(false)
                            .ButtonStyle(PillActionButtonStyle())
                            .Visibility_Lambda([this]()
                            {
                                const AZMRogueGameMode* GM = GetGM();
                                return (GM && GM->GetRunState() == EZMRogueRunState::OpeningDraft) ? EVisibility::Collapsed : EVisibility::Visible;
                            })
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
                                return HandledWithViewportFocus();
                            })
                            .ContentPadding(FMargin(14.f, 6.f))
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

        if (C.Def.bIsOpeningResonance)
        {
            FrameCol = FLinearColor(0.99f, 0.78f, 0.22f, 0.98f);
            TierBadge = TEXT("★ 开局共鸣");
            BadgeBg = FLinearColor(0.58f, 0.36f, 0.04f, 0.96f);
        }
        else if (C.Def.bIsEvolution)
        {
            FrameCol = FLinearColor(1.00f, 0.56f, 0.14f, 0.98f);
            TierBadge = TEXT("✦ 流派进化");
            BadgeBg = FLinearColor(0.64f, 0.22f, 0.04f, 0.96f);
        }
        else if (bSynergy)
        {
            FrameCol = FLinearColor(0.18f, 0.88f, 0.62f, 0.98f);
            TierBadge = TEXT("◈ 协同推荐");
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
            ? FString::Printf(TEXT("[%d] 吸收强化 · 升至 Lv.%d"), Idx + 1, C.NextStackLevel)
            : FString::Printf(TEXT("[%d] 点击或按键吸收"), Idx + 1);

        const FString Emblem = C.Def.bIsCurse ? TEXT("险")
            : (C.Def.Id == TEXT("form_barrage") ? TEXT("◈")
            : (C.Def.Id == TEXT("form_ink_turf") ? TEXT("◉")
            : (C.Def.Id == TEXT("form_maw_devour") ? TEXT("❖")
            : (C.Def.bIsEvolution ? TEXT("✦") : (bSynergy ? TEXT("◈") : TEXT("★"))))));

        TSharedRef<SVerticalBox> CardBody = SNew(SVerticalBox)
            // Top glowing color ribbon
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)
            [
                SNew(SBox).HeightOverride(4.f)
                [
                    SNew(SBorder)
                    .BorderImage(PillBrush())
                    .BorderBackgroundColor(FrameCol)
                ]
            ]
            // Category + Rarity pill row
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SBorder)
                    .BorderImage(PillBrush())
                    .BorderBackgroundColor(FLinearColor(0.14f, 0.20f, 0.32f, 0.95f))
                    .Padding(FMargin(8.f, 2.5f))
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(C.Def.CategoryLabel))
                        .Font(UiFont(9, true))
                        .ColorAndOpacity(FLinearColor(0.80f, 0.90f, 1.0f))
                    ]
                ]
                + SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SSpacer) ]
                + SHorizontalBox::Slot().AutoWidth()
                [
                    SNew(SBorder)
                    .BorderImage(PillBrush())
                    .BorderBackgroundColor(BadgeBg)
                    .Padding(FMargin(8.f, 2.5f))
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(TierBadge))
                        .Font(UiFont(9, true))
                        .ColorAndOpacity(FLinearColor::White)
                    ]
                ]
            ]
            // Emblem medallion + Bold Card Title
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 2.f, 0.f, 10.f)
            [
                SNew(SHorizontalBox)
                + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 10.f, 0.f)
                [
                    SNew(SBorder)
                    .BorderImage(MedallionBrush())
                    .Padding(FMargin(10.f, 6.f))
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(Emblem))
                        .Font(UiFont(16, true))
                        .ColorAndOpacity(FrameCol)
                    ]
                ]
                + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(C.Def.Name))
                    .Font(UiFont(15, true))
                    .ColorAndOpacity(FLinearColor::White)
                    .AutoWrapText(true)
                ]
            ]
            // Subtle divider
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 10.f)
            [
                SNew(SBox).HeightOverride(1.f)
                [
                    SNew(SBorder)
                    .BorderImage(WhiteBrush())
                    .BorderBackgroundColor(FLinearColor(0.32f, 0.44f, 0.62f, 0.35f))
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(C.Def.ShortDesc))
                .Font(UiFont(11, true))
                .ColorAndOpacity(FLinearColor(0.65f, 0.96f, 0.84f))
                .AutoWrapText(true)
            ];

        if (!C.Def.ShortNegDesc.IsEmpty())
        {
            CardBody->AddSlot().AutoHeight().Padding(0.f, 2.f, 0.f, 6.f)
            [
                SNew(SBorder)
                .BorderImage(PillBrush())
                .BorderBackgroundColor(FLinearColor(0.32f, 0.06f, 0.12f, 0.85f))
                .Padding(FMargin(8.f, 4.f))
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(C.Def.ShortNegDesc))
                    .Font(UiFont(10, true))
                    .ColorAndOpacity(FLinearColor(1.0f, 0.56f, 0.62f))
                    .AutoWrapText(true)
                ]
            ];
        }

        if (bSynergy)
        {
            CardBody->AddSlot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(FString::Printf(TEXT("◈ 与「%s」强力联动"), *C.SynergySourceName)))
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
        .Padding(FMargin(8.f, 0.f))
        [
            SNew(SBorder)
            .BorderImage(SoftRoundedBrush())
            .BorderBackgroundColor(FrameCol)
            .Padding(2.2f)
            [
                SNew(SButton)
                .IsFocusable(false)
                .ButtonStyle(DarkCardButtonStyle())
                .OnClicked_Lambda([this, Idx]()
                {
                    if (AZMRogueGameMode* Mode = GetGM()) Mode->SelectDraftChoice(Idx);
                    return HandledWithViewportFocus();
                })
                .ContentPadding(FMargin(16.f, 14.f))
                [
                    SNew(SBox)
                    .MinDesiredHeight(bDetailed ? 290.f : 230.f)
                    [
                        CardBody
                    ]
                ]
            ]
        ];
    }
}

TSharedRef<SWidget> SZMRogueOverlay::BuildRouteModal()
{
    return SNew(SBorder)
        .Visibility(this, &SZMRogueOverlay::GetRouteVisibility)
        .BorderImage(WhiteBrush())
        .BorderBackgroundColor(FLinearColor(0.015f, 0.022f, 0.045f, 0.82f))
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        [
            SNew(SBorder)
            .BorderImage(ModalGlassBrush())
            .Padding(FMargin(28.f, 22.f))
            [
                SNew(SBox)
                .WidthOverride(760.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this]()
                        {
                            const int32 NextR = GetGM() ? GetGM()->GetPendingNextRoom() : 2;
                            return FText::FromString(FString::Printf(TEXT("✦ 选择前往第 %d 房的路线"), NextR));
                        })
                        .Font(UiFont(18, true))
                        .ColorAndOpacity(FLinearColor(0.48f, 0.92f, 1.0f))
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 4.f, 0.f, 14.f)
                    [
                        SNew(STextBlock)
                        .Text(FText::FromString(TEXT("按 1 / 2 或点击路线卡开启下一房（不同房型影响怪群密度、金币与卡池品质）")))
                        .Font(UiFont(10))
                        .ColorAndOpacity(FLinearColor(0.76f, 0.82f, 0.90f))
                    ]
                    + SVerticalBox::Slot().AutoHeight()
                    [
                        SAssignNew(RouteCardContainer, SHorizontalBox)
                    ]
                ]
            ]
        ];
}

void SZMRogueOverlay::RebuildRouteCards()
{
    if (!RouteCardContainer.IsValid()) return;
    RouteCardContainer->ClearChildren();
    AZMRogueGameMode* GM = GetGM();
    if (!GM) return;

    const TArray<FZMRogueRouteOption>& Options = GM->GetCurrentRouteOptions();
    for (int32 Idx = 0; Idx < Options.Num(); ++Idx)
    {
        const FZMRogueRouteOption& Opt = Options[Idx];
        FLinearColor FrameCol = FLinearColor(0.28f, 0.38f, 0.52f, 0.96f);
        FLinearColor BadgeBg = FLinearColor(0.18f, 0.25f, 0.36f, 0.95f);
        if (Opt.bEnterShopFirst)
        {
            FrameCol = FLinearColor(0.22f, 0.86f, 0.88f, 0.98f);
            BadgeBg = FLinearColor(0.08f, 0.44f, 0.48f, 0.96f);
        }
        else if (Opt.RoomKind == EZMRogueRoomKind::Elite)
        {
            FrameCol = FLinearColor(0.98f, 0.54f, 0.16f, 0.98f);
            BadgeBg = FLinearColor(0.58f, 0.22f, 0.06f, 0.96f);
        }
        else if (Opt.RoomKind == EZMRogueRoomKind::BountySwarm)
        {
            FrameCol = FLinearColor(0.98f, 0.82f, 0.22f, 0.98f);
            BadgeBg = FLinearColor(0.50f, 0.38f, 0.04f, 0.96f);
        }

        RouteCardContainer->AddSlot()
        .FillWidth(1.f)
        .Padding(FMargin(8.f, 0.f))
        [
            SNew(SBorder)
            .BorderImage(SoftRoundedBrush())
            .BorderBackgroundColor(FrameCol)
            .Padding(2.2f)
            [
                SNew(SButton)
                .IsFocusable(false)
                .ButtonStyle(DarkCardButtonStyle())
                .OnClicked_Lambda([this, Idx]()
                {
                    if (AZMRogueGameMode* Mode = GetGM()) Mode->SelectRouteOption(Idx);
                    return HandledWithViewportFocus();
                })
                .ContentPadding(FMargin(18.f, 16.f))
                [
                    SNew(SBox)
                    .MinDesiredHeight(175.f)
                    [
                        SNew(SVerticalBox)
                        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.f, 0.f, 0.f, 10.f)
                        [
                            SNew(SBorder)
                            .BorderImage(PillBrush())
                            .BorderBackgroundColor(BadgeBg)
                            .Padding(FMargin(10.f, 3.f))
                            [
                                SNew(STextBlock)
                                .Text(FText::FromString(Opt.RewardTag))
                                .Font(UiFont(10, true))
                                .ColorAndOpacity(FLinearColor::White)
                            ]
                        ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(Opt.Title))
                            .Font(UiFont(15, true))
                            .ColorAndOpacity(FLinearColor::White)
                        ]
                        + SVerticalBox::Slot().AutoHeight()
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(Opt.Subtitle))
                            .Font(UiFont(10))
                            .ColorAndOpacity(FLinearColor(0.80f, 0.86f, 0.94f))
                            .AutoWrapText(true)
                        ]
                        + SVerticalBox::Slot().FillHeight(1.f) [ SNew(SSpacer) ]
                        + SVerticalBox::Slot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
                        [
                            SNew(STextBlock)
                            .Text(FText::FromString(FString::Printf(TEXT("按 %d 或点击进入"), Idx + 1)))
                            .Font(UiFont(10, true))
                            .ColorAndOpacity(FLinearColor(0.99f, 0.88f, 0.42f))
                        ]
                    ]
                ]
            ]
        ];
    }
}

TSharedRef<SWidget> SZMRogueOverlay::BuildShopModal()
{
    return SNew(SBorder)
        .Visibility(this, &SZMRogueOverlay::GetShopVisibility)
        .BorderImage(WhiteBrush())
        .BorderBackgroundColor(FLinearColor(0.015f, 0.022f, 0.045f, 0.84f))
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        [
            SNew(SBorder)
            .BorderImage(ModalGlassBrush())
            .Padding(FMargin(28.f, 22.f))
            [
                SNew(SBox)
                .WidthOverride(940.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                        [
                            SNew(STextBlock)
                            .Text_Lambda([this]()
                            {
                                const AZMRogueGameMode* GM = GetGM();
                                const int32 NextR = GM ? GM->GetPendingNextRoom() : 5;
                                return FText::FromString((GM && GM->IsBossRoom(NextR))
                                    ? FString::Printf(TEXT("★ Boss 前整备商店 · 备战第 %d 房领主"), NextR)
                                    : TEXT("★ 晶核整备商店 · 消费金币强化构筑"));
                            })
                            .Font(UiFont(17, true))
                            .ColorAndOpacity(FLinearColor(0.99f, 0.86f, 0.36f))
                        ]
                        + SHorizontalBox::Slot().FillWidth(1.f) [ SNew(SSpacer) ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0.f, 0.f, 12.f, 0.f)
                        [
                            SNew(STextBlock)
                            .Text_Lambda([this]()
                            {
                                const int32 G = GetGM() ? GetGM()->GetGold() : 0;
                                return FText::FromString(FString::Printf(TEXT("当前金币: %d"), G));
                            })
                            .Font(UiFont(14, true))
                            .ColorAndOpacity(FLinearColor(0.99f, 0.88f, 0.28f))
                        ]
                        + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
                        [
                            SNew(SButton)
                            .IsFocusable(false)
                            .IsEnabled_Lambda([this]()
                            {
                                const AZMRogueGameMode* GM = GetGM();
                                return GM && GM->GetShopRerollsUsed() < AZMRogueGameMode::MaxShopRerolls && GM->GetGold() >= GM->GetShopRerollCost();
                            })
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM())
                                {
                                    if (GM->RerollShopOffers())
                                    {
                                        LastShopHash = 0;
                                        RebuildShopCards();
                                    }
                                }
                                return HandledWithViewportFocus();
                            })
                            .ButtonColorAndOpacity(FLinearColor(0.24f, 0.34f, 0.56f, 0.95f))
                            .ContentPadding(FMargin(10.f, 5.f))
                            [
                                SNew(STextBlock)
                                .Text_Lambda([this]()
                                {
                                    const AZMRogueGameMode* GM = GetGM();
                                    if (!GM) return FText::GetEmpty();
                                    const int32 Left = AZMRogueGameMode::MaxShopRerolls - GM->GetShopRerollsUsed();
                                    if (Left <= 0) return FText::FromString(TEXT("刷新已用尽"));
                                    return FText::FromString(FString::Printf(TEXT("[R] 刷新货架 (-%d金 · 剩%d)"), GM->GetShopRerollCost(), Left));
                                })
                                .Font(UiFont(10, true))
                                .ColorAndOpacity(FLinearColor::White)
                            ]
                        ]
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 14.f)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this]()
                        {
                            const auto* GM = GetGM();
                            if (GM && GM->ActiveRoom() && GM->IsBossRoom(GM->GetPendingNextRoom()))
                                return FText::FromString(TEXT("按 1 / 2 / 3 / 4 购买，R 刷新货架，按 Enter / Space 离店后走入左侧首领门"));
                            return FText::FromString(TEXT("按 1 / 2 / 3 / 4 购买，R 刷新货架，完成后按 Enter / Space 进入下一房"));
                        })
                        .Font(UiFont(10))
                        .ColorAndOpacity(FLinearColor(0.76f, 0.82f, 0.90f))
                    ]
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 16.f)
                    [
                        SAssignNew(ShopCardContainer, SHorizontalBox)
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(SButton)
                        .IsFocusable(false)
                        .ButtonStyle(PillActionButtonStyle())
                        .OnClicked_Lambda([this]()
                        {
                            if (AZMRogueGameMode* GM = GetGM()) GM->LeaveShop();
                            return HandledWithViewportFocus();
                        })
                        .ContentPadding(FMargin(24.f, 10.f))
                        [
                            SNew(STextBlock)
                            .Text_Lambda([this]()
                            {
                                const auto* GM = GetGM();
                                const int32 NextR = GM ? GM->GetPendingNextRoom() : 2;
                                if (GM && GM->ActiveRoom() && GM->IsBossRoom(NextR))
                                    return FText::FromString(TEXT("整备完成 · 开启首领门 (Enter / Space)"));
                                return FText::FromString(FString::Printf(TEXT("整备完成 · 进入第 %d 房 (Enter / Space)"), NextR));
                            })
                            .Font(UiFont(12, true))
                            .ColorAndOpacity(FLinearColor::White)
                        ]
                    ]
                ]
            ]
        ];
}

void SZMRogueOverlay::RebuildShopCards()
{
    if (!ShopCardContainer.IsValid()) return;
    ShopCardContainer->ClearChildren();
    AZMRogueGameMode* GM = GetGM();
    if (!GM) return;

    const TArray<FZMRogueShopOffer>& Offers = GM->GetCurrentShopOffers();
    const int32 CurGold = GM->GetGold();
    for (int32 Idx = 0; Idx < Offers.Num(); ++Idx)
    {
        const FZMRogueShopOffer& O = Offers[Idx];
        const bool bCanBuy = GM->CanPurchaseShopOffer(Idx);
        const bool bMaxedOut = !O.bPurchased && !bCanBuy && CurGold >= O.Cost;
        const FLinearColor FrameCol = O.bPurchased
            ? FLinearColor(0.20f, 0.24f, 0.30f, 0.80f)
            : (bCanBuy
                ? (O.bIsCurse ? FLinearColor(0.74f, 0.32f, 0.96f, 0.98f) : FLinearColor(0.95f, 0.76f, 0.24f, 0.96f))
                : FLinearColor(0.36f, 0.24f, 0.28f, 0.88f));

        TSharedRef<SVerticalBox> OfferBody = SNew(SVerticalBox)
            + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Left).Padding(0.f, 0.f, 0.f, 6.f)
            [
                SNew(SBorder)
                .BorderImage(WhiteBrush())
                .BorderBackgroundColor(O.bIsCurse ? FLinearColor(0.42f, 0.14f, 0.60f, 0.95f) : FLinearColor(0.16f, 0.24f, 0.36f, 0.95f))
                .Padding(FMargin(6.f, 2.f))
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(O.Tag))
                    .Font(UiFont(9, true))
                    .ColorAndOpacity(O.bIsCurse ? FLinearColor(0.96f, 0.84f, 1.0f) : FLinearColor(0.75f, 0.92f, 1.0f))
                ]
            ]
            + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 6.f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(O.Title))
                .Font(UiFont(13, true))
                .ColorAndOpacity(O.bPurchased ? FLinearColor(0.55f, 0.60f, 0.68f) : FLinearColor::White)
                .AutoWrapText(true)
            ]
            + SVerticalBox::Slot().AutoHeight()
            [
                SNew(STextBlock)
                .Text(FText::FromString(O.Description))
                .Font(UiFont(10))
                .ColorAndOpacity(FLinearColor(0.68f, 0.92f, 0.80f))
                .AutoWrapText(true)
            ];

        if (!O.NegDescription.IsEmpty())
        {
            OfferBody->AddSlot().AutoHeight().Padding(0.f, 5.f, 0.f, 0.f)
            [
                SNew(STextBlock)
                .Text(FText::FromString(O.NegDescription))
                .Font(UiFont(10, true))
                .ColorAndOpacity(FLinearColor(0.98f, 0.48f, 0.56f))
                .AutoWrapText(true)
            ];
        }

        OfferBody->AddSlot().FillHeight(1.f) [ SNew(SSpacer) ];
        OfferBody->AddSlot().AutoHeight().Padding(0.f, 10.f, 0.f, 0.f)
        [
            SNew(STextBlock)
            .Text(FText::FromString(O.bPurchased
                ? TEXT("✓ 已购入")
                : (bMaxedOut ? TEXT("已达最大层数")
                : (bCanBuy ? FString::Printf(TEXT("[%d] %d 金币购买"), Idx + 1, O.Cost)
                           : FString::Printf(TEXT("%d 金币（金币不足）"), O.Cost)))))
            .Font(UiFont(10, true))
            .ColorAndOpacity(O.bPurchased ? FLinearColor(0.45f, 0.86f, 0.60f)
                : (bCanBuy ? FLinearColor(0.99f, 0.88f, 0.32f) : FLinearColor(0.92f, 0.45f, 0.48f)))
        ];

        ShopCardContainer->AddSlot()
        .FillWidth(1.f)
        .Padding(FMargin(6.f, 0.f))
        [
            SNew(SBorder)
            .BorderImage(SoftRoundedBrush())
            .BorderBackgroundColor(FrameCol)
            .Padding(2.0f)
            [
                SNew(SButton)
                .IsFocusable(false)
                .ButtonStyle(DarkCardButtonStyle())
                .IsEnabled(bCanBuy)
                .OnClicked_Lambda([this, Idx]()
                {
                    if (AZMRogueGameMode* Mode = GetGM())
                    {
                        if (Mode->PurchaseShopOffer(Idx))
                        {
                            LastShopHash = 0;
                            RebuildShopCards();
                        }
                    }
                    return HandledWithViewportFocus();
                })
                .ButtonColorAndOpacity(O.bPurchased ? FLinearColor(0.06f, 0.08f, 0.12f, 0.92f) : FLinearColor(0.09f, 0.12f, 0.19f, 0.98f))
                .ContentPadding(FMargin(12.f, 10.f))
                [
                    SNew(SBox)
                    .MinDesiredHeight(195.f)
                    [
                        OfferBody
                    ]
                ]
            ]
        ];
    }
}

TSharedRef<SWidget> SZMRogueOverlay::BuildVictoryModal()
{
    return SNew(SBorder)
        .Visibility(this, &SZMRogueOverlay::GetVictoryVisibility)
        .BorderImage(WhiteBrush())
        .BorderBackgroundColor(FLinearColor(0.02f, 0.03f, 0.05f, 0.84f))
        .HAlign(HAlign_Center)
        .VAlign(VAlign_Center)
        [
            SNew(SBorder)
            .BorderImage(WhiteBrush())
            .BorderBackgroundColor(FLinearColor(0.08f, 0.09f, 0.14f, 0.98f))
            .Padding(FMargin(28.f, 24.f))
            [
                SNew(SBox)
                .WidthOverride(640.f)
                [
                    SNew(SVerticalBox)
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this]()
                        {
                            return FText::FromString(GetGM() && GetGM()->bFirstZone ?
                                TEXT("✦ 首区通关 · 已击败巴尔克 ✦") : TEXT("✦ 15 房深渊征服 · 凯旋胜利 ✦"));
                        })
                        .Font(UiFont(22, true))
                        .ColorAndOpacity(FLinearColor(1.0f, 0.86f, 0.32f))
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center).Padding(0.f, 8.f, 0.f, 16.f)
                    [
                        SNew(STextBlock)
                        .Text_Lambda([this]()
                        {
                            const AZMRogueGameMode* GM = GetGM();
                            const UZMRogueSaveGame* Save = GM ? GM->GetMetaSave() : nullptr;
                            if (GM && GM->bFirstZone)
                                return FText::FromString(FString::Printf(TEXT("首区 5 房  ·  本局击杀 %d  ·  最高回抽 %d"),
                                    GM->GetRunKills(), GM->GetBestRecallDamage()));
                            return FText::FromString(FString::Printf(
                                TEXT("通关形态：%s  ·  本局击杀 %d  ·  最高回抽 %d\n已获龙血精华 +%d（累计 %d · 已通关 %d / %d 核心形态）"),
                                GM ? FZMRogueUpgradeCatalog::GetArchetypeDisplayName(GM->GetPrimaryArchetype()) : TEXT("—"),
                                GM ? GM->GetRunKills() : 0,
                                GM ? GM->GetBestRecallDamage() : 0,
                                GM ? GM->GetRunEssenceEarned() : 0,
                                Save ? Save->LifetimeEssence : 0,
                                Save ? Save->GetClearedCoreFormCount() : 0,
                                UZMRogueSaveGame::PlayableCoreFormCount));
                        })
                        .Font(UiFont(11, true))
                        .Justification(ETextJustify::Center)
                        .ColorAndOpacity(FLinearColor(0.86f, 0.94f, 0.98f))
                    ]
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().Padding(8.f, 0.f)
                        [
                            SNew(SButton)
                            .IsFocusable(false)
                            .Visibility_Lambda([this]() { return GetGM() && GetGM()->bFirstZone ? EVisibility::Collapsed : EVisibility::Visible; })
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM()) GM->ContinueEndlessMode();
                                return HandledWithViewportFocus();
                            })
                            .ButtonColorAndOpacity(FLinearColor(0.16f, 0.64f, 0.44f, 0.96f))
                            .ContentPadding(FMargin(20.f, 10.f))
                            [
                                SNew(STextBlock)
                                .Text(FText::FromString(TEXT("继续无尽模式 16F+ (Enter)")))
                                .Font(UiFont(12, true))
                                .ColorAndOpacity(FLinearColor::White)
                            ]
                        ]
                        + SHorizontalBox::Slot().AutoWidth().Padding(8.f, 0.f)
                        [
                            SNew(SButton)
                            .IsFocusable(false)
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM()) GM->StartNewRun();
                                return HandledWithViewportFocus();
                            })
                            .ButtonColorAndOpacity(FLinearColor(0.76f, 0.36f, 0.16f, 0.96f))
                            .ContentPadding(FMargin(20.f, 10.f))
                            [
                                SNew(STextBlock)
                                .Text(FText::FromString(TEXT("凯旋重开新局 (R)")))
                                .Font(UiFont(12, true))
                                .ColorAndOpacity(FLinearColor::White)
                            ]
                        ]
                    ]
                ]
            ]
        ];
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
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 12.f)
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
                                SNew(SBox).MaxDesiredHeight(220.f)
                                [
                                    SAssignNew(SummaryAffixesContainer, SScrollBox)
                                ]
                            ]
                        ]
                    ]

                    // Persistent Meta-Save Records & Permanent Talents bar
                    + SVerticalBox::Slot().AutoHeight().Padding(0.f, 0.f, 0.f, 14.f)
                    [
                        SNew(SBorder)
                        .BorderImage(WhiteBrush())
                        .BorderBackgroundColor(FLinearColor(0.09f, 0.12f, 0.20f, 0.96f))
                        .Padding(FMargin(10.f, 8.f))
                        [
                            SAssignNew(MetaTalentsContainer, SHorizontalBox)
                        ]
                    ]

                    // Action buttons
                    + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
                    [
                        SNew(SHorizontalBox)
                        + SHorizontalBox::Slot().AutoWidth().Padding(6.f, 0.f)
                        [
                            SNew(SButton)
                            .IsFocusable(false)
                            .Visibility(this, &SZMRogueOverlay::GetManualResumeVisibility)
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM()) GM->CloseSummaryModal();
                                return HandledWithViewportFocus();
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
                            .IsFocusable(false)
                            .Visibility(this, &SZMRogueOverlay::GetDeathReviveVisibility)
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM()) GM->ReviveCurrentRoom();
                                return HandledWithViewportFocus();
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
                            .IsFocusable(false)
                            .OnClicked_Lambda([this]()
                            {
                                if (AZMRogueGameMode* GM = GetGM()) GM->StartNewRun();
                                return HandledWithViewportFocus();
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
    AddAttrRow(TEXT("核心流派"), FZMRogueUpgradeCatalog::GetArchetypeDisplayName(GM->GetPrimaryArchetype()));
    AddAttrRow(TEXT("子弹直伤"), FString::Printf(TEXT("%.0f ~ %.0f"), LightDmg, HeavyDmg));
    AddAttrRow(TEXT("暴击率 / 暴伤"), FString::Printf(TEXT("%.0f%% / %.0f%%"), B.CritChance * 100.f, B.CritDamageMultiplier * 100.f));
    AddAttrRow(TEXT("甩胶射速"), FString::Printf(TEXT("%.2fx%s"), EffFire, EffFire >= 4.499f ? TEXT(" MAX") : TEXT("")));
    AddAttrRow(TEXT("黏液上限"), FString::Printf(TEXT("%d 团"), B.MaxActiveBlobs));
    AddAttrRow(TEXT("分裂 / 穿透 / 墙反"), FString::Printf(TEXT("%d(%d) / %d / %d"), B.GetShotCountForStep(true), B.AllStepSplitCount, B.ProjectilePierceCount, B.WallBounces));
    if (B.KillExplodeDamage > 0.f || B.KillSplitShardCount > 0)
    {
        AddAttrRow(TEXT("连爆 / 裂片"), FString::Printf(TEXT("%.0f伤 / %d片"), B.KillExplodeDamage, B.KillSplitShardCount));
    }
    if (B.SlideAcidDurationSeconds > 0.f || B.SlideWaveBladePairs > 0)
    {
        AddAttrRow(TEXT("酸潮 / 裂浪"), FString::Printf(TEXT("%.1fs / %d对"), B.SlideAcidDurationSeconds, B.SlideWaveBladePairs));
    }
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
    if (MetaTalentsContainer.IsValid())
    {
        MetaTalentsContainer->ClearChildren();
        const UZMRogueSaveGame* Save = GM->GetMetaSave();
        const int32 Essence = Save ? Save->LifetimeEssence : 0;
        MetaTalentsContainer->AddSlot().FillWidth(1.1f).VAlign(VAlign_Center).Padding(0.f, 0.f, 8.f, 0.f)
        [
            SNew(STextBlock)
            .Text(FText::FromString(FString::Printf(
                TEXT("局外档案 · 最高 %dF · 胜 %d 场 (%d/%d核心形态)\n持有龙血精华：%d（下局生效）"),
                Save ? Save->BestRoomReached : 1,
                Save ? Save->TotalVictories : 0,
                Save ? Save->GetClearedCoreFormCount() : 0,
                UZMRogueSaveGame::PlayableCoreFormCount,
                Essence)))
            .Font(UiFont(9, true))
            .ColorAndOpacity(FLinearColor(0.74f, 0.92f, 1.0f))
        ];

        auto AddTalentBtn = [&](int32 Idx, const TCHAR* Name, int32 Lvl, int32 MaxLvl)
        {
            const int32 Cost = Save ? Save->GetMetaTalentCost(Lvl) : 20;
            const bool bMax = Lvl >= MaxLvl;
            const bool bCan = !bMax && Essence >= Cost;
            MetaTalentsContainer->AddSlot().AutoWidth().Padding(3.f, 0.f)
            [
                SNew(SButton)
                .IsFocusable(false)
                .IsEnabled(bCan)
                .OnClicked_Lambda([this, Idx]()
                {
                    if (AZMRogueGameMode* Mode = GetGM())
                    {
                        if (Mode->PurchaseMetaTalent(Idx))
                        {
                            LastSummaryHash = 0;
                            RebuildSummaryDetails();
                        }
                    }
                    return HandledWithViewportFocus();
                })
                .ButtonColorAndOpacity(bCan ? FLinearColor(0.18f, 0.44f, 0.56f, 0.95f) : FLinearColor(0.12f, 0.16f, 0.24f, 0.85f))
                .ContentPadding(FMargin(8.f, 5.f))
                [
                    SNew(STextBlock)
                    .Text(FText::FromString(bMax
                        ? FString::Printf(TEXT("%s Lv.%d MAX"), Name, Lvl)
                        : FString::Printf(TEXT("%s Lv.%d/%d (%d精)"), Name, Lvl, MaxLvl, Cost)))
                    .Font(UiFont(9, true))
                    .ColorAndOpacity(bCan ? FLinearColor::White : FLinearColor(0.62f, 0.68f, 0.76f))
                ]
            ];
        };

        AddTalentBtn(0, TEXT("血上限+8"), Save ? Save->MetaHealthLevel : 0, UZMRogueSaveGame::MaxMetaHealthLevel);
        AddTalentBtn(1, TEXT("初始金+12"), Save ? Save->MetaGoldLevel : 0, UZMRogueSaveGame::MaxMetaGoldLevel);
        AddTalentBtn(2, TEXT("折扣-10%"), Save ? Save->MetaDiscountLevel : 0, UZMRogueSaveGame::MaxMetaDiscountLevel);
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

    if (GM->GetRunState() == EZMRogueRunState::Drafting || GM->GetRunState() == EZMRogueRunState::OpeningDraft)
    {
        uint32 H = GetTypeHash(static_cast<uint8>(GM->GetRunState())) ^ GetTypeHash(GM->GetCurrentRoom()) ^ (GetTypeHash(GM->GetDraftRerollsUsed()) << 3) ^ (GM->IsDetailedCardsEnabled() ? 0x5555u : 0u);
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

    if (GM->GetRunState() == EZMRogueRunState::RouteChoice)
    {
        uint32 H = GetTypeHash(GM->GetPendingNextRoom()) ^ (GetTypeHash(GM->GetCurrentRouteOptions().Num()) << 4);
        for (const FZMRogueRouteOption& R : GM->GetCurrentRouteOptions())
        {
            H = HashCombine(H, GetTypeHash(static_cast<uint8>(R.RoomKind)) ^ (R.bEnterShopFirst ? 0xAAu : 0u));
        }
        if (H != LastRouteHash)
        {
            LastRouteHash = H;
            RebuildRouteCards();
        }
    }
    else
    {
        LastRouteHash = 0;
    }

    if (GM->GetRunState() == EZMRogueRunState::Shop)
    {
        uint32 H = GetTypeHash(GM->GetGold()) ^ (GetTypeHash(GM->GetPendingNextRoom()) << 6) ^ (GetTypeHash(GM->GetShopRerollsUsed()) << 11);
        for (const FZMRogueShopOffer& O : GM->GetCurrentShopOffers())
        {
            H = HashCombine(H, GetTypeHash(O.Title) ^ (O.bPurchased ? 0x1337u : 0u));
        }
        if (H != LastShopHash)
        {
            LastShopHash = H;
            RebuildShopCards();
        }
    }
    else
    {
        LastShopHash = 0;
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
    const int32 Pending = GM->GetPendingWaveEnemyCount();
    const FString ArchTag = (GM->GetPrimaryArchetype() != EZMRogueArchetype::None)
        ? FString::Printf(TEXT(" [%s]"), FZMRogueUpgradeCatalog::GetArchetypeDisplayName(GM->GetPrimaryArchetype()))
        : FString();
    const FString KindTag = (GM->GetCurrentRoomKind() == EZMRogueRoomKind::Elite) ? TEXT(" [精英]")
        : ((GM->GetCurrentRoomKind() == EZMRogueRoomKind::BountySwarm) ? TEXT(" [赏金]")
        : (GM->IsEndlessMode() ? TEXT(" [无尽]") : FString()));
    const FString Status = (Alive <= 0 && Pending <= 0)
        ? TEXT("✦ 已清空")
        : (Pending > 0 ? FString::Printf(TEXT("剩余 %d (+%d增援)"), Alive, Pending) : FString::Printf(TEXT("剩余 %d 敌"), Alive));
    return FText::FromString(FString::Printf(TEXT("第 %d 房%s%s · %s · %d 金币"), GM->GetCurrentRoom(), *KindTag, *ArchTag, *Status, GM->GetGold()));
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
    if (GM->GetRunState() == EZMRogueRunState::OpeningDraft) return FText::FromString(TEXT("状态: 开局核心共鸣"));
    if (GM->GetRunState() == EZMRogueRunState::Drafting) return FText::FromString(TEXT("状态: 三选一构筑"));
    if (GM->CanUsePassageCombatControls())
        return FText::FromString(GM->PassageRoute() != INDEX_NONE
            ? TEXT("WASD 前进 · Shift 冲刺 · 左键攻击")
            : TEXT("WASD 走入亮门 · Shift 冲刺 · 左键攻击"));
    if (GM->UsesLegacyExitControls()) return FText::FromString(TEXT("WASD / 点地走入亮门"));
    if (GM->GetRunState() == EZMRogueRunState::RouteChoice) return FText::FromString(TEXT("状态: 选择路线"));
    if (GM->GetRunState() == EZMRogueRunState::Shop) return FText::FromString(TEXT("状态: 整备商店"));
    if (GM->GetRunState() == EZMRogueRunState::Victory) return FText::FromString(GM->bFirstZone ? TEXT("状态: 首区通关") : TEXT("状态: 15F 凯旋"));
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
    if (P && P->IsPuddleSliding()) return FText::FromString(TEXT("破滩突刺!"));
    const USlimeCombatComponent* C = P ? P->GetCombatSystem() : nullptr;
    if (C)
    {
        if (C->GetAttackForm() == ESlimeAttackForm::InkSplatter)
        {
            return FText::FromString(C->IsInkReserveMode() ? TEXT("吸能酸鞭") : TEXT("喷射涂地"));
        }
        if (C->GetAttackForm() == ESlimeAttackForm::MawDevour)
        {
            return FText::FromString(TEXT("黏液鞭噬"));
        }
    }
    return FText::FromString(TEXT("弹幕连射"));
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
    if (!P) return FText::FromString(TEXT("◆ ◆"));
    const int32 Charges = P->GetDashCharges();
    const int32 MaxCharges = P->GetMaxDashCharges();
    FString Pips;
    for (int32 I = 0; I < MaxCharges; ++I)
    {
        if (I > 0) Pips += TEXT(" ");
        Pips += (I < Charges) ? TEXT("◆") : TEXT("◇");
    }
    if (Charges >= MaxCharges)
    {
        return FText::FromString(Pips);
    }
    const int32 Pct = FMath::RoundToInt(P->GetDashRechargeAlpha() * 100.f);
    return FText::FromString(FString::Printf(TEXT("%s %d%%"), *Pips, Pct));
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
            Boss->GetCoatCount() >= Need ? TEXT("按 E 绞杀破甲") : TEXT("继续射击，或 Shift 冲刺穿过降低门槛")));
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
    return (GM && (GM->GetRunState() == EZMRogueRunState::Drafting || GM->GetRunState() == EZMRogueRunState::OpeningDraft))
        ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SZMRogueOverlay::GetRouteVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && GM->GetRunState() == EZMRogueRunState::RouteChoice) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SZMRogueOverlay::GetShopVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && GM->GetRunState() == EZMRogueRunState::Shop) ? EVisibility::Visible : EVisibility::Collapsed;
}

EVisibility SZMRogueOverlay::GetVictoryVisibility() const
{
    const AZMRogueGameMode* GM = GetGM();
    return (GM && GM->GetRunState() == EZMRogueRunState::Victory) ? EVisibility::Visible : EVisibility::Collapsed;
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
    if (!GM || GM->GetRunState() == EZMRogueRunState::OpeningDraft) return EVisibility::Collapsed;
    const bool bNextBoss = GM->IsDraftRoomClear() && GM->IsBossRoom(GM->GetCurrentRoom() + 1);
    return bNextBoss ? EVisibility::Visible : EVisibility::Collapsed;
}

FText SZMRogueOverlay::GetDraftTitleText() const
{
    const AZMRogueGameMode* GM = GetGM();
    if (!GM) return FText::GetEmpty();
    if (GM->GetRunState() == EZMRogueRunState::OpeningDraft)
    {
        return FText::FromString(TEXT("★ 开局龙血共鸣 · 选择本局核心流派"));
    }
    if (GM->IsDraftRoomClear() && GM->IsLastClearedBoss())
    {
        return FText::FromString(FString::Printf(TEXT("★ 第 %d 房 BOSS 击破 · 领主遗物三选一"), GM->GetCurrentRoom()));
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
    if (GM && GM->GetRunState() == EZMRogueRunState::OpeningDraft)
    {
        return FText::FromString(TEXT("3 大核心战斗形态任选开局（左键攻击形态 + Shift 冲刺特效）· 按 1 / 2 / 3 开启第 1 房"));
    }
    if (GM && GM->IsDraftRoomClear() && GM->IsLastClearedBoss())
    {
        return FText::FromString(TEXT("已自动回复 35% 生命 · 本次高概率出现稀有 / 进化 / 构筑协同词条"));
    }
    return FText::FromString(TEXT("按 1 / 2 / 3 或点击卡片选择（彩色高亮边框 = 稀有 / 进化 / 构筑协同）"));
}

FText SZMRogueOverlay::GetNextBossWarnText() const
{
    const AZMRogueGameMode* GM = GetGM();
    const int32 NextRoom = GM ? (GM->GetCurrentRoom() + 1) : 5;
    return FText::FromString(FString::Printf(TEXT("警告：下一房（第 %d 房）为领主 BOSS 战 · 建议优先选择破甲 / 生存强化"), NextRoom));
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
