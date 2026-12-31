#pragma once

// One input-frame decision for the original modal shortcuts. The controller
// snapshots the modal before input delegates and dispatches only if unchanged.
namespace ZMRogueModalHotkeys
{
    enum class EShortcutKey { None, Choice1, Choice2, Choice3, Choice4, R, Enter, Space, Escape, Tab };
    using FPressMask = unsigned int;
    inline FPressMask KeyBit(EShortcutKey Key)
    {
        return Key == EShortcutKey::None ? 0u : (1u << (static_cast<unsigned int>(Key) - 1u));
    }
    inline bool OwnsKey(bool bModal, EShortcutKey Key)
    {
        // Tab belongs to the game, not Slate's focus-navigation system. The
        // other shortcut keys belong to the game only during a rogue modal.
        return Key == EShortcutKey::Tab || (bModal && Key != EShortcutKey::None);
    }
    inline FPressMask RecordPhysicalPress(FPressMask Mask, EShortcutKey Key, bool bPressed)
    {
        // Never turn OS repeat/release (or a PlayerInput flush's synthetic
        // press) into a second purchase, restart or state transition.
        return bPressed ? (Mask | KeyBit(Key)) : Mask;
    }
    inline bool WasPressed(FPressMask Mask, EShortcutKey Key)
    {
        return (Mask & KeyBit(Key)) != 0;
    }

    enum class EMode { None, OpeningDraft, Draft, Route, Shop, Victory, Summary, Dead };
    enum class EAction { None, DraftChoice, DraftReroll, RouteChoice, Purchase,
        ShopReroll, LeaveShop, ContinueEndless, Restart, CloseSummary };
    struct FPressed
    {
        bool Choice[4] = {};
        bool R = false, Enter = false, Space = false, Escape = false, Tab = false;
    };
    struct FCommand { EAction Action = EAction::None; int Index = -1; };
    inline FPressed DecodePressed(FPressMask Mask)
    {
        FPressed Keys;
        Keys.Choice[0] = WasPressed(Mask, EShortcutKey::Choice1);
        Keys.Choice[1] = WasPressed(Mask, EShortcutKey::Choice2);
        Keys.Choice[2] = WasPressed(Mask, EShortcutKey::Choice3);
        Keys.Choice[3] = WasPressed(Mask, EShortcutKey::Choice4);
        Keys.R = WasPressed(Mask, EShortcutKey::R);
        Keys.Enter = WasPressed(Mask, EShortcutKey::Enter);
        Keys.Space = WasPressed(Mask, EShortcutKey::Space);
        Keys.Escape = WasPressed(Mask, EShortcutKey::Escape);
        Keys.Tab = WasPressed(Mask, EShortcutKey::Tab);
        return Keys;
    }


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
