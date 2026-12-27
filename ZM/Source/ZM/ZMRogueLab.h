#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "SlimeBuildStats.h"

enum class EZMLabWave : uint8 { Six, Standard, Target, Custom, Lane, Chokepoint };

struct FZMLabStats
{
    int32 Casts = 0;
    int32 Shots = 0;
    int32 Hits = 0;
    int32 Kills = 0;
    int32 Devoured = 0;
    float Damage = 0;
    float FirstKill = -1;
    double Start = -1;
    double End = -1;
    double FirstCast = -1;
    double LastCast = -1;
    double PreviousFrame = 0;
    double WindowSeconds = 0;
    int32 WindowFrames = 0;
    float FrameMs = 0;
    int32 PeakShots = 0;
    int32 PeakDerived = 0;

    void Begin(double Now) { if (Start < 0) Start = Now; }
    void Finish(double Now) { if (End < 0) End = Now; }
    void SampleFrame(int32 Flying);
    float Elapsed(double Now) const { return Start < 0 ? 0.f : float((End >= 0 ? End : Now) - Start); }
    float Rate() const { return LastCast > FirstCast ? float((Casts - 1) / (LastCast - FirstCast)) : 0.f; }
};

// Per-world, transient only. No defaults, save games or global RNG are modified.
struct FZMRogueLab
{
    bool bOpen = false;
    bool bActive = false;
    bool bPoolNext = false;
    bool bUsingPool = false;
    uint64 WorkCycles = 0;
    int32 Samples = 0;
    float LastCPU = 0;
    static constexpr int32 Window = 180;
    float Timings[Window] = {};
    void SampleCPU();
    FString CPUReport() const;
    bool bFrozen = false;
    EZMLabWave Wave = EZMLabWave::Six;
    int32 Seed = 150;
    int32 PlayingSeed = 150;
    ESlimeMimicCore SavedCore = ESlimeMimicCore::PureFluid;
    int32 LaneCount = 1;
    int32 Count = 12;
    int32 Type = 0;
    FSlimeBuildStats Build;
    FZMLabStats Stats;
    FRandomStream SavedRng;
    FRandomStream EnemyRng;
    FRandomStream CritRng;

    const TCHAR* WaveName() const;
    const TCHAR* TypeName() const;
    void RecordCast(double Now, int32 ProjectileCount);
    void RecordHit(double Now, float Applied);
    void RecordKill(double Now, bool bDevoured);
};
struct FZMLabTickScope
{
    FZMRogueLab* Lab;
    uint64 Start;
    explicit FZMLabTickScope(FZMRogueLab* In) : Lab(In), Start(In ? FPlatformTime::Cycles64() : 0) {}
    ~FZMLabTickScope() { if (Lab) Lab->WorkCycles += FPlatformTime::Cycles64() - Start; }
};
#endif
