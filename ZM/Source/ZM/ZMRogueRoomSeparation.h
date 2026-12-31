#pragma once

// Pure 2D candidate selection. The caller checks actual blocking geometry.
#include <algorithm>
#include <array>
#include <cmath>

namespace ZMRoomSeparation
{
    struct FPoint
    {
        double X = 0.0, Y = 0.0;
        FPoint operator+(const FPoint& B) const { return {X + B.X, Y + B.Y}; }
        FPoint operator-(const FPoint& B) const { return {X - B.X, Y - B.Y}; }
        FPoint operator*(double S) const { return {X * S, Y * S}; }
        double Dot(const FPoint& B) const { return X * B.X + Y * B.Y; }
        double SizeSquared() const { return Dot(*this); }
    };

    // Existing pawn penetration may only improve monotonically. If the start
    // is separated, the whole straight path must remain outside the circle.
    inline bool IsPawnPathSafe(FPoint Start, FPoint End, FPoint Pawn, double Required)
    {
        constexpr double Tolerance = 1.e-6;
        const FPoint From = Start - Pawn, Delta = End - Start;
        const double From2 = From.SizeSquared(), R2 = Required * Required;
        if (From2 < R2 - Tolerance)
            return From.Dot(Delta) >= -Tolerance;
        const double D2 = Delta.SizeSquared();
        if (D2 <= Tolerance) return true;
        const double T = std::clamp(-From.Dot(Delta) / D2, 0.0, 1.0);
        return (From + Delta * T).SizeSquared() >= R2 - Tolerance;
    }

    enum class EResult { Separated, Improved, Held };
    struct FResult { FPoint Position; EResult Result; };
    inline constexpr int MaxFullChecks = 12;
    inline constexpr int MaxPartialChecks = 8;
    inline constexpr double MaxPartialMove = 12.0; // bounded depenetration, not normal movement

    // Clear(Position, bFull): full endpoint must be free; partial endpoint may
    // only retain a non-deepened initial room penetration, never a new one.
    template <typename FClamp, typename FClear>
    FResult Choose(FPoint Start, FPoint Desired, FPoint Pawn, double Required, FClamp Clamp, FClear Clear)
    {
        constexpr double Tolerance = 1.e-6;
        constexpr int Directions = 16;
        constexpr double Pi2 = 6.28318530717958647692;
        const double Required2 = Required * Required;
        const double StartDist2 = (Start - Pawn).SizeSquared();
        FPoint Away = Desired - Pawn;
        if (Away.SizeSquared() <= Tolerance) Away = Start - Pawn;
        const double Length = std::sqrt(Away.SizeSquared());
        Away = Length > 0.001 ? Away * (1.0 / Length) : FPoint{1.0, 0.0};

        struct FCandidate { FPoint Position; double Cost; };
        std::array<FCandidate, 2 * (Directions + 1) + 2> Candidates{};
        int Count = 0;
        auto Add = [&](FPoint Position, bool bFull)
        {
            Position = Clamp(Position);
            const double NewDist2 = (Position - Pawn).SizeSquared();
            if (bFull ? NewDist2 < Required2 - Tolerance :
                (NewDist2 <= StartDist2 + Tolerance || NewDist2 >= Required2 - Tolerance ||
                    (Position - Start).SizeSquared() > MaxPartialMove * MaxPartialMove + Tolerance))
                return;
            if (!IsPawnPathSafe(Start, Position, Pawn, Required)) return;
            for (int I = 0; I < Count; ++I)
                if ((Candidates[I].Position - Position).SizeSquared() <= Tolerance) return;
            Candidates[Count++] = {Position, bFull ? (Desired - Position).SizeSquared() : -NewDist2};
        };
        auto AddRing = [&](FPoint Center, double Radius, bool bFull)
        {
            Add(Center + Away * Radius, bFull);
            for (int I = 0; I < Directions; ++I)
            {
                const double Angle = Pi2 * I / Directions;
                Add(Center + FPoint{std::cos(Angle), std::sin(Angle)} * Radius, bFull);
            }
        };
        auto Try = [&](EResult Result, int Limit, FResult& Out)
        {
            std::stable_sort(Candidates.begin(), Candidates.begin() + Count,
                [](const FCandidate& A, const FCandidate& B) { return A.Cost < B.Cost; });
            for (int I = 0; I < std::min(Count, Limit); ++I)
            {
                if (Clear(Candidates[I].Position, Result == EResult::Separated))
                {
                    Out = {Candidates[I].Position, Result};
                    return true;
                }
            }
            return false;
        };

        Add(Desired, true); // preserve natural movement if it already separates safely
        AddRing(Pawn, Required, true);
        AddRing(Pawn, Required * 1.25, true);
        Add(Start, true); // avoid introducing pawn overlap if previously apart
        FResult Out{Start, EResult::Held};
        if (Try(EResult::Separated, MaxFullChecks, Out)) return Out;

        // A trapped enemy may be unable to leave all initial room overlaps in
        // one straight move. Allow a short strictly improving retreat and retry
        // each tick. Never move through the pawn, deepen penetration or warp.
        if (StartDist2 < Required2 - Tolerance)
        {
            Count = 0;
            AddRing(Start, MaxPartialMove, false);
            AddRing(Start, MaxPartialMove * 0.5, false);
            if (Try(EResult::Improved, MaxPartialChecks, Out)) return Out;
        }
        return Out;
    }
}
