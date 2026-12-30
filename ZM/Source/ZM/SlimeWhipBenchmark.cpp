// Opt-in only: deterministic V0.21.3c whip alignment & A/B regression harness.
// Active ONLY in editor builds when launched with -ZMWhipBench.
#include "SlimeCombatComponent.h"

#if WITH_EDITOR
#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"
#include "SceneView.h"
#include "SlimeCombatVfxComponent.h"
#include "SlimeVolumeComponent.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueEnemy.h"
#include "ZMRogueGameMode.h"
#include "ZMRogueHazard.h"

namespace
{
    struct FWhipBenchState
    {
        int32 AttackCounter = 0;
        FVector AnchorFoot = FVector::ZeroVector;
    };

    FWhipBenchState GBench;

    AZMPlayerCharacter* GetBenchPlayer(UWorld* World)
    {
        return Cast<AZMPlayerCharacter>(UGameplayStatics::GetPlayerPawn(World, 0));
    }

    FVector GetFootPos(AZMPlayerCharacter* Player, AZMRogueGameMode* GM)
    {
        FVector Loc = Player->GetActorLocation();
        if (GM) Loc.Z = GM->GetArenaFloorZ();
        else if (UCapsuleComponent* Cap = Player->GetCapsuleComponent()) Loc.Z -= Cap->GetScaledCapsuleHalfHeight();
        return Loc;
    }

    void ClearBenchEntities(UWorld* World, AZMRogueGameMode* GM, USlimeCombatComponent* Combat)
    {
        if (GM)
        {
            GM->Crowd.Clear();
            GM->Crowd.SyncVisuals(*GM, World->GetTimeSeconds(), true);
            TArray<AZMRogueEnemy*> ToKill;
            for (TActorIterator<AZMRogueEnemy> It(World); It; ++It)
            {
                if (IsValid(*It)) ToKill.Add(*It);
            }
            for (AZMRogueEnemy* E : ToKill) E->Destroy();

            TArray<AZMRogueHazard*> Haz;
            for (TActorIterator<AZMRogueHazard> It(World); It; ++It)
            {
                if (IsValid(*It)) Haz.Add(*It);
            }
            for (AZMRogueHazard* H : Haz) H->Destroy();
        }
        if (Combat)
        {
            Combat->ClearAllFieldFluid();
            Combat->ClearTurfGrid();
        }
    }

    void AdvanceCombatTime(USlimeCombatComponent* Combat, float Seconds)
    {
        const int32 Steps = FMath::Max(1, FMath::CeilToInt(Seconds / 0.04f));
        const float StepDt = Seconds / static_cast<float>(Steps);
        for (int32 I = 0; I < Steps; ++I)
        {
            static_cast<UActorComponent*>(Combat)->TickComponent(StepDt, LEVELTICK_All, nullptr);
        }
    }

    void SnapPlayerToCenter(AZMPlayerCharacter* Player, AZMRogueGameMode* GM)
    {
        const float HalfH = Player->GetCapsuleComponent() ? Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 62.f;
        const FVector Center = GM ? GM->ArenaCenter : FVector(0.0, 0.0, 0.0);
        const FVector Pos(Center.X, Center.Y, Center.Z + HalfH);
        Player->SetActorLocation(Pos, false, nullptr, ETeleportType::TeleportPhysics);
        Player->SetActorRotation(FRotator(0.f, 0.f, 0.f));
        if (UCharacterMovementComponent* Move = Player->GetCharacterMovement())
        {
            Move->StopMovementImmediately();
        }
        GBench.AnchorFoot = FVector(Center.X, Center.Y, Center.Z);
    }

    void LogCameraAndCalibration(UWorld* World, AZMPlayerCharacter* Player, AZMRogueGameMode* GM, const FString& Tag)
    {
        APlayerController* PC = UGameplayStatics::GetPlayerController(World, 0);
        if (!PC || !PC->PlayerCameraManager) return;
        const FVector CamLoc = PC->PlayerCameraManager->GetCameraLocation();
        const FRotator CamRot = PC->PlayerCameraManager->GetCameraRotation();
        const float Fov = PC->PlayerCameraManager->GetFOVAngle();
        int32 ViewW = 0, ViewH = 0;
        PC->GetViewportSize(ViewW, ViewH);
        const FVector Foot = GetFootPos(Player, GM);

        UE_LOG(LogTemp, Display,
            TEXT("ZMWHIP_CAM tag=%s frame=%llu time=%.4f view=%dx%d fov=%.3f cam=(%.3f,%.3f,%.3f) rot=(%.3f,%.3f,%.3f) foot=(%.3f,%.3f,%.3f)"),
            *Tag, GFrameCounter, World->GetTimeSeconds(), ViewW, ViewH, Fov,
            CamLoc.X, CamLoc.Y, CamLoc.Z, CamRot.Pitch, CamRot.Yaw, CamRot.Roll,
            Foot.X, Foot.Y, Foot.Z);

        // Project exact calibration grid points on FloorZ and FloorZ+32 for inverse-projection verification.
        const float Angles[] = { 0.f, 35.f, -35.f, 55.f, -55.f, 67.5f, -67.5f, 90.f, -90.f, 135.f, -135.f, 180.f };
        const float Radii[] = { 0.f, 100.f, 200.f, 240.f, 275.f, 320.f };
        for (float ZOff : { 0.f, 6.f, 32.f })
        {
            FVector2D CenterPx = FVector2D::ZeroVector;
            PC->ProjectWorldLocationToScreen(Foot + FVector(0.0, 0.0, ZOff), CenterPx, false);
            UE_LOG(LogTemp, Display, TEXT("ZMWHIP_CAL tag=%s zoff=%.1f r=0 ang=0 world=(%.2f,%.2f,%.2f) px=(%.3f,%.3f)"),
                *Tag, ZOff, Foot.X, Foot.Y, Foot.Z + ZOff, CenterPx.X, CenterPx.Y);
            for (float R : Radii)
            {
                if (R <= 0.f) continue;
                for (float A : Angles)
                {
                    const FVector D = FRotator(0.f, A, 0.f).Vector();
                    const FVector W = Foot + D * R + FVector(0.0, 0.0, ZOff);
                    FVector2D Px = FVector2D::ZeroVector;
                    PC->ProjectWorldLocationToScreen(W, Px, false);
                    UE_LOG(LogTemp, Display, TEXT("ZMWHIP_CAL tag=%s zoff=%.1f r=%.1f ang=%.1f world=(%.2f,%.2f,%.2f) px=(%.3f,%.3f)"),
                        *Tag, ZOff, R, A, W.X, W.Y, W.Z, Px.X, Px.Y);
                }
            }
        }
    }

    void LogTargetSnapshots(UWorld* World, AZMRogueGameMode* GM, const FVector& Foot, const FString& Stage, int32 AttackId)
    {
        if (GM)
        {
            for (int32 SlotIdx : GM->Crowd.Indices())
            {
                const FZMCrawler& C = GM->Crowd.At(SlotIdx);
                const float Dist = static_cast<float>(FVector::Dist2D(C.Pos, Foot));
                const FVector Delta = C.Pos - Foot;
                const float AngDeg = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
                UE_LOG(LogTemp, Display,
                    TEXT("ZMWHIP_TGT stage=%s atk=%d kind=pool id=%d serial=%llu hp=%.2f maxhp=%.2f dist=%.2f ang=%.2f capR=%.1f pos=(%.2f,%.2f,%.2f)"),
                    *Stage, AttackId, SlotIdx, C.Serial, C.HP, C.MaxHP, Dist, AngDeg, FZMCrawler::Radius,
                    C.Pos.X, C.Pos.Y, C.Pos.Z);
            }
        }
        for (TActorIterator<AZMRogueEnemy> It(World); It; ++It)
        {
            AZMRogueEnemy* E = *It;
            if (!IsValid(E)) continue;
            const FVector Pos = E->GetActorLocation();
            const float Dist = static_cast<float>(FVector::Dist2D(Pos, Foot));
            const FVector Delta = Pos - Foot;
            const float AngDeg = FMath::RadiansToDegrees(FMath::Atan2(Delta.Y, Delta.X));
            float CapR = 34.f;
            if (UCapsuleComponent* Cap = E->FindComponentByClass<UCapsuleComponent>()) CapR = Cap->GetScaledCapsuleRadius();
            UE_LOG(LogTemp, Display,
                TEXT("ZMWHIP_TGT stage=%s atk=%d kind=actor id=%s boss=%d alive=%d hp=%.2f maxhp=%.2f dist=%.2f ang=%.2f capR=%.1f pos=(%.2f,%.2f,%.2f)"),
                *Stage, AttackId, *E->GetName(), E->IsBoss() ? 1 : 0,
                IZMDamageable::Execute_IsTargetAlive(E) ? 1 : 0,
                E->GetCurrentHealth(), E->GetMaxHealth(), Dist, AngDeg, CapR,
                Pos.X, Pos.Y, Pos.Z);
        }
    }

    void LogVfxState(UWorld* World, USlimeCombatVfxComponent* Vfx, AZMPlayerCharacter* Player, const FString& Tag)
    {
        if (!Vfx) return;
        TArray<USlimeCombatVfxComponent::FSlashArcAuditInfo> Arcs;
        Vfx->GetSlashArcAuditList(Arcs);
        const FLinearColor GelC = Vfx->GetLastSyncedGelColor();
        const FLinearColor CoreC = Vfx->GetLastSyncedCoreColor();
        const FVector PLoc = Player ? Player->GetActorLocation() : FVector::ZeroVector;
        const FVector PVel = Player && Player->GetCharacterMovement() ? Player->GetCharacterMovement()->Velocity : FVector::ZeroVector;
        UE_LOG(LogTemp, Display,
            TEXT("ZMWHIP_VFX tag=%s frame=%llu time=%.4f arcs=%d rings=%d drops=%d mat=%s gel=(%.3f,%.3f,%.3f) core=(%.3f,%.3f,%.3f) ppos=(%.2f,%.2f,%.2f) pvel=(%.1f,%.1f)"),
            *Tag, GFrameCounter, World->GetTimeSeconds(),
            Arcs.Num(), Vfx->GetShockRingActiveCount(), Vfx->GetDropletActiveCount(),
            *Vfx->GetSlashArcActiveMaterialName(),
            GelC.R, GelC.G, GelC.B, CoreC.R, CoreC.G, CoreC.B,
            PLoc.X, PLoc.Y, PLoc.Z, PVel.X, PVel.Y);
        for (int32 I = 0; I < Arcs.Num(); ++I)
        {
            const auto& A = Arcs[I];
            UE_LOG(LogTemp, Display,
                TEXT("ZMWHIP_ARC tag=%s idx=%d origin=(%.2f,%.2f,%.2f) dir=(%.4f,%.4f) r=%.2f halfDeg=%.2f sweep=%.1f age=%.4f life=%.4f ageNorm=%.4f col=(%.3f,%.3f,%.3f)"),
                *Tag, I, A.Origin.X, A.Origin.Y, A.Origin.Z, A.Direction.X, A.Direction.Y,
                A.RadiusCm, FMath::RadiansToDegrees(A.HalfAngleRad), A.SweepSign,
                A.Age, A.Lifetime, A.Lifetime > 0.f ? A.Age / A.Lifetime : 0.f,
                A.Color.R, A.Color.G, A.Color.B);
        }
    }

    void RunWhipProbe(const TArray<FString>& Args, UWorld* World)
    {
        if (!World || World->WorldType != EWorldType::Game || Args.Num() < 1 ||
            !FParse::Param(FCommandLine::Get(), TEXT("ZMWhipBench")))
        {
            return;
        }

        AZMPlayerCharacter* Player = GetBenchPlayer(World);
        USlimeCombatComponent* Combat = Player ? Player->GetCombatSystem() : nullptr;
        USlimeCombatVfxComponent* Vfx = Player ? Player->FindComponentByClass<USlimeCombatVfxComponent>() : nullptr;
        USlimeVolumeComponent* Vol = Player ? Player->FindComponentByClass<USlimeVolumeComponent>() : nullptr;
        AZMRogueGameMode* GM = World->GetAuthGameMode<AZMRogueGameMode>();
        if (!Player || !Combat || !GM) return;

        const FString& Cmd = Args[0];

        if (Cmd == TEXT("clear"))
        {
            ClearBenchEntities(World, GM, Combat);
            SnapPlayerToCenter(Player, GM);
            FlushPersistentDebugLines(World);
            UE_LOG(LogTemp, Display, TEXT("ZMWHIP_CMD clear ok"));
            return;
        }

        if (Cmd == TEXT("cam"))
        {
            const FString Tag = Args.Num() >= 2 ? Args[1] : TEXT("cam");
            LogCameraAndCalibration(World, Player, GM, Tag);
            return;
        }

        if (Cmd == TEXT("setup_lowink"))
        {
            // Keep existing InkStress setup, drain naturally into reserve mode without mutating combat rules.
            ClearBenchEntities(World, GM, Combat);
            if (Vol)
            {
                Vol->SetSlimeVolume(1.0f);
                for (int32 K = 0; K < 80; ++K) static_cast<UActorComponent*>(Vol)->TickComponent(0.04f, LEVELTICK_All, nullptr);
            }
            Combat->SetAttackForm(ESlimeAttackForm::InkSplatter);
            SnapPlayerToCenter(Player, GM);
            // Fire normal InkSplatter shots away from arena until InkReserveMode is reached naturally.
            int32 DrainShots = 0;
            while (!Combat->IsInkReserveMode() && DrainShots < 90)
            {
                Combat->ClearTurfGrid();
                AdvanceCombatTime(Combat, 0.25f);
                int32 Step = -1;
                bool bHeavy = false;
                Combat->TryFireViscousCast(FVector(0.0, -1.0, 0.0), Step, bHeavy);
                ++DrainShots;
            }
            // Wait for drain projectiles to finish & cooldown to expire WITHOUT calling ClearAllFieldFluid (which refills InkSpentMass).
            Combat->ClearTurfGrid();
            AdvanceCombatTime(Combat, 0.65f);
            Combat->ClearTurfGrid();
            SnapPlayerToCenter(Player, GM);
            UE_LOG(LogTemp, Display,
                TEXT("ZMWHIP_SETUP form=InkReserve drainShots=%d reserve=%d reservePct=%.4f inkSpent=%.4f vol=%.4f whipWaveStacks=%d"),
                DrainShots, Combat->IsInkReserveMode() ? 1 : 0, Combat->GetInkReservePercent(),
                Combat->GetInkSpentMass(), Vol ? Vol->GetCurrentVolume() : -1.f, Combat->BuildStats.WhipWaveStacks);
            return;
        }

        if (Cmd == TEXT("setup_devour"))
        {
            ClearBenchEntities(World, GM, Combat);
            if (Vol)
            {
                Vol->SetSlimeVolume(1.0f);
                for (int32 K = 0; K < 80; ++K) static_cast<UActorComponent*>(Vol)->TickComponent(0.04f, LEVELTICK_All, nullptr);
            }
            Combat->SetAttackForm(ESlimeAttackForm::MawDevour);
            AdvanceCombatTime(Combat, 1.0f); // reset combo cleanly to step 0
            SnapPlayerToCenter(Player, GM);
            UE_LOG(LogTemp, Display,
                TEXT("ZMWHIP_SETUP form=MawDevour nextStep=%d vol=%.4f frenzy=%d frenzyRange=%.3f"),
                Combat->GetNextComboStep(), Vol ? Vol->GetCurrentVolume() : -1.f,
                Combat->GetDevourFrenzyStacks(), Combat->GetFrenzyRangeMultiplier());
            return;
        }

        if (Cmd == TEXT("set_vol_frenzy") && Args.Num() >= 3)
        {
            const float TargetVol = FCString::Atof(*Args[1]);
            const int32 TargetFrenzy = FCString::Atoi(*Args[2]);
            if (Vol)
            {
                Vol->SetSlimeVolume(TargetVol);
                for (int32 K = 0; K < 120; ++K) static_cast<UActorComponent*>(Vol)->TickComponent(0.04f, LEVELTICK_All, nullptr);
            }
            // Reach frenzy stacks via real devour on disposable frozen pool crawlers at a safe spot if requested.
            if (TargetFrenzy > 0)
            {
                const FVector Foot = GetFootPos(Player, GM);
                for (int32 K = 0; K < TargetFrenzy; ++K)
                {
                    GM->Crowd.Spawn(*GM, Foot + FVector(90.0, 0.0, 0.0), 1.0f, 10.f, false, 0.f);
                    float VG = 0.f, HG = 0.f;
                    Combat->ExecuteHydroLungeImpact(0.5f, VG, HG);
                }
                ClearBenchEntities(World, GM, Combat);
                if (Vol)
                {
                    Vol->SetSlimeVolume(TargetVol);
                    for (int32 K = 0; K < 120; ++K) static_cast<UActorComponent*>(Vol)->TickComponent(0.04f, LEVELTICK_All, nullptr);
                }
                AdvanceCombatTime(Combat, 1.0f);
                SnapPlayerToCenter(Player, GM);
            }
            UE_LOG(LogTemp, Display, TEXT("ZMWHIP_SCALE vol=%.4f frenzy=%d frenzyRange=%.4f"),
                Vol ? Vol->GetCurrentVolume() : -1.f, Combat->GetDevourFrenzyStacks(), Combat->GetFrenzyRangeMultiplier());
            return;
        }

        if (Cmd == TEXT("spawn_pool") && Args.Num() >= 4)
        {
            const float Dist = FCString::Atof(*Args[1]);
            const float Ang = FCString::Atof(*Args[2]);
            const float Hp = FCString::Atof(*Args[3]);
            const FVector Foot = GetFootPos(Player, GM);
            const FVector Pos = Foot + FRotator(0.f, Ang, 0.f).Vector() * Dist;
            const FZMCombatTarget T = GM->Crowd.Spawn(*GM, Pos, 1.0f, Hp, false, 1.0f);
            GM->Lab.bActive = true;
            GM->Lab.bFrozen = true;
            GM->Crowd.SyncVisuals(*GM, World->GetTimeSeconds(), true);
            const int32 LastSlot = GM->Crowd.Indices().Num() > 0 ? GM->Crowd.Indices().Last() : INDEX_NONE;
            const uint64 LastSerial = LastSlot != INDEX_NONE ? GM->Crowd.At(LastSlot).Serial : 0;
            UE_LOG(LogTemp, Display, TEXT("ZMWHIP_SPAWN kind=pool slot=%d serial=%llu dist=%.1f ang=%.1f hp=%.1f pos=(%.2f,%.2f,%.2f)"),
                LastSlot, LastSerial, Dist, Ang, Hp, Pos.X, Pos.Y, Pos.Z);
            return;
        }

        if (Cmd == TEXT("spawn_actor") && Args.Num() >= 4)
        {
            const float Dist = FCString::Atof(*Args[1]);
            const float Ang = FCString::Atof(*Args[2]);
            const float Hp = FCString::Atof(*Args[3]);
            const bool bBoss = Args.Num() >= 5 && Args[4] == TEXT("boss");
            const FVector Foot = GetFootPos(Player, GM);
            const FVector Pos = Foot + FRotator(0.f, Ang, 0.f).Vector() * Dist;
            const EZMRogueEnemyType EType = bBoss ? EZMRogueEnemyType::BossJuggernaut : EZMRogueEnemyType::Crawler;
            const float BaseDefault = bBoss ? 900.f : 85.f;
            AZMRogueEnemy* E = GM->SpawnEnemy(EType, Pos, FMath::Max(0.05f, Hp / BaseDefault));
            if (E)
            {
                E->SetActorLocation(FVector(Pos.X, Pos.Y, E->GetActorLocation().Z), false, nullptr, ETeleportType::TeleportPhysics);
                E->SetActorTickEnabled(false); // keep deterministic target pose for edge measurement
            }
            UE_LOG(LogTemp, Display, TEXT("ZMWHIP_SPAWN kind=actor name=%s boss=%d dist=%.1f ang=%.1f hp=%.1f"),
                E ? *E->GetName() : TEXT("FAIL"), bBoss ? 1 : 0, Dist, Ang, E ? E->GetCurrentHealth() : -1.f);
            return;
        }

        if (Cmd == TEXT("spawn_hazard") && Args.Num() >= 4)
        {
            const float Dist = FCString::Atof(*Args[1]);
            const float Ang = FCString::Atof(*Args[2]);
            const float Rad = FCString::Atof(*Args[3]);
            const FVector Foot = GetFootPos(Player, GM);
            const FVector Pos = Foot + FRotator(0.f, Ang, 0.f).Vector() * Dist;
            AZMRogueHazard* H = GM->SpawnBossHazard(EZMRogueHazardKind::GroundSlam, Pos, Rad, 18.f, 1.5f, 1.0f);
            UE_LOG(LogTemp, Display, TEXT("ZMWHIP_HAZARD name=%s dist=%.1f ang=%.1f rad=%.1f"),
                H ? *H->GetName() : TEXT("FAIL"), Dist, Ang, Rad);
            return;
        }

        if (Cmd == TEXT("ready_cd"))
        {
            // Advance cooldown slightly without triggering combo reset (0.35s < ComboResetSeconds=0.78s)
            AdvanceCombatTime(Combat, 0.35f);
            SnapPlayerToCenter(Player, GM);
            return;
        }

        if (Cmd == TEXT("fire") && Args.Num() >= 2)
        {
            const float AimDeg = FCString::Atof(*Args[1]);
            const FVector Dir = FRotator(0.f, AimDeg, 0.f).Vector();
            const FVector Foot = GetFootPos(Player, GM);
            const int32 AttackId = ++GBench.AttackCounter;
            const float InkBefore = Combat->GetInkSpentMass();
            const float HpBefore = Player->GetCurrentHealth();
            const float NutrBefore = Combat->GetNutrition();
            const int32 ProcsBefore = Combat->GetTotalProcTriggerCount();
            const int32 DropsBefore = Vfx ? Vfx->GetDropletActiveCount() : 0;
            const int32 RingsBefore = Vfx ? Vfx->GetShockRingActiveCount() : 0;

            LogTargetSnapshots(World, GM, Foot, TEXT("pre"), AttackId);

            int32 StepFired = -1;
            bool bHeavy = false;
            const bool bFired = Combat->TryFireViscousCast(Dir, StepFired, bHeavy);

            const float VolVal = Vol ? Vol->GetCurrentVolume() : 1.f;
            const float VolScale = FMath::Pow(FMath::Max(0.25f, VolVal), 1.f / 3.f);
            float NomR = 240.f;
            float NomHalf = 55.f;
            if (Combat->GetAttackForm() == ESlimeAttackForm::MawDevour)
            {
                const float BaseR = bHeavy ? 275.f : (StepFired == 1 ? 245.f : 230.f);
                NomR = BaseR * (0.85f + 0.24f * VolScale) * Combat->GetFrenzyRangeMultiplier();
                NomHalf = bHeavy ? 180.f : (StepFired == 1 ? 72.5f : 67.5f);
            }

            const FVector VelAfter = Player->GetCharacterMovement() ? Player->GetCharacterMovement()->Velocity : FVector::ZeroVector;
            UE_LOG(LogTemp, Display,
                TEXT("ZMWHIP_FIRE atk=%d frame=%llu time=%.4f fired=%d form=%d reserve=%d step=%d heavy=%d aimDeg=%.1f foot=(%.2f,%.2f,%.2f) nomR=%.2f nomHalf=%.2f vol=%.4f frenzy=%d ink=%.4f->%.4f cd=%.4f hp=%.1f->%.1f nutr=%.2f->%.2f procs=%d->%d rings=%d->%d drops=%d->%d vel=(%.1f,%.1f)"),
                AttackId, GFrameCounter, World->GetTimeSeconds(), bFired ? 1 : 0,
                int32(Combat->GetAttackForm()), Combat->IsInkReserveMode() ? 1 : 0,
                StepFired, bHeavy ? 1 : 0, AimDeg,
                Foot.X, Foot.Y, Foot.Z, NomR, NomHalf, VolVal, Combat->GetDevourFrenzyStacks(),
                InkBefore, Combat->GetInkSpentMass(), Combat->GetCastCooldownRemaining(),
                HpBefore, Player->GetCurrentHealth(), NutrBefore, Combat->GetNutrition(),
                ProcsBefore, Combat->GetTotalProcTriggerCount(),
                RingsBefore, Vfx ? Vfx->GetShockRingActiveCount() : 0,
                DropsBefore, Vfx ? Vfx->GetDropletActiveCount() : 0,
                VelAfter.X, VelAfter.Y);

            LogTargetSnapshots(World, GM, Foot, TEXT("post"), AttackId);
            LogVfxState(World, Vfx, Player, FString::Printf(TEXT("fire_%d"), AttackId));
            return;
        }

        if (Cmd == TEXT("fire_q"))
        {
            const float Charge = Args.Num() >= 2 ? FCString::Atof(*Args[1]) : 0.6f;
            const FVector Foot = GetFootPos(Player, GM);
            const int32 AttackId = ++GBench.AttackCounter;
            const float HpBefore = Player->GetCurrentHealth();
            const float NutrBefore = Combat->GetNutrition();
            const int32 DropsBefore = Vfx ? Vfx->GetDropletActiveCount() : 0;
            LogTargetSnapshots(World, GM, Foot, TEXT("pre_q"), AttackId);
            float VolGain = 0.f, HealGain = 0.f;
            const bool bOk = Combat->ExecuteHydroLungeImpact(Charge, VolGain, HealGain);
            UE_LOG(LogTemp, Display,
                TEXT("ZMWHIP_Q atk=%d frame=%llu ok=%d charge=%.2f volGain=%.3f healGain=%.2f hp=%.1f->%.1f nutr=%.2f->%.2f drops=%d->%d"),
                AttackId, GFrameCounter, bOk ? 1 : 0, Charge, VolGain, HealGain,
                HpBefore, Player->GetCurrentHealth(), NutrBefore, Combat->GetNutrition(),
                DropsBefore, Vfx ? Vfx->GetDropletActiveCount() : 0);
            LogTargetSnapshots(World, GM, Foot, TEXT("post_q"), AttackId);
            return;
        }

        if (Cmd == TEXT("move_turn") && Args.Num() >= 4)
        {
            const float Dx = FCString::Atof(*Args[1]);
            const float Dy = FCString::Atof(*Args[2]);
            const float Yaw = FCString::Atof(*Args[3]);
            Player->SetActorLocation(Player->GetActorLocation() + FVector(Dx, Dy, 0.0), false, nullptr, ETeleportType::TeleportPhysics);
            Player->SetActorRotation(FRotator(0.f, Yaw, 0.f));
            LogVfxState(World, Vfx, Player, TEXT("move_turn"));
            return;
        }

        if (Cmd == TEXT("draw_debug") && Args.Num() >= 5)
        {
            const float Rad = FCString::Atof(*Args[1]);
            const float HalfDeg = FCString::Atof(*Args[2]);
            const float ExemptR = FCString::Atof(*Args[3]);
            const float AimDeg = FCString::Atof(*Args[4]);
            const FVector Origin = GBench.AnchorFoot + FVector(0.0, 0.0, 2.0);
            FlushPersistentDebugLines(World);

            // Nominal sector outer arc (bright yellow)
            const int32 Segs = 72;
            const float StartDeg = AimDeg - HalfDeg;
            const float EndDeg = AimDeg + HalfDeg;
            for (int32 I = 0; I < Segs; ++I)
            {
                const float A0 = FMath::Lerp(StartDeg, EndDeg, float(I) / Segs);
                const float A1 = FMath::Lerp(StartDeg, EndDeg, float(I + 1) / Segs);
                const FVector P0 = Origin + FRotator(0.f, A0, 0.f).Vector() * Rad;
                const FVector P1 = Origin + FRotator(0.f, A1, 0.f).Vector() * Rad;
                DrawDebugLine(World, P0, P1, FColor::Yellow, true, 10.f, 0, 2.5f);
            }
            if (HalfDeg < 179.f)
            {
                DrawDebugLine(World, Origin, Origin + FRotator(0.f, StartDeg, 0.f).Vector() * Rad, FColor::Yellow, true, 10.f, 0, 2.0f);
                DrawDebugLine(World, Origin, Origin + FRotator(0.f, EndDeg, 0.f).Vector() * Rad, FColor::Yellow, true, 10.f, 0, 2.0f);
            }
            // Center & side measurement rays (cyan)
            DrawDebugLine(World, Origin, Origin + FRotator(0.f, AimDeg, 0.f).Vector() * Rad, FColor::Cyan, true, 10.f, 0, 1.5f);
            // Close-range angle-exemption circle (magenta)
            if (ExemptR > 1.f)
            {
                for (int32 I = 0; I < 36; ++I)
                {
                    const float A0 = (360.f * I) / 36.f;
                    const float A1 = (360.f * (I + 1)) / 36.f;
                    DrawDebugLine(World, Origin + FRotator(0.f, A0, 0.f).Vector() * ExemptR,
                        Origin + FRotator(0.f, A1, 0.f).Vector() * ExemptR, FColor::Magenta, true, 10.f, 0, 1.8f);
                }
            }
            return;
        }

        if (Cmd == TEXT("flush_debug"))
        {
            FlushPersistentDebugLines(World);
            return;
        }

        if (Cmd == TEXT("log_vfx"))
        {
            const FString Tag = Args.Num() >= 2 ? Args[1] : TEXT("vfx");
            LogVfxState(World, Vfx, Player, Tag);
            return;
        }

        if (Cmd == TEXT("preset_color"))
        {
            if (Vfx)
            {
                // Seed a known non-whip slime preset color (emerald) to detect global color corruption in C12.
                Vfx->SyncFluidColors(FLinearColor(0.15f, 0.80f, 0.69f, 1.f), FLinearColor(0.80f, 1.00f, 0.94f, 1.f));
                LogVfxState(World, Vfx, Player, TEXT("preset_seeded"));
            }
            return;
        }
    }

    FAutoConsoleCommandWithWorldAndArgs WhipProbe(
        TEXT("zm.Test.Whip"),
        TEXT("Requires -ZMWhipBench. Deterministic 3c whip calibration and A/B audit harness."),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunWhipProbe));
}
#endif
