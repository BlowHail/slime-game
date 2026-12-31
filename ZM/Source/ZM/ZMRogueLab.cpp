#include "ZMRogueLab.h"

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "TimerManager.h"
#include "UnrealClient.h"
#include "SlimeCombatComponent.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueEnemy.h"
#include "ZMRogueGameMode.h"
#include "ZMRogueSaveGame.h"
#include "ZMRogueUpgradeCatalog.h"

namespace
{
    // Console and Slate exercise the same actions. Value is a signed number of steps.
    FAutoConsoleCommandWithWorldAndArgs LabConsole(
        TEXT("zm.Lab"),
        TEXT("Toggle | Pool | Actor | Six | Standard | Chokepoint | Target | Lane N | Custom | Replay | Freeze | Clear | Reset | Exit | Report | Snapshot [delay seconds] | Wpo | Seed N | Count N | Type | Base | Rapid | Split | Combo | FullKit | SlideKit | OpenBarrage | OpenDevour | OpenRecall | OpenSlide | Damage/Rate/Spread/AllSplit/Pierce/Bounce/WallBounce/Explode/Crit/Speed +/-N"),
        FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World)
        {
            auto* GM = World ? World->GetAuthGameMode<AZMRogueGameMode>() : nullptr;
            if (!GM || Args.IsEmpty()) return;
            int32 N = 0;
            if (Args.Num() > 1 && !LexTryParseString(N, *Args[1])) return;
            GM->LabCommand(FName(*Args[0]), N);
        }), ECVF_Cheat);
}

void FZMRogueLab::SampleCPU()
{
    Timings[Samples % Window] = float(FPlatformTime::ToMilliseconds64(WorkCycles));
    WorkCycles = 0;
    ++Samples;
    if (Samples % 15 == 0)
    {
        LastCPU = 0;
        for (int32 I = 1; I <= 15; ++I) LastCPU += Timings[(Samples-I) % Window] / 15.f;
    }
}

FString FZMRogueLab::CPUReport() const
{
    const int32 N = FMath::Min(Samples, Window);
    if (!N) return TEXT("samples=0");
    TArray<float> Sorted(Timings, N);
    Sorted.Sort();
    double Mean = 0;
    for (float V : Sorted) Mean += V / N;
    return FString::Printf(TEXT("samples=%d avg=%.4f median=%.4f p95=%.4f"), N, Mean, Sorted[(N-1)/2], Sorted[FMath::CeilToInt(.95f*N)-1]);
}

const TCHAR* FZMRogueLab::WaveName() const
{
    if (Wave == EZMLabWave::Lane) return TEXT("直线靶");
    if (Wave == EZMLabWave::Six) return TEXT("首房六怪");
    if (Wave == EZMLabWave::Standard) return TEXT("标准怪潮");
    if (Wave == EZMLabWave::Chokepoint) return TEXT("狭口扎堆");
    if (Wave == EZMLabWave::Target) return TEXT("单体靶");
    return TEXT("自定义");
}

const TCHAR* FZMRogueLab::TypeName() const
{
    return Type == 0 ? TEXT("爬虫") : Type == 1 ? TEXT("喷吐怪") : TEXT("石像");
}

void FZMLabStats::SampleFrame(int32 Flying)
{
    PeakShots = FMath::Max(PeakShots, Flying);
    const double Now = FPlatformTime::Seconds();
    if (PreviousFrame > 0)
    {
        WindowSeconds += Now - PreviousFrame;
        ++WindowFrames;
        if (WindowSeconds >= 0.5)
        {
            FrameMs = float(1000.0 * WindowSeconds / WindowFrames);
            WindowSeconds = 0;
            WindowFrames = 0;
        }
    }
    PreviousFrame = Now;
}

void FZMRogueLab::RecordCast(double Now, int32 ProjectileCount)
{
    if (Stats.End >= 0) return;
    Stats.Begin(Now);
    if (!Stats.Casts) Stats.FirstCast = Now;
    Stats.LastCast = Now;
    ++Stats.Casts;
    Stats.Shots += ProjectileCount;
}

void FZMRogueLab::RecordHit(double Now, float Applied)
{
    if (Stats.End >= 0 || Applied <= 0.f) return;
    Stats.Begin(Now);
    Stats.Damage += Applied;
    ++Stats.Hits;
}

void FZMRogueLab::RecordKill(double Now, bool bDevoured)
{
    if (Stats.End >= 0) return;
    Stats.Begin(Now);
    if (!Stats.Kills) Stats.FirstKill = Stats.Elapsed(Now);
    ++Stats.Kills;
    if (bDevoured) ++Stats.Devoured;
}

void AZMRogueGameMode::StartLabWave()
{
    auto* Player = GetSlimePlayer();
    auto* Combat = Player ? Player->GetCombatSystem() : nullptr;
    if (!Combat) return;
    if (!Lab.bActive)
    {
        Lab.SavedRng = Rng;
        Lab.SavedCore = Combat->MimicCore;
    }
    Lab.PlayingSeed = Lab.Seed;
    Lab.bUsingPool = (Lab.Wave == EZMLabWave::Standard || Lab.Wave == EZMLabWave::Chokepoint) ||
                     (Lab.bPoolNext && (Lab.Wave != EZMLabWave::Custom || Lab.Type == 0));
    Lab.Samples = 0;
    Lab.WorkCycles = 0;
    Lab.LastCPU = 0;
    Lab.bActive = true;
    Lab.Stats = FZMLabStats();
    Rng.Initialize(Lab.Seed);
    Lab.EnemyRng.Initialize(Lab.Seed ^ 0x52a7);
    Lab.CritRng.Initialize(Lab.Seed ^ 0x718b);
    ResetRunState();
    Player->ResetLabTransientState();
    Combat->SetMimicCore(ESlimeMimicCore::PureFluid);
    Combat->BuildStats = Lab.Build;
    const auto Spawn = [this](EZMRogueEnemyType Type, FVector Pos, float Scale)
    {
        if (Lab.bUsingPool && Type == EZMRogueEnemyType::Crawler)
            Crowd.Spawn(*this, Pos, Scale);
        else SpawnEnemy(Type, Pos, Scale);
    };
    if (Lab.Wave == EZMLabWave::Six || Lab.Wave == EZMLabWave::Standard)
    {
        SpawnRoomWave(1);
    }
    else if (Lab.Wave == EZMLabWave::Chokepoint)
    {
        const int32 Total = FMath::Clamp(Lab.Count, 10, 500);
        const FVector ChokeCenter = ClampToArena(ArenaCenter + FVector(460.0, 0.0, 0.0), 160.f);
        for (int32 I = 0; I < Total; ++I)
        {
            const FVector Offset(Rng.FRandRange(-140.f, 140.f), Rng.FRandRange(-140.f, 140.f), 0.0);
            Crowd.Spawn(*this, ClampToArena(ChokeCenter + Offset, 80.f), 1.f, 22.f, true, 0.25f);
        }
    }
    else if (Lab.Wave == EZMLabWave::Lane)
    {
        for (int32 I=0; I<Lab.LaneCount; ++I)
            Spawn(EZMRogueEnemyType::Crawler, ArenaCenter + FVector(190 + I * (Lab.LaneCount > 3 ? 115 : 155), 0, 0), 1.f);
    }
    else if (Lab.Wave == EZMLabWave::Target)
    {
        Spawn(EZMRogueEnemyType::Crawler, ArenaCenter + FVector(380, 0, 0), 1000.f);
    }
    else
    {
        const EZMRogueEnemyType Types[] = {EZMRogueEnemyType::Crawler, EZMRogueEnemyType::Spitter, EZMRogueEnemyType::Golem};
        const int32 Total = Lab.Type == 0 ? Lab.Count : FMath::Min(50, Lab.Count);
        for (int32 I = 0; I < Total; ++I)
            Spawn(Types[Lab.Type], FindSafeSpawnPosition(360.f), 1.f);
    }
    Crowd.SyncVisuals(*this, GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f, bCrowdWpoEnabled);
}

void AZMRogueGameMode::LabCommand(FName Action, int32 Value)
{
    if (bBal01Sandbox) { UE_LOG(LogTemp, Warning, TEXT("BAL01: Lab mutations disabled")); return; }
    auto* Player = GetSlimePlayer();
    auto* Combat = Player ? Player->GetCombatSystem() : nullptr;
    if (!Combat || !bRunInitialized) return;
    if (Action == TEXT("TestDerivedBudget"))
    {
        UE_LOG(LogTemp, Display, TEXT("ZMDERIVEDBUDGET %s"), USlimeCombatComponent::TestDerivedBudget() ? TEXT("PASS") : TEXT("FAIL"));
        return;
    }
    if (Action == TEXT("TestSaveGuard"))
    {
        // V0.20.7 Verify Fix #10 (CoreFormCount=3 even with legacy Recall) and Fix #11 (incompatible Primary v99 never overwrites valid Backup v1).
        UZMRogueSaveGame* FormProbe = NewObject<UZMRogueSaveGame>();
        FormProbe->ClearedArchetypes = {
            EZMRogueArchetype::Barrage,
            EZMRogueArchetype::Slide,
            EZMRogueArchetype::Devour,
            EZMRogueArchetype::Recall
        };
        const int32 CoreCount = FormProbe->GetClearedCoreFormCount();
        const bool bFix10Ok = (CoreCount == 3);

        // Use the real rotation path without touching live slots or the run's read-only state.
        const FString PrimarySlot = TEXT("ZMLabGuard_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
        const FString BackupSlot = PrimarySlot + TEXT("_Bak");
        constexpr int32 User = UZMRogueSaveGame::DefaultUserIndex;
        UZMRogueSaveGame* ValidBak = NewObject<UZMRogueSaveGame>();
        ValidBak->SaveVersion = UZMRogueSaveGame::CurrentSaveVersion;
        ValidBak->BestRoomReached = 12;
        const bool bBackupReady = UGameplayStatics::SaveGameToSlot(ValidBak, BackupSlot, User);

        UZMRogueSaveGame* BadPrim = NewObject<UZMRogueSaveGame>();
        BadPrim->SaveVersion = 99;
        BadPrim->BestRoomReached = 1;
        const bool bPrimaryReady = UGameplayStatics::SaveGameToSlot(BadPrim, PrimarySlot, User);
        FormProbe->BestRoomReached = 13;
        const bool bSavedOk = bBackupReady && bPrimaryReady && WriteMetaSlots(*FormProbe, PrimarySlot, BackupSlot, true);
        auto LoadProbe = [](const FString& Slot)
        {
            return Cast<UZMRogueSaveGame>(UGameplayStatics::LoadGameFromSlot(Slot, UZMRogueSaveGame::DefaultUserIndex));
        };
        const auto* BakAfter = LoadProbe(BackupSlot);
        const auto* PrimaryAfter = LoadProbe(PrimarySlot);
        const bool bFix11Ok = bSavedOk && BakAfter && BakAfter->IsSchemaCompatible() && BakAfter->BestRoomReached == 12
            && PrimaryAfter && PrimaryAfter->IsSchemaCompatible() && PrimaryAfter->BestRoomReached == 13;

        // Also check that the next compatible primary DOES rotate normally.
        FormProbe->BestRoomReached = 14;
        const bool bRotated = bFix11Ok && WriteMetaSlots(*FormProbe, PrimarySlot, BackupSlot, true);
        const auto* Rotated = bRotated ? LoadProbe(BackupSlot) : nullptr;
        const bool bRotationOk = Rotated && Rotated->IsSchemaCompatible() && Rotated->BestRoomReached == 13;
        const bool bPrimaryClean = !UGameplayStatics::DoesSaveGameExist(PrimarySlot, User) || UGameplayStatics::DeleteGameInSlot(PrimarySlot, User);
        const bool bBackupClean = !UGameplayStatics::DoesSaveGameExist(BackupSlot, User) || UGameplayStatics::DeleteGameInSlot(BackupSlot, User);
        UE_LOG(LogTemp, Display, TEXT("ZMSAVEGUARD fix10=%d(core=%d) fix11=%d(bak_ver=%d bak_room=%d) rotation=%d cleanup=%d"),
            bFix10Ok ? 1 : 0, CoreCount,
            bFix11Ok ? 1 : 0, BakAfter ? BakAfter->SaveVersion : -1, BakAfter ? BakAfter->BestRoomReached : -1,
            bRotationOk, bPrimaryClean && bBackupClean);
        return;
    }
    if (Action == TEXT("TankChoke"))
    {
        // High-HP chokepoint cluster (1000 HP each) so 200+ mobs survive simultaneous InkDetonator hits across >96 threshold.
        Lab.Wave = EZMLabWave::Chokepoint;
        Lab.bFrozen = true;
        StartLabWave();
        for (int32 Idx : Crowd.Indices())
        {
            FZMCrawler& M = const_cast<FZMCrawler&>(Crowd.At(Idx));
            M.HP = M.MaxHP = 2500.f;
        }
        return;
    }
    if (Action == TEXT("CheckPool") && Lab.bActive && Lab.bUsingPool && Lab.bFrozen && !IsInputBlockedByModal())
    {
        ClearArenaEntities();
        const bool bPassed = Crowd.VerifyReuse(*this);
        UE_LOG(LogTemp, Display, TEXT("ZMREUSE %s"), bPassed ? TEXT("PASS") : TEXT("FAIL"));
        StartLabWave();
        return;
    }
    if (Action == TEXT("Snapshot") && Lab.bActive)
    {
        // For repeatable captures after shaders and fluid rendering have warmed up.
        FTimerHandle Handle;
        GetWorldTimerManager().SetTimer(Handle, FTimerDelegate::CreateWeakLambda(this, [this]()
        {
            if (!Lab.bActive) return;
            LabCommand(TEXT("Report"));
            FScreenshotRequest::RequestScreenshot(TEXT("ZMLab"), true, true);
        }), FMath::Clamp(float(Value), 0.1f, 60.f), false);
        return;
    }
    if (Action == TEXT("Report"))
    {
        UE_LOG(LogTemp, Display, TEXT("ZMLAB %s"), *LabReport());
        UE_LOG(LogTemp, Display, TEXT("ZMCROWD pool=%d live=%d pending=%d pending_wave=%d ism=%d ghosts=%d pickups=%d wpo=%d recycled=%d cells=%d hot=%d neighbors=%d queries=%d %s"),
            Lab.bUsingPool, Crowd.Num(), Crowd.Pending(), GetPendingWaveEnemyCount(), GetCrowdVisualInstanceCount(),
            Crowd.DeathGhostCount(), GetActivePickupCount(), bCrowdWpoEnabled ? 1 : 0,
            Crowd.Recycled, Crowd.UsedCells(), Crowd.MaxCell(),
            Crowd.NeighborChecks, Crowd.LastQueries, *Lab.CPUReport());
        for (int32 I : Crowd.Indices())
        {
            const auto& M = Crowd.At(I);
            if (M.HP <= 0) continue;
            UE_LOG(LogTemp, Display, TEXT("ZMFOCUS id=%d hp=%.0f x=%.1f y=%.1f coats=%d need=%d edible=%d shred=%.2f"),
                I, M.HP, M.Pos.X, M.Pos.Y, M.Coats, Combat->ShredRequirementFor(Crowd.Target(*this, I)),
                Combat->CanDevourRef(Crowd.Target(*this,I), 0), M.Shred);
            break;
        }
        return;
    }
    // Allow Lab actions even if OpeningDraft paused a brand-new run, except during Summary/Dead.
    if (RunState == EZMRogueRunState::SummaryPaused || RunState == EZMRogueRunState::Dead || RunState == EZMRogueRunState::DeathDelay) return;
    if (Action == TEXT("Toggle"))
    {
        Lab.bOpen = !Lab.bOpen;
        return;
    }
    if (Action == TEXT("Exit"))
    {
        if (Lab.bActive) StartNewRun();
        else Lab = FZMRogueLab();
        return;
    }
    if (Action == TEXT("Wpo"))
    {
        bCrowdWpoEnabled = (Value == 0) ? !bCrowdWpoEnabled : (Value > 0);
        Crowd.SyncVisuals(*this, GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f, bCrowdWpoEnabled);
        return;
    }
    if (Action == TEXT("SkipOpening"))
    {
        bEnableOpeningDraft = (Value == 0) ? !bEnableOpeningDraft : (Value < 0);
        return;
    }
    if (Action == TEXT("ClearTaint"))
    {
        bRunTaintedByDevTools = false;
        return;
    }
    // Configuration can be prepared without touching the current run.
    if (Action == TEXT("Pool") || Action == TEXT("Actor")) Lab.bPoolNext = Action == TEXT("Pool");
    else if (Action == TEXT("Seed")) Lab.Seed = FMath::Clamp(Value, 0, 999999);
    else if (Action == TEXT("Count")) Lab.Count = FMath::Clamp(Value, 1, Lab.Type ? 50 : 500);
    else if (Action == TEXT("Type"))
    {
        Lab.Type = (Lab.Type + 1) % 3;
        if (Lab.Type) Lab.Count = FMath::Min(50, Lab.Count);
    }
    else if (Action == TEXT("Lane"))
    {
        Lab.Wave = EZMLabWave::Lane;
        Lab.LaneCount = FMath::Clamp(Value, 1, 6);
        Lab.bFrozen = true;
        StartLabWave();
    }
    else if (Action == TEXT("Six") || Action == TEXT("Standard") || Action == TEXT("Chokepoint") || Action == TEXT("Target") || Action == TEXT("Custom"))
    {
        if (Action == TEXT("Six")) Lab.Wave = EZMLabWave::Six;
        else if (Action == TEXT("Standard")) Lab.Wave = EZMLabWave::Standard;
        else if (Action == TEXT("Chokepoint")) Lab.Wave = EZMLabWave::Chokepoint;
        else if (Action == TEXT("Target")) Lab.Wave = EZMLabWave::Target;
        else Lab.Wave = EZMLabWave::Custom;
        Lab.bFrozen = Lab.Wave == EZMLabWave::Target;
        StartLabWave();
    }
    else if (Action == TEXT("Replay") && Lab.bActive) StartLabWave();
    else if (Action == TEXT("Freeze") && Lab.bActive) Lab.bFrozen = !Lab.bFrozen;
    else if (Action == TEXT("Reset") && Lab.bActive) Lab.Stats = FZMLabStats();
    else if (Action == TEXT("Clear") && Lab.bActive)
    {
        Lab.Stats.Finish(GetWorld()->GetTimeSeconds());
        Combat->ClearAllFieldFluid();
        ClearArenaEntities();
        FloatingTexts.Reset();
    }
    else
    {
        auto& B = Lab.Build;
        const int32 Steps = FMath::Clamp(Value, -100, 100);
        if (Action == TEXT("Base") || Action == TEXT("Rapid") || Action == TEXT("Split") || Action == TEXT("Combo") || Action == TEXT("FullKit") || Action == TEXT("SlideKit"))
        {
            B = FSlimeBuildStats();
            if (Action == TEXT("Rapid") || Action == TEXT("Combo")) B.FireRateMultiplier = 4.5f;
            if (Action == TEXT("Split") || Action == TEXT("Combo")) B.HeavySplitCount = 11;
            if (Action == TEXT("Combo"))
            {
                B.CastDamageBonusPct = 1.f;
                B.ProjectileBounces = 2;
            }
            else if (Action == TEXT("FullKit"))
            {
                B.AllStepSplitCount = 7;
                B.SplitFanAngleDeg = 36.f;
                B.FireRateMultiplier = 2.5f;
                B.ProjectilePierceCount = 3;
                B.ProjectileBounces = 2;
                B.WallBounces = 1;
                B.KillExplodeRadiusCm = 180.f;
                B.KillExplodeDamage = 20.f;
                B.CastFlatDamageBonus = 4.f;
                B.CastDamageBonusPct = 0.25f;
            }
            else if (Action == TEXT("SlideKit"))
            {
                B.SlideAcidDurationSeconds = 1.8f;
                B.SlideAcidDamagePerTick = 12.f;
                B.SlideAcidWidthCm = 92.f;
                B.SlideWaveBladePairs = 2;
                B.SlideWaveBladeDamage = 24.f;
                B.PuddleCooldownMultiplier = 0.65f;
                B.MoveSpeedMultiplier = 1.25f;
            }
        }
        else if (Action == TEXT("FormBarrage") || Action == TEXT("FormInk") || Action == TEXT("FormDevour"))
        {
            B = FSlimeBuildStats();
            TArray<FZMRogueOwnedUpgrade> DummyOwned;
            if (Action == TEXT("FormBarrage")) FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("form_barrage"), B, Player, DummyOwned);
            else if (Action == TEXT("FormInk")) FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("form_ink_turf"), B, Player, DummyOwned);
            else if (Action == TEXT("FormDevour")) FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("form_maw_devour"), B, Player, DummyOwned);
        }
        else if (Action == TEXT("ProcKit") || Action == TEXT("ProcMax"))
        {
            // Apply all 12 V0.20.1 RoR2 proc-chain items (1 stack for ProcKit, 5 max stacks for ProcMax stress test).
            TArray<FZMRogueOwnedUpgrade> DummyOwned;
            static const TCHAR* ProcIds[] = {
                TEXT("item_arc_gel"), TEXT("item_spore_pop"), TEXT("item_prism_shrapnel"), TEXT("item_plague_coat"),
                TEXT("core_maw_barrage"), TEXT("core_ink_detonator"), TEXT("core_whip_waves"), TEXT("core_turf_glutton"),
                TEXT("core_dash_nova"), TEXT("item_crit_dash"), TEXT("item_frenzy_kill"), TEXT("item_gel_capacitor")
            };
            const int32 RepeatCount = (Action == TEXT("ProcMax")) ? 5 : 1;
            for (int32 R = 0; R < RepeatCount; ++R)
            {
                for (const TCHAR* Id : ProcIds)
                {
                    FZMRogueUpgradeCatalog::ApplyUpgrade(FName(Id), B, Player, DummyOwned);
                }
            }
            if (Action == TEXT("ProcMax"))
            {
                B.CritChance = 0.75f;
                B.FireRateMultiplier = FMath::Max(B.FireRateMultiplier, 2.5f);
            }
        }
        else if (Action == TEXT("ShrapnelStress"))
        {
            // Stress Preset 1: 90% Crit + 5x PrismShrapnel (verify derived projectile cap & zero exponential chain).
            B = FSlimeBuildStats();
            TArray<FZMRogueOwnedUpgrade> DummyOwned;
            FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("form_barrage"), B, Player, DummyOwned);
            for (int32 R = 0; R < 5; ++R)
                FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("item_prism_shrapnel"), B, Player, DummyOwned);
            B.CritChance = 0.90f;
            B.FireRateMultiplier = 3.0f;
            B.AllStepSplitCount = 3;
        }
        else if (Action == TEXT("InkStress"))
        {
            // Stress Preset 2: InkSplatter + 5x InkDetonator (verify per-target 0.55s ICD holds at 200+ mobs).
            B = FSlimeBuildStats();
            TArray<FZMRogueOwnedUpgrade> DummyOwned;
            FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("form_ink_turf"), B, Player, DummyOwned);
            for (int32 R = 0; R < 5; ++R)
                FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("core_ink_detonator"), B, Player, DummyOwned);
            B.FireRateMultiplier = 2.5f;
        }
        else if (Action == TEXT("KillStress"))
        {
            // Stress Preset 3: 5x SporePop + 5x PlagueCoat (verify zero double kill-proc triggers).
            B = FSlimeBuildStats();
            TArray<FZMRogueOwnedUpgrade> DummyOwned;
            FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("form_barrage"), B, Player, DummyOwned);
            for (int32 R = 0; R < 5; ++R)
            {
                FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("item_spore_pop"), B, Player, DummyOwned);
                FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("item_plague_coat"), B, Player, DummyOwned);
            }
            B.FireRateMultiplier = 2.5f;
            B.CastDamageBonusPct = 1.5f;
        }
        else if (Action == TEXT("OpenBarrage") || Action == TEXT("OpenDevour") || Action == TEXT("OpenRecall") || Action == TEXT("OpenSlide"))
        {
            B = FSlimeBuildStats();
            TArray<FZMRogueOwnedUpgrade> DummyOwned;
            if (Action == TEXT("OpenBarrage")) FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("res_split_gland"), B, Player, DummyOwned);
            else if (Action == TEXT("OpenDevour")) FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("res_gluttony"), B, Player, DummyOwned);
            else if (Action == TEXT("OpenRecall")) FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("res_barbed_thread"), B, Player, DummyOwned);
            else if (Action == TEXT("OpenSlide")) FZMRogueUpgradeCatalog::ApplyUpgrade(TEXT("res_acid_tide"), B, Player, DummyOwned);
        }
        else if (Action == TEXT("Damage")) B.CastDamageBonusPct = FMath::Clamp(B.CastDamageBonusPct + Steps * .25f, 0.f, 5.f);
        else if (Action == TEXT("Rate")) B.FireRateMultiplier = FMath::Clamp(B.FireRateMultiplier + Steps * .25f, .5f, 4.5f);
        else if (Action == TEXT("Spread")) B.HeavySplitCount = FMath::Clamp(B.HeavySplitCount + 2 * Steps, 1, 11);
        else if (Action == TEXT("AllSplit")) B.AllStepSplitCount = FMath::Clamp(B.AllStepSplitCount + Steps, 0, 11);
        else if (Action == TEXT("Pierce")) B.ProjectilePierceCount = FMath::Clamp(B.ProjectilePierceCount + Steps, 0, 8);
        else if (Action == TEXT("Bounce")) B.ProjectileBounces = FMath::Clamp(B.ProjectileBounces + Steps, 0, 5);
        else if (Action == TEXT("WallBounce")) B.WallBounces = FMath::Clamp(B.WallBounces + Steps, 0, 4);
        else if (Action == TEXT("Explode"))
        {
            B.KillExplodeDamage = FMath::Clamp(B.KillExplodeDamage + Steps * 10.f, 0.f, 120.f);
            B.KillExplodeRadiusCm = (B.KillExplodeDamage > 0.f) ? 180.f : 0.f;
        }
        else if (Action == TEXT("Crit")) B.CritChance = FMath::Clamp(B.CritChance + Steps * .05f, 0.f, .85f);
        else if (Action == TEXT("Speed")) B.MoveSpeedMultiplier = FMath::Clamp(B.MoveSpeedMultiplier + Steps * .1f, .5f, 1.6f);
        else return;
        if (Lab.bActive) Combat->BuildStats = B;
    }
}

FString AZMRogueGameMode::LabReport() const
{
    const auto* Player = GetSlimePlayer();
    const auto* Combat = Player ? Player->GetCombatSystem() : nullptr;
    const auto& S = Lab.Stats;
    const auto& B = Lab.Build;
    const float Elapsed = S.Elapsed(GetWorld()->GetTimeSeconds());
    return FString::Printf(TEXT("open=%d active=%d wave=%d seed=%d frozen=%d living=%d flying=%d derived=%d hostile=%d peak=%d ")
        TEXT("casts=%d shots=%d hits=%d kills=%d procs=%d kill_procs=%d ink_det=%d damage=%.0f first=%.3f time=%.3f rate=%.2f dps=%.2f ms=%.2f ")
        TEXT("bonus=%.2f speed=%.2f split=%d light=%d pierce=%d bounce=%d crit=%.2f move=%.2f peak_derived=%d devoured=%d"),
        Lab.bOpen, Lab.bActive, int32(Lab.Wave), Lab.bActive ? Lab.PlayingSeed : Lab.Seed, Lab.bFrozen, GetAliveEnemyCount(),
        Combat ? Combat->GetFlyingShotCount() : 0, Combat ? Combat->GetDerivedProjectileCount() : 0,
        GetEnemyShotCount(), S.PeakShots, S.Casts, S.Shots,
        S.Hits, S.Kills,
        Combat ? Combat->GetTotalProcTriggerCount() : 0,
        Combat ? Combat->GetTotalKillProcsDispatched() : 0,
        Combat ? Combat->GetTotalInkDetonations() : 0,
        S.Damage, S.FirstKill, Elapsed, S.Rate(), Elapsed > 0 ? S.Damage / Elapsed : 0.f, S.FrameMs,
        B.CastDamageBonusPct, B.FireRateMultiplier, B.GetShotCountForStep(true), B.GetShotCountForStep(false), B.ProjectilePierceCount, B.ProjectileBounces, B.CritChance, B.MoveSpeedMultiplier,
        S.PeakDerived, S.Devoured);
}
#endif
