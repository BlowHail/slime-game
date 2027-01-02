#pragma once

#include <algorithm>
#include <cmath>

namespace SlimeTurfOverlayCoverage
{
    constexpr int DefaultCols = 48;
    constexpr int DefaultRows = 36;
    constexpr int TexelsPerCell = 4;
    constexpr double CellCm = 48.0;
    constexpr double BorderCm = 192.0; // max visible blob envelope (~120 cm) plus filtering/clearance

    struct FRoomGrid
    {
        double X = -DefaultCols * CellCm * 0.5;
        double Y = -DefaultRows * CellCm * 0.5;
        int Cols = DefaultCols;
        int Rows = DefaultRows;
    };

    // Relative to this room centre. Cover the room and (if present) its entire
    // outgoing passage through the next-room commit line; keep the old cell/
    // texel pitch rather than stretching a room-sized texture over more area.
    inline FRoomGrid CoverRoom(double ExtentX, double ExtentY, bool bPassage,
        double FrontX, double PassageLength, double PassageHalfWidth, double Bend, double ArrivalLead)
    {
        FRoomGrid G;
        double MinX = -ExtentX, MaxX = ExtentX;
        double MinY = -ExtentY, MaxY = ExtentY;
        if (bPassage)
        {
            MaxX = std::max(MaxX, FrontX + PassageLength + ArrivalLead);
            MinY = std::min(MinY, std::min(0.0, Bend) - PassageHalfWidth);
            MaxY = std::max(MaxY, std::max(0.0, Bend) + PassageHalfWidth);
        }
        const double LoX = std::min(G.X, std::floor((MinX - BorderCm) / CellCm) * CellCm);
        const double LoY = std::min(G.Y, std::floor((MinY - BorderCm) / CellCm) * CellCm);
        const double HiX = std::max(-G.X, std::ceil((MaxX + BorderCm) / CellCm) * CellCm);
        const double HiY = std::max(-G.Y, std::ceil((MaxY + BorderCm) / CellCm) * CellCm);
        G.X = LoX;
        G.Y = LoY;
        G.Cols = static_cast<int>(std::round((HiX - LoX) / CellCm));
        G.Rows = static_cast<int>(std::round((HiY - LoY) / CellCm));
        return G;
    }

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
