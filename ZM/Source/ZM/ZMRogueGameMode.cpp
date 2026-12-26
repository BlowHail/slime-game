#include "ZMRogueGameMode.h"

#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "SlimeCombatComponent.h"
#include "SlimeVolumeComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "ZMPlayerCharacter.h"
#include "ZMPlayerController.h"
#include "ZMRogueEnemy.h"
#include "ZMRogueHazard.h"
#include "ZMRogueHUD.h"
#include "ZMRoguePickup.h"
#include "ZMRogueUpgradeCatalog.h"

AZMRogueGameMode::AZMRogueGameMode()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bTickEvenWhenPaused = true;

    HUDClass = AZMRogueHUD::StaticClass();

    static ConstructorHelpers::FClassFinder<APawn> SlimePawnClass(TEXT("/Game/ZM/Characters/Slime/BP_SlimePlayer"));
    if (SlimePawnClass.Succeeded())
    {
        DefaultPawnClass = SlimePawnClass.Class;
    }
    else
    {
        DefaultPawnClass = AZMPlayerCharacter::StaticClass();
    }

    static ConstructorHelpers::FClassFinder<APlayerController> PcClass(TEXT("/Game/ZM/Core/Framework/PC_ZM"));
    if (PcClass.Succeeded())
    {
        PlayerControllerClass = PcClass.Class;
    }
    else
    {
        PlayerControllerClass = AZMPlayerController::StaticClass();
    }
}

void AZMRogueGameMode::BeginPlay()
{
    Super::BeginPlay();
    Rng.Initialize(FMath::Rand());
    TryBindPlayerAndStart();
}

void AZMRogueGameMode::TryBindPlayerAndStart()
{
    AZMPlayerCharacter* Player = GetSlimePlayer();
    if (!IsValid(Player)) return;

    if (!bPlayerDelegatesBound)
    {
        bPlayerDelegatesBound = true;
        Player->OnPlayerDamaged.AddDynamic(this, &AZMRogueGameMode::HandlePlayerDamaged);
        Player->OnPlayerDied.AddDynamic(this, &AZMRogueGameMode::HandlePlayerDied);
        if (USlimeCombatComponent* Combat = Player->GetCombatSystem())
        {
            Combat->OnDamageDealt.AddDynamic(this, &AZMRogueGameMode::HandleSlimeDamageDealt);
            Combat->OnRecallStarted.AddDynamic(this, &AZMRogueGameMode::HandleSlimeRecallStarted);
            Combat->OnRecallCompleted.AddDynamic(this, &AZMRogueGameMode::HandleSlimeRecallCompleted);
            Combat->OnEnemyDevoured.AddDynamic(this, &AZMRogueGameMode::HandleSlimeEnemyDevoured);
        }
    }

    if (!bRunInitialized && bAutoStartRunOnBeginPlay)
    {
        PlayerStartLocation = Player->GetActorLocation();
        if (bAutoCenterOnPlayerSpawn)
        {
            // The arena is one combat plane. Anchor it once to static geometry
            // below the player, never to a pawn, pickup or pillar at a random spawn.
            FHitResult Hit;
            const bool bFloor = GetWorld()->LineTraceSingleByObjectType(Hit, PlayerStartLocation,
                PlayerStartLocation - FVector(0, 0, 600), FCollisionObjectQueryParams(ECC_WorldStatic),
                FCollisionQueryParams(SCENE_QUERY_STAT(RogueFloor), false, Player));
            const double GroundZ = bFloor && Hit.ImpactNormal.Z > 0.7 ? Hit.ImpactPoint.Z : ArenaCenter.Z;
            ArenaCenter = FVector(PlayerStartLocation.X, PlayerStartLocation.Y, static_cast<double>(GroundZ));
        }
        bRunInitialized = true;
        StartNewRun();
    }
}

AZMPlayerCharacter* AZMRogueGameMode::GetSlimePlayer() const
{
    UWorld* World = GetWorld();
    if (!World) return nullptr;
    if (APlayerController* PC = World->GetFirstPlayerController())
    {
        return Cast<AZMPlayerCharacter>(PC->GetPawn());
    }
    return nullptr;
}

FVector AZMRogueGameMode::ClampToArena(const FVector& Pos, float PaddingCm) const
{
    const float MaxX = FMath::Max(80.f, ArenaHalfExtentX - PaddingCm);
    const float MaxY = FMath::Max(80.f, ArenaHalfExtentY - PaddingCm);
    return FVector(
        FMath::Clamp(Pos.X, ArenaCenter.X - static_cast<double>(MaxX), ArenaCenter.X + static_cast<double>(MaxX)),
        FMath::Clamp(Pos.Y, ArenaCenter.Y - static_cast<double>(MaxY), ArenaCenter.Y + static_cast<double>(MaxY)),
        Pos.Z);
}

FVector AZMRogueGameMode::FindSafeSpawnPosition(float MinDistFromPlayerCm) const
{
    const AZMPlayerCharacter* Player = GetSlimePlayer();
    const FVector PlayerPos = Player ? Player->GetActorLocation() : ArenaCenter;

    for (int32 Try = 0; Try < 24; ++Try)
    {
        const double X = ArenaCenter.X + static_cast<double>(Rng.FRandRange(-(ArenaHalfExtentX - 140.f), ArenaHalfExtentX - 140.f));
        const double Y = ArenaCenter.Y + static_cast<double>(Rng.FRandRange(-(ArenaHalfExtentY - 140.f), ArenaHalfExtentY - 140.f));
        const FVector Cand(X, Y, ArenaCenter.Z);
        if (FVector::Dist2D(Cand, PlayerPos) >= static_cast<double>(MinDistFromPlayerCm))
        {
            return Cand;
        }
    }

    return ClampToArena(ArenaCenter + FVector(ArenaHalfExtentX * 0.65, 0.0, 0.0), 120.f);
}

float AZMRogueGameMode::GetRoomHpScale(int32 RoomNum) const
{
    const float R = static_cast<float>(FMath::Max(0, RoomNum - 1));
    return 1.0f + R * 0.30f + R * R * 0.045f;
}

int32 AZMRogueGameMode::GetRerollCost() const
{
    const float Base = 10.f + static_cast<float>(FMath::Max(0, CurrentRoom - 1)) * 3.f;
    const float Step = 6.f + FMath::FloorToFloat(static_cast<float>(CurrentRoom) * 0.8f);
    return FMath::RoundToInt(Base + static_cast<float>(DraftRerollsUsed) * Step);
}

int32 AZMRogueGameMode::GetAliveEnemyCount() const
{
    int32 Count = 0;
    for (const TWeakObjectPtr<AZMRogueEnemy>& E : ActiveEnemies)
    {
        if (E.IsValid() && IZMDamageable::Execute_IsTargetAlive(E.Get()))
        {
            ++Count;
        }
    }
    return Count;
}

int32 AZMRogueGameMode::GetAliveBossEggCount() const
{
    int32 Count = 0;
    for (const TWeakObjectPtr<AZMRogueEnemy>& E : ActiveEnemies)
    {
        if (E.IsValid() && E->GetEnemyType() == EZMRogueEnemyType::BossEgg && IZMDamageable::Execute_IsTargetAlive(E.Get()))
        {
            ++Count;
        }
    }
    return Count;
}

AZMRogueEnemy* AZMRogueGameMode::GetActiveBoss() const
{
    for (const TWeakObjectPtr<AZMRogueEnemy>& E : ActiveEnemies)
    {
        if (E.IsValid() && E->IsBoss() && IZMDamageable::Execute_IsTargetAlive(E.Get()))
        {
            return E.Get();
        }
    }
    return nullptr;
}

void AZMRogueGameMode::SetCombatPaused(bool bPaused)
{
    if (UWorld* World = GetWorld())
    {
        UGameplayStatics::SetGamePaused(World, bPaused);
        if (APlayerController* PC = World->GetFirstPlayerController())
        {
            PC->bShowMouseCursor = true;
            FInputModeGameAndUI Mode;
            Mode.SetHideCursorDuringCapture(false);
            Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
            PC->SetInputMode(Mode);
        }
    }
}

void AZMRogueGameMode::ClearArenaEntities(bool bKeepPickups)
{
    for (const TWeakObjectPtr<AZMRogueEnemy>& E : ActiveEnemies)
    {
        if (E.IsValid()) E->Destroy();
    }
    ActiveEnemies.Reset();

    for (const TWeakObjectPtr<AZMRogueEnemyProjectile>& P : ActiveProjectiles)
    {
        if (P.IsValid()) P->Destroy();
    }
    ActiveProjectiles.Reset();

    for (const TWeakObjectPtr<AZMRogueHazard>& H : ActiveHazards)
    {
        if (H.IsValid()) H->Destroy();
    }
    ActiveHazards.Reset();

    if (!bKeepPickups)
    {
        for (const TWeakObjectPtr<AZMRoguePickup>& K : ActivePickups)
        {
            if (K.IsValid()) K->Destroy();
        }
        ActivePickups.Reset();
    }
}

void AZMRogueGameMode::StartNewRun()
{
    SetCombatPaused(false);
    ClearArenaEntities(false);
    FloatingTexts.Reset();

    CurrentRoom = 1;
    RunKills = 0;
    Gold = 0;
    DraftRerollsUsed = 0;
    BestRecallDamage = 0.f;
    LastRecallDamage = 0.f;
    RecallBannerRemaining = 0.f;
    RoomClearDelayRemaining = 0.f;
    DeathDelayRemaining = 0.f;
    bLastClearedWasBoss = false;
    OwnedUpgrades.Reset();
    CurrentDraftChoices.Reset();
    RunState = EZMRogueRunState::Combat;

    if (AZMPlayerCharacter* Player = GetSlimePlayer())
    {
        const FVector SpawnLoc = !PlayerStartLocation.IsNearlyZero() ? PlayerStartLocation : (ArenaCenter + FVector(0.0, 0.0, 70.0));
        Player->ResetPlayerForNewRun(SpawnLoc);
        if (USlimeCombatComponent* Combat = Player->GetCombatSystem()) Combat->BeginRogueGrowth();
    }

    SpawnRoomWave(1);
}

void AZMRogueGameMode::ReviveCurrentRoom()
{
    SetCombatPaused(false);
    ClearArenaEntities(false);
    FloatingTexts.Reset();

    RoomClearDelayRemaining = 0.f;
    DeathDelayRemaining = 0.f;
    CurrentDraftChoices.Reset();
    RunState = EZMRogueRunState::Combat;

    if (AZMPlayerCharacter* Player = GetSlimePlayer())
    {
        const FVector SpawnLoc = !PlayerStartLocation.IsNearlyZero() ? PlayerStartLocation : (ArenaCenter + FVector(0.0, 0.0, 70.0));
        Player->RevivePlayer(SpawnLoc);
        PushFloatingText(Player->GetActorLocation() + FVector(0.0, 0.0, 80.0), TEXT("凝胶重组!"), FLinearColor(0.43f, 0.91f, 0.72f), 1.25f);
    }

    SpawnRoomWave(CurrentRoom);
}

void AZMRogueGameMode::JumpToRoom(int32 RoomNumber)
{
    if (RoomNumber < 1) return;
    SetCombatPaused(false);
    ClearArenaEntities(false);
    CurrentRoom = RoomNumber;
    CurrentDraftChoices.Reset();
    RunState = EZMRogueRunState::Combat;
    SpawnRoomWave(CurrentRoom);
}

void AZMRogueGameMode::SpawnRoomWave(int32 RoomNum)
{
    ClearArenaEntities(true);
    RoomClearDelayRemaining = 0.f;
    bLastClearedWasBoss = IsBossRoom(RoomNum);
    RunState = EZMRogueRunState::Combat;

    if (AZMPlayerCharacter* Player = GetSlimePlayer())
    {
        if (USlimeCombatComponent* Combat = Player->GetCombatSystem())
        {
            if (Combat->BuildStats.ShieldPerTrigger > 0.f)
            {
                Player->AddShield(Combat->BuildStats.ShieldPerTrigger);
            }
        }
    }

    if (IsBossRoom(RoomNum))
    {
        SpawnBossForRoom(RoomNum);
        return;
    }

    const float HpScale = GetRoomHpScale(RoomNum);
    const int32 Crawlers = FMath::Min(10, 3 + RoomNum);
    const int32 Spitters = (RoomNum >= 2) ? FMath::Min(5, FMath::FloorToInt(static_cast<float>(RoomNum) * 0.7f)) : 1;
    const int32 Golems = (RoomNum >= 2) ? FMath::Min(4, (RoomNum + 1) / 2) : 1;

    for (int32 I = 0; I < Crawlers; ++I)
    {
        SpawnEnemy(EZMRogueEnemyType::Crawler, FindSafeSpawnPosition(380.f), HpScale);
    }
    for (int32 I = 0; I < Spitters; ++I)
    {
        SpawnEnemy(EZMRogueEnemyType::Spitter, FindSafeSpawnPosition(420.f), HpScale);
    }
    for (int32 I = 0; I < Golems; ++I)
    {
        SpawnEnemy(EZMRogueEnemyType::Golem, FindSafeSpawnPosition(440.f), HpScale);
    }

    // The persistent room header already identifies the encounter. Keep the arena clear.
}

void AZMRogueGameMode::SpawnBossForRoom(int32 RoomNum)
{
    const int32 Tier = FMath::Max(1, RoomNum / 5);
    const int32 KindIdx = (Tier - 1) % 3;
    const EZMRogueEnemyType BossType = (KindIdx == 0)
        ? EZMRogueEnemyType::BossJuggernaut
        : ((KindIdx == 1) ? EZMRogueEnemyType::BossPrismQueen : EZMRogueEnemyType::BossDragonCore);

    const float HpScale = GetRoomHpScale(RoomNum);
    const FVector BossPos = FindSafeSpawnPosition(460.f);
    // Boss identity and mechanic hints are displayed by the boss HUD.
    SpawnEnemy(BossType, BossPos, HpScale, nullptr);
}

AZMRogueEnemy* AZMRogueGameMode::SpawnEnemy(EZMRogueEnemyType Type, const FVector& WorldPos, float HpScale, AZMRogueEnemy* OwnerBoss)
{
    UWorld* World = GetWorld();
    if (!World) return nullptr;

    FVector SpawnPos = ClampToArena(WorldPos, 80.f);
    const float FloorZ = GetArenaFloorZ();
    SpawnPos.Z = static_cast<double>(FloorZ) + 60.0;

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AZMRogueEnemy* Enemy = World->SpawnActor<AZMRogueEnemy>(AZMRogueEnemy::StaticClass(), SpawnPos, FRotator::ZeroRotator, Params);
    if (Enemy)
    {
        const int32 Tier = FMath::Max(1, CurrentRoom / 5);
        Enemy->InitEnemy(Type, HpScale, FloorZ, Tier, OwnerBoss);
        // Keep the actual capsule clear of solid scenery, including summoned adds.
        const float R = Enemy->GetTargetRadiusCm_Implementation();
        const auto IsClear = [this, R](const FVector& Point)
        {
            return !GetWorld()->OverlapAnyTestByObjectType(Point + FVector(0, 0, R + 3.f),
                FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(R));
        };
        SpawnPos.Z = FloorZ;
        if (!IsClear(SpawnPos))
        {
            for (int32 I = 0; I < 24; ++I)
            {
                const double Angle = I * UE_DOUBLE_PI / 4.0;
                const double Distance = (1 + I / 8) * (R + 50.0);
                const FVector Candidate = ClampToArena(SpawnPos + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0) * Distance, R + 16.f);
                if (!IsClear(Candidate)) continue;
                Enemy->SetActorLocation(FVector(Candidate.X, Candidate.Y, Enemy->GetActorLocation().Z));
                break;
            }
        }
        ActiveEnemies.Add(Enemy);
    }
    return Enemy;
}

AZMRogueEnemyProjectile* AZMRogueGameMode::SpawnEnemyProjectile(const FVector& Origin, const FVector& Dir, float SpeedCmPerSec, float Damage, float RadiusCm)
{
    UWorld* World = GetWorld();
    if (!World) return nullptr;

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector SpawnPos(Origin.X, Origin.Y, ArenaCenter.Z + 38.0);
    AZMRogueEnemyProjectile* Proj = World->SpawnActor<AZMRogueEnemyProjectile>(AZMRogueEnemyProjectile::StaticClass(), SpawnPos, FRotator::ZeroRotator, Params);
    if (Proj)
    {
        Proj->InitProjectile(Dir, SpeedCmPerSec, Damage, RadiusCm);
        ActiveProjectiles.Add(Proj);
    }
    return Proj;
}

AZMRogueHazard* AZMRogueGameMode::SpawnBossHazard(EZMRogueHazardKind Kind, const FVector& Origin, float RadiusCm, float Damage, float TelegraphSec, float ActiveSec, float ExtraParam)
{
    UWorld* World = GetWorld();
    if (!World) return nullptr;

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector GroundPos(Origin.X, Origin.Y, static_cast<double>(GetArenaFloorZ()) + 4.0);
    AZMRogueHazard* Hazard = World->SpawnActor<AZMRogueHazard>(AZMRogueHazard::StaticClass(), GroundPos, FRotator::ZeroRotator, Params);
    if (Hazard)
    {
        Hazard->InitHazard(Kind, RadiusCm, Damage, TelegraphSec, ActiveSec, ExtraParam);
        ActiveHazards.Add(Hazard);
    }
    return Hazard;
}

void AZMRogueGameMode::SpawnCoinDrops(const FVector& Origin, EZMRogueEnemyType EnemyType, bool bIsBoss)
{
    if (EnemyType == EZMRogueEnemyType::BossEgg || EnemyType == EZMRogueEnemyType::BossClone) return;
    UWorld* World = GetWorld();
    if (!World) return;

    const int32 RoomBonus = FMath::Max(0, (CurrentRoom - 1) / 3);
    const int32 DropCount = bIsBoss ? 14 : ((EnemyType == EZMRogueEnemyType::Golem) ? 4 : 2);
    const int32 CoinVal = bIsBoss ? (8 + RoomBonus * 2) : (((EnemyType == EZMRogueEnemyType::Crawler) ? 2 : 3) + RoomBonus);
    const float GroundZ = GetArenaFloorZ();

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    for (int32 K = 0; K < DropCount; ++K)
    {
        const float Ang = (static_cast<float>(K) / static_cast<float>(DropCount)) * 2.f * PI + Rng.FRandRange(0.f, 1.2f);
        const float Spd = Rng.FRandRange(160.f, 340.f);
        const FVector SpawnPos(Origin.X + FMath::Cos(Ang) * 14.0, Origin.Y + FMath::Sin(Ang) * 14.0, static_cast<double>(GroundZ));
        if (AZMRoguePickup* Coin = World->SpawnActor<AZMRoguePickup>(AZMRoguePickup::StaticClass(), SpawnPos, FRotator::ZeroRotator, Params))
        {
            Coin->InitPickup(EZMRoguePickupKind::Coin, static_cast<float>(CoinVal), FVector(FMath::Cos(Ang) * Spd, FMath::Sin(Ang) * Spd, 0.0), 15.f);
            ActivePickups.Add(Coin);
        }
    }
}

void AZMRogueGameMode::SpawnCoreDrop(const FVector& Origin, float VolumeValue, float RadiusCm)
{
    UWorld* World = GetWorld();
    if (!World) return;

    const float GroundZ = GetArenaFloorZ();
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    const FVector SpawnPos(Origin.X, Origin.Y, static_cast<double>(GroundZ));
    if (AZMRoguePickup* Core = World->SpawnActor<AZMRoguePickup>(AZMRoguePickup::StaticClass(), SpawnPos, FRotator::ZeroRotator, Params))
    {
        const FVector InitVel(Rng.FRandRange(-200.f, 200.f), Rng.FRandRange(-200.f, 200.f), 0.0);
        Core->InitPickup(EZMRoguePickupKind::CrystalCore, VolumeValue, InitVel, RadiusCm);
        ActivePickups.Add(Core);
    }
}

void AZMRogueGameMode::CollectAllGroundCoins()
{
    AZMPlayerCharacter* Player = GetSlimePlayer();
    int32 Total = 0;
    for (int32 I = ActivePickups.Num() - 1; I >= 0; --I)
    {
        AZMRoguePickup* P = ActivePickups[I].Get();
        if (!IsValid(P))
        {
            ActivePickups.RemoveAtSwap(I);
            continue;
        }
        if (P->GetPickupKind() == EZMRoguePickupKind::Coin && !P->IsCollected())
        {
            Total += FMath::Max(1, FMath::RoundToInt(P->GetPickupValue()));
            P->CollectImmediate(Player, this, true);
            ActivePickups.RemoveAtSwap(I);
        }
    }
    if (Total > 0 && IsValid(Player))
    {
        PushFloatingText(
            Player->GetActorLocation() + FVector(0.0, 0.0, 95.0),
            FString::Printf(TEXT("+%d 金币"), Total),
            FLinearColor(0.99f, 0.88f, 0.28f),
            1.15f);
    }
}

void AZMRogueGameMode::NotifyEnemyDied(AZMRogueEnemy* Enemy, bool bDevoured)
{
    if (!Enemy) return;
    RunKills += 1;

    const FVector Loc = Enemy->GetActorLocation();
    const bool bIsBoss = Enemy->IsBoss();
    const EZMRogueEnemyType Type = Enemy->GetEnemyType();

    if (bIsBoss)
    {
        // Clean up Boss hazards, projectiles, eggs & clones
        for (const TWeakObjectPtr<AZMRogueEnemyProjectile>& P : ActiveProjectiles)
        {
            if (P.IsValid()) P->Destroy();
        }
        ActiveProjectiles.Reset();
        for (const TWeakObjectPtr<AZMRogueHazard>& H : ActiveHazards)
        {
            if (H.IsValid()) H->Destroy();
        }
        ActiveHazards.Reset();
        for (const TWeakObjectPtr<AZMRogueEnemy>& Other : ActiveEnemies)
        {
            if (Other.IsValid() && Other.Get() != Enemy &&
                (Other->GetEnemyType() == EZMRogueEnemyType::BossEgg || Other->GetEnemyType() == EZMRogueEnemyType::BossClone))
            {
                Other->ForceSilentKill();
            }
        }
        if (!bDevoured)
        {
            PushFloatingText(Loc + FVector(0.0, 0.0, 120.0), TEXT("BOSS 击破!"), FLinearColor(0.99f, 0.88f, 0.28f), 1.65f);
        }
        if (AZMPlayerCharacter* Player = GetSlimePlayer())
        {
            Player->TriggerHitstop(0.046f);
            Player->AddCameraPunch(FVector(0.0, 0.0, -20.0));
        }
    }

    if (!bDevoured)
    {
        if (Type != EZMRogueEnemyType::BossEgg && Type != EZMRogueEnemyType::BossClone)
        {
            const float CoreVal = bIsBoss ? 0.45f
                : ((Type == EZMRogueEnemyType::Golem) ? 0.32f
                : ((Type == EZMRogueEnemyType::Spitter) ? 0.18f : 0.14f));
            const float CoreRad = bIsBoss ? 26.f : ((Type == EZMRogueEnemyType::Golem) ? 20.f : 15.f);
            SpawnCoreDrop(Loc, CoreVal, CoreRad);
        }
        SpawnCoinDrops(Loc, Type, bIsBoss);
    }
}

void AZMRogueGameMode::AddGold(int32 Amount, const FVector& PopupPos, bool bShowPopup)
{
    if (Amount <= 0) return;
    Gold += Amount;
    if (bShowPopup)
    {
        PushFloatingText(PopupPos, FString::Printf(TEXT("+%d 金币"), Amount), FLinearColor(0.99f, 0.88f, 0.28f), 0.96f);
    }
}

void AZMRogueGameMode::PushFloatingText(const FVector& WorldPos, const FString& Text, const FLinearColor& Color, float Scale)
{
    if (FloatingTexts.Num() >= 64)
    {
        FloatingTexts.RemoveAt(0);
    }
    FZMRogueFloatingText Entry;
    Entry.WorldPos = WorldPos + FVector(Rng.FRandRange(-18.f, 18.f), Rng.FRandRange(-18.f, 18.f), 0.0);
    Entry.Velocity = FVector(0.0, 0.0, Rng.FRandRange(80.f, 125.f));
    Entry.Text = Text;
    Entry.Color = Color;
    Entry.Scale = Scale;
    Entry.Age = 0.f;
    Entry.Lifetime = 0.85f;
    FloatingTexts.Add(MoveTemp(Entry));
}

void AZMRogueGameMode::OpenDraftModal(bool bIsRoomClear)
{
    if (bIsRoomClear)
    {
        CollectAllGroundCoins();
    }

    const bool bIsBossReward = bIsRoomClear && bLastClearedWasBoss;
    AZMPlayerCharacter* Player = GetSlimePlayer();
    if (bIsBossReward && IsValid(Player))
    {
        const float BossHeal = FMath::RoundToFloat(Player->GetMaxHealth() * 0.35f);
        Player->HealPlayer(BossHeal);
        PushFloatingText(
            Player->GetActorLocation() + FVector(0.0, 0.0, 105.0),
            FString::Printf(TEXT("Boss 战利品 · 回复 %.0f 生命!"), BossHeal),
            FLinearColor(0.29f, 0.87f, 0.50f),
            1.3f);
    }

    bCurrentDraftIsRoomClear = bIsRoomClear;
    DraftRerollsUsed = 0;
    RunState = EZMRogueRunState::Drafting;

    const ESlimeMimicCore ActiveCore = (Player && Player->GetCombatSystem())
        ? Player->GetCombatSystem()->MimicCore
        : ESlimeMimicCore::PureFluid;

    CurrentDraftChoices = FZMRogueUpgradeCatalog::RollDraftChoices(
        3, CurrentRoom, bIsBossReward, bIsRoomClear, OwnedUpgrades, ActiveCore, Rng);

    SetCombatPaused(true);
}

bool AZMRogueGameMode::SelectDraftChoice(int32 ChoiceIndex)
{
    if (RunState != EZMRogueRunState::Drafting || !CurrentDraftChoices.IsValidIndex(ChoiceIndex)) return false;

    const FZMRogueDraftChoice Chosen = CurrentDraftChoices[ChoiceIndex];
    AZMPlayerCharacter* Player = GetSlimePlayer();
    if (Player && Player->GetCombatSystem())
    {
        FZMRogueUpgradeCatalog::ApplyUpgrade(Chosen.Def.Id, Player->GetCombatSystem()->BuildStats, Player, OwnedUpgrades);
        PushFloatingText(
            Player->GetActorLocation() + FVector(0.0, 0.0, 105.0),
            FString::Printf(TEXT("获得: %s"), *Chosen.Def.Name),
            Chosen.Def.bIsCurse ? FLinearColor(0.91f, 0.83f, 1.0f) : FLinearColor(0.99f, 0.83f, 0.30f),
            1.28f);
    }

    const bool bAdvance = Chosen.bIsRoomClear;
    CurrentDraftChoices.Reset();
    RunState = EZMRogueRunState::Combat;
    SetCombatPaused(false);

    if (bAdvance)
    {
        CurrentRoom += 1;
        SpawnRoomWave(CurrentRoom);
    }
    return true;
}

bool AZMRogueGameMode::RerollDraftChoices()
{
    if (RunState != EZMRogueRunState::Drafting) return false;
    if (DraftRerollsUsed >= MaxDraftRerolls) return false;

    const int32 Cost = GetRerollCost();
    if (Gold < Cost) return false;

    Gold -= Cost;
    DraftRerollsUsed += 1;

    AZMPlayerCharacter* Player = GetSlimePlayer();
    const ESlimeMimicCore ActiveCore = (Player && Player->GetCombatSystem())
        ? Player->GetCombatSystem()->MimicCore
        : ESlimeMimicCore::PureFluid;

    const bool bIsBossReward = bCurrentDraftIsRoomClear && bLastClearedWasBoss;
    CurrentDraftChoices = FZMRogueUpgradeCatalog::RollDraftChoices(
        3, CurrentRoom, bIsBossReward, bCurrentDraftIsRoomClear, OwnedUpgrades, ActiveCore, Rng);
    return true;
}

void AZMRogueGameMode::TriggerTestDraft()
{
    if (RunState == EZMRogueRunState::Combat || RunState == EZMRogueRunState::RoomClearDelay)
    {
        OpenDraftModal(false);
    }
}

void AZMRogueGameMode::OpenSummaryModal(bool bManualMode)
{
    AZMPlayerCharacter* Player = GetSlimePlayer();
    const bool bDead = Player && Player->IsDead();
    bSummaryManualMode = bManualMode && !bDead;
    RunState = bSummaryManualMode ? EZMRogueRunState::SummaryPaused : EZMRogueRunState::Dead;
    SetCombatPaused(true);
}

void AZMRogueGameMode::CloseSummaryModal()
{
    if (RunState != EZMRogueRunState::SummaryPaused) return;
    RunState = EZMRogueRunState::Combat;
    SetCombatPaused(false);
}

void AZMRogueGameMode::CycleMimicCore()
{
    AZMPlayerCharacter* Player = GetSlimePlayer();
    if (!Player || !Player->GetCombatSystem()) return;

    USlimeCombatComponent* Combat = Player->GetCombatSystem();
    const ESlimeMimicCore Next = (Combat->MimicCore == ESlimeMimicCore::PureFluid)
        ? ESlimeMimicCore::PickaxeScythe
        : ((Combat->MimicCore == ESlimeMimicCore::PickaxeScythe)
            ? ESlimeMimicCore::CrystalSpines
            : ESlimeMimicCore::PureFluid);
    Combat->SetMimicCore(Next);

    const TCHAR* Label = (Next == ESlimeMimicCore::PickaxeScythe)
        ? TEXT("切换内核：矿镐断刃锁镰")
        : ((Next == ESlimeMimicCore::CrystalSpines) ? TEXT("切换内核：晶虫刺壳海胆") : TEXT("切换内核：裸态纯流体"));
    PushFloatingText(Player->GetActorLocation() + FVector(0.0, 0.0, 95.0), Label, FLinearColor(0.40f, 0.91f, 0.98f), 1.15f);
}

void AZMRogueGameMode::HandlePlayerDamaged(float HealthLost, float ShieldAbsorbed, FVector HitLocation)
{
    if (ShieldAbsorbed > 0.f && HealthLost <= 0.f)
    {
        PushFloatingText(HitLocation + FVector(0.0, 0.0, 85.0), FString::Printf(TEXT("护盾 -%.0f"), ShieldAbsorbed), FLinearColor(0.49f, 0.83f, 0.99f), 1.08f);
    }
    else if (ShieldAbsorbed > 0.f)
    {
        PushFloatingText(HitLocation + FVector(0.0, 0.0, 85.0), FString::Printf(TEXT("-%.0f (盾%.0f)"), HealthLost, ShieldAbsorbed), FLinearColor(0.97f, 0.44f, 0.44f), 1.12f);
    }
    else if (HealthLost > 0.f)
    {
        PushFloatingText(HitLocation + FVector(0.0, 0.0, 85.0), FString::Printf(TEXT("-%.0f"), HealthLost), FLinearColor(0.97f, 0.44f, 0.44f), 1.12f);
    }
}

void AZMRogueGameMode::HandlePlayerDied()
{
    if (AZMPlayerCharacter* Player = GetSlimePlayer())
    {
        PushFloatingText(Player->GetActorLocation() + FVector(0.0, 0.0, 100.0), TEXT("凝胶溃散!"), FLinearColor(0.98f, 0.44f, 0.52f), 1.45f);
    }
    RunState = EZMRogueRunState::DeathDelay;
    DeathDelayRemaining = 0.55f;
}

void AZMRogueGameMode::HandleSlimeDamageDealt(AActor* Target, FVector HitLocation, float AppliedDamage, bool bIsCrit, bool bIsRecall, bool bTriggeredShred)
{
    // Coalesce simultaneous split shots and multi-blob recalls per victim.
    // Keep the first timestamp so continuous fire cannot pin a label forever.
    FZMRogueFloatingText* Entry = nullptr;
    if (IsValid(Target))
    {
        for (int32 I = FloatingTexts.Num() - 1; I >= 0; --I)
        {
            auto& Candidate = FloatingTexts[I];
            if (Candidate.Age <= 0.20f && Candidate.bRecall == bIsRecall && Candidate.DamageTarget.Get() == Target)
            {
                Entry = &Candidate;
                break;
            }
        }
    }
    if (!Entry)
    {
        PushFloatingText(HitLocation + FVector(0.0, 0.0, 80.0), FString(), FLinearColor::White);
        Entry = &FloatingTexts.Last();
        Entry->DamageTarget = Target;
        Entry->bRecall = bIsRecall;
        Entry->Lifetime = 0.60f;
    }
    Entry->DamageTotal += AppliedDamage;
    Entry->bCrit |= bIsCrit;
    Entry->bBreak |= bTriggeredShred;
    Entry->Scale = Entry->bBreak ? 1.18f : (Entry->bCrit ? 1.06f : .90f);
    Entry->Color = Entry->bBreak ? FLinearColor(.99f, .39f, .36f)
        : (Entry->bCrit ? FLinearColor(.99f, .88f, .28f)
        : (bIsRecall ? FLinearColor(.54f, .96f, 1.f) : FLinearColor::White));
    Entry->Text = FString::Printf(TEXT("%s%.0f%s"), Entry->bBreak ? TEXT("破甲 ") : TEXT(""),
        Entry->DamageTotal, Entry->bCrit ? TEXT("!") : TEXT(""));
}

void AZMRogueGameMode::HandleSlimeRecallStarted(int32 ReadyBlobCount)
{
    if (ReadyBlobCount <= 0) return;
    if (AZMRogueEnemy* Boss = GetActiveBoss())
    {
        Boss->TryInterruptBossVortex();
    }

    if (AZMPlayerCharacter* Player = GetSlimePlayer())
    {
        if (USlimeCombatComponent* Combat = Player->GetCombatSystem())
        {
            if (Combat->BuildStats.ShieldPerTrigger > 0.f && ReadyBlobCount >= 5)
            {
                PushFloatingText(
                    Player->GetActorLocation() + FVector(0.0, 0.0, 95.0),
                    FString::Printf(TEXT("护膜 +%.0f"), Combat->BuildStats.ShieldPerTrigger),
                    FLinearColor(0.49f, 0.83f, 0.99f),
                    1.05f);
            }
        }
    }
}

void AZMRogueGameMode::HandleSlimeRecallCompleted(int32 RecalledBlobs, float TotalRecallDamage)
{
    LastRecallDamage = TotalRecallDamage;
    if (TotalRecallDamage > BestRecallDamage)
    {
        BestRecallDamage = TotalRecallDamage;
    }
    if (TotalRecallDamage >= 60.f)
    {
        RecallBannerRemaining = 1.6f;
    }
}

void AZMRogueGameMode::HandleSlimeEnemyDevoured(AActor* DevouredActor, float VolumeGained)
{
    // Also vacuum nearby crystal cores on Hydro-Lunge impact
    AZMPlayerCharacter* Player = GetSlimePlayer();
    if (!IsValid(Player)) return;
    for (int32 I = ActivePickups.Num() - 1; I >= 0; --I)
    {
        AZMRoguePickup* P = ActivePickups[I].Get();
        if (IsValid(P) && P->GetPickupKind() == EZMRoguePickupKind::CrystalCore &&
            FVector::Dist2D(P->GetActorLocation(), Player->GetActorLocation()) < 260.0)
        {
            P->CollectImmediate(Player, this, false);
            ActivePickups.RemoveAtSwap(I);
        }
    }
}

void AZMRogueGameMode::PruneDeadReferences()
{
    ActiveEnemies.RemoveAll([](const TWeakObjectPtr<AZMRogueEnemy>& E) { return !E.IsValid(); });
    ActiveProjectiles.RemoveAll([](const TWeakObjectPtr<AZMRogueEnemyProjectile>& P) { return !P.IsValid(); });
    ActiveHazards.RemoveAll([](const TWeakObjectPtr<AZMRogueHazard>& H) { return !H.IsValid(); });
    ActivePickups.RemoveAll([](const TWeakObjectPtr<AZMRoguePickup>& K) { return !K.IsValid(); });
}

void AZMRogueGameMode::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    if (!bPlayerDelegatesBound || !bRunInitialized)
    {
        TryBindPlayerAndStart();
    }

    const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.05f);
    PruneDeadReferences();

    if (RecallBannerRemaining > 0.f)
    {
        RecallBannerRemaining = FMath::Max(0.f, RecallBannerRemaining - Dt);
    }

    // Update floating texts even during brief delays
    for (int32 I = FloatingTexts.Num() - 1; I >= 0; --I)
    {
        FZMRogueFloatingText& FT = FloatingTexts[I];
        FT.Age += Dt;
        FT.WorldPos += FT.Velocity * Dt;
        FT.Velocity *= FMath::Exp(-Dt * 3.5f);
        if (FT.Age >= FT.Lifetime)
        {
            FloatingTexts.RemoveAt(I);
        }
    }

    if (RunState == EZMRogueRunState::DeathDelay)
    {
        DeathDelayRemaining -= Dt;
        if (DeathDelayRemaining <= 0.f)
        {
            OpenSummaryModal(false);
        }
        return;
    }

    if (RunState == EZMRogueRunState::Combat)
    {
        if (GetAliveEnemyCount() == 0)
        {
            RunState = EZMRogueRunState::RoomClearDelay;
            RoomClearDelayRemaining = 0.75f;
        }
    }
    else if (RunState == EZMRogueRunState::RoomClearDelay)
    {
        if (GetAliveEnemyCount() > 0)
        {
            RunState = EZMRogueRunState::Combat;
            return;
        }
        RoomClearDelayRemaining -= Dt;
        if (RoomClearDelayRemaining <= 0.f)
        {
            OpenDraftModal(true);
        }
    }
}
