#pragma once

#include <cmath>

namespace SlimeTurfOverlayCoverage
{
    // Rasterized satellites may extend to (0.706 + 0.312) * EffRadius.
    // Use a conservative envelope over the full animation plus a texel for bilinear filtering.
    inline bool ContainsBlob(double X, double Y, double GroundZ, double Radius,
        double OriginX, double OriginY, double WorldWidth, double WorldHeight,
        double FloorZ, int TexW, int TexH)
    {
        if (!std::isfinite(X) || !std::isfinite(Y) || !std::isfinite(GroundZ) ||
            !std::isfinite(Radius) || !std::isfinite(OriginX) || !std::isfinite(OriginY) ||
            !std::isfinite(WorldWidth) || !std::isfinite(WorldHeight) || !std::isfinite(FloorZ) ||
            !(Radius > 0.0 && WorldWidth > 0.0 && WorldHeight > 0.0) || TexW <= 0 || TexH <= 0 ||
            std::abs(GroundZ - FloorZ) > 1.0)
        {
            return false;
        }
        const double Envelope = Radius * 2.55 * 1.04;
        const double MarginX = Envelope + WorldWidth / TexW;
        const double MarginY = Envelope + WorldHeight / TexH;
        const double LocalX = X - OriginX;
        const double LocalY = Y - OriginY;
        return LocalX >= MarginX && LocalY >= MarginY &&
            LocalX <= WorldWidth - MarginX && LocalY <= WorldHeight - MarginY;
    }

    inline bool UsesOverlay(bool bStamped, bool bEligible, bool bUploadReady, bool bMaskDirty)
    {
        return bStamped && bEligible && bUploadReady && !bMaskDirty;
    }
}
