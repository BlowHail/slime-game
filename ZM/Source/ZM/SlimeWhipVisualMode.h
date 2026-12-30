#pragma once

namespace SlimeWhipVisualMode
{
    // The effective presentation, not the requested CVar alias.
    enum class EMode : int { Hidden = -2, Legacy = 0, Whip3c = 1 };

    inline EMode Resolve(int Requested, bool bHasPlane, bool bHasLegacy, bool bHas3c)
    {
        if (!bHasPlane || Requested <= -2) return EMode::Hidden;
        if (Requested >= 1 && bHas3c) return EMode::Whip3c;
        return bHasLegacy ? EMode::Legacy : EMode::Hidden;
    }

    inline bool MustClear(EMode Previous, EMode Desired, bool bMaterialChanged)
    {
        return Previous != Desired || Desired == EMode::Hidden || bMaterialChanged;
    }
}
