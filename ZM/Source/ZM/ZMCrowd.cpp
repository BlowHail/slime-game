#include "ZMCrowd.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "SlimeCombatComponent.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueEnemy.h"
#include "ZMRogueGameMode.h"

FZMCombatTarget::FZMCombatTarget(AActor* ActorPtr) : Owner(ActorPtr) {}
FZMCombatTarget::FZMCombatTarget(AZMRogueGameMode& GM, int32 Index, uint64 SpawnSerial)
    : Owner(&GM), Slot(Index), Serial(SpawnSerial) {}

AActor* FZMCombatTarget::Actor() const { return IsPool() ? nullptr : Owner.Get(); }
AZMRogueGameMode* FZMCombatTarget::Arena() const { return IsPool() ? Cast<AZMRogueGameMode>(Owner.Get()) : nullptr; }
FZMCrawler* FZMCombatTarget::Resolve() const
{
    auto* GM = Arena();
    return GM ? GM->Crowd.Resolve(*this) : nullptr;
}
bool FZMCombatTarget::IsValid() const { return IsPool() ? Resolve() != nullptr : Owner.IsValid(); }
bool FZMCombatTarget::IsStale() const { return IsPool() ? !Resolve() : Owner.IsStale(); }
FVector FZMCombatTarget::Position() const
{
    if (const auto* Mob = Resolve()) return Mob->Pos;
    if (const auto* Obj = Actor()) return Obj->GetActorLocation();
    return FVector::ZeroVector;
}

FZMCombatTarget FZMCrowd::Target(AZMRogueGameMode& GM, int32 I) const
{
    return FZMCombatTarget(GM, I, Slots[I].Serial);
}

FZMCrawler* FZMCrowd::Resolve(const FZMCombatTarget& Ref)
{
    if (!Slots.IsValidIndex(Ref.Slot)) return nullptr;
    auto& Mob = Slots[Ref.Slot];
    return Mob.Serial == Ref.Serial && Mob.HP > 0 ? &Mob : nullptr;
}

void FZMCrowd::Clear()
{
    // Serial deliberately survives resets, including repeated replays of the same seed.
    Slots.Reset();
    Active.Reset();
    Free.Reset();
    Cells.Reset();
    StaticCells.Reset();
    SeparationFrameSalt = 0;
    Ghosts.Reset();
    Alive = Occupied = PeakCell = Recycled = LastQueries = QueryChecks = NeighborChecks = 0;
    MaxTravel = 0;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    VatSimClock = 0.;
    ++VatSubmissionEpoch; // invalidate old host history epoch on pool reset
#endif
}

FZMCombatTarget FZMCrowd::Spawn(AZMRogueGameMode& GM, FVector Floor, float HPScale, float BaseHP, bool bSwarmer, float RewardScale)
{
    if (Slots.IsEmpty())
    {
        Slots.SetNum(Capacity);
        Active.Reserve(Capacity);
        Free.Reserve(Capacity);
        for (int32 I = Capacity - 1; I >= 0; --I) Free.Add(I);
        GridMin = GM.ArenaCenter - FVector(GM.ArenaHalfExtentX, GM.ArenaHalfExtentY, 0);
        Columns = FMath::Max(1, FMath::CeilToInt(2.f * GM.ArenaHalfExtentX / CellSize));
        Rows = FMath::Max(1, FMath::CeilToInt(2.f * GM.ArenaHalfExtentY / CellSize));
        Cells.SetNum(Columns * Rows);
        CacheStaticBounds(GM);
    }
    if (Free.IsEmpty()) return {};
    const int32 I = Free.Pop(EAllowShrinking::No);
    auto& Mob = Slots[I];
    Mob = FZMCrawler();
    Mob.Serial = ++Serial;
    Mob.bSwarmer = bSwarmer;
    Mob.RewardScale = FMath::Clamp(RewardScale, 0.05f, 2.0f);
    Mob.HP = Mob.MaxHP = FMath::Max(1.f, FMath::RoundToFloat(BaseHP * HPScale));
    Mob.Pos = GM.ClearSpawn(Floor, Mob.Radius);
    Mob.Pos.Z = GM.GetArenaFloorZ() + Mob.HalfHeight;
    Mob.Previous = Mob.Pos;
    Mob.Speed = GM.EnemyRandom(bSwarmer ? 275.f : 285.f, bSwarmer ? 345.f : 335.f);
    Mob.Timer = GM.EnemyRandom(bSwarmer ? 1.1f : 0.6f, bSwarmer ? 2.4f : 1.5f);
    Mob.Heading = (GM.ArenaCenter - Mob.Pos).GetSafeNormal2D();
    Mob.AnimPhase = static_cast<float>(I % 37) * 0.43f;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (GM.IsMon01VatDriveTestActive())
        Mob.VatDrive.spawn(Mob.Serial, Mob.AnimPhase, Mob.Heading.X, Mob.Heading.Y, GM.bCrowdWpoEnabled, VatSimClock, GM.IsMon01VatDriveV3Active());
#endif
    Mob.Think = (I % 12) / 144.f;
    Mob.Avoid = (I % 4) / 96.f;
    Active.Add(I);
    ++Alive;
    Insert(I);
    return Target(GM, I);
}

void FZMCrowd::CacheStaticBounds(AZMRogueGameMode& GM)
{
    StaticCells.SetNum(Columns * Rows);
    // Ignore floor markings below the bottom of the movement capsule.
    const FVector Center = GM.ArenaCenter + FVector(0, 0, FZMCrawler::HalfHeight);
    const FVector Size(GM.ArenaHalfExtentX, GM.ArenaHalfExtentY, FZMCrawler::HalfHeight - 3.f);
    TArray<FOverlapResult> Overlaps;
    GM.GetWorld()->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity,
        FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeBox(Size),
        FCollisionQueryParams(SCENE_QUERY_STAT(ZMCrowdStaticCache), false));
    for (const FOverlapResult& Hit : Overlaps)
    {
        const auto* Component = Hit.GetComponent();
        if (!Component) continue;
        const FBox Bounds = Component->Bounds.GetBox().ExpandBy(FZMCrawler::Radius + 2.);
        const FBox2D XY(FVector2D(Bounds.Min), FVector2D(Bounds.Max));
        for (int32 Row = Y(XY.Min.Y); Row <= Y(XY.Max.Y); ++Row)
            for (int32 Col = X(XY.Min.X); Col <= X(XY.Max.X); ++Col)
                StaticCells[Row * Columns + Col].AddUnique(XY);
    }
}

bool FZMCrowd::NearObstacle(const FVector& A, const FVector& B) const
{
    const FVector Min = A.ComponentMin(B), Max = A.ComponentMax(B);
    const int32 Left = X(Min.X), Right = X(Max.X), Top = Y(Min.Y), Bottom = Y(Max.Y);
    for (int32 Row = Top; Row <= Bottom; ++Row)
        for (int32 Col = Left; Col <= Right; ++Col)
            for (const FBox2D& Box : StaticCells[Row * Columns + Col])
                if (Min.X <= Box.Max.X && Max.X >= Box.Min.X && Min.Y <= Box.Max.Y && Max.Y >= Box.Min.Y)
                    return true;
    return false;
}

FVector FZMCrowd::MoveOnFloor(AZMRogueGameMode& GM, const FVector& From, const FVector& To, int32 Index) const
{
    // Only paths crossing cached expanded bounds touch Chaos. Sweep the
    // actual shape so circular pillars and rotated walls keep their profile.
    FVector P = From, End = To;
    const FCollisionShape Shape = FCollisionShape::MakeCapsule(FZMCrawler::Radius, FZMCrawler::HalfHeight - 3.f);
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(ZMCrowdSlide), false);
    for (int32 Pass = 0; Pass < 2; ++Pass)
    {
        const FVector D = End - P;
        if (D.IsNearlyZero()) break;
        FHitResult Hit;
        if (!GM.GetWorld()->SweepSingleByObjectType(Hit, P, End, FQuat::Identity,
            FCollisionObjectQueryParams(ECC_WorldStatic), Shape, Params)) return End;
        const FVector N = Hit.Normal.GetSafeNormal2D();
        if (N.IsNearlyZero()) break;
        if (Hit.bStartPenetrating)
        {
            P = GM.ClampToArena(P + N * (Hit.PenetrationDepth + .5), FZMCrawler::Radius + 16);
            continue;
        }
        P += D * FMath::Max(0., double(Hit.Time) - .5 / D.Size());
        const FVector Tangent(-N.Y, N.X, 0.);
        double Along = FVector::DotProduct(D, Tangent);
        // Break symmetric head-on approaches with a stable choice of side.
        if (FMath::Abs(Along) < D.Size() * .5 && Slots[Index].Stun <= 0 && Slots[Index].Charge <= 0)
        {
            const double Sign = FMath::Abs(Along) > .1 ? FMath::Sign(Along) : (Index % 2 ? 1. : -1.);
            Along = Sign * D.Size() * .5;
        }
        End = GM.ClampToArena(P + Tangent * Along * (1. - Hit.Time), FZMCrawler::Radius + 16);
    }
    return P;
}

void FZMCrowd::Insert(int32 I)
{
    const auto& Mob = Slots[I];
    const int32 Cell = Y(Mob.Pos.Y) * Columns + X(Mob.Pos.X);
    auto& Bin = Cells[Cell];
    if (Bin.IsEmpty()) ++Occupied;
    Bin.Add(I);
    PeakCell = FMath::Max(PeakCell, Bin.Num());
    MaxTravel = FMath::Max(MaxTravel, FVector::Dist2D(Mob.Pos, Mob.Previous));
}

void FZMCrowd::Rebuild()
{
    MaxTravel = 0;
    Occupied = PeakCell = 0;
    for (FCell& Cell : Cells) Cell.Reset();
    for (int32 I : Active)
        if (Slots[I].HP > 0) Insert(I);
}

void FZMCrowd::Retire(const FZMCombatTarget& Ref, FZMCrawler& Mob, bool bDevoured)
{
    Mob.HP = 0; // invalidate before any callback, release only at the next manager tick
    --Alive;

    // Independent death fade ghost (capped so 100+ simultaneous kills stay fast)
    if (Ghosts.Num() < 96)
    {
        FZMDeathGhost G;
        G.Pos = Mob.Pos;
        G.Heading = Mob.Heading.IsNearlyZero() ? FVector::ForwardVector : Mob.Heading;
        G.Age = 0.f;
        G.Duration = 0.26f;
        G.bSwarmer = Mob.bSwarmer;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        if (Mob.VatDrive.initialized)
        {
            const auto* VatGM = Ref.Arena();
            G.VatDrive.start(Mob.VatDrive, VatGM ? VatGM->bCrowdWpoEnabled : Mob.VatDrive.enabledLast);
        }
#endif
        Ghosts.Add(G);
    }

    if (auto* GM = Ref.Arena())
    {
        if (bDevoured) GM->AwardDevourGold(Mob.Pos, EZMRogueEnemyType::Crawler, Mob.RewardScale);
        GM->ResolveEnemyDeath(Mob.Pos, EZMRogueEnemyType::Crawler, false, bDevoured, nullptr, Mob.RewardScale);
    }
}

void FZMCrowd::ReleaseDead()
{
    if (!Pending()) return;
    for (int32 N = Active.Num() - 1; N >= 0; --N)
    {
        const int32 I = Active[N];
        if (Slots[I].HP > 0) continue;
        Free.Add(I);
        Active.RemoveAtSwap(N, 1, EAllowShrinking::No);
        ++Recycled;
    }
    Rebuild();
}

float FZMCrowd::Consume(const FZMCombatTarget& Ref)
{
    auto* Mob = Ref.Resolve();
    if (!Mob) return 0;
    const float Reward = 0.20f * Mob->RewardScale;
    Retire(Ref, *Mob, true);
    return Reward;
}

void FZMCrowd::ApplyImpulse(const FZMCombatTarget& Ref, const FVector& Impulse)
{
    if (auto* Mob = Ref.Resolve())
    {
        Mob->Velocity += FVector(Impulse.X, Impulse.Y, 0.0);
    }
}

float FZMCrowd::Damage(const FZMCombatTarget& Ref, const FSlimeDamageInfo& Info)
{
    auto* Mob = Ref.Resolve();
    if (!Mob || Info.Damage <= 0) return 0;
    float Scale = 1;
    if (Info.bIsSplitProjectile)
    {
        if (Mob->SplitTime > 0) Scale = FMath::Max(.32f, 1.f / (1.f + ++Mob->SplitHits * .55f));
        else { Mob->SplitTime = .14f; Mob->SplitHits = 0; }
    }
    if (Info.bTriggeredArmorShred) Mob->Shred = FMath::Max(3.2f, Mob->Shred);
    const float Hit = FMath::Clamp(FMath::RoundToFloat(Info.Damage * Scale * (Mob->Shred > 0 ? 1.32f : 1.f)), 1.f, Mob->HP);
    Mob->Flash = .14f;
    Mob->Stun = FMath::Max(Mob->Stun, Info.StunSeconds);
    if (Info.StunSeconds > 0)
    {
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        if (Mob->Windup > 0.f && Mob->VatDrive.initialized)
            Mob->VatDrive.onWindupCancel(VatSimClock);
#endif
        Mob->Windup = 0; // identical gameplay branch
    }
    if (Info.BurnDamagePerSecond > 0 && Info.BurnDurationSeconds > 0)
    {
        Mob->Burn = FMath::Max(Mob->Burn, Info.BurnDurationSeconds);
        Mob->BurnDps = FMath::Max(Mob->BurnDps, Info.BurnDamagePerSecond);
    }
    Mob->Velocity += FVector(Info.Impulse.X, Info.Impulse.Y, 0) * .95;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (auto* GM = Ref.Arena(); GM && GM->Lab.bActive) GM->Lab.RecordHit(GM->GetWorld()->GetTimeSeconds(), Hit);
#endif
    if (Hit >= Mob->HP) Retire(Ref, *Mob, false);
    else Mob->HP -= Hit;
    return Hit;
}

namespace
{
    // First time a segment touches a vertical capsule, including both hemispheres.
    // Minkowski expansion adds sweep radius and the query's straight half-section.
    bool SegmentCapsule(const FVector& P, const FVector& D, double R, double Half, double& T, FVector& Normal)
    {
        auto Delta = [Half](FVector V)
        {
            V.Z -= FMath::Clamp(V.Z, -Half, Half);
            return V;
        };
        T = Delta(P).SizeSquared() <= R * R ? 0.0 : 2.0;
        auto Root = [&](const FVector& From, const FVector& Step, bool bCylinder)
        {
            const double A = Step.SizeSquared();
            const double B = FVector::DotProduct(From, Step);
            const double C = From.SizeSquared() - R * R;
            const double Disc = B * B - A * C;
            if (A < UE_DOUBLE_SMALL_NUMBER || Disc < 0) return;
            const double Candidate = (-B - FMath::Sqrt(Disc)) / A;
            if (Candidate >= 0 && Candidate < T && (!bCylinder || FMath::Abs(P.Z + Candidate * D.Z) <= Half))
                T = Candidate;
        };
        if (T > 0)
        {
            Root(FVector(P.X,P.Y,0), FVector(D.X,D.Y,0), true);
            Root(P - FVector(0,0,Half), D, false);
            Root(P + FVector(0,0,Half), D, false);
        }
        if (T > 1) return false;
        Normal = Delta(P + T * D).GetSafeNormal(UE_SMALL_NUMBER, -D.GetSafeNormal());
        return true;
    }
}

void FZMCrowd::Sweep(AZMRogueGameMode& GM, const FVector& A, const FVector& B, float Radius, float ExtraHeight,
    bool bMoving, TArray<FZMCombatHit>& Hits) const
{
    const double R = Radius + FZMCrawler::Radius;
    const FVector Pad(R + (bMoving ? MaxTravel : 0));
    Visit(A.ComponentMin(B) - Pad, A.ComponentMax(B) + Pad, [&](int32 I, const FZMCrawler& Mob)
    {
        ++QueryChecks;
        const FVector Base = bMoving ? Mob.Previous : Mob.Pos;
        double T;
        FVector Normal;
        if (!SegmentCapsule(A - Base, B - A - (Mob.Pos - Base), R, Mob.HalfHeight - Mob.Radius + ExtraHeight, T, Normal)) return;
        auto& Hit = Hits.AddDefaulted_GetRef();
        Hit.Target = Target(GM, I);
        Hit.Time = float(T);
        Hit.bStartPenetrating = T == 0;
        Hit.ImpactNormal = Normal;
        Hit.ImpactPoint = FMath::Lerp(A, B, T) - Normal * Radius;
    });
}

FVector FZMCrowd::Separation(const FVector& Pos, float Radius, int32 Ignore)
{
    FVector Push = FVector::ZeroVector;
    const double Range = Radius + FZMCrawler::Radius + 8;
    const double RangeSq = Range * Range;
    if (!Alive) return Push;

    // Rotating neighbor budget keeps chokepoint pileups O(N) instead of O(K^2).
    const int32 Left = X(Pos.X - Range), Right = X(Pos.X + Range);
    const int32 MinRow = Y(Pos.Y - Range), MaxRow = Y(Pos.Y + Range);
    // Visit nonempty bins round-robin. Each cursor wraps once, starting
    // anywhere in the bin, so late entries also participate in dense crowds.
    struct FCursor { const int32* Data; int32 Count, Offset; };
    TArray<FCursor, TInlineAllocator<9>> Cursors;
    const uint32 Seed = SeparationFrameSalt * 2654435761u + uint32(Ignore + 1) * 2246822519u;
    for (int32 Row = MinRow; Row <= MaxRow; ++Row)
        for (int32 Col = Left; Col <= Right; ++Col)
        {
            const FCell& Bin = Cells[Row * Columns + Col];
            if (!Bin.IsEmpty())
                Cursors.Add({Bin.GetData(), Bin.Num(), int32((uint64(Seed) * uint32(Bin.Num())) >> 32)});
        }

    // Rear ranks yield when a nearer crawler already occupies the approach.
    // Only pursuit is throttled. Impulses, windups and committed attacks stay independent.
    FZMCrawler* Self = Ignore == INDEX_NONE ? nullptr : &Slots[Ignore];
    double Blockage = 0.;
    int32 Checked = 0;
    for (int32 Round = 0; Checked < MaxSeparationNeighbors; ++Round)
    {
        bool bAny = false;
        for (FCursor& Cursor : Cursors)
        {
            if (Checked == MaxSeparationNeighbors) break;
            if (Round >= Cursor.Count) continue;
            bAny = true;
            const int32 I = Cursor.Data[Cursor.Offset];
            if (++Cursor.Offset == Cursor.Count) Cursor.Offset = 0;
            if (I == Ignore || Slots[I].HP <= 0) continue;
            ++NeighborChecks;
            ++Checked;
            const FVector Delta(Pos.X - Slots[I].Pos.X, Pos.Y - Slots[I].Pos.Y, 0);
            const double DistSq = Delta.SizeSquared();
            if (DistSq > .25 && DistSq < RangeSq)
            {
                const double Dist = FMath::Sqrt(DistSq);
                const double Penetration = Range - Dist;
                const FVector Normal = Delta / Dist;
                Push += Normal * (Penetration * 6.);
                if (Self)
                {
                    const double Ahead = -FVector::DotProduct(Normal, Self->Heading);
                    if (Ahead > .35) Blockage += Penetration * Ahead;
                }
            }
            else if (DistSq <= .25 && Ignore != INDEX_NONE)
                Push += FVector(I < Ignore ? 1. : -1., (I + Ignore) % 2 ? 1. : -1., 0.) * 40.;
        }
        if (!bAny) break;
    }
    if (Self)
    {
        // A sample of 16 alone underestimates crowding when many agents
        // share a cell. Interpolate occupancy one body ahead across bin edges.
        const FVector Probe = (Pos + Self->Heading * Range - GridMin) / CellSize;
        const double FX = FMath::Clamp(Probe.X - .5, 0., double(Columns - 1));
        const double FY = FMath::Clamp(Probe.Y - .5, 0., double(Rows - 1));
        const int32 X0 = int32(FX), X1 = FMath::Min(X0 + 1, Columns - 1);
        const int32 Y0 = int32(FY), Y1 = FMath::Min(Y0 + 1, Rows - 1);
        auto Density = [&](int32 Row)
        {
            return FMath::Lerp(double(Cells[Row*Columns + X0].Num()), double(Cells[Row*Columns + X1].Num()), FX - X0);
        };
        const double AheadCount = FMath::Lerp(Density(Y0), Density(Y1), FY - Y0);
        // One 200 cm cell fits about nine 68 cm bodies. Do not let the
        // rear ranks push the front through its neighbours.
        const float Queue = FMath::Clamp(float(AheadCount - 7.) / 7.f, 0.f, 1.f);
        Self->ApproachScale = FMath::Clamp(1.f - float(Blockage) / 22.f, 0.f, 1.f) * (1.f - Queue);
        Push -= Self->Heading * (Queue * FMath::Max(0., FVector::DotProduct(Self->Heading, Push)));
    }
    return Push.GetClampedToMaxSize(420.);
}

void FZMCrowd::Tick(AZMRogueGameMode& GM, float Dt, bool bFrozen)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(ZM_CrowdStep);
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    const bool bVatTest = GM.IsMon01VatDriveTestActive();
    if (bVatTest && FMath::IsFinite(Dt) && Dt > 0.f) { VatSimClock += double(Dt); ++VatSubmissionEpoch; }
#endif
    ReleaseDead();
    ++SeparationFrameSalt;
    NeighborChecks = 0;
    LastQueries = QueryChecks;
    QueryChecks = 0;

    // Advance death ghosts even if all living crawlers are cleared
    for (int32 I = Ghosts.Num() - 1; I >= 0; --I)
    {
        Ghosts[I].Age += Dt;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        if (bVatTest) Ghosts[I].VatDrive.step(Ghosts[I].Age, GM.bCrowdWpoEnabled);
#endif
        if (Ghosts[I].Age >= Ghosts[I].Duration)
        {
            Ghosts.RemoveAtSwap(I, 1, EAllowShrinking::No);
        }
    }

    auto* Player = GM.GetSlimePlayer();
    if (!Alive || !Player || Dt <= 0) return;
    const auto* Combat = Player->GetCombatSystem();
    const FVector Goal = Player->GetActorLocation();
    const bool bContact = !Player->IsDead() &&
        Goal.Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() - GM.GetArenaFloorZ() < 32.;
    auto Decay = [Dt](float& Value){ Value = FMath::Max(0.f, Value - Dt); };

    // Limit simultaneous charge windups in dense waves so telegraph density stays readable.
    int32 ActiveCharges = 0;
    for (int32 I : Active)
    {
        if (Slots[I].HP > 0 && (Slots[I].Windup > 0.f || Slots[I].Charge > 0.f)) ++ActiveCharges;
    }
    const int32 MaxSimultaneousCharges = 4;

    // Read one coherent snapshot for separation. Decisions are staggered,
    // but charge telegraphs, damage timers and physical motion advance every step.
    for (int32 I : Active)
    {
        auto& M = Slots[I];
        M.Previous = M.Pos;
        Decay(M.Flash);
        Decay(M.Shred);
        Decay(M.Stun);
        Decay(M.SplitTime);
        if (M.Burn > 0)
        {
            Decay(M.Burn);
            M.BurnAccum += Dt;
            if (M.BurnAccum >= .5f)
            {
                M.BurnAccum -= .5f;
                FSlimeDamageInfo Info;
                const float Mult = Combat ? FMath::Clamp(Combat->BuildStats.RecallDamageMultiplier, .5f, 6.5f) : 1.f;
                Info.Damage = FMath::RoundToFloat(M.BurnDps * .5f * Mult);
                const float Applied = Damage(Target(GM,I), Info);
                if (Applied > 0) GM.PushFloatingText(M.Pos + FVector(0,0,65), FString::Printf(TEXT("%.0f"), Applied), FLinearColor(1,.55f,.2f));
                if (M.HP <= 0) continue;
            }
        }
        if (bFrozen)
        {
            M.Velocity = FVector::ZeroVector;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
            if (bVatTest) M.VatDrive.freeze();
#endif
            continue;
        }
        const double D2 = FVector::DistSquared2D(Goal, M.Pos);
        M.Think -= Dt;
        if (M.Think <= 0)
        {
            M.Think += D2 > 800.*800. ? .2f : 1.f / 12.f;
            M.Heading = (Goal - M.Pos).GetSafeNormal2D();
        }
        M.Avoid -= Dt;
        if (M.Avoid <= 0)
        {
            M.Avoid += 1.f / 24.f;
            M.Avoidance = Separation(M.Pos, M.Radius, I);
            for (const auto& Other : GM.GetActiveEnemies())
            {
                if (!Other.IsValid() || Other->GetCurrentHealth() <= 0) continue;
                const FVector Diff = M.Pos - Other->GetActorLocation();
                const double Overlap = M.Radius + Other->GetTargetRadiusCm_Implementation() + 8. - Diff.Size2D();
                if (Overlap > 0) M.Avoidance += Diff.GetSafeNormal2D() * Overlap * 6.;
            }
        }
        const bool bSlow = Combat && Combat->IsOverlappingGroundBlob(M.Pos, M.Radius);
        const float TurfSlow = Combat ? Combat->GetTurfSlowMultiplierAt(M.Pos, false) : 1.f;
        const float Slow = FMath::Max(.42f, 1.f - M.Coats * .18f) * (bSlow ? .72f : 1.f) * TurfSlow;
        if (M.Stun > 0 || Player->IsDead()) M.Velocity *= FMath::Exp(-Dt * 10.f);
        else if (M.Charge > 0)
        {
            Decay(M.Charge);
            M.Velocity = FMath::VInterpTo(M.Velocity, M.ChargeDir * (660.f * Slow), Dt, 12.f);
        }
        else if (M.Windup > 0)
        {
            Decay(M.Windup);
            M.Velocity *= FMath::Exp(-Dt * 12.f);
            if (M.Windup <= 0)
            {
                M.Charge = .24f; M.Timer = 1.7f;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
                if (bVatTest) M.VatDrive.onChargeStart(VatSimClock);
#endif
            }
        }
        else
        {
            M.Timer -= Dt;
            if (M.Timer <= 0 && D2 < 320.*320. && ActiveCharges < MaxSimultaneousCharges)
            {
                ++ActiveCharges;
                M.Windup = .38f;
                M.ChargeDir = (Goal - M.Pos).GetSafeNormal2D();
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
                // Record real gameplay event at the assignment, don't invent from Clock.
                if (bVatTest) M.VatDrive.onWindupStart(VatSimClock);
#endif
            }
            else M.Velocity = FMath::VInterpTo(M.Velocity, M.Heading * (M.Speed * Slow * M.ApproachScale), Dt, 4.5f);
        }
    }
    if (bFrozen) { MaxTravel = 0; return; }
    for (int32 I : Active)
    {
        auto& M = Slots[I];
        if (M.HP <= 0) continue;
        const FVector To = GM.ClampToArena(M.Pos + (M.Velocity + M.Avoidance) * Dt, M.Radius + 16);
        M.Pos = NearObstacle(M.Pos, To) ? MoveOnFloor(GM, M.Pos, To, I) : To;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        if (bVatTest)
        {
            // Reuse this existing physical step; no actor Tick, no MID, no extra simulation pass.
            const FVector Forward = (M.Charge > 0.f || M.Windup > 0.f) ? M.ChargeDir : M.Heading;
            // Missing initialization is a diagnostic fallback, not normal in immutable test map.
            if (!M.VatDrive.initialized || M.VatDrive.serial != M.Serial)
                M.VatDrive.spawn(M.Serial, M.AnimPhase, Forward.X, Forward.Y, GM.bCrowdWpoEnabled, VatSimClock, GM.IsMon01VatDriveV3Active());
            MON01VATTest::Input Vat;
            Vat.dt = Dt; Vat.dx = M.Pos.X - M.Previous.X; Vat.dy = M.Pos.Y - M.Previous.Y;
            Vat.forwardX = Forward.X; Vat.forwardY = Forward.Y; Vat.scale = M.bSwarmer ? .84 : 1.;
            Vat.windupRemaining = M.Windup; Vat.chargeRemaining = M.Charge; Vat.wpoEnabled = GM.bCrowdWpoEnabled;
            M.VatDrive.step(Vat, VatSimClock);
        }
#endif
        if (bContact && FVector::DistSquared2D(Goal,M.Pos) < 66.*66.)
            Player->ApplySlimePlayerDamage(FMath::RoundToFloat(7.f * GM.GetEnemyDamageScale()), (Goal - M.Pos).GetSafeNormal2D() * 420.);
    }
    Rebuild();
}

void FZMCrowd::SyncVisuals(AZMRogueGameMode& GM, float TimeSec, bool bUseWpo)
{
    TRACE_CPUPROFILER_EVENT_SCOPE(ZM_CrowdISM);
    GM.SubmitCrowdVisuals(Slots, Active, Ghosts, TimeSec, bUseWpo);
}

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
// Runs only inside a frozen pool test. No actors or rewards survive the replay.
bool FZMCrowd::VerifyReuse(AZMRogueGameMode& GM)
{
    const FVector Point = GM.ArenaCenter + FVector(240,0,0);
    const int32 Kills = GM.GetRunKills();
    const int32 Gold = GM.GetGold();
    auto Current = Spawn(GM, Point, 1.f);
    if (!Current || Current.Slot != 0) return false;
    FSlimeDamageInfo Hit;
    Hit.Damage = 17;
    TSet<FZMCombatTarget> Retired;
    for (int32 N=0; N<128; ++N)
    {
        const auto Old = Current;
        Old.Resolve()->Coats = 3;
        Old.Resolve()->Shred = 1;
        if (Consume(Old) <= 0 || Old.IsValid() || Pending()!=1 || Num()!=0) return false;
        Retired.Add(Old);
        if (Damage(Old,Hit) != 0 || Consume(Old) != 0) return false;
        ReleaseDead();
        Current = Spawn(GM,Point,1.f);
        auto* M = Current.Resolve();
        if (!M || Current.Slot != Old.Slot || Retired.Contains(Current) || Damage(Old, Hit) != 0 ||
            M->HP != 85 || M->Coats || M->Shred || Pending() || Num()!=1) return false;
    }
    if (Retired.Num()!=128 || GM.GetRunKills()!=Kills+128 || GM.GetGold()!=Gold+512) return false;
    Clear();
    if (Current.IsValid()) return false;
    for (int32 I=0; I<Capacity; ++I)
        if (!Spawn(GM, Point,1.f)) return false;
    if (Spawn(GM,Point,1.f) || Num()!=Capacity || Current.IsValid()) return false;
    TArray<FZMCombatHit> Hits;
    Sweep(GM, Point-FVector(390,0,0), Point+FVector(390,0,0), 17,62,true,Hits);
    TSet<FZMCombatTarget> Unique;
    for (const auto& H : Hits) Unique.Add(H.Target);
    if (Unique.Num()!=Capacity || Hits.Num()!=Capacity) return false;
    Hits.Reset();
    Sweep(GM, Point+FVector(0,90,0), Point+FVector(0,90,0), 17,62,false,Hits);
    if (!Hits.IsEmpty()) return false;
    Clear();
    Current = Spawn(GM,Point,1.f);
    auto* Moving = Current.Resolve();
    if (!Moving) return false;
    Moving->Previous = Moving->Pos - FVector(0,500,0);
    Rebuild();
    const FVector Cross = Moving->Pos - FVector(0,250,0);
    Sweep(GM, Cross-FVector(220,0,0), Cross+FVector(220,0,0), 17,62,true,Hits);
    return Hits.Num()==1 && Hits[0].Target==Current && Hits[0].Time > 0 && Hits[0].Time < .5;
}
#endif
