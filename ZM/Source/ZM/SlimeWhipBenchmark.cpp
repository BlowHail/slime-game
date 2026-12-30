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
#include "Materials/MaterialInterface.h"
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
        TWeakObjectPtr<USlimeCombatVfxComponent> MaterialFixtureOwner;
        TWeakObjectPtr<UMaterialInterface> SavedLegacy;
        TWeakObjectPtr<UMaterialInterface> Saved3c;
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

    void ClearBenchSpawnedEntities(UWorld* World, AZMRogueGameMode* GM)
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
    }

    void ClearBenchEntities(UWorld* World, AZMRogueGameMode* GM, USlimeCombatComponent* Combat)
    {
        ClearBenchSpawnedEntities(World, GM);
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
            TEXT("ZMWHIP_VFX tag=%s frame=%llu time=%.4f arcs=%d rings=%d drops=%d mat=%s gel=(%.3f,%.3f,%.3f) core=(%.3f,%.3f,%.3f) ppos=(%.2f,%.2f,%.2f) pvel=(%.1f,%.1f) requestedMode=%d effectiveMode=%d visible=%d visibleInstances=%d hasLegacy=%d has3c=%d"),
            *Tag, GFrameCounter, World->GetTimeSeconds(),
            Arcs.Num(), Vfx->GetShockRingActiveCount(), Vfx->GetDropletActiveCount(),
            *Vfx->GetSlashArcActiveMaterialName(),
            GelC.R, GelC.G, GelC.B, CoreC.R, CoreC.G, CoreC.B,
            PLoc.X, PLoc.Y, PLoc.Z, PVel.X, PVel.Y, Vfx->GetSlashArcRequestedMode(), Vfx->GetSlashArcEffectiveMode(),
            Vfx->IsSlashArcVisible() ? 1 : 0, Vfx->GetSlashArcVisibleInstanceCount(),
            IsValid(Vfx->SlashArcMaterial) ? 1 : 0, IsValid(Vfx->SlashArc3cMaterial) ? 1 : 0);
        for (int32 I = 0; I < Arcs.Num(); ++I)
        {
            const auto& A = Arcs[I];
            UE_LOG(LogTemp, Display,
                TEXT("ZMWHIP_ARC tag=%s idx=%d origin=(%.2f,%.2f,%.2f) dir=(%.4f,%.4f) r=%.2f halfDeg=%.2f sweep=%.1f age=%.4f life=%.4f ageNorm=%.4f col=(%.3f,%.3f,%.3f) serial=%llu"),
                *Tag, I, A.Origin.X, A.Origin.Y, A.Origin.Z, A.Direction.X, A.Direction.Y,
                A.RadiusCm, FMath::RadiansToDegrees(A.HalfAngleRad), A.SweepSign,
                A.Age, A.Lifetime, A.Lifetime > 0.f ? A.Age / A.Lifetime : 0.f,
                A.Color.R, A.Color.G, A.Color.B, A.Serial);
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
            if (!FMath::IsFinite(TargetVol) || TargetVol <= 0.f || TargetFrenzy < 0 || TargetFrenzy > 5)
            {
                UE_LOG(LogTemp, Warning, TEXT("ZMWHIP_SCALE ok=0 reason=invalid_fixture_input"));
                return;
            }

            // Reset before creating the fixture. ClearAllFieldFluid clears the actual frenzy state.
            ClearBenchEntities(World, GM, Combat);
            if (TargetFrenzy > 0) Combat->SetAttackForm(ESlimeAttackForm::MawDevour);
            AdvanceCombatTime(Combat, 1.0f); // clean combo/cooldown BEFORE real devours
            SnapPlayerToCenter(Player, GM);
            GM->Lab.bActive = true;
            GM->Lab.bFrozen = true;
            if (Vol)
            {
                Vol->SetSlimeVolume(TargetVol);
                for (int32 K = 0; K < 120; ++K) static_cast<UActorComponent*>(Vol)->TickComponent(0.04f, LEVELTICK_All, nullptr);
            }

            // Reach requested stacks through real devours; do not claim a requested number was reached.
            for (int32 K = 0; K < TargetFrenzy; ++K)
            {
                const FVector Foot = GetFootPos(Player, GM);
                const int32 Before = Combat->GetDevourFrenzyStacks();
                const FZMCombatTarget Target = GM->Crowd.Spawn(*GM, Foot + FVector(90.0, 0.0, 0.0), 1.0f, 10.f, false, 0.f);
                if (!Target.IsValid()) break;
                float VG = 0.f, HG = 0.f;
                const bool bDevoured = Combat->ExecuteHydroLungeImpact(0.5f, VG, HG);
                const int32 After = Combat->GetDevourFrenzyStacks();
                UE_LOG(LogTemp, Display, TEXT("ZMWHIP_FRENZY_DEVOUR idx=%d devoured=%d frenzy=%d->%d volGain=%.4f healGain=%.2f"),
                    K, bDevoured ? 1 : 0, Before, After, VG, HG);
                if (!bDevoured || After <= Before) break;
            }
            // Only remove benchmark targets/hazards now: no combat reset, no artificial frenzy writes.
            ClearBenchSpawnedEntities(World, GM);
            Combat->ClearTurfGrid();
            if (Vol)
            {
                Vol->SetSlimeVolume(TargetVol);
                for (int32 K = 0; K < 120; ++K) static_cast<UActorComponent*>(Vol)->TickComponent(0.04f, LEVELTICK_All, nullptr);
            }
            SnapPlayerToCenter(Player, GM);
            const int32 ActualFrenzy = Combat->GetDevourFrenzyStacks();
            const float ActualVol = Vol ? Vol->GetCurrentVolume() : -1.f;
            const bool bVolumeOk = Vol && FMath::Abs(ActualVol - TargetVol) <= FMath::Max(0.02f, TargetVol * 0.02f);
            const bool bFixtureOk = bVolumeOk && ActualFrenzy == TargetFrenzy &&
                (TargetFrenzy == 0 || Combat->GetDevourFrenzyRemaining() > 0.f);
            UE_LOG(LogTemp, Display, TEXT("ZMWHIP_SCALE vol=%.4f frenzy=%d frenzyRange=%.4f requestedVol=%.4f requestedFrenzy=%d frenzyRemaining=%.4f volumeOk=%d ok=%d nextStep=%d cd=%.4f"),
                ActualVol, ActualFrenzy, Combat->GetFrenzyRangeMultiplier(), TargetVol, TargetFrenzy,
                Combat->GetDevourFrenzyRemaining(), bVolumeOk ? 1 : 0, bFixtureOk ? 1 : 0,
                Combat->GetNextComboStep(), Combat->GetCastCooldownRemaining());
            if (!bFixtureOk) UE_LOG(LogTemp, Warning, TEXT("ZMWHIP_FIXTURE_INVALID requested scale/frenzy not reached; do not use as regression evidence"));
            return;
        }

        if (Cmd == TEXT("prepare_heal"))
        {
            // C09 requires an actual health deficit, not a nominal heal at full HP.
            const float Requested = Args.Num() >= 2 ? FCString::Atof(*Args[1]) : 20.f;
            if (!FMath::IsFinite(Requested) || Requested <= 0.f)
            {
                UE_LOG(LogTemp, Warning, TEXT("ZMWHIP_HEAL_FIXTURE ok=0 reason=invalid_input"));
                return;
            }
            const float MaxHp = Player->GetMaxHealth();
            const float Before = Player->GetCurrentHealth();
            const float TargetMissing = FMath::Clamp(Requested, 5.f, MaxHp * 0.5f);
            const float Needed = FMath::Max(0.f, TargetMissing - (MaxHp - Before));
            float Applied = 0.f;
            if (Needed > 0.f && Before > 12.f && !Player->IsDead())
            {
                // Isolated benchmark only. Clear shield deliberately, then use normal damage,
                // respecting invulnerability and the actual damage multiplier; leave >= 10 HP.
                Player->ClearShield();
                const float TakenMult = FMath::Clamp(Combat->BuildStats.DamageTakenMultiplier, 0.5f, 2.5f);
                const float SafeRaw = FMath::Min(Needed / TakenMult, (Before - 12.f) / 2.5f);
                Applied = Player->ApplySlimePlayerDamage(SafeRaw, FVector::ZeroVector);
            }
            const float After = Player->GetCurrentHealth();
            const float Missing = MaxHp - After;
            const bool bReady = !Player->IsDead() && After > 0.f && Missing >= TargetMissing - 1.f;
            UE_LOG(LogTemp, Display, TEXT("ZMWHIP_HEAL_FIXTURE hp=%.2f->%.2f maxHp=%.2f missing=%.2f requestedMissing=%.2f applied=%.2f ok=%d"),
                Before, After, MaxHp, Missing, TargetMissing, Applied, bReady ? 1 : 0);
            if (!bReady) UE_LOG(LogTemp, Warning, TEXT("ZMWHIP_FIXTURE_INVALID real heal deficit not ready (check invulnerability/health); do not claim healing coverage"));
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
            const ESlimeAttackForm FormBefore = Combat->GetAttackForm();
            const bool bReserveBefore = Combat->IsInkReserveMode();
            const float VolBefore = Vol ? Vol->GetCurrentVolume() : 1.f;
            const int32 FrenzyBefore = Combat->GetDevourFrenzyStacks();
            const float FrenzyRangeBefore = Combat->GetFrenzyRangeMultiplier();
            const uint64 ArcSerialBefore = Vfx ? Vfx->GetLastSlashArcSerial() : 0;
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

            const float VolAfter = Vol ? Vol->GetCurrentVolume() : 1.f;
            const float VolScale = FMath::Pow(FMath::Max(0.25f, VolBefore), 1.f / 3.f);
            TArray<USlimeCombatVfxComponent::FSlashArcAuditInfo> Arcs;
            if (Vfx) Vfx->GetSlashArcAuditList(Arcs);
            uint64 ArcSerial = 0;
            float ArcRadius = -1.f;
            float ArcHalfDeg = -1.f;
            for (const auto& A : Arcs)
            {
                if (A.Serial <= ArcSerialBefore || A.Serial <= ArcSerial) continue;
                ArcSerial = A.Serial;
                ArcRadius = A.RadiusCm;
                ArcHalfDeg = FMath::RadiansToDegrees(A.HalfAngleRad);
            }
            // Nominal attack radius uses the pre-attack volume/frenzy, not post-devour growth.
            // A non-whip or rejected cast has no measured nominal whip radius.
            float NomR = -1.f;
            float NomHalf = -1.f;
            if (bFired && FormBefore == ESlimeAttackForm::MawDevour)
            {
                const float BaseR = bHeavy ? 275.f : (StepFired == 1 ? 245.f : 230.f);
                NomR = BaseR * (0.85f + 0.24f * VolScale) * FrenzyRangeBefore;
                NomHalf = bHeavy ? 180.f : (StepFired == 1 ? 72.5f : 67.5f);
            }
            else if (bFired && FormBefore == ESlimeAttackForm::InkSplatter && ArcSerial != 0)
            {
                NomR = 240.f;
                NomHalf = 55.f;
            }

            const FVector VelAfter = Player->GetCharacterMovement() ? Player->GetCharacterMovement()->Velocity : FVector::ZeroVector;
            UE_LOG(LogTemp, Display,
                TEXT("ZMWHIP_FIRE atk=%d frame=%llu time=%.4f fired=%d form=%d reserve=%d step=%d heavy=%d aimDeg=%.1f foot=(%.2f,%.2f,%.2f) nomR=%.2f nomHalf=%.2f vol=%.4f frenzy=%d ink=%.4f->%.4f cd=%.4f hp=%.1f->%.1f nutr=%.2f->%.2f procs=%d->%d rings=%d->%d drops=%d->%d vel=(%.1f,%.1f) volPost=%.4f frenzyPost=%d reservePost=%d arcSerial=%llu arcRadius=%.2f arcHalfDeg=%.2f nomValid=%d hpDelta=%.2f hpMax=%.2f"),
                AttackId, GFrameCounter, World->GetTimeSeconds(), bFired ? 1 : 0,
                int32(FormBefore), bReserveBefore ? 1 : 0,
                StepFired, bHeavy ? 1 : 0, AimDeg,
                Foot.X, Foot.Y, Foot.Z, NomR, NomHalf, VolBefore, FrenzyBefore,
                InkBefore, Combat->GetInkSpentMass(), Combat->GetCastCooldownRemaining(),
                HpBefore, Player->GetCurrentHealth(), NutrBefore, Combat->GetNutrition(),
                ProcsBefore, Combat->GetTotalProcTriggerCount(),
                RingsBefore, Vfx ? Vfx->GetShockRingActiveCount() : 0,
                DropsBefore, Vfx ? Vfx->GetDropletActiveCount() : 0,
                VelAfter.X, VelAfter.Y, VolAfter, Combat->GetDevourFrenzyStacks(), Combat->IsInkReserveMode() ? 1 : 0,
                ArcSerial, ArcRadius, ArcHalfDeg, NomR > 0.f ? 1 : 0, Player->GetCurrentHealth() - HpBefore, Player->GetMaxHealth());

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
                TEXT("ZMWHIP_Q atk=%d frame=%llu ok=%d charge=%.2f volGain=%.3f healGain=%.2f hp=%.1f->%.1f nutr=%.2f->%.2f drops=%d->%d hpDelta=%.2f hpMax=%.2f"),
                AttackId, GFrameCounter, bOk ? 1 : 0, Charge, VolGain, HealGain,
                HpBefore, Player->GetCurrentHealth(), NutrBefore, Combat->GetNutrition(),
                DropsBefore, Vfx ? Vfx->GetDropletActiveCount() : 0, Player->GetCurrentHealth() - HpBefore, Player->GetMaxHealth());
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

        if (Cmd == TEXT("missing_material") && Args.Num() >= 2 && Vfx)
        {
            // C12 actual null-reference fixture, limited to this opt-in benchmark component.
            // No asset deletion, CDO change, or packaged-game path.
            const FString& Which = Args[1];
            if (Which != TEXT("legacy") && Which != TEXT("3c") && Which != TEXT("both") && Which != TEXT("restore"))
                return;
            if (GBench.MaterialFixtureOwner.Get() != Vfx)
            {
                if (Which == TEXT("restore")) return;
                GBench.MaterialFixtureOwner = Vfx;
                GBench.SavedLegacy = Vfx->SlashArcMaterial.Get();
                GBench.Saved3c = Vfx->SlashArc3cMaterial.Get();
            }
            Vfx->SlashArcMaterial = Which == TEXT("legacy") || Which == TEXT("both") ? nullptr : GBench.SavedLegacy.Get();
            Vfx->SlashArc3cMaterial = Which == TEXT("3c") || Which == TEXT("both") ? nullptr : GBench.Saved3c.Get();
            Vfx->RefreshSlashArcAuditSelection();
            LogVfxState(World, Vfx, Player, FString::Printf(TEXT("missing_material_%s"), *Which));
            if (Which == TEXT("restore"))
            {
                GBench.MaterialFixtureOwner.Reset();
                GBench.SavedLegacy.Reset();
                GBench.Saved3c.Reset();
            }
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
