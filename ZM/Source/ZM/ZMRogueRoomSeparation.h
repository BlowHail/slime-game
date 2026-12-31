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

    // Distance between two upright capsule axis segments. Rounded caps can
    // still intersect after the player's feet rise above the damage threshold.
    // Return the XY clearance required at this pair of actual center heights;
    // a true vertical separation requires no horizontal correction.
    inline double HorizontalCapsuleClearance(double RadiusA, double HalfA,
        double RadiusB, double HalfB, double CenterDeltaZ, double Pullback)
    {
        const double AxisGap = std::max(0.0, std::abs(CenterDeltaZ) -
            std::max(0.0, HalfA - RadiusA) - std::max(0.0, HalfB - RadiusB));
        const double Radius = RadiusA + RadiusB + Pullback;
        return std::sqrt(std::max(0.0, Radius * Radius - AxisGap * AxisGap));
    }

    // Exact closest distance between two upright capsule axis segments while
    // one capsule moves along a straight 3D segment. The vertical gap is
    // piecewise linear, so each interval is a quadratic with a closed-form
    // minimum. This catches crossing with both endpoints outside the pawn.
    inline double MinimumCapsuleAxisDistanceSquared(FPoint From, FPoint To,
        double FromZ, double ToZ, double AxisSum)
    {
        const FPoint Delta = To - From;
        const double DZ = ToZ - FromZ;
        std::array<double, 4> Cuts{0.0, 1.0, 1.0, 1.0};
        int Count = 2;
        if (std::abs(DZ) > 1.e-12)
            for (double Height : {-AxisSum, AxisSum})
            {
                const double T = (Height - FromZ) / DZ;
                if (T > 0.0 && T < 1.0) Cuts[Count++] = T;
            }
        for (int I = 1; I < Count; ++I)
            for (int J = I; J > 0 && Cuts[J] < Cuts[J - 1]; --J)
                std::swap(Cuts[J], Cuts[J - 1]);
        const double StartGap = std::max(0.0, std::abs(FromZ) - AxisSum);
        double Best = From.SizeSquared() + StartGap * StartGap;
        for (int I = 0; I + 1 < Count; ++I)
        {
            const double Low = Cuts[I], High = Cuts[I + 1], MidZ = FromZ + DZ * (Low + High) * 0.5;
            double A = 0.0, B = 0.0;
            if (MidZ > AxisSum) { A = FromZ - AxisSum; B = DZ; }
            else if (MidZ < -AxisSum) { A = -FromZ - AxisSum; B = -DZ; }
            const double Q = Delta.SizeSquared() + B * B;
            const double T = Q > 1.e-12 ? std::clamp(-(From.Dot(Delta) + A * B) / Q, Low, High) : Low;
            const double V = A + B * T;
            Best = std::min(Best, (From + Delta * T).SizeSquared() + V * V);
        }
        return Best;
    }

    // The physics body's entire collision AABB is below the floor; at most
    // 0.1cm of numerical support contact is possible at the capsule bottom.
    inline bool IsFloorContactBounds(double BodyTopZ, double LowestFootZ, double FloorZ)
    {
        constexpr double Tolerance = 0.05;
        return std::isfinite(BodyTopZ) && std::isfinite(LowestFootZ) && std::isfinite(FloorZ) &&
            LowestFootZ >= FloorZ - Tolerance && BodyTopZ <= FloorZ + Tolerance;
    }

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

    // Stop a naturally advancing enemy at the first contact on its original
    // straight segment. No extra displacement, unlike a radial projection of
    // the desired position. A pre-existing penetration is handled separately.
    inline bool ClipAdvancingPath(FPoint Start, FPoint Desired, FPoint Pawn, double Required, FPoint& Out)
    {
        constexpr double Tolerance = 1.e-6;
        const FPoint From = Start - Pawn, Delta = Desired - Start;
        const double R2 = Required * Required, A = Delta.SizeSquared();
        const double C = From.SizeSquared() - R2, B = From.Dot(Delta);
        if (C < -Tolerance || A <= Tolerance || B >= 0.0) return false;
        const double ClosestT = std::clamp(-B / A, 0.0, 1.0);
        if ((From + Delta * ClosestT).SizeSquared() >= R2 - Tolerance) return false;
        const double Discriminant = B * B - A * std::max(0.0, C);
        if (Discriminant < -Tolerance) return false;
        const double Denom = -B + std::sqrt(std::max(0.0, Discriminant));
        if (Denom <= Tolerance) return false;
        // Stable near tangency (avoid subtracting nearly equal large roots).
        const double T = std::clamp(std::max(0.0, C) / Denom, 0.0, 1.0);
        Out = Start + Delta * T;
        return (Out - Pawn).SizeSquared() >= R2 - Tolerance;
    }

    // A *new* correction must not tunnel through a neighbouring blocking
    // capsule. Preserve already-existing soft overlaps only if they do not
    // deepen. The supplied clearance includes the largest possible vertical
    // overlap over the path; reject a worsening vertical adjustment too.
    inline bool IsNovelNeighbourPathSafe(FPoint Start, FPoint End, FPoint Neighbour,
        double StartClearance, double MaxClearance)
    {
        constexpr double Tolerance = 1.e-6;
        const double D2 = (Start - Neighbour).SizeSquared();
        if (MaxClearance > StartClearance + Tolerance && D2 < MaxClearance * MaxClearance)
            return false;
        return IsPawnPathSafe(Start, End, Neighbour, MaxClearance);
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

        struct FCandidate { FPoint Position; double Cost; int Priority; };
        std::array<FCandidate, 2 * (Directions + 1) + 3> Candidates{};
        int Count = 0;
        auto Add = [&](FPoint Position, bool bFull, int Priority = 2)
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
            Candidates[Count++] = {Position, bFull ? (Desired - Position).SizeSquared() : -NewDist2, Priority};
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
                [](const FCandidate& A, const FCandidate& B) {
                    return A.Priority == B.Priority ? A.Cost < B.Cost : A.Priority < B.Priority;
                });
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

        Add(Desired, true, 0); // preserve natural movement if it already separates safely
        FPoint Clipped;
        if (ClipAdvancingPath(Start, Desired, Pawn, Required, Clipped))
            Add(Clipped, true, 1); // common centre-arena contact: one bounded candidate
        else if (StartDist2 < Required2 - Tolerance)
        {
            const FPoint From = Start - Pawn;
            const double StartDist = std::sqrt(StartDist2);
            Add(Pawn + (StartDist > 0.001 ? From * (1.0 / StartDist) : Away) * Required, true, 1);
        }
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
