#pragma once

#include "CoreMinimal.h"
#include "ZMCombatTarget.h"
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "Mon01VATDriveTest.h"
#include "Mon01VATVersioned.h"
#endif

struct FSlimeDamageInfo;

struct FZMCrawler
{
    static constexpr float Radius = 34.f;
    static constexpr float HalfHeight = 44.f;
    FVector Pos = FVector::ZeroVector;
    FVector Previous = FVector::ZeroVector;
    FVector Velocity = FVector::ZeroVector;
    FVector Heading = FVector::ForwardVector;
    FVector Avoidance = FVector::ZeroVector;
    FVector ChargeDir = FVector::ZeroVector;
    uint64 Serial = 0;
    float HP = 0, MaxHP = 0, Speed = 0;
    float Think = 0, Avoid = 0, Timer = 0, Windup = 0, Charge = 0;
    float Flash = 0, Shred = 0, Stun = 0, SplitTime = 0;
    float Burn = 0, BurnDps = 0, BurnAccum = 0;
    float InkDetonateReadyTime = 0.f;
    float AnimPhase = 0.f;
    float ApproachScale = 1.f;
    float RewardScale = 1.f;
    int32 Coats = 0, SplitHits = 0;
    bool bSwarmer = false;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    // Isolated VAT visual test; never used in combat calculations.
    MON01VATVersioned::Drive VatDrive;
#endif
};

struct FZMDeathGhost
{
    FVector Pos = FVector::ZeroVector;
    FVector Heading = FVector::ForwardVector;
    float Age = 0.f;
    float Duration = 0.26f;
    bool bSwarmer = false;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    MON01VATVersioned::GhostDrive VatDrive;
#endif
};

class FZMCrowd
{
public:
    static constexpr int32 Capacity = 512;
    static constexpr float CellSize = 200.f;
    static constexpr int32 MaxSeparationNeighbors = 16;

    void Clear();
    FZMCombatTarget Spawn(AZMRogueGameMode& GM, FVector Floor, float HPScale, float BaseHP = 85.f, bool bSwarmer = false, float RewardScale = 1.f);
    void Tick(AZMRogueGameMode& GM, float Dt, bool bFrozen);
    void SyncVisuals(AZMRogueGameMode& GM, float TimeSec, bool bUseWpo);
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    uint64 GetVatSubmissionEpoch() const { return VatSubmissionEpoch; }
#endif
    int32 Num() const { return Alive; }
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    bool VerifyReuse(AZMRogueGameMode& GM);
#endif
    int32 Pending() const { return Active.Num() - Alive; }
    int32 DeathGhostCount() const { return Ghosts.Num(); }
    int32 UsedCells() const { return Occupied; }
    int32 MaxCell() const { return PeakCell; }
    int32 NeighborChecks = 0;
    mutable int32 QueryChecks = 0;
    int32 LastQueries = 0;
    int32 Recycled = 0;
    const TArray<int32>& Indices() const { return Active; }
    const FZMCrawler& At(int32 I) const { return Slots[I]; }
    FZMCombatTarget Target(AZMRogueGameMode& GM, int32 I) const;
    FZMCrawler* Resolve(const FZMCombatTarget& Ref);
    float Damage(const FZMCombatTarget& Target, const FSlimeDamageInfo& Info);
    float Consume(const FZMCombatTarget& Target);
    void ApplyImpulse(const FZMCombatTarget& Target, const FVector& Impulse);
    void Sweep(AZMRogueGameMode& GM, const FVector& A, const FVector& B, float Radius, float ExtraHeight,
        bool bMoving, TArray<FZMCombatHit>& Hits) const;
    FVector Separation(const FVector& Pos, float Radius, int32 Ignore = INDEX_NONE);

private:
    TArray<FZMCrawler> Slots;
    TArray<int32> Active, Free;
    using FCell = TArray<int32, TInlineAllocator<8>>;
    TArray<FCell> Cells;
    // Bounds expanded by crawler radius, populated once on the first spawn.
    TArray<TArray<FBox2D>> StaticCells;
    void CacheStaticBounds(AZMRogueGameMode& GM);
    FVector MoveOnFloor(AZMRogueGameMode& GM, const FVector& From, const FVector& To, int32 Index) const;
    bool NearObstacle(const FVector& A, const FVector& B) const;
    TArray<FZMDeathGhost> Ghosts;
    FVector GridMin = FVector::ZeroVector;
    int32 Columns = 0, Rows = 0;
    int32 Alive = 0, Occupied = 0, PeakCell = 0;
    uint32 SeparationFrameSalt = 0;
    uint64 Serial = 0;
    double MaxTravel = 0;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    // Relative simulation time only for exact event stamps/diagnostics;
    // actual timer remnants drive attack/ghost rows.
    double VatSimClock = 0.;
    uint64 VatSubmissionEpoch = 0; // monotonic across pool Clear, not render index
#endif
    void Insert(int32 Index);
    void Rebuild();
    void Retire(const FZMCombatTarget& Target, FZMCrawler& Mob, bool bDevoured);
    void ReleaseDead();
    int32 X(double V) const { return FMath::Clamp(FMath::FloorToInt((V - GridMin.X) / CellSize), 0, Columns - 1); }
    int32 Y(double V) const { return FMath::Clamp(FMath::FloorToInt((V - GridMin.Y) / CellSize), 0, Rows - 1); }

    // Each center belongs to exactly one bin. Expand the query by capsule radius
    // and, for a swept projectile, by the largest displacement of this step.
    template<class Visitor>
    void Visit(const FVector& Min, const FVector& Max, Visitor Fn) const
    {
        if (!Alive) return;
        const int32 Left = X(Min.X), Right = X(Max.X), Bottom = Y(Min.Y), Top = Y(Max.Y);
        for (int32 Row = Bottom; Row <= Top; ++Row)
            for (int32 Col = Left; Col <= Right; ++Col)
                for (int32 I : Cells[Row * Columns + Col])
                    if (Slots[I].HP > 0) Fn(I, Slots[I]);
    }
};
