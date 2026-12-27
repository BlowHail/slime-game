#include "SZMRogueOverlay.h"

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "Engine/World.h"
#include "SlimeCombatComponent.h"
#include "Styling/CoreStyle.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Layout/SBorder.h"
#include "Widgets/Layout/SBox.h"
#include "Widgets/Layout/SScrollBox.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/SOverlay.h"
#include "Widgets/Text/STextBlock.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueGameMode.h"

TSharedRef<SWidget> SZMRogueOverlay::BuildLabPanel()
{
    const auto Weak = GameModePtr;
    const FLinearColor Mint(.28f, .94f, .76f);
    const FLinearColor Sky(.48f, .76f, 1.f);
    const FLinearColor Muted(.62f, .72f, .82f);
    const auto Font = FCoreStyle::GetDefaultFontStyle("Regular", 10);
    const auto Bold = FCoreStyle::GetDefaultFontStyle("Bold", 11);
    const auto* White = FCoreStyle::Get().GetBrush("WhiteBrush");

    auto Button = [Weak, Font, White, Mint](const TCHAR* Label, FName Action, int32 Step = 0, bool bPrimary = false)
    {
        // Draw centered strokes at every DPI instead of relying on narrow font glyphs.
        auto Content = [&]() -> TSharedRef<SWidget>
        {
            if (FMath::Abs(Step) != 1)
                return SNew(STextBlock).Text(FText::FromString(Label)).Font(Font).ColorAndOpacity(FLinearColor::White);
            return SNew(SBox).WidthOverride(16).HeightOverride(17).ToolTipText(FText::FromString(Label))
            [
                SNew(SOverlay)
                + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
                [SNew(SBox).WidthOverride(12).HeightOverride(2)[SNew(SBorder).BorderImage(White).BorderBackgroundColor(Mint)]]
                + SOverlay::Slot().HAlign(HAlign_Center).VAlign(VAlign_Center)
                [SNew(SBox).WidthOverride(2).HeightOverride(12).Visibility(Step > 0 ? EVisibility::Visible : EVisibility::Collapsed)
                    [SNew(SBorder).BorderImage(White).BorderBackgroundColor(Mint)]]
            ];
        };
        return SNew(SButton)
            .IsFocusable(false)
            .HAlign(HAlign_Center)
            .VAlign(VAlign_Center)
            .ContentPadding(FMargin(4, 4))
            .ButtonColorAndOpacity(bPrimary ? FLinearColor(.04f, .37f, .29f) : FLinearColor(.09f, .16f, .24f))
            .OnClicked_Lambda([Weak, Action, Step]()
            {
                if (auto* GM = Weak.Get())
                {
                    int32 Value = Step;
                    if (Action == TEXT("Seed")) Value += GM->Lab.Seed;
                    if (Action == TEXT("Count") && FMath::Abs(Step) == 1) Value += GM->Lab.Count;
                    GM->LabCommand(Action, Value);
                }
                return FReply::Handled();
            })
            [Content()];
    };
    auto Read = [Weak](TFunction<FString(const FZMRogueLab&)> Format)
    {
        return TAttribute<FText>::CreateLambda([Weak, Format]()
        {
            return Weak.IsValid() ? FText::FromString(Format(Weak->Lab)) : FText::GetEmpty();
        });
    };
    auto Controls = SNew(SVerticalBox);
    auto Row = [&Controls](std::initializer_list<TSharedRef<SWidget>> Items)
    {
        auto Line = SNew(SHorizontalBox);
        for (const auto& Item : Items)
            Line->AddSlot().FillWidth(1.f).Padding(2, 1)[Item];
        Controls->AddSlot().AutoHeight()[Line];
    };
    auto Heading = [&](const TCHAR* Label)
    {
        Controls->AddSlot().AutoHeight().Padding(3, 8, 0, 3)
        [SNew(STextBlock).Text(FText::FromString(Label)).Font(Font).ColorAndOpacity(Sky)];
    };
    auto Adjust = [&](const TCHAR* Label, FName Action, TAttribute<FText> Display)
    {
        Controls->AddSlot().AutoHeight().Padding(3, 1)
        [
            SNew(SHorizontalBox)
            + SHorizontalBox::Slot().FillWidth(1.f).VAlign(VAlign_Center)
            [SNew(STextBlock).Text(FText::FromString(Label)).Font(Font).ColorAndOpacity(Muted)]
            + SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(38)[Button(TEXT("减"), Action, -1)]]
            + SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center)
            [SNew(SBox).WidthOverride(82).HAlign(HAlign_Center)[SNew(STextBlock).Text(Display).Font(Font)]]
            + SHorizontalBox::Slot().AutoWidth()[SNew(SBox).WidthOverride(38)[Button(TEXT("加"), Action, 1)]]
        ];
    };

    Heading(TEXT("下轮爬虫   /   重测或选择场景后切换"));
    Row({Button(TEXT("Actor"), TEXT("Actor")), Button(TEXT("数据池"), TEXT("Pool")), Button(TEXT("WPO 动画"), TEXT("Wpo"))});
    Heading(TEXT("场景   /   选择后重开测试"));
    Row({Button(TEXT("标准怪潮"), TEXT("Standard"), 0, true), Button(TEXT("首房六怪"), TEXT("Six")), Button(TEXT("狭口扎堆"), TEXT("Chokepoint"))});
    Row({Button(TEXT("静止靶"), TEXT("Target")), Button(TEXT("直线三靶"), TEXT("Lane"), 3), Button(TEXT("自定义生成"), TEXT("Custom"))});
    Adjust(TEXT("下一轮种子"), TEXT("Seed"), Read([](const auto& L){ return FString::FromInt(L.Seed); }));
    Adjust(TEXT("自定义数量"), TEXT("Count"), Read([](const auto& L){ return FString::FromInt(L.Count); }));
    Row({Button(TEXT("30"),TEXT("Count"),30), Button(TEXT("100"),TEXT("Count"),100),
        Button(TEXT("200"),TEXT("Count"),200), Button(TEXT("500"),TEXT("Count"),500)});
    Row({Button(TEXT("切换怪种"), TEXT("Type")),
        SNew(STextBlock).Text(Read([](const auto& L){ return FString(L.TypeName()); })).Font(Font).ColorAndOpacity(Mint).Margin(FMargin(4,4))});

    Heading(TEXT("构筑   /   测试中即时生效"));
    Row({Button(TEXT("原版"), TEXT("Base")), Button(TEXT("满配爽感"), TEXT("FullKit"), 0, true), Button(TEXT("滑行流"), TEXT("SlideKit"))});
    Row({Button(TEXT("满射速"), TEXT("Rapid")), Button(TEXT("满分裂"), TEXT("Split")), Button(TEXT("组合"), TEXT("Combo"))});
    Row({Button(TEXT("弹幕共鸣"), TEXT("OpenBarrage")), Button(TEXT("吞噬共鸣"), TEXT("OpenDevour")), Button(TEXT("回抽共鸣"), TEXT("OpenRecall")), Button(TEXT("滑行共鸣"), TEXT("OpenSlide"))});
    Adjust(TEXT("射击加伤"), TEXT("Damage"), Read([](const auto& L){ return FString::Printf(TEXT("+%.0f%%"), L.Build.CastDamageBonusPct * 100); }));
    Adjust(TEXT("射速倍率"), TEXT("Rate"), Read([](const auto& L){ return FString::Printf(TEXT("%.2f ×"), L.Build.FireRateMultiplier); }));
    Adjust(TEXT("全段分裂"), TEXT("AllSplit"), Read([](const auto& L){ return FString::FromInt(L.Build.AllStepSplitCount); }));
    Adjust(TEXT("重击弹数"), TEXT("Spread"), Read([](const auto& L){ return FString::FromInt(L.Build.HeavySplitCount); }));
    Adjust(TEXT("穿透次数"), TEXT("Pierce"), Read([](const auto& L){ return FString::FromInt(L.Build.ProjectilePierceCount); }));
    Adjust(TEXT("弹射次数"), TEXT("Bounce"), Read([](const auto& L){ return FString::FromInt(L.Build.ProjectileBounces); }));
    Adjust(TEXT("撞墙反弹"), TEXT("WallBounce"), Read([](const auto& L){ return FString::FromInt(L.Build.WallBounces); }));
    Adjust(TEXT("击杀连爆"), TEXT("Explode"), Read([](const auto& L){ return FString::Printf(TEXT("%.0f"), L.Build.KillExplodeDamage); }));
    Adjust(TEXT("暴击率"), TEXT("Crit"), Read([](const auto& L){ return FString::Printf(TEXT("%.0f%%"), L.Build.CritChance * 100); }));
    Adjust(TEXT("移速倍率"), TEXT("Speed"), Read([](const auto& L){ return FString::Printf(TEXT("%.1f ×"), L.Build.MoveSpeedMultiplier); }));

    // Keep restart and exit reachable on small PIE viewports.
    auto Actions = SNew(SVerticalBox);
    Actions->SetVisibility(TAttribute<EVisibility>::CreateLambda([Weak]()
    {
        return Weak.IsValid() && Weak->Lab.bOpen && Weak->Lab.bActive ? EVisibility::Visible : EVisibility::Collapsed;
    }));
    Actions->AddSlot().AutoHeight().Padding(2,4,2,2)
    [
        SNew(STextBlock).Font(Font).ColorAndOpacity(Muted).Text(Read([](const auto& L)
        {
            return FString::Printf(TEXT("本轮种子 %d   ·   F6 / F7 将退出测试"), L.PlayingSeed);
        }))
    ];
    Actions->AddSlot().AutoHeight()
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().Padding(2,1)[Button(TEXT("重测"), TEXT("Replay"), 0, true)]
        + SHorizontalBox::Slot().Padding(2,1)[Button(TEXT("冻结 / 恢复"), TEXT("Freeze"))]
        + SHorizontalBox::Slot().Padding(2,1)[Button(TEXT("清场"), TEXT("Clear"))]
    ];
    Actions->AddSlot().AutoHeight()
    [
        SNew(SHorizontalBox)
        + SHorizontalBox::Slot().Padding(2,1)[Button(TEXT("统计归零"), TEXT("Reset"))]
        + SHorizontalBox::Slot().Padding(2,1)[Button(TEXT("退出并开普通新局"), TEXT("Exit"))]
    ];

    auto Detail = [Weak]()
    {
        const auto* GM = Weak.Get();
        if (!GM || !GM->Lab.bActive) return FText::FromString(TEXT("预设待用 · 选择场景后开始测试"));
        const auto& L = GM->Lab;
        const auto& S = L.Stats;
        const auto* Player = GM->GetSlimePlayer();
        const auto* C = Player ? Player->GetCombatSystem() : nullptr;
        const float T = S.Elapsed(GM->GetWorld()->GetTimeSeconds());
        const FString First = S.FirstKill < 0 ? TEXT("—") : FString::Printf(TEXT("%.2fs"), S.FirstKill);
        return FText::FromString(FString::Printf(
            TEXT("%s   %s   %.1fs    ·    %.0f FPS   %.1f ms\n")
            TEXT("DPS  %.1f     射速  %.2f 次/s     首杀  %s\n")
            TEXT("出手  %d     弹数  %d     命中  %d     击杀  %d\n")
            TEXT("存活  %d (+%d待刷)   在飞 我 %d / 敌 %d   伤 %.0f\n")
            TEXT("%s  更新 %.2f ms  ISM %d  残影 %d  WPO %s\n")
            TEXT("池内 %d  活格 %d  最密 %d  邻居 %d  精测 %d"),
            L.WaveName(), S.End >= 0 ? TEXT("结束") : L.bFrozen ? TEXT("冻结") : TEXT("实战"),
            T, S.FrameMs > 0 ? 1000.f / S.FrameMs : 0.f, S.FrameMs, T > 0 ? S.Damage / T : 0.f, S.Rate(),
            *First, S.Casts, S.Shots, S.Hits, S.Kills, GM->GetAliveEnemyCount(), GM->GetPendingWaveEnemyCount(),
            C ? C->GetFlyingShotCount() : 0, GM->GetEnemyShotCount(), S.Damage,
            L.bUsingPool ? TEXT("数据池") : TEXT("Actor"), L.LastCPU, GM->GetCrowdVisualInstanceCount(),
            GM->Crowd.DeathGhostCount(), GM->bCrowdWpoEnabled ? TEXT("开") : TEXT("关"),
            GM->Crowd.Num(), GM->Crowd.UsedCells(), GM->Crowd.MaxCell(), GM->Crowd.NeighborChecks, GM->Crowd.LastQueries));
    };

    return SNew(SVerticalBox)
        .Visibility_Lambda([Weak]()
        {
            const auto* GM = Weak.Get();
            return GM && !GM->IsInputBlockedByModal() && (GM->Lab.bOpen || GM->Lab.bActive)
                ? EVisibility::SelfHitTestInvisible : EVisibility::Collapsed;
        })
        + SVerticalBox::Slot().AutoHeight()
        [
            SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor(.012f,.025f,.042f,.92f))
            .Padding(11).Cursor(EMouseCursor::Default)
            .Visibility_Lambda([Weak](){ return Weak.IsValid() && Weak->Lab.bOpen ? EVisibility::Visible : EVisibility::HitTestInvisible; })
            [
                SNew(SVerticalBox)
                + SVerticalBox::Slot().AutoHeight()
                [
                    SNew(SHorizontalBox)
                    + SHorizontalBox::Slot().FillWidth(1).VAlign(VAlign_Center)
                    [SNew(STextBlock).Text(FText::FromString(TEXT("战斗调试    /    V0.20.8"))).Font(Bold).ColorAndOpacity(Mint)]
                    + SHorizontalBox::Slot().AutoWidth()
                    [
                        SNew(SBox).Visibility_Lambda([Weak](){ return Weak.IsValid() && Weak->Lab.bOpen ? EVisibility::Visible : EVisibility::Collapsed; })
                        [Button(TEXT("K   收起"), TEXT("Toggle"))]
                    ]
                ]
                + SVerticalBox::Slot().AutoHeight().Padding(0,5,0,0)
                [SNew(STextBlock).Text_Lambda(Detail).Font(Font).ColorAndOpacity(FLinearColor::White)]
                + SVerticalBox::Slot().AutoHeight()[Actions]
            ]
        ]
        + SVerticalBox::Slot().FillHeight(1.f).VAlign(VAlign_Top)
        [
            SNew(SBox).WidthOverride(338)
            .Visibility_Lambda([Weak](){ return Weak.IsValid() && Weak->Lab.bOpen ? EVisibility::Visible : EVisibility::Collapsed; })
            [
                SNew(SBorder).BorderImage(White).BorderBackgroundColor(FLinearColor(.02f,.04f,.066f,.97f))
                .Padding(FMargin(9,0,9,10)).Cursor(EMouseCursor::Default)
                .OnMouseButtonDown_Lambda([](const FGeometry&,const FPointerEvent&){ return FReply::Handled(); })
                [SNew(SScrollBox) + SScrollBox::Slot()[Controls]]
            ]
        ];
}
#endif
