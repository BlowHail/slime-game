#pragma once

// One input-frame decision for the original modal shortcuts. The controller
// snapshots the modal before input delegates and dispatches only if unchanged.
namespace ZMRogueModalHotkeys
{
    enum class EMode { None, OpeningDraft, Draft, Route, Shop, Victory, Summary, Dead };
    enum class EAction { None, DraftChoice, DraftReroll, RouteChoice, Purchase,
        ShopReroll, LeaveShop, ContinueEndless, Restart, CloseSummary };
    struct FPressed
    {
        bool Choice[4] = {};
        bool R = false, Enter = false, Space = false, Escape = false, Tab = false;
    };
    struct FCommand { EAction Action = EAction::None; int Index = -1; };

    inline FCommand Resolve(EMode Mode, const FPressed& Keys)
    {
        switch (Mode)
        {
        case EMode::OpeningDraft:
        case EMode::Draft:
            for (int I = 0; I < 3; ++I) if (Keys.Choice[I]) return {EAction::DraftChoice, I};
            if (Mode == EMode::Draft && Keys.R) return {EAction::DraftReroll};
            break;
        case EMode::Route:
            for (int I = 0; I < 2; ++I) if (Keys.Choice[I]) return {EAction::RouteChoice, I};
            break;
        case EMode::Shop:
            for (int I = 0; I < 4; ++I) if (Keys.Choice[I]) return {EAction::Purchase, I};
            if (Keys.R) return {EAction::ShopReroll};
            if (Keys.Enter || Keys.Space || Keys.Escape) return {EAction::LeaveShop};
            break;
        case EMode::Victory:
            if (Keys.Enter || Keys.Space) return {EAction::ContinueEndless};
            if (Keys.R) return {EAction::Restart};
            break;
        case EMode::Summary:
            if (Keys.Tab || Keys.Escape) return {EAction::CloseSummary};
            if (Keys.R) return {EAction::Restart};
            break;
        case EMode::Dead:
            if (Keys.R || Keys.Enter) return {EAction::Restart};
            break;
        default:
            break; // no route selection, purchase, etc. in ordinary play / door walking
        }
        return {};
    }
}
