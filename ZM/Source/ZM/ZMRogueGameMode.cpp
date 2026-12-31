#include "ZMRogueGameMode.h"
#include "ZMBal01V01.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "HAL/IConsoleManager.h"

#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/StaticMesh.h"
#include "Widgets/SViewport.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Kismet/GameplayStatics.h"
#include "Materials/MaterialInterface.h"
#include "SlimeCombatComponent.h"
#include "SlimeVolumeComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "ZMCombatAudioSubsystem.h"
#include "ZMPlayerCharacter.h"
#include "ZMPlayerController.h"
#include "ZMRogueEnemy.h"
#include "ZMRogueHazard.h"
#include "ZMRogueHUD.h"
#include "ZMRoguePickup.h"
#include "ZMRogueRoom.h"
#include "ZMRogueSaveGame.h"
#include "ZMRogueUpgradeCatalog.h"

AZMRogueGameMode::AZMRogueGameMode()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.bTickEvenWhenPaused = true;

    HUDClass = AZMRogueHUD::StaticClass();

    // Hard references keep both assets in the cook even on maps without placed mobs.
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Mesh(TEXT("/Game/ZM/Combat/SM_CrowdCrawler"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> Material(TEXT("/Game/ZM/Combat/M_CrowdCrawler"));
    CrowdMesh = Mesh.Object;
    CrowdMaterial = Material.Object;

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
        if (UGameplayStatics::GetCurrentLevelName(this, true) == TEXT("LVL_RogueRoomFlowTest"))
        {
            for (TActorIterator<AZMRogueRoom> It(GetWorld()); It; ++It)
            {
                Rooms.Add(*It);
                It->SetOpenDoors(0, 0, Player->GetActorLocation());
            }
        }
        Rooms.Sort([](const AZMRogueRoom& A, const AZMRogueRoom& B)
        {
            return A.RoomIndex < B.RoomIndex;
        });
        if (!Rooms.IsEmpty())
        {
            bAutoCenterOnPlayerSpawn = false;
            bEnableArenaBoundaryWalls = false;
        }
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        const TCHAR* Cmd = FCommandLine::Get();
        const bool bRequested = FParse::Param(Cmd, TEXT("ZMBal01V01"));
        const bool bControl = FParse::Param(Cmd, TEXT("ZMBal01Control"));
        FString UserDir;
        if (bRequested || bControl)
        {
            // Fail closed: an accidental invocation must not touch production save slots.
            if (bRequested == bControl || Rooms.IsEmpty() || GetWorld()->WorldType != EWorldType::Game
                || !FParse::Value(Cmd, TEXT("UserDir="), UserDir) || UserDir.IsEmpty())
            {
                bRunInitialized = true;
                bBal01Sandbox = true;
                bBal01Refused = true;
                bRunTaintedByDevTools = true;
                SetCombatPaused(true);
                UE_LOG(LogTemp, Error, TEXT("BAL01 REFUSED: standalone LVL_RogueRoomFlowTest, one mode flag and separate -UserDir required"));
                return;
            }
            bBal01Sandbox = true;
            // Discard any UI-driven early in-memory meta object; a sample starts
            // with the explicit zero/full transient profile, never a loaded save.
            MetaSave = nullptr;
            MetaSaveState = EMetaSaveState::Unloaded;
            bBal01V01 = bRequested;
            bBal02Observe = FParse::Param(Cmd,TEXT("ZMBal02Observe"));
            bBal02TuneRequested = FParse::Param(Cmd,TEXT("ZMBal02Tune"));
            if (bBal02TuneRequested)
                UE_LOG(LogTemp,Display,TEXT("BAL02_TUNE request active=%d (requires V01+Observe in valid sandbox, rooms 1-5)"),IsBal02TuneActiveForRoom(1));
            bBal01FullMeta = FParse::Param(Cmd, TEXT("ZMBal01FullMeta"));
            FParse::Value(Cmd, TEXT("ZMBal01Seed="), Bal01Seed);
            UE_LOG(LogTemp, Display, TEXT("BAL01 start variant=%d seed=%d fullmeta=%d transient_saves_only=1"), bBal01V01, Bal01Seed, bBal01FullMeta);
        }
#endif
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
        EnsureArenaBoundaryWalls();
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

bool AZMRogueGameMode::IsInsideArenaBounds(const FVector& Pos, float PaddingCm) const
{
    const double MaxX = static_cast<double>(FMath::Max(40.f, ArenaHalfExtentX - PaddingCm));
    const double MaxY = static_cast<double>(FMath::Max(40.f, ArenaHalfExtentY - PaddingCm));
    return FMath::Abs(Pos.X - ArenaCenter.X) <= MaxX && FMath::Abs(Pos.Y - ArenaCenter.Y) <= MaxY;
}

void AZMRogueGameMode::EnsureArenaBoundaryWalls()
{
    if (!bEnableArenaBoundaryWalls || IsValid(ArenaBoundaryHost)) return;
    UWorld* World = GetWorld();
    if (!World) return;

    FActorSpawnParameters Params;
    Params.ObjectFlags |= RF_Transient;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    ArenaBoundaryHost = World->SpawnActor<AActor>(AActor::StaticClass(), ArenaCenter, FRotator::ZeroRotator, Params);
    if (!IsValid(ArenaBoundaryHost)) return;

    USceneComponent* Root = NewObject<USceneComponent>(ArenaBoundaryHost, TEXT("ArenaBoundaryRoot"));
    Root->SetMobility(EComponentMobility::Static);
    Root->SetWorldLocation(ArenaCenter);
    ArenaBoundaryHost->SetRootComponent(Root);
    Root->RegisterComponent();

    constexpr float WallHalfThickness = 40.f;
    constexpr float WallSkinOutward = 4.f; // Keeps inner face just outside Crowd static cache box while bounding player tightly.
    constexpr float WallHalfHeight = 220.f;
    const float HalfX = FMath::Max(200.f, ArenaHalfExtentX);
    const float HalfY = FMath::Max(200.f, ArenaHalfExtentY);
    const float CenterZ = WallHalfHeight - 20.f;

    auto AddWall = [&](const TCHAR* Name, const FVector& RelLoc, const FVector& BoxExtent)
    {
        UBoxComponent* Box = NewObject<UBoxComponent>(ArenaBoundaryHost, Name);
        Box->SetupAttachment(Root);
        Box->SetMobility(EComponentMobility::Static);
        Box->SetBoxExtent(BoxExtent, false);
        Box->SetRelativeLocation(RelLoc);
        Box->SetCollisionObjectType(ECC_WorldStatic);
        Box->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Box->SetCollisionResponseToAllChannels(ECR_Ignore);
        Box->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
        Box->SetCollisionResponseToChannel(ECC_WorldDynamic, ECR_Block);
        Box->SetGenerateOverlapEvents(false);
        Box->SetCanEverAffectNavigation(false);
        Box->SetHiddenInGame(true);
        Box->RegisterComponent();
    };

    const float OffsetX = HalfX + WallSkinOutward + WallHalfThickness;
    const float OffsetY = HalfY + WallSkinOutward + WallHalfThickness;
    AddWall(TEXT("ArenaWallPosX"), FVector( OffsetX, 0.f, CenterZ), FVector(WallHalfThickness, HalfY + WallHalfThickness * 2.f, WallHalfHeight));
    AddWall(TEXT("ArenaWallNegX"), FVector(-OffsetX, 0.f, CenterZ), FVector(WallHalfThickness, HalfY + WallHalfThickness * 2.f, WallHalfHeight));
    AddWall(TEXT("ArenaWallPosY"), FVector(0.f,  OffsetY, CenterZ), FVector(HalfX + WallHalfThickness * 2.f, WallHalfThickness, WallHalfHeight));
    AddWall(TEXT("ArenaWallNegY"), FVector(0.f, -OffsetY, CenterZ), FVector(HalfX + WallHalfThickness * 2.f, WallHalfThickness, WallHalfHeight));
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

namespace
{
ZMBal01::Kind BalKind(EZMRogueRoomKind K)
{
    switch(K)
    {
    case EZMRogueRoomKind::Elite: return ZMBal01::Kind::Elite;
    case EZMRogueRoomKind::BountySwarm: return ZMBal01::Kind::Bounty;
    case EZMRogueRoomKind::Boss: return ZMBal01::Kind::Boss;
    default: return ZMBal01::Kind::Standard;
    }
}
}
bool AZMRogueGameMode::IsBal01ActiveForRoom(int32 Room) const
{
    return ZMBal01::Active(bBal01Sandbox && bBal01V01, Room);
}
float AZMRogueGameMode::GetEnemyDamageScale() const
{
    if (IsBal01ActiveForRoom(CurrentRoom)) return ZMBal01::EnemyDamage(CurrentRoom, BalKind(CurrentRoomKind));
    return FMath::Min(2.4f, 1.0f + static_cast<float>(FMath::Max(0, CurrentRoom - 1)) * 0.075f);
}
float AZMRogueGameMode::GetRoomHpScale(int32 RoomNum) const
{
    if (IsBal01ActiveForRoom(RoomNum)) return ZMBal01::ActorHP(RoomNum);
    const float R = static_cast<float>(FMath::Max(0, RoomNum - 1));
    return 1.0f + R * 0.30f + R * R * 0.045f;
}

const TCHAR* AZMRogueGameMode::GetRoomKindDisplayName(EZMRogueRoomKind Kind)
{
    switch (Kind)
    {
    case EZMRogueRoomKind::Elite:       return TEXT("精英晶阵");
    case EZMRogueRoomKind::BountySwarm: return TEXT("割草赏金潮");
    case EZMRogueRoomKind::Boss:        return TEXT("领主 Boss");
    default:                            return TEXT("标准怪潮");
    }
}

void AZMRogueGameMode::EnsureMetaSaveLoaded()
{
    if (MetaSaveState != EMetaSaveState::Unloaded && IsValid(MetaSave)) return;

    if (bBal01Sandbox)
    {
        MetaSave = Cast<UZMRogueSaveGame>(UGameplayStatics::CreateSaveGameObject(UZMRogueSaveGame::StaticClass()));
        MetaSaveState = EMetaSaveState::CorruptedReadOnly;
        if (IsValid(MetaSave) && bBal01FullMeta)
        {
            MetaSave->MetaHealthLevel = UZMRogueSaveGame::MaxMetaHealthLevel;
            MetaSave->MetaGoldLevel = UZMRogueSaveGame::MaxMetaGoldLevel;
            MetaSave->MetaDiscountLevel = UZMRogueSaveGame::MaxMetaDiscountLevel;
        }
        return;
    }
    const FString PrimarySlot = UZMRogueSaveGame::GetPrimarySlotName();
    const FString BackupSlot = UZMRogueSaveGame::GetBackupSlotName();
    const bool bPrimaryExists = UGameplayStatics::DoesSaveGameExist(PrimarySlot, UZMRogueSaveGame::DefaultUserIndex);
    const bool bBackupExists = UGameplayStatics::DoesSaveGameExist(BackupSlot, UZMRogueSaveGame::DefaultUserIndex);

    auto TryLoadCompatible = [](const FString& Slot) -> UZMRogueSaveGame*
    {
        USaveGame* Raw = UGameplayStatics::LoadGameFromSlot(Slot, UZMRogueSaveGame::DefaultUserIndex);
        UZMRogueSaveGame* Typed = Cast<UZMRogueSaveGame>(Raw);
        return (IsValid(Typed) && Typed->IsSchemaCompatible()) ? Typed : nullptr;
    };

    if (bPrimaryExists)
    {
        if (UZMRogueSaveGame* Primary = TryLoadCompatible(PrimarySlot))
        {
            MetaSave = Primary;
            MetaSaveState = EMetaSaveState::Loaded;
            return;
        }
        UE_LOG(LogTemp, Warning, TEXT("ZMRogueSave: Primary slot '%s' failed to load or has incompatible version; trying backup."), *PrimarySlot);
    }

    if (bBackupExists)
    {
        if (UZMRogueSaveGame* Backup = TryLoadCompatible(BackupSlot))
        {
            MetaSave = Backup;
            MetaSaveState = EMetaSaveState::Loaded;
            UE_LOG(LogTemp, Warning, TEXT("ZMRogueSave: Recovered meta save from backup slot '%s'."), *BackupSlot);
            return;
        }
        UE_LOG(LogTemp, Error, TEXT("ZMRogueSave: Backup slot '%s' also failed to load or is incompatible."), *BackupSlot);
    }

    MetaSave = Cast<UZMRogueSaveGame>(UGameplayStatics::CreateSaveGameObject(UZMRogueSaveGame::StaticClass()));
    if (bPrimaryExists || bBackupExists)
    {
        // Existing save data failed to load: run in read-only memory mode so we NEVER overwrite user data.
        MetaSaveState = EMetaSaveState::CorruptedReadOnly;
        UE_LOG(LogTemp, Error, TEXT("ZMRogueSave: Save exists on disk but could not be loaded safely. Entering read-only protection mode."));
    }
    else
    {
        MetaSaveState = EMetaSaveState::Fresh;
    }
}

bool AZMRogueGameMode::SaveMetaProgress()
{
    if (bBal01Sandbox) return false;
    EnsureMetaSaveLoaded();
    if (!IsValid(MetaSave)) return false;
    if (MetaSaveState == EMetaSaveState::CorruptedReadOnly)
    {
        UE_LOG(LogTemp, Warning, TEXT("ZMRogueSave: Write blocked because existing save data could not be loaded safely."));
        return false;
    }

    if (!WriteMetaSlots(*MetaSave, UZMRogueSaveGame::GetPrimarySlotName(), UZMRogueSaveGame::GetBackupSlotName(),
        MetaSaveState == EMetaSaveState::Loaded)) return false;
    MetaSaveState = EMetaSaveState::Loaded;
    return true;
}

bool AZMRogueGameMode::WriteMetaSlots(UZMRogueSaveGame& Save, const FString& PrimarySlot, const FString& BackupSlot, bool bRotate)
{
    // V0.20.7 Rotate previous primary save into backup ONLY if it loads AND passes schema compatibility!
    if (bRotate && UGameplayStatics::DoesSaveGameExist(PrimarySlot, UZMRogueSaveGame::DefaultUserIndex))
    {
        if (UZMRogueSaveGame* PrevPrimary = Cast<UZMRogueSaveGame>(UGameplayStatics::LoadGameFromSlot(PrimarySlot, UZMRogueSaveGame::DefaultUserIndex)))
        {
            if (PrevPrimary->IsSchemaCompatible())
            {
                if (!UGameplayStatics::SaveGameToSlot(PrevPrimary, BackupSlot, UZMRogueSaveGame::DefaultUserIndex))
                {
                    UE_LOG(LogTemp, Warning, TEXT("ZMRogueSave: Failed to write backup slot '%s'."), *BackupSlot);
                }
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("ZMRogueSave: Skipped rotating incompatible primary save (v%d) into backup slot."), PrevPrimary->SaveVersion);
            }
        }
    }

    Save.SaveVersion = UZMRogueSaveGame::CurrentSaveVersion;
    const bool bOk = UGameplayStatics::SaveGameToSlot(&Save, PrimarySlot, UZMRogueSaveGame::DefaultUserIndex);
    if (!bOk)
    {
        UE_LOG(LogTemp, Error, TEXT("ZMRogueSave: Failed to save primary slot '%s'."), *PrimarySlot);
        return false;
    }
    return true;
}

void AZMRogueGameMode::ApplyMetaTalentsToRun()
{
    EnsureMetaSaveLoaded();
    if (!IsValid(MetaSave))
    {
        ActiveRunDiscountMultiplier = 1.0f;
        return;
    }

    // Snapshot all 3 meta-talents once at run start so every talent consistently takes effect on the next run.
    ActiveRunDiscountMultiplier = MetaSave->GetShopDiscountMultiplier();
    Gold += MetaSave->GetBonusStartingGold();
    if (AZMPlayerCharacter* Player = GetSlimePlayer())
    {
        if (USlimeCombatComponent* Combat = Player->GetCombatSystem())
        {
            const float BonusHp = MetaSave->GetBonusStartingMaxHealth();
            if (BonusHp > 0.f)
            {
                Combat->BuildStats.BonusMaxHealth += BonusHp;
                Player->SyncHealthBounds();
                Player->HealPlayer(BonusHp);
            }
        }
    }
}

void AZMRogueGameMode::CommitRunProgressToMeta(bool bVictory)
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (Lab.bActive) return;
#endif
    if (bRunTaintedByDevTools) return;
    EnsureMetaSaveLoaded();
    if (!IsValid(MetaSave)) return;

    MetaSave->BestRoomReached = FMath::Max(MetaSave->BestRoomReached, CurrentRoom);
    MetaSave->BestRecallDamageAllTime = FMath::Max(MetaSave->BestRecallDamageAllTime, FMath::RoundToInt(BestRecallDamage));

    // Strictly monotonic incremental settlement: survives ReviveCurrentRoom & Endless continuation cleanly.
    const int32 DeltaKills = FMath::Max(0, RunKills - CommittedRunKills);
    if (DeltaKills > 0)
    {
        MetaSave->TotalKillsAllTime += DeltaKills;
        CommittedRunKills += DeltaKills;
    }

    const bool bHasVictoryBonus = bVictory || bVictoryRewardCommitted;
    const int32 TargetEssence = FMath::Max(5, CurrentRoom * 4 + RunKills / 8 + (bHasVictoryBonus ? 50 : 0));
    const int32 DeltaEssence = FMath::Max(0, TargetEssence - CommittedRunEssence);
    LastRunEssenceEarned = DeltaEssence;
    if (DeltaEssence > 0)
    {
        MetaSave->LifetimeEssence += DeltaEssence;
        CommittedRunEssence += DeltaEssence;
    }

    if (bVictory && !bVictoryRewardCommitted)
    {
        bVictoryRewardCommitted = true;
        MetaSave->TotalVictories += 1;
        if (PrimaryArchetype != EZMRogueArchetype::None)
        {
            MetaSave->ClearedArchetypes.AddUnique(PrimaryArchetype);
        }
    }
    SaveMetaProgress();
}

bool AZMRogueGameMode::PurchaseMetaTalent(int32 TalentIndex)
{
    EnsureMetaSaveLoaded();
    if (!IsValid(MetaSave) || MetaSaveState == EMetaSaveState::CorruptedReadOnly) return false;

    int32* LevelPtr = nullptr;
    int32 MaxLvl = 0;
    if (TalentIndex == 0) { LevelPtr = &MetaSave->MetaHealthLevel; MaxLvl = UZMRogueSaveGame::MaxMetaHealthLevel; }
    else if (TalentIndex == 1) { LevelPtr = &MetaSave->MetaGoldLevel; MaxLvl = UZMRogueSaveGame::MaxMetaGoldLevel; }
    else if (TalentIndex == 2) { LevelPtr = &MetaSave->MetaDiscountLevel; MaxLvl = UZMRogueSaveGame::MaxMetaDiscountLevel; }
    else return false;

    if (*LevelPtr >= MaxLvl) return false;
    const int32 Cost = MetaSave->GetMetaTalentCost(*LevelPtr);
    if (MetaSave->LifetimeEssence < Cost) return false;

    const int32 OldEssence = MetaSave->LifetimeEssence;
    const int32 OldLevel = *LevelPtr;
    MetaSave->LifetimeEssence -= Cost;
    *LevelPtr += 1;
    if (!SaveMetaProgress())
    {
        MetaSave->LifetimeEssence = OldEssence;
        *LevelPtr = OldLevel;
        UE_LOG(LogTemp, Warning, TEXT("ZMRogueSave: PurchaseMetaTalent(%d) rolled back because SaveMetaProgress failed."), TalentIndex);
        return false;
    }
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::DraftSelect, 1.12f, 1.0f);
    return true;
}

float AZMRogueGameMode::GetCurrentRoomGoldMultiplier() const
{
    if (IsBal01ActiveForRoom(CurrentRoom))
    {
        if (CurrentRoomKind == EZMRogueRoomKind::Elite) return 1.45f;
        if (CurrentRoomKind == EZMRogueRoomKind::BountySwarm) return 1.20f;
    }
    if (CurrentRoomKind == EZMRogueRoomKind::Elite) return 2.0f;
    if (CurrentRoomKind == EZMRogueRoomKind::BountySwarm) return 1.8f;
    return 1.0f;
}

int32 AZMRogueGameMode::GetRerollCost() const
{
    const float Base = 10.f + static_cast<float>(FMath::Max(0, CurrentRoom - 1)) * 3.f;
    const float Step = 6.f + FMath::FloorToFloat(static_cast<float>(CurrentRoom) * 0.8f);
    return FMath::Max(4, FMath::RoundToInt((Base + static_cast<float>(DraftRerollsUsed) * Step) * ActiveRunDiscountMultiplier));
}

int32 AZMRogueGameMode::GetShopRerollCost() const
{
    const float Base = 18.f + static_cast<float>(ShopRerollsUsed) * 12.f + static_cast<float>(FMath::Max(0, CurrentRoom - 1)) * 1.5f;
    return FMath::Max(6, FMath::RoundToInt(Base * ActiveRunDiscountMultiplier));
}

int32 AZMRogueGameMode::GetAliveEnemyCount() const
{
    int32 Count = Crowd.Num();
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

int32 AZMRogueGameMode::GetPendingWaveEnemyCount() const
{
    int32 Count = 0;
    for (const FZMPendingWaveBatch& Batch : PendingWaveBatches)
    {
        Count += Batch.Swarmers + Batch.Spitters + Batch.Golems;
    }
    return Count;
}

void AZMRogueGameMode::EnsureCrowdVisuals()
{
    if (IsValid(CrowdVisualHost) && IsValid(CrowdISM)) return;
    if (!GetWorld() || !CrowdMesh || !CrowdMaterial) return;
    FActorSpawnParameters Params;
    Params.ObjectFlags |= RF_Transient;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    CrowdVisualHost = GetWorld()->SpawnActor<AActor>(AActor::StaticClass(), FVector::ZeroVector, FRotator::ZeroRotator, Params);
    if (!CrowdVisualHost) return;

    CrowdISM = NewObject<UInstancedStaticMeshComponent>(CrowdVisualHost, TEXT("CrowdISM"));
    CrowdVisualHost->SetRootComponent(CrowdISM);
    CrowdISM->SetMobility(EComponentMobility::Movable);
    CrowdISM->SetStaticMesh(CrowdMesh);
    CrowdISM->SetMaterial(0, CrowdMaterial);
    CrowdISM->SetNumCustomDataFloats(CrowdStride);
    CrowdISM->SetHasPerInstancePrevTransforms(true);
    CrowdISM->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CrowdISM->SetGenerateOverlapEvents(false);
    CrowdISM->SetCanEverAffectNavigation(false);
    CrowdISM->SetCastShadow(false);
    CrowdISM->SetAffectDistanceFieldLighting(false);
    CrowdISM->SetAffectDynamicIndirectLighting(false);
    CrowdISM->SetVisibleInRayTracing(false);
    CrowdISM->SetBoundsScale(1.4f);
    bSubmittedWpo = bCrowdWpoEnabled;
    CrowdISM->SetEvaluateWorldPositionOffset(bSubmittedWpo);
    CrowdISM->RegisterComponent();
}

void AZMRogueGameMode::ClearCrowdVisuals()
{
    if (GetCrowdVisualInstanceCount())
    {
        // UE 5.8 ClearInstances does not clear the optional previous matrices.
        CrowdISM->SetHasPerInstancePrevTransforms(false);
        CrowdISM->ClearInstances();
        CrowdISM->SetHasPerInstancePrevTransforms(true);
    }
    CrowdPrevious.Reset();
    CrowdPoses.Reset();
    CrowdData.Reset();
}

int32 AZMRogueGameMode::GetCrowdVisualInstanceCount() const
{
    return IsValid(CrowdISM) ? CrowdISM->GetInstanceCount() : 0;
}

void AZMRogueGameMode::SubmitCrowdVisuals(const TArray<FZMCrawler>& Slots, const TArray<int32>& Active, const TArray<FZMDeathGhost>& Ghosts, float TimeSec, bool bUseWpo)
{
    const int32 Num = Crowd.Num() + Ghosts.Num();
    if (!Num)
    {
        ClearCrowdVisuals();
        return;
    }
    EnsureCrowdVisuals();
    if (!IsValid(CrowdISM)) return;
    if (bSubmittedWpo != bUseWpo)
    {
        bSubmittedWpo = bUseWpo;
        CrowdISM->SetEvaluateWorldPositionOffset(bUseWpo);
    }

    // A dense prefix follows Active (including swap removals), followed by ghosts.
    // Transform and custom data always use the same index, never the pool slot.
    CrowdPoses.Reset(Num);
    CrowdPrevious.Reset(Num);
    CrowdData.Reset(Num * CrowdStride);
    auto Add = [&](FVector Pos, FVector Prev, const FVector& Forward, bool bSmall, float Phase, float Motion, float Flash, float DeadAt)
    {
        if (bSmall) { Pos.Z -= 7.; Prev.Z -= 7.; }
        const double Yaw = FMath::Atan2(Forward.Y, Forward.X);
        CrowdPoses.Emplace(FQuat(FVector::UpVector, Yaw), Pos, FVector(bSmall ? .84 : 1.));
        // Motion vectors follow the mob through index swaps, never another
        // occupant of the same render index. Newly spawned mobs have Prev == Pos.
        CrowdPrevious.Add(CrowdPoses.Last());
        CrowdPrevious.Last().SetTranslation(Prev);
        // M_CrowdCrawler: world pivot, gait offset, run state, flash and death start.
        CrowdData.Add(float(Pos.X));
        CrowdData.Add(float(Pos.Y));
        CrowdData.Add(float(Pos.Z));
        CrowdData.Add(Phase);
        CrowdData.Add(bUseWpo ? Motion : -Motion);
        CrowdData.Add(Flash);
        CrowdData.Add(DeadAt);
    };
    for (int32 I : Active)
    {
        const auto& M = Slots[I];
        if (M.HP <= 0) continue;
        const float State = M.Charge > 0 ? 3.f : M.Windup > 0 ? 2.f : 1.f;
        Add(M.Pos, M.Previous, State > 1 ? M.ChargeDir : M.Heading, M.bSwarmer, M.AnimPhase, State, M.Flash / .14f, 0.f);
    }
    for (const auto& Ghost : Ghosts)
        Add(Ghost.Pos, Ghost.Pos, Ghost.Heading, Ghost.bSwarmer, 0.f, 0.f, 0.f, FMath::Max(.0001f, TimeSec - Ghost.Age));

    check(CrowdPoses.Num() == Num && CrowdData.Num() == Num * CrowdStride);
    const int32 Old = CrowdISM->GetInstanceCount();
    if (Old < Num)
    {
        TArray<FTransform> Added(CrowdPoses.GetData() + Old, Num - Old);
        CrowdISM->AddInstances(Added, false, false, false);
    }
    else if (Old > Num)
    {
        TArray<int32> Removed;
        Removed.Reserve(Old - Num);
        for (int32 I = Old - 1; I >= Num; --I) Removed.Add(I);
        CrowdISM->RemoveInstances(Removed, true);
    }
    CrowdISM->SetCustomData(0, Num - 1, CrowdData, false);
    // The transient visual host stays at identity. Avoid two world-to-local
    // conversions per instance. UE tracks these changes in the instance manager.
    if (Old) CrowdISM->BatchUpdateInstancesTransforms(0, CrowdPoses, CrowdPrevious, false, false, true);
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
            if (PC->IsLocalPlayerController())
                if (UGameViewportClient* Viewport = World->GetGameViewport())
                    Mode.SetWidgetToFocus(Viewport->GetGameViewportWidget());
            PC->SetInputMode(Mode);
        }
    }
}

void AZMRogueGameMode::ClearArenaEntities(bool bKeepPickups)
{
    Crowd.Clear();
    ClearCrowdVisuals();
    PendingWaveBatches.Reset();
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

void AZMRogueGameMode::ExitLabToRunState()
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (Lab.bActive)
    {
        Rng = Lab.SavedRng;
        if (auto* Player = GetSlimePlayer())
        {
            Player->ResetLabTransientState();
            if (auto* Combat = Player->GetCombatSystem()) Combat->SetMimicCore(Lab.SavedCore);
        }
    }
    Lab = FZMRogueLab();
#endif
    ResetRunState();
}

void AZMRogueGameMode::StartNewRun()
{
    if (bBal01Refused) return;
    ExitLabToRunState();
    if (bBal01Sandbox) Rng.Initialize(Bal01Seed);
    EnsureMetaSaveLoaded();
    if (IsValid(MetaSave))
    {
        MetaSave->TotalRunsPlayed += 1;
        SaveMetaProgress();
    }
    ApplyMetaTalentsToRun();
    if (bEnableOpeningDraft)
    {
        OpenOpeningDraft();
    }
    else
    {
        SpawnRoomWave(1);
    }
}

void AZMRogueGameMode::OpenOpeningDraft()
{
    bCurrentDraftIsRoomClear = false;
    DraftRerollsUsed = 0;
    RunState = EZMRogueRunState::OpeningDraft;
    CurrentDraftChoices = FZMRogueUpgradeCatalog::RollOpeningResonances(Rng);
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::DraftOpen, 1.0f, 1.0f);
    SetCombatPaused(true);
}

void AZMRogueGameMode::ResetRunState()
{
    FinishBal02Room(TEXT("restart"));
    SetCombatPaused(false);
    ClearArenaEntities(false);
    FloatingTexts.Reset();

    if (auto* Room = ActiveRoom())
    {
        Room->SetOpenDoors(0, RoomSerial, PlayerStartLocation);
        if (auto* Player = GetSlimePlayer()) Player->StopRoomActions();
    }
    CurrentRoom = 1;
    if (auto* Room = ActiveRoom()) BindRoom(*Room);
    PendingNextRoom = 2;
    CurrentRoomKind = EZMRogueRoomKind::Standard;
    PendingNextRoomKind = EZMRogueRoomKind::Standard;
    RunKills = 0;
    CommittedRunKills = 0;
    CommittedRunEssence = 0;
    Gold = 0;
    DraftRerollsUsed = 0;
    ShopRerollsUsed = 0;
    LastRunEssenceEarned = 0;
    ActiveRunDiscountMultiplier = 1.0f;
    BestRecallDamage = 0.f;
    LastRecallDamage = 0.f;
    RecallBannerRemaining = 0.f;
    RoomClearDelayRemaining = 0.f;
    DeathDelayRemaining = 0.f;
    bLastClearedWasBoss = false;
    bLastClearedWasElite = false;
    bEndlessMode = false;
    bVictoryRewardCommitted = false;
    bRunTaintedByDevTools = bBal01Sandbox;
    PrimaryArchetype = EZMRogueArchetype::None;
    OpeningResonanceId = NAME_None;
    OwnedUpgrades.Reset();
    CurrentDraftChoices.Reset();
    CurrentShopOffers.Reset();
    CurrentRouteOptions.Reset();
    RunState = EZMRogueRunState::Combat;

    if (AZMPlayerCharacter* Player = GetSlimePlayer())
    {
        const FVector SpawnLoc = !PlayerStartLocation.IsNearlyZero() ? PlayerStartLocation : (ArenaCenter + FVector(0.0, 0.0, 70.0));
        Player->ResetPlayerForNewRun(SpawnLoc);
        if (ActiveRoom())
        {
            Player->SnapRoomCamera();
            if (auto* Combat = Player->GetCombatSystem()) Combat->RebindRoomTurf();
        }
        if (USlimeCombatComponent* Combat = Player->GetCombatSystem())
        {
            Combat->BeginRogueGrowth();
            Combat->BuildStats.bBal01V01Active = IsBal01ActiveForRoom(1);
        }
    }
}

void AZMRogueGameMode::ReviveCurrentRoom()
{
    if (bBal01Sandbox)
    {
        UE_LOG(LogTemp, Warning, TEXT("BAL01: death ends the sample; use normal restart for a fresh sample"));
        return;
    }
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (Lab.bActive)
    {
        StartLabWave();
        return;
    }
#endif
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
        if (auto* Room = ActiveRoom())
        {
            BindRoom(*Room);
            Player->SnapRoomCamera();
            if (auto* Combat = Player->GetCombatSystem()) Combat->RebindRoomTurf();
        }
        PushFloatingText(Player->GetActorLocation() + FVector(0.0, 0.0, 80.0), TEXT("凝胶重组!"), FLinearColor(0.43f, 0.91f, 0.72f), 1.25f);
    }

    SpawnRoomWave(CurrentRoom);
}

void AZMRogueGameMode::JumpToRoom(int32 RoomNumber)
{
#if UE_BUILD_SHIPPING || UE_BUILD_TEST
    (void)RoomNumber;
    return;
#else
    if (RoomNumber < 1 || ActiveRoom()) return;
    if (Lab.bActive) ExitLabToRunState();
    bRunTaintedByDevTools = true;
    SetCombatPaused(false);
    ClearArenaEntities(false);
    CurrentRoom = RoomNumber;
    CurrentRoomKind = IsBossRoom(RoomNumber) ? EZMRogueRoomKind::Boss : EZMRogueRoomKind::Standard;
    CurrentDraftChoices.Reset();
    CurrentShopOffers.Reset();
    CurrentRouteOptions.Reset();
    RunState = EZMRogueRunState::Combat;
    SpawnRoomWave(CurrentRoom);
#endif
}

void AZMRogueGameMode::SpawnWaveBatch(const FZMPendingWaveBatch& Batch)
{
    const bool bObserve=IsBal02Recording();
    const int32 PriorPool=bObserve?Bal02Room.PoolSpawned:0;
    const int32 PriorActor=bObserve?Bal02Room.ActorSpawned:0;
    const double PriorHP=bObserve?Bal02Room.SpawnHP:0.;
    for (int32 I = 0; I < Batch.Swarmers; ++I)
    {
        Crowd.Spawn(*this, FindSafeSpawnPosition(380.f), Batch.SwarmerHpScale, 22.f, true, 0.25f);
    }
    for (int32 I = 0; I < Batch.Spitters; ++I)
    {
        SpawnEnemy(EZMRogueEnemyType::Spitter, FindSafeSpawnPosition(420.f), Batch.HpScale);
    }
    for (int32 I = 0; I < Batch.Golems; ++I)
    {
        SpawnEnemy(EZMRogueEnemyType::Golem, FindSafeSpawnPosition(440.f), Batch.HpScale);
    }
    if (bObserve)
        UE_LOG(LogTemp,Display,TEXT("BAL02 wave variant=%d seed=%d room=%d serial=%u t=%.3f planned_pool=%d planned_spitter=%d planned_golem=%d actual_pool=%d actual_actors=%d actual_hp=%.3f"),
            bBal01V01,Bal01Seed,CurrentRoom,RoomSerial,GetWorld()->GetTimeSeconds()-Bal02StartTime,Batch.Swarmers,Batch.Spitters,Batch.Golems,
            Bal02Room.PoolSpawned-PriorPool,Bal02Room.ActorSpawned-PriorActor,Bal02Room.SpawnHP-PriorHP);
}

void AZMRogueGameMode::SpawnRoomWave(int32 RoomNum)
{
    if (ActiveRoom())
    {
        UE_LOG(LogTemp, Display, TEXT("R02 spawn serial=%u room=%d kind=%s"), RoomSerial, RoomNum, GetRoomKindDisplayName(CurrentRoomKind));
    }
    // Start each room with no previous-room shots, trails or queued effects.
    // Reinforcements use SpawnWaveBatch and deliberately keep these alive.
    if (auto* Player = GetSlimePlayer())
        if (auto* Combat = Player->GetCombatSystem()) Combat->ClearAllFieldFluid();
    ClearArenaEntities(true);
    RoomClearDelayRemaining = 0.f;
    bLastClearedWasBoss = IsBossRoom(RoomNum);
    if (bLastClearedWasBoss) CurrentRoomKind = EZMRogueRoomKind::Boss;
    bLastClearedWasElite = (!bLastClearedWasBoss && CurrentRoomKind == EZMRogueRoomKind::Elite);
    RunState = EZMRogueRunState::Combat;

    if (AZMPlayerCharacter* Player = GetSlimePlayer())
    {
        if (USlimeCombatComponent* Combat = Player->GetCombatSystem())
        {
            Combat->BuildStats.bBal01V01Active = IsBal01ActiveForRoom(RoomNum);
            if (Combat->BuildStats.ShieldPerTrigger > 0.f)
            {
                Player->AddShield(Combat->BuildStats.ShieldPerTrigger);
            }
        }
    }

    BeginBal02Room();
    if (bBal02TuneRequested && IsBal02TuneActiveForRoom(RoomNum))
    {
        const auto* P=GetSlimePlayer();
        const auto* C=P?P->GetCombatSystem():nullptr;
        if (C && C->BuildStats.AttackForm==ESlimeAttackForm::MawDevour)
            UE_LOG(LogTemp,Display,TEXT("BAL02_TUNE room=%d maw=1 pre_chomp_cap=%.3f chomp_nutrition_scale=%.3f"),
                RoomNum,ZMBal02Tune::PreChompCap(C->BuildStats.DevourHealthPctBonus),ZMBal02Tune::ChompNutritionScale);
    }
    else if (bBal02TuneRequested && RoomNum==6)
        UE_LOG(LogTemp,Display,TEXT("BAL02_TUNE room=6 active=0"));
    if (bBal01Sandbox)
    {
        Bal01GoldExpected = 0.0;
        Bal01GoldMinted = 0;
        Bal01RoomStartGold = Gold;
        Bal01RoomStartTime = GetWorld()->GetTimeSeconds();
        ReportBal01();
    }
    if (IsBal01ActiveForRoom(RoomNum))
    {
        FRandomStream GoldRng(static_cast<int32>(static_cast<uint32>(Bal01Seed) ^ (static_cast<uint32>(RoomNum)*65537u)));
        Bal01GoldOffset = GoldRng.FRand();
        UE_LOG(LogTemp, Display, TEXT("BAL01 room=%d kind=%d hp_scale=%.3f damage_scale=%.3f gold_budget=%.3f"),
            RoomNum, static_cast<int32>(CurrentRoomKind), GetRoomHpScale(RoomNum), GetEnemyDamageScale(),
            ZMBal01::GoldBudget(RoomNum, BalKind(CurrentRoomKind)));
        if (!IsBossRoom(RoomNum))
        {
            const auto Plan = ZMBal01::GetPlan(RoomNum, BalKind(CurrentRoomKind));
            for (int32 I=0; I<2; ++I)
            {
                FZMPendingWaveBatch Batch;
                Batch.Swarmers = Plan.Waves[I].Pool;
                Batch.Spitters = Plan.Waves[I].Spitter;
                Batch.Golems = Plan.Waves[I].Golem;
                Batch.HpScale = Plan.ActorScale;
                Batch.SwarmerHpScale = Plan.PoolScale;
                if (I==0) SpawnWaveBatch(Batch);
                else PendingWaveBatches.Add(Batch);
            }
            Crowd.SyncVisuals(*this, GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f, bCrowdWpoEnabled);
            return;
        }
    }
    if (IsBossRoom(RoomNum))
    {
        SpawnBossForRoom(RoomNum);
        return;
    }

    const float HpScale = GetRoomHpScale(RoomNum);

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    // Preserve exact V0.15.0 / V0.15.1 legacy 6-mob regression room for Lab::Six.
    if (Lab.bActive && Lab.Wave == EZMLabWave::Six)
    {
        const int32 Crawlers = FMath::Min(10, 3 + RoomNum);
        const int32 Spitters = (RoomNum >= 2) ? FMath::Min(5, FMath::FloorToInt(static_cast<float>(RoomNum) * 0.7f)) : 1;
        const int32 Golems = (RoomNum >= 2) ? FMath::Min(4, (RoomNum + 1) / 2) : 1;

        for (int32 I = 0; I < Crawlers; ++I)
        {
            if (Lab.bUsingPool)
            {
                Crowd.Spawn(*this, FindSafeSpawnPosition(380.f), HpScale);
                continue;
            }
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
        return;
    }
#endif

    // V0.15.2 + V0.19.0 Phased Swarm / Elite / Bounty Waves:
    const float SwarmerHpScale = 1.0f + static_cast<float>(FMath::Max(0, RoomNum - 1)) * 0.14f;

    if (CurrentRoomKind == EZMRogueRoomKind::Elite)
    {
        const float EliteScale = HpScale * 1.25f;
        FZMPendingWaveBatch FrontBatch;
        FrontBatch.Swarmers = FMath::Min(14, 6 + RoomNum);
        FrontBatch.Spitters = 2;
        FrontBatch.Golems = 2;
        FrontBatch.HpScale = EliteScale;
        FrontBatch.SwarmerHpScale = SwarmerHpScale * 1.2f;
        SpawnWaveBatch(FrontBatch);

        FZMPendingWaveBatch Reinforce;
        Reinforce.Swarmers = FMath::Min(16, 8 + RoomNum);
        Reinforce.Spitters = 2;
        Reinforce.Golems = FMath::Min(3, 1 + RoomNum / 4);
        Reinforce.HpScale = EliteScale;
        Reinforce.SwarmerHpScale = SwarmerHpScale * 1.2f;
        PendingWaveBatches.Add(Reinforce);
    }
    else if (CurrentRoomKind == EZMRogueRoomKind::BountySwarm)
    {
        // High-density low-HP mowing swarm with generous gold drops!
        FZMPendingWaveBatch Wave1;
        Wave1.Swarmers = FMath::Min(32, 18 + RoomNum * 2);
        Wave1.Spitters = 1;
        Wave1.Golems = 0;
        Wave1.HpScale = HpScale * 0.85f;
        Wave1.SwarmerHpScale = SwarmerHpScale * 0.82f;
        SpawnWaveBatch(Wave1);

        FZMPendingWaveBatch Wave2;
        Wave2.Swarmers = FMath::Min(36, 20 + RoomNum * 2);
        Wave2.Spitters = 1;
        Wave2.Golems = 0;
        Wave2.HpScale = HpScale * 0.85f;
        Wave2.SwarmerHpScale = SwarmerHpScale * 0.82f;
        PendingWaveBatches.Add(Wave2);
    }
    else
    {
        FZMPendingWaveBatch FrontBatch;
        FrontBatch.Swarmers = FMath::Min(22, 10 + RoomNum * 2);
        FrontBatch.Spitters = (RoomNum >= 2) ? FMath::Min(3, 1 + RoomNum / 3) : 1;
        FrontBatch.Golems = (RoomNum >= 3) ? 1 : 0;
        FrontBatch.HpScale = HpScale;
        FrontBatch.SwarmerHpScale = SwarmerHpScale;
        SpawnWaveBatch(FrontBatch);

        FZMPendingWaveBatch Reinforce1;
        Reinforce1.Swarmers = FMath::Min(24, 12 + RoomNum * 2);
        Reinforce1.Spitters = FMath::Min(3, 1 + RoomNum / 2);
        Reinforce1.Golems = (RoomNum >= 2) ? FMath::Min(2, RoomNum / 2) : 1;
        Reinforce1.HpScale = HpScale;
        Reinforce1.SwarmerHpScale = SwarmerHpScale;
        PendingWaveBatches.Add(Reinforce1);

        if (RoomNum >= 4)
        {
            FZMPendingWaveBatch Reinforce2;
            Reinforce2.Swarmers = FMath::Min(20, 8 + RoomNum);
            Reinforce2.Spitters = 1;
            Reinforce2.Golems = 1;
            Reinforce2.HpScale = HpScale;
            Reinforce2.SwarmerHpScale = SwarmerHpScale;
            PendingWaveBatches.Add(Reinforce2);
        }
    }

    // Populate ISM visuals immediately on wave start so even frame-0 snapshots show the swarm.
    Crowd.SyncVisuals(*this, GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f, bCrowdWpoEnabled);
}

void AZMRogueGameMode::SpawnBossForRoom(int32 RoomNum)
{
    const int32 Tier = FMath::Max(1, RoomNum / 5);
    const int32 KindIdx = (Tier - 1) % 3;
    const EZMRogueEnemyType BossType = (KindIdx == 0)
        ? EZMRogueEnemyType::BossJuggernaut
        : ((KindIdx == 1) ? EZMRogueEnemyType::BossPrismQueen : EZMRogueEnemyType::BossDragonCore);

    const float HpScale = IsBal01ActiveForRoom(RoomNum) ? 3550.f / 1650.f : GetRoomHpScale(RoomNum);
    const FVector BossPos = FindSafeSpawnPosition(460.f);
    // Boss identity and mechanic hints are displayed by the boss HUD.
    SpawnEnemy(BossType, BossPos, HpScale, nullptr);
}

float AZMRogueGameMode::EnemyRandom(float Low, float High)
{
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (Lab.bActive) return Lab.EnemyRng.FRandRange(Low, High);
#endif
    return FMath::FRandRange(Low, High);
}

FVector AZMRogueGameMode::ClearSpawn(FVector Pos, float R) const
{
    Pos = ClampToArena(Pos, 80.f);
    Pos.Z = GetArenaFloorZ();
    auto IsClear = [this, R](const FVector& P)
    {
        return !GetWorld()->OverlapAnyTestByObjectType(P + FVector(0,0,R+3.f), FQuat::Identity,
            FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(R));
    };
    if (IsClear(Pos)) return Pos;
    for (int32 I=0; I<24; ++I)
    {
        const double Angle = I * UE_DOUBLE_PI / 4.0;
        const double D = (1 + I / 8) * (R + 50.0);
        const FVector Candidate = ClampToArena(Pos + FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0) * D, R + 16.f);
        if (IsClear(Candidate)) return Candidate;
    }
    return Pos;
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
        const FVector Floor = ClearSpawn(SpawnPos, Enemy->GetTargetRadiusCm_Implementation());
        if (!Floor.Equals(FVector(SpawnPos.X, SpawnPos.Y, FloorZ)))
            Enemy->SetActorLocation(FVector(Floor.X, Floor.Y, Enemy->GetActorLocation().Z));
        ActiveEnemies.Add(Enemy);
        Bal02Spawn(false,Enemy->IsBoss(),Enemy->GetMaxHealth());
        if (Enemy->IsBoss()) Bal02BossEvent(TEXT("spawn"),*Enemy);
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

bool AZMRogueGameMode::TryMergePickup(EZMRoguePickupKind Kind, const FVector& Origin, float ExtraValue)
{
    const int32 Cap = (Kind == EZMRoguePickupKind::Coin) ? MaxActiveCoinPickups : MaxActiveCorePickups;
    const double MergeSq = static_cast<double>(PickupMergeRadiusCm) * static_cast<double>(PickupMergeRadiusCm);
    int32 KindCount = 0;
    AZMRoguePickup* Nearest = nullptr;
    double BestSq = TNumericLimits<double>::Max();

    for (const TWeakObjectPtr<AZMRoguePickup>& Weak : ActivePickups)
    {
        AZMRoguePickup* P = Weak.Get();
        if (!IsValid(P) || P->IsCollected() || P->GetPickupKind() != Kind) continue;
        ++KindCount;
        const double DistSq = FVector::DistSquared2D(P->GetActorLocation(), Origin);
        if (DistSq < BestSq)
        {
            BestSq = DistSq;
            Nearest = P;
        }
    }

    if (Nearest && (BestSq <= MergeSq || KindCount >= Cap))
    {
        Nearest->MergeValue(ExtraValue);
        return true;
    }
    return false;
}

int32 AZMRogueGameMode::AllocateBal01Gold(EZMRogueEnemyType Type, bool bBoss, float RewardScale)
{
    const auto K = BalKind(CurrentRoomKind);
    const auto S = bBoss ? ZMBal01::Source::Boss
        : Type==EZMRogueEnemyType::Golem ? ZMBal01::Source::Golem
        : Type==EZMRogueEnemyType::Spitter ? ZMBal01::Source::Spitter
        : RewardScale<.99f ? ZMBal01::Source::Pool : ZMBal01::Source::Crawler;
    const double Inc = ZMBal01::GoldBudget(CurrentRoom,K) * ZMBal01::Weight(CurrentRoom,S,RewardScale)
        / ZMBal01::TotalWeight(CurrentRoom,K);
    const int32 Gain = ZMBal01::AccumulateGold(Bal01GoldExpected,Inc,Bal01GoldOffset);
    Bal01GoldMinted += Gain;
    return Gain;
}

void AZMRogueGameMode::SpawnCoinDrops(const FVector& Origin, EZMRogueEnemyType EnemyType, bool bIsBoss, float RewardScale)
{
    if (EnemyType == EZMRogueEnemyType::BossEgg || EnemyType == EZMRogueEnemyType::BossClone) return;
    UWorld* World = GetWorld();
    if (!World) return;

    const int32 RoomBonus = FMath::Max(0, (CurrentRoom - 1) / 3);
    const float KindGoldMult = GetCurrentRoomGoldMultiplier();
    const int32 BaseDropCount = bIsBoss ? 14 : ((EnemyType == EZMRogueEnemyType::Golem) ? 4 : 2);
    const int32 BaseCoinVal = FMath::Max(1, FMath::RoundToInt(
        static_cast<float>(bIsBoss ? (8 + RoomBonus * 2) : (((EnemyType == EZMRogueEnemyType::Crawler) ? 2 : 3) + RoomBonus)) * KindGoldMult));

    int32 DropCount = BaseDropCount;
    int32 CoinVal = BaseCoinVal;
    if (!bIsBoss && RewardScale < 0.99f)
    {
        const float TotalScaled = static_cast<float>(BaseDropCount * BaseCoinVal) * FMath::Clamp(RewardScale, 0.05f, 1.f);
        DropCount = 1;
        CoinVal = FMath::Max(1, FMath::RoundToInt(TotalScaled));
    }

    if (IsBal01ActiveForRoom(CurrentRoom))
    {
        CoinVal = AllocateBal01Gold(EnemyType, bIsBoss, RewardScale);
        if (CoinVal <= 0) return;
        DropCount = 1;
    }
    const float GroundZ = GetArenaFloorZ();
    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    for (int32 K = 0; K < DropCount; ++K)
    {
        const float Ang = (static_cast<float>(K) / static_cast<float>(FMath::Max(1, DropCount))) * 2.f * PI + Rng.FRandRange(0.f, 1.2f);
        const float Spd = Rng.FRandRange(160.f, 340.f);
        const FVector SpawnPos(Origin.X + FMath::Cos(Ang) * 14.0, Origin.Y + FMath::Sin(Ang) * 14.0, static_cast<double>(GroundZ));
        if (TryMergePickup(EZMRoguePickupKind::Coin, SpawnPos, static_cast<float>(CoinVal)))
        {
            continue;
        }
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
    if (!World || VolumeValue <= 0.001f) return;

    const float GroundZ = GetArenaFloorZ();
    const FVector SpawnPos(Origin.X, Origin.Y, static_cast<double>(GroundZ));
    if (TryMergePickup(EZMRoguePickupKind::CrystalCore, SpawnPos, VolumeValue))
    {
        return;
    }

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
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
    ResolveEnemyDeath(Enemy->GetActorLocation(), Enemy->GetEnemyType(), Enemy->IsBoss(), bDevoured, Enemy);
}

void AZMRogueGameMode::AwardDevourGold(const FVector& Loc, EZMRogueEnemyType Type, float RewardScale)
{
    if (IsBal01ActiveForRoom(CurrentRoom))
    {
        if (Type == EZMRogueEnemyType::BossEgg || Type == EZMRogueEnemyType::BossClone) return;
        const bool bBoss = Type == EZMRogueEnemyType::BossJuggernaut || Type == EZMRogueEnemyType::BossPrismQueen || Type == EZMRogueEnemyType::BossDragonCore;
        const int32 Gain = AllocateBal01Gold(Type,bBoss,RewardScale);
        if (Gain > 0) AddGold(Gain,Loc + FVector(0,0,70),true);
        return;
    }
    const int32 Bonus = FMath::Max(0, (CurrentRoom - 1) / 3);
    const int32 DropCount = Type == EZMRogueEnemyType::Golem ? 4 : 2;
    const float KindGoldMult = GetCurrentRoomGoldMultiplier();
    const int32 RawGain = FMath::Max(1, FMath::RoundToInt(
        static_cast<float>(DropCount * ((Type == EZMRogueEnemyType::Crawler ? 2 : 3) + Bonus)) * KindGoldMult));
    const int32 Gain = (RewardScale >= 0.99f) ? RawGain : FMath::Max(1, FMath::RoundToInt(static_cast<float>(RawGain) * FMath::Clamp(RewardScale, 0.05f, 1.f)));
    AddGold(Gain, Loc + FVector(0,0,70), false);
    PushFloatingText(Loc + FVector(0,0,80), FString::Printf(TEXT("吞噬! +%d金"), Gain), FLinearColor(.29f,.87f,.50f), 1.28f);
}

void AZMRogueGameMode::ResolveEnemyDeath(const FVector& Loc, EZMRogueEnemyType Type, bool bIsBoss, bool bDevoured, AZMRogueEnemy* Enemy, float RewardScale)
{
    RunKills += 1;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (Lab.bActive)
    {
        Lab.RecordKill(GetWorld()->GetTimeSeconds(), bDevoured);
        if (GetAliveEnemyCount() == 0 && PendingWaveBatches.IsEmpty()) Lab.Stats.Finish(GetWorld()->GetTimeSeconds());
    }
#endif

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
        UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::BossKill, 1.0f, 1.0f);
        if (AZMPlayerCharacter* Player = GetSlimePlayer())
        {
            Player->TriggerHitstop(0.046f);
            Player->AddCameraPunch(FVector(0.0, 0.0, -20.0));
        }
    }

    if (!bDevoured)
    {
        if (!bIsBoss)
        {
            UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::KillBurst, RewardScale < 0.5f ? 1.08f : 0.96f, RewardScale < 0.5f ? 0.72f : 0.95f);
        }
        if (Type != EZMRogueEnemyType::BossEgg && Type != EZMRogueEnemyType::BossClone)
        {
            const float BaseCoreVal = bIsBoss ? 0.45f
                : ((Type == EZMRogueEnemyType::Golem) ? 0.32f
                : ((Type == EZMRogueEnemyType::Spitter) ? 0.18f : 0.14f));
            const float CoreVal = BaseCoreVal * FMath::Clamp(RewardScale, 0.05f, 2.0f);
            const float CoreRad = bIsBoss ? 26.f : ((Type == EZMRogueEnemyType::Golem) ? 20.f : 15.f);
            SpawnCoreDrop(Loc, CoreVal, CoreRad);
        }
        SpawnCoinDrops(Loc, Type, bIsBoss, RewardScale);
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
    if (ActiveRoom() && bIsRoomClear && ((RunState != EZMRogueRunState::RoomClearDelay &&
        RunState != EZMRogueRunState::Victory) || GetAliveEnemyCount() || !PendingWaveBatches.IsEmpty())) return;
    if (bIsRoomClear)
    {
        CollectAllGroundCoins();
        FinishBal02Room(TEXT("clear"));
        if (bBal01Sandbox)
        {
            UE_LOG(LogTemp, Display, TEXT("BAL01 clear room=%d elapsed_game_s=%.3f start_wallet=%d end_wallet=%d minted=%d expected=%.3f"),
                CurrentRoom,GetWorld()->GetTimeSeconds()-Bal01RoomStartTime,Bal01RoomStartGold,Gold,Bal01GoldMinted,Bal01GoldExpected);
            ReportBal01();
        }
        if (!bRunTaintedByDevTools)
        {
            EnsureMetaSaveLoaded();
            if (IsValid(MetaSave) && CurrentRoom > MetaSave->BestRoomReached)
            {
                MetaSave->BestRoomReached = CurrentRoom;
                SaveMetaProgress();
            }
        }
    }

    bCurrentDraftIsRoomClear = bIsRoomClear;
    const bool bIsBossReward = IsHighTierDraftReward();
    AZMPlayerCharacter* Player = GetSlimePlayer();
    if (bIsRoomClear && bLastClearedWasBoss && IsValid(Player))
    {
        const float BossHeal = FMath::RoundToFloat(Player->GetMaxHealth() * 0.35f);
        Player->HealPlayer(BossHeal);
        PushFloatingText(
            Player->GetActorLocation() + FVector(0.0, 0.0, 105.0),
            FString::Printf(TEXT("Boss 战利品 · 回复 %.0f 生命!"), BossHeal),
            FLinearColor(0.29f, 0.87f, 0.50f),
            1.3f);
    }

    DraftRerollsUsed = 0;
    RunState = EZMRogueRunState::Drafting;

    const ESlimeMimicCore ActiveCore = (Player && Player->GetCombatSystem())
        ? Player->GetCombatSystem()->MimicCore
        : ESlimeMimicCore::PureFluid;

    CurrentDraftChoices = FZMRogueUpgradeCatalog::RollDraftChoices(
        3, CurrentRoom, bIsBossReward, bIsRoomClear, OwnedUpgrades, ActiveCore, Rng, PrimaryArchetype, OpeningResonanceId,
        Player && Player->GetCombatSystem() ? &Player->GetCombatSystem()->BuildStats : nullptr);
    if (bBal01Sandbox)
        for (const auto& Choice : CurrentDraftChoices)
            UE_LOG(LogTemp, Display, TEXT("BAL01 draft_offer room=%d id=%s layer=%d"),CurrentRoom,*Choice.Def.Id.ToString(),Choice.NextStackLevel);

    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::DraftOpen, bIsBossReward ? 1.08f : 1.0f, 1.0f);
    SetCombatPaused(true);
}

bool AZMRogueGameMode::SelectDraftChoice(int32 ChoiceIndex)
{
    const bool bIsOpening = (RunState == EZMRogueRunState::OpeningDraft);
    if ((!bIsOpening && RunState != EZMRogueRunState::Drafting) || !CurrentDraftChoices.IsValidIndex(ChoiceIndex)) return false;

    const FZMRogueDraftChoice Chosen = CurrentDraftChoices[ChoiceIndex];
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::DraftSelect, Chosen.Def.bIsEvolution ? 1.12f : 1.0f, 1.0f);
    AZMPlayerCharacter* Player = GetSlimePlayer();
    if (bBal01Sandbox && (!Player || !Player->GetCombatSystem())) return false;
    if (Player && Player->GetCombatSystem())
    {
        const bool bApplied = FZMRogueUpgradeCatalog::ApplyUpgrade(Chosen.Def.Id, Player->GetCombatSystem()->BuildStats, Player, OwnedUpgrades);
        if (bBal01Sandbox)
        {
            if (!bApplied) return false;
            UE_LOG(LogTemp, Display, TEXT("BAL01 draft_pick room=%d opening=%d id=%s layer=%d"),CurrentRoom,bIsOpening,*Chosen.Def.Id.ToString(),Chosen.NextStackLevel);
        }
        const FLinearColor PopupCol = Chosen.Def.bIsEvolution
            ? FLinearColor(1.0f, 0.84f, 0.25f)
            : (Chosen.Def.bIsCurse ? FLinearColor(0.91f, 0.83f, 1.0f) : FLinearColor(0.99f, 0.83f, 0.30f));
        PushFloatingText(
            Player->GetActorLocation() + FVector(0.0, 0.0, 105.0),
            FString::Printf(TEXT("%s: %s"), bIsOpening ? TEXT("核心共鸣") : TEXT("获得"), *Chosen.Def.Name),
            PopupCol,
            bIsOpening ? 1.40f : 1.28f);
    }

    if (bIsOpening)
    {
        PrimaryArchetype = Chosen.Def.Archetype;
        OpeningResonanceId = Chosen.Def.Id;
        CurrentDraftChoices.Reset();
        RunState = EZMRogueRunState::Combat;
        SetCombatPaused(false);
        SpawnRoomWave(1);
        return true;
    }

    const bool bAdvance = Chosen.bIsRoomClear;
    CurrentDraftChoices.Reset();

    if (bAdvance)
    {
        const int32 NextRoom = CurrentRoom + 1;
        if (IsBossRoom(NextRoom))
        {
            OpenShopModal(NextRoom, EZMRogueRoomKind::Boss, true);
        }
        else
        {
            OpenRouteChoiceModal(NextRoom);
        }
        return true;
    }

    RunState = EZMRogueRunState::Combat;
    SetCombatPaused(false);
    return true;
}

AZMRogueRoom* AZMRogueGameMode::ActiveRoom() const
{
    if (Rooms.IsEmpty()) return nullptr;
    auto* Room = Rooms[(CurrentRoom - 1) % Rooms.Num()].Get();
    return IsValid(Room) ? Room : nullptr;
}

AZMRogueRoom* AZMRogueGameMode::Destination() const
{
    if (Rooms.Num() < 3 || PendingNextRoom != CurrentRoom + 1 || !ActiveRoom()) return nullptr;
    const int32 Index = (PendingNextRoom - 1) % Rooms.Num();
    auto* Room = Rooms[Index].Get();
    auto* Player = GetSlimePlayer();
    if (!IsValid(Room) || Room == ActiveRoom() || Room->RoomIndex != Index + 1 ||
        (FMath::Abs(Room->FloorCenter().X - ArenaCenter.X) < Room->HalfX + ArenaHalfExtentX &&
         FMath::Abs(Room->FloorCenter().Y - ArenaCenter.Y) < Room->HalfY + ArenaHalfExtentY) ||
        !IsValid(Player) || Player->IsDead()) return nullptr;

    const auto* Cap = Player->GetCapsuleComponent();
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(RogueEntry), false, Player);
    FHitResult Floor;
    if (!GetWorld()->LineTraceSingleByObjectType(Floor, Room->Entry(), Room->Entry() - FVector(0,0,120),
        FCollisionObjectQueryParams(ECC_WorldStatic), Params) ||
        !FMath::IsNearlyEqual(Floor.ImpactPoint.Z, Room->FloorCenter().Z, 2.0) ||
        GetWorld()->OverlapBlockingTestByChannel(Room->Entry(), FQuat::Identity, ECC_Pawn,
            Cap->GetCollisionShape(), Params)) return nullptr;
    return Room;
}

void AZMRogueGameMode::BindRoom(AZMRogueRoom& Room)
{
    ArenaCenter = Room.FloorCenter();
    ArenaHalfExtentX = Room.HalfX;
    ArenaHalfExtentY = Room.HalfY;
    PlayerStartLocation = Room.Entry();
    LockedOption = INDEX_NONE;
    Room.SetOpenDoors(0, ++RoomSerial, PlayerStartLocation);
    UE_LOG(LogTemp, Display, TEXT("R02 lock serial=%u cell=%d center=%s entry=%s"), RoomSerial,
        Room.RoomIndex, *ArenaCenter.ToString(), *PlayerStartLocation.ToString());
}

void AZMRogueGameMode::PrepareExits()
{
    auto* Player = GetSlimePlayer();
    auto* Room = ActiveRoom();
    if (!IsValid(Player) || !Room) return;
    RunState = EZMRogueRunState::RoomExitReady;
    LockedOption = INDEX_NONE;
    Player->StopRoomActions();
    if (auto* Combat = Player->GetCombatSystem())
    {
        Combat->ClearAllFieldFluid();
        Combat->RebindRoomTurf();
    }
    ClearArenaEntities(true);
    FloatingTexts.Reset();
    RecallBannerRemaining = 0.f;
    Room->SetOpenDoors(CurrentRouteOptions.Num(), RoomSerial, Player->GetActorLocation());
    UE_LOG(LogTemp, Display, TEXT("R02 ready serial=%u room=%d routes=%d gold=%d upgrades=%d HP=%.1f shield=%.1f"),
        RoomSerial, CurrentRoom, CurrentRouteOptions.Num(), Gold, OwnedUpgrades.Num(),
        Player->GetCurrentHealth(), Player->GetCurrentShield());
    SetCombatPaused(false);
}

void AZMRogueGameMode::CheckDoorEntry()
{
    auto* Player = GetSlimePlayer();
    auto* Room = ActiveRoom();
    if (!IsValid(Player) || Player->IsDead() || !Room || LockedOption != INDEX_NONE ||
        GetAliveEnemyCount() || !PendingWaveBatches.IsEmpty()) return;
    const int32 Side = Room->PollEntrance(Player->GetActorLocation(), RoomSerial);
    if (!CurrentRouteOptions.IsValidIndex(Side)) return;
    if (!Destination())
    {
        UE_LOG(LogTemp, Warning, TEXT("R02 blocked entry to room %d"), PendingNextRoom);
        return;
    }
    LockedOption = Side;
    RunState = EZMRogueRunState::RoomTransition;
    Room->SetOpenDoors(0, RoomSerial, Player->GetActorLocation());
    UE_LOG(LogTemp, Display, TEXT("R02 door serial=%u room=%d side=%d shop=%d"), RoomSerial,
        CurrentRoom, Side, CurrentRouteOptions[Side].bEnterShopFirst);
    if (!SelectRouteOption(Side)) PrepareExits();
}

bool AZMRogueGameMode::EnterPendingRoom(EZMRogueRoomKind Kind)
{
    auto* Room = Destination();
    if (!Room || LockedOption == INDEX_NONE || RunState != EZMRogueRunState::RoomTransition) return false;
    auto* Player = GetSlimePlayer();
    Player->StopRoomActions();
    if (!Player->TeleportTo(Room->Entry(), Player->GetActorRotation(), false, true)) return false;
    BindRoom(*Room);
    Player->SnapRoomCamera();
    if (auto* Combat = Player->GetCombatSystem()) Combat->RebindRoomTurf();
    int32 Carried = 0;
    for (auto& Pickup : ActivePickups)
    {
        if (!Pickup.IsValid() || Pickup->IsCollected() || Pickup->GetPickupKind() == EZMRoguePickupKind::Coin) continue;
        const FVector Offset(85 + (Carried / 6) * 32, (Carried % 6 - 2.5) * 36, 26);
        Pickup->MoveUncollectedCore(FVector(PlayerStartLocation.X, PlayerStartLocation.Y, ArenaCenter.Z) + Offset);
        ++Carried;
    }
    FloatingTexts.Reset();
    CurrentRouteOptions.Reset();
    CurrentRoom = PendingNextRoom;
    CurrentRoomKind = Kind;
    UE_LOG(LogTemp, Display, TEXT("R02 arrive serial=%u room=%d kind=%s pawn=%s pos=%s cores=%d gold=%d upgrades=%d HP=%.1f shield=%.1f nutrition=%.1f"),
        RoomSerial, CurrentRoom, GetRoomKindDisplayName(Kind), *Player->GetName(), *Player->GetActorLocation().ToString(),
        Carried, Gold, OwnedUpgrades.Num(), Player->GetCurrentHealth(), Player->GetCurrentShield(),
        Player->GetCombatSystem() ? Player->GetCombatSystem()->GetNutrition() : 0.f);
    // SpawnRoomWave clears the old Crowd grid. The first spawn recaches walls at the new center.
    SpawnRoomWave(CurrentRoom);
    return true;
}

void AZMRogueGameMode::OpenRouteChoiceModal(int32 NextRoomNum)
{
    if (ActiveRoom() && (RunState != EZMRogueRunState::Drafting || NextRoomNum != CurrentRoom + 1 ||
        !CurrentDraftChoices.IsEmpty() || GetAliveEnemyCount() || !PendingWaveBatches.IsEmpty())) return;
    PendingNextRoom = FMath::Max(2, NextRoomNum);
    CurrentRouteOptions.Reset();

    // Option 0: steady standard room or Bounty Swarm on variety rooms
    FZMRogueRouteOption OptA;
    if (PendingNextRoom % 3 == 0)
    {
        OptA.RoomKind = EZMRogueRoomKind::BountySwarm;
        OptA.bEnterShopFirst = false;
        OptA.Title = FString::Printf(TEXT("第 %d 房 · 割草赏金潮"), PendingNextRoom);
        OptA.Subtitle = TEXT("海量低血量赏金怪潮涌入，爽快收割大量金币与养分");
        OptA.RewardTag = TEXT("金币 ×1.8 · 高密割草");
    }
    else
    {
        OptA.RoomKind = EZMRogueRoomKind::Standard;
        OptA.bEnterShopFirst = false;
        OptA.Title = FString::Printf(TEXT("第 %d 房 · 标准怪潮"), PendingNextRoom);
        OptA.Subtitle = TEXT("常规分批杂兵、吐手与魔像混合推进，节奏稳健");
        OptA.RewardTag = TEXT("稳健成长 · 常规掉落");
    }
    CurrentRouteOptions.Add(OptA);

    // Option 1: Elite Crystal Formation OR Supply Shop detour
    FZMRogueRouteOption OptB;
    const bool bBal = IsBal01ActiveForRoom(PendingNextRoom);
    if (bBal && OptA.RoomKind == EZMRogueRoomKind::BountySwarm)
    {
        CurrentRouteOptions[0].RewardTag = TEXT("金币 ×1.2 · 高密割草");
        CurrentRouteOptions[0].Title += TEXT(" · 金币×1.2");
    }
    const bool bOfferShopDetour = bBal ? ZMBal01::OfferShop(PendingNextRoom,Gold,ActiveRunDiscountMultiplier)
        : (PendingNextRoom % 3 == 1 && Gold >= 25);
    if (bOfferShopDetour)
    {
        OptB.RoomKind = EZMRogueRoomKind::Standard;
        OptB.bEnterShopFirst = true;
        OptB.Title = bBal ? FString::Printf(TEXT("整备营地（%d金）→ 第 %d 房"), ZMBal01::Fee(CurrentRoom,ActiveRunDiscountMultiplier),PendingNextRoom)
            : FString::Printf(TEXT("整备营地 → 第 %d 房"), PendingNextRoom);
        OptB.Subtitle = TEXT("先进入晶核整备商店消费金币补给与升星，再战下一房");
        OptB.RewardTag = bBal ? FString::Printf(TEXT("入店 %d 金 · 可选补给"), ZMBal01::Fee(CurrentRoom,ActiveRunDiscountMultiplier))
            : FString(TEXT("★ 整备商店 · 立即强化"));
    }
    else
    {
        OptB.RoomKind = EZMRogueRoomKind::Elite;
        OptB.bEnterShopFirst = false;
        OptB.Title = FString::Printf(TEXT("第 %d 房 · 精英晶阵"), PendingNextRoom);
        OptB.Subtitle = TEXT("高血量双魔像 + 双吐手精锐阵型，风险高但战利品极丰厚");
        OptB.RewardTag = bBal ? TEXT("金币 ×1.45 · 稀有/进化高概率") : TEXT("金币 ×2.0 · 稀有/进化高概率");
        if (bBal) OptB.Title += TEXT(" · 金币×1.45");
    }
    CurrentRouteOptions.Add(OptB);

    if (ActiveRoom())
    {
        PrepareExits();
        return;
    }
    RunState = EZMRogueRunState::RouteChoice;
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::DraftOpen, 0.96f, 0.9f);
    SetCombatPaused(true);
}

bool AZMRogueGameMode::SelectRouteOption(int32 OptionIndex)
{
    if (!CurrentRouteOptions.IsValidIndex(OptionIndex)) return false;
    if (ActiveRoom())
    {
        if (RunState != EZMRogueRunState::RoomTransition || LockedOption != OptionIndex) return false;
    }
    else if (RunState != EZMRogueRunState::RouteChoice) return false;

    const FZMRogueRouteOption Chosen = CurrentRouteOptions[OptionIndex];
    const bool bBalDetour = Chosen.bEnterShopFirst && IsBal01ActiveForRoom(PendingNextRoom);
    const int32 Fee = bBalDetour ? ZMBal01::Fee(CurrentRoom,ActiveRunDiscountMultiplier) : 0;
    if (bBalDetour && !ZMBal01::OfferShop(PendingNextRoom,Gold,ActiveRunDiscountMultiplier)) return false;
    if (!ActiveRoom() || (Chosen.bEnterShopFirst && !bBalDetour)) CurrentRouteOptions.Reset();
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::DraftSelect, 1.0f, 0.95f);

    if (Chosen.bEnterShopFirst)
    {
        OpenShopModal(PendingNextRoom, Chosen.RoomKind, true);
        if (bBalDetour)
        {
            if (RunState != EZMRogueRunState::Shop) return false;
            Gold -= Fee;
            CurrentRouteOptions.Reset();
            UE_LOG(LogTemp, Display, TEXT("BAL01 detour fee=%d wallet=%d"), Fee,Gold);
        }
        return true;
    }

    if (ActiveRoom()) return EnterPendingRoom(Chosen.RoomKind);
    CurrentRoom = PendingNextRoom;
    CurrentRoomKind = Chosen.RoomKind;
    RunState = EZMRogueRunState::Combat;
    SetCombatPaused(false);
    SpawnRoomWave(CurrentRoom);
    return true;
}

void AZMRogueGameMode::OpenShopModal(int32 TargetNextRoom, EZMRogueRoomKind TargetNextKind, bool bAdvanceOnLeave)
{
    if (ActiveRoom() && bAdvanceOnLeave && (TargetNextRoom != CurrentRoom + 1 ||
        (RunState != EZMRogueRunState::RoomTransition && RunState != EZMRogueRunState::Drafting) ||
        !CurrentDraftChoices.IsEmpty() || GetAliveEnemyCount() || !PendingWaveBatches.IsEmpty())) return;
    PendingNextRoom = FMath::Max(1, TargetNextRoom);
    PendingNextRoomKind = TargetNextKind;
    bShopAdvanceOnLeave = bAdvanceOnLeave;
    ShopRerollsUsed = 0;
    BuildShopOffers();

    RunState = EZMRogueRunState::Shop;
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::DraftOpen, 1.05f, 1.0f);
    SetCombatPaused(true);
}

void AZMRogueGameMode::BuildShopOffers()
{
    CurrentShopOffers.Reset();

    const bool bBal = IsBal01ActiveForRoom(CurrentRoom);
    const float Discount = ActiveRunDiscountMultiplier;
    const float R = static_cast<float>(FMath::Max(0, CurrentRoom - 1));
    const float RoomScale = 1.f + R * 0.08f + R * R * 0.004f;
    auto Price = [Discount, RoomScale, bBal, this](float Base) { return bBal ? ZMBal01::Price(Base,CurrentRoom,Discount) : FMath::Max(8, FMath::RoundToInt(Base * RoomScale * Discount)); };

    // Offer 1: Heal & Shield Supply (locked kind)
    {
        FZMRogueShopOffer O;
        O.Kind = EZMRogueShopItemKind::HealAndShield;
        O.Title = TEXT("龙泉凝胶修复");
        O.Description = TEXT("立即回复 45% 最大生命，并补充 28 点凝胶护盾");
        O.Tag = TEXT("续航补给");
        O.Cost = Price(bBal ? 22.f : 16.f);
        CurrentShopOffers.Add(O);
    }

    // Offer 2: Featured Archetype Card (dedicated 70% Primary / 20% Universal / 10% Cross strategy + full curse disclosure)
    FName Offer2CardId = NAME_None;
    {
        AZMPlayerCharacter* Player = GetSlimePlayer();
        const ESlimeMimicCore ActiveCore = (Player && Player->GetCombatSystem())
            ? Player->GetCombatSystem()->MimicCore : ESlimeMimicCore::PureFluid;
        if (TOptional<FZMRogueDraftChoice> Rolled = FZMRogueUpgradeCatalog::RollShopCard(
            CurrentRoom, OwnedUpgrades, ActiveCore, Rng, PrimaryArchetype, OpeningResonanceId,
            Player && Player->GetCombatSystem() ? &Player->GetCombatSystem()->BuildStats : nullptr))
        {
            const FZMRogueUpgradeDef& Def = Rolled->Def;
            Offer2CardId = Def.Id;
            FZMRogueShopOffer O;
            O.Kind = EZMRogueShopItemKind::UpgradeCard;
            O.UpgradeId = Def.Id;
            O.Title = Def.Name;
            O.Description = Def.ShortDesc;
            O.NegDescription = Def.ShortNegDesc;
            O.bIsCurse = Def.bIsCurse;
            O.Tag = Def.bIsEvolution ? TEXT("✦ 进化直购") : (Def.bIsCurse ? TEXT("✦ 排异晶核") : TEXT("流派精选"));
            O.Cost = Price(bBal ? (Def.bIsEvolution ? 50.f : (Def.Tier == EZMRogueUpgradeTier::Rare ? 36.f : 28.f)) : (Def.bIsEvolution ? 44.f : (Def.Tier == EZMRogueUpgradeTier::Rare ? 30.f : 24.f)));
            CurrentShopOffers.Add(O);
        }
    }

    // Offer 3: Upgrade an existing non-curse owned card (+1 stack, excluding Offer 2 to prevent duplicates) OR locked VolumeInfusion
    {
        TArray<FName> UpgradableIds;
        const auto* P = GetSlimePlayer();
        const auto* Stats = P && P->GetCombatSystem() ? &P->GetCombatSystem()->BuildStats : nullptr;
        for (const FZMRogueOwnedUpgrade& Own : OwnedUpgrades)
        {
            if (Own.bIsCurse || Own.Id == Offer2CardId) continue;
            if (const FZMRogueUpgradeDef* Def = FZMRogueUpgradeCatalog::FindById(Own.Id))
            {
                if (!Def->bIsOpeningResonance && FZMRogueUpgradeCatalog::CanApplyUpgrade(Own.Id, OwnedUpgrades, Stats))
                {
                    UpgradableIds.Add(Own.Id);
                }
            }
        }
        FZMRogueShopOffer O;
        if (!UpgradableIds.IsEmpty())
        {
            const FName PickId = UpgradableIds[Rng.RandRange(0, UpgradableIds.Num() - 1)];
            const FZMRogueUpgradeDef* Def = FZMRogueUpgradeCatalog::FindById(PickId);
            O.Kind = EZMRogueShopItemKind::UpgradeOwned;
            O.UpgradeId = PickId;
            O.Title = FString::Printf(TEXT("共鸣升星：%s"), Def ? *Def->Name : TEXT("词条"));
            if (Def && bBal)
            {
                int32 OwnedLayers = 0;
                for (const auto& Own : OwnedUpgrades) if (Own.Id == PickId) { OwnedLayers = Own.Stacks; break; }
                O.Description = FString::Printf(TEXT("直接叠加 +1 层（%s）"), *FZMRogueUpgradeCatalog::DescribeForBal01(*Def, OwnedLayers).ShortDesc);
            }
            else O.Description = Def ? FString::Printf(TEXT("直接叠加 +1 层（%s）"), *Def->ShortDesc) : TEXT("提升已持有词条 +1 层");
            O.Tag = TEXT("词条升星");
            O.Cost = Price(bBal ? 40.f : 32.f);
        }
        else
        {
            O.Kind = EZMRogueShopItemKind::VolumeInfusion;
            O.UpgradeId = NAME_None;
            O.Title = TEXT("浓缩龙血晶核");
            O.Description = TEXT("永久基础体积 +0.35（同步提升成长移速与体型伤害）");
            O.Tag = TEXT("体积成长");
            O.Cost = Price(bBal ? 34.f : 26.f);
        }
        CurrentShopOffers.Add(O);
    }

    // Offer 4: Locked at generation time as either PurifyCurse OR FortifyVitality (never mutates mid-shop)
    {
        AZMPlayerCharacter* Player = GetSlimePlayer();
        const bool bHasPenalty = Player && Player->GetCombatSystem() && Player->GetCombatSystem()->BuildStats.DamageTakenMultiplier > 1.01f;
        FZMRogueShopOffer O;
        if (bHasPenalty)
        {
            O.Kind = EZMRogueShopItemKind::PurifyCurse;
            O.Title = TEXT("排异稳定剂");
            O.Description = TEXT("净化排异负面：承伤倍率 -15%（最低 100%），并回复 25 生命");
            O.Tag = TEXT("排异净化");
            O.Cost = Price(bBal ? 36.f : 28.f);
        }
        else
        {
            O.Kind = EZMRogueShopItemKind::FortifyVitality;
            O.Title = TEXT("晶壳壁垒强化");
            O.Description = TEXT("永久最大生命 +20，并立即获得满额凝胶护盾");
            O.Tag = TEXT("Boss 备战");
            O.Cost = Price(bBal ? 34.f : 26.f);
        }
        CurrentShopOffers.Add(O);
    }
}

bool AZMRogueGameMode::CanPurchaseShopOffer(int32 OfferIndex) const
{
    if (RunState != EZMRogueRunState::Shop || !CurrentShopOffers.IsValidIndex(OfferIndex)) return false;
    const FZMRogueShopOffer& Offer = CurrentShopOffers[OfferIndex];
    if (Offer.bPurchased || Gold < Offer.Cost) return false;
    if (Offer.Kind == EZMRogueShopItemKind::UpgradeCard || Offer.Kind == EZMRogueShopItemKind::UpgradeOwned)
    {
        const auto* P=GetSlimePlayer();
        return FZMRogueUpgradeCatalog::CanApplyUpgrade(Offer.UpgradeId, OwnedUpgrades, P && P->GetCombatSystem() ? &P->GetCombatSystem()->BuildStats : nullptr);
    }
    return true;
}

bool AZMRogueGameMode::PurchaseShopOffer(int32 OfferIndex)
{
    if (!CanPurchaseShopOffer(OfferIndex)) return false;
    FZMRogueShopOffer& Offer = CurrentShopOffers[OfferIndex];

    AZMPlayerCharacter* Player = GetSlimePlayer();
    USlimeCombatComponent* Combat = Player ? Player->GetCombatSystem() : nullptr;
    if (!IsValid(Player)) return false;

    // Atomic validate & apply BEFORE deducting gold (never deducts if application fails or hits MaxStacks).
    bool bApplied = false;
    switch (Offer.Kind)
    {
    case EZMRogueShopItemKind::HealAndShield:
        Player->HealPlayer(FMath::RoundToFloat(Player->GetMaxHealth() * 0.45f));
        Player->AddShield(28.f);
        bApplied = true;
        break;
    case EZMRogueShopItemKind::UpgradeCard:
    case EZMRogueShopItemKind::UpgradeOwned:
        if (Combat)
        {
            bApplied = FZMRogueUpgradeCatalog::ApplyUpgrade(Offer.UpgradeId, Combat->BuildStats, Player, OwnedUpgrades);
        }
        break;
    case EZMRogueShopItemKind::VolumeInfusion:
        if (Player->GetSlimeVolumeControl())
        {
            Player->GetSlimeVolumeControl()->AddPermanentVolume(0.35f);
            bApplied = true;
        }
        break;
    case EZMRogueShopItemKind::PurifyCurse:
        if (Combat)
        {
            Combat->BuildStats.DamageTakenMultiplier = FMath::Max(1.0f, Combat->BuildStats.DamageTakenMultiplier - 0.15f);
            Player->HealPlayer(25.f);
            bApplied = true;
        }
        break;
    case EZMRogueShopItemKind::FortifyVitality:
        if (Combat)
        {
            Combat->BuildStats.BonusMaxHealth += 20.f;
            Player->SyncHealthBounds();
            Player->HealPlayer(20.f);
            Player->AddShield(Player->GetMaxShield());
            bApplied = true;
        }
        break;
    }

    if (!bApplied) return false;

    Gold -= Offer.Cost;
    Offer.bPurchased = true;
    if (bBal01Sandbox)
        UE_LOG(LogTemp, Display, TEXT("BAL01 buy room=%d kind=%d id=%s cost=%d wallet=%d"),CurrentRoom,static_cast<int32>(Offer.Kind),*Offer.UpgradeId.ToString(),Offer.Cost,Gold);
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::DraftSelect, 1.08f, 1.0f);
    PushFloatingText(Player->GetActorLocation() + FVector(0.0, 0.0, 105.0),
        FString::Printf(TEXT("购得: %s"), *Offer.Title), FLinearColor(0.99f, 0.88f, 0.32f), 1.22f);
    return true;
}

bool AZMRogueGameMode::RerollShopOffers()
{
    if (RunState != EZMRogueRunState::Shop) return false;
    if (ShopRerollsUsed >= MaxShopRerolls) return false;
    const int32 Cost = GetShopRerollCost();
    if (Gold < Cost) return false;

    Gold -= Cost;
    ShopRerollsUsed += 1;
    if (bBal01Sandbox) UE_LOG(LogTemp, Display, TEXT("BAL01 shop_reroll room=%d cost=%d wallet=%d"),CurrentRoom,Cost,Gold);
    BuildShopOffers();
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::DraftOpen, 1.08f, 0.9f);
    return true;
}

void AZMRogueGameMode::LeaveShop()
{
    if (RunState != EZMRogueRunState::Shop) return;
    CurrentShopOffers.Reset();
    RunState = EZMRogueRunState::Combat;
    SetCombatPaused(false);
    if (bShopAdvanceOnLeave)
    {
        if (ActiveRoom())
        {
            if (IsBossRoom(PendingNextRoom))
            {
                FZMRogueRouteOption Boss;
                Boss.RoomKind = EZMRogueRoomKind::Boss;
                Boss.Title = FString::Printf(TEXT("第 %d 房 · Boss"), PendingNextRoom);
                Boss.RewardTag = TEXT("首领战");
                CurrentRouteOptions = {Boss};
                PrepareExits();
            }
            else
            {
                // The physical choice was already consumed before the optional shop.
                RunState = EZMRogueRunState::RoomTransition;
                if (!EnterPendingRoom(PendingNextRoomKind))
                {
                    FZMRogueRouteOption Retry;
                    Retry.RoomKind = PendingNextRoomKind;
                    Retry.Title = TEXT("重试已选路线");
                    CurrentRouteOptions = {Retry};
                    PrepareExits();
                }
            }
            return;
        }
        CurrentRoom = PendingNextRoom;
        CurrentRoomKind = PendingNextRoomKind;
        SpawnRoomWave(CurrentRoom);
    }
}

void AZMRogueGameMode::TriggerTestShop()
{
    if (bBal01Sandbox) return;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (Lab.bActive) ExitLabToRunState();
    bRunTaintedByDevTools = true;
    if (RunState == EZMRogueRunState::Combat || RunState == EZMRogueRunState::RoomClearDelay)
    {
        OpenShopModal(CurrentRoom, CurrentRoomKind, false);
    }
#endif
}

void AZMRogueGameMode::OpenVictoryModal()
{
    CollectAllGroundCoins();
    CommitRunProgressToMeta(true);
    RunState = EZMRogueRunState::Victory;
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::BossKill, 1.05f, 1.0f);
    SetCombatPaused(true);
}

void AZMRogueGameMode::ContinueEndlessMode()
{
    if (RunState != EZMRogueRunState::Victory) return;
    OpenDraftModal(true);
    // The physical-room draft guard may reject an uncleared room. Commit
    // endless mode only after the normal draft transition actually succeeded.
    if (RunState == EZMRogueRunState::Drafting)
        bEndlessMode = true;
}

bool AZMRogueGameMode::RerollDraftChoices()
{
    if (RunState != EZMRogueRunState::Drafting) return false;
    if (DraftRerollsUsed >= MaxDraftRerolls) return false;

    const int32 Cost = GetRerollCost();
    if (Gold < Cost) return false;

    Gold -= Cost;
    DraftRerollsUsed += 1;
    if (bBal01Sandbox) UE_LOG(LogTemp, Display, TEXT("BAL01 draft_reroll room=%d cost=%d wallet=%d"),CurrentRoom,Cost,Gold);

    AZMPlayerCharacter* Player = GetSlimePlayer();
    const ESlimeMimicCore ActiveCore = (Player && Player->GetCombatSystem())
        ? Player->GetCombatSystem()->MimicCore
        : ESlimeMimicCore::PureFluid;

    const bool bIsBossReward = IsHighTierDraftReward();
    CurrentDraftChoices = FZMRogueUpgradeCatalog::RollDraftChoices(
        3, CurrentRoom, bIsBossReward, bCurrentDraftIsRoomClear, OwnedUpgrades, ActiveCore, Rng, PrimaryArchetype, OpeningResonanceId,
        Player && Player->GetCombatSystem() ? &Player->GetCombatSystem()->BuildStats : nullptr);
    return true;
}

void AZMRogueGameMode::TriggerTestDraft()
{
    if (bBal01Sandbox) return;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    // Draft rewards belong to an ordinary run, never overwrite a lab preset.
    if (Lab.bActive) ExitLabToRunState();
    bRunTaintedByDevTools = true;
    if (RunState == EZMRogueRunState::Combat || RunState == EZMRogueRunState::RoomClearDelay)
    {
        OpenDraftModal(false);
    }
#endif
}

void AZMRogueGameMode::OpenSummaryModal(bool bManualMode)
{
    AZMPlayerCharacter* Player = GetSlimePlayer();
    const bool bDead = Player && Player->IsDead();
    bSummaryManualMode = bManualMode && !bDead;
    if (!bSummaryManualMode)
    {
        CommitRunProgressToMeta(false);
    }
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
    FinishBal02Room(TEXT("death"));
    if (AZMPlayerCharacter* Player = GetSlimePlayer())
    {
        PushFloatingText(Player->GetActorLocation() + FVector(0.0, 0.0, 100.0), TEXT("凝胶溃散!"), FLinearColor(0.98f, 0.44f, 0.52f), 1.45f);
    }
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (Lab.bActive) Lab.Stats.Finish(GetWorld()->GetTimeSeconds());
#endif
    RunState = EZMRogueRunState::DeathDelay;
    DeathDelayRemaining = 0.55f;
}

void AZMRogueGameMode::HandleSlimeDamageDealt(AActor* Target, FVector HitLocation, float AppliedDamage, bool bIsCrit, bool bIsRecall, bool bTriggeredShred)
{
    ShowDamage(Target, HitLocation, AppliedDamage, bIsCrit, bIsRecall, bTriggeredShred);
}

void AZMRogueGameMode::ShowDamage(FZMCombatTarget Target, FVector HitLocation, float AppliedDamage, bool bIsCrit, bool bIsRecall, bool bTriggeredShred)
{
    // Coalesce simultaneous split shots and multi-blob recalls per victim.
    // Keep the first timestamp so continuous fire cannot pin a label forever.
    FZMRogueFloatingText* Entry = nullptr;
    if (Target.IsPool() || Target.IsValid())
    {
        for (int32 I = FloatingTexts.Num() - 1; I >= 0; --I)
        {
            auto& Candidate = FloatingTexts[I];
            if (Candidate.Age <= 0.20f && Candidate.bRecall == bIsRecall && Candidate.DamageTarget == Target)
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
    Bal02Cast(ZMBal02::Source::Recall,0);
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
    VacuumDevourCores();
}

void AZMRogueGameMode::VacuumDevourCores()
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
    if (bBal01Refused) return;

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

    const bool bPaused = UGameplayStatics::IsGamePaused(this);
    const float TimeSec = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.f;

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (Lab.bActive)
    {
        // A finished test stays on screen until explicitly replayed or exited.
        if (RunState == EZMRogueRunState::Combat && !bPaused)
        {
            const auto* Player = GetSlimePlayer();
            const auto* Combat = Player ? Player->GetCombatSystem() : nullptr;
            Lab.SampleCPU();
            if (Crowd.Num() || Crowd.Pending() || Crowd.DeathGhostCount() > 0)
            {
                FZMLabTickScope Scope(&Lab);
                Crowd.Tick(*this, Dt, Lab.bFrozen);
                Crowd.SyncVisuals(*this, TimeSec, bCrowdWpoEnabled);
            }
            if (!Lab.bFrozen && !PendingWaveBatches.IsEmpty() && GetAliveEnemyCount() <= 4)
            {
                const FZMPendingWaveBatch NextBatch = PendingWaveBatches[0];
                PendingWaveBatches.RemoveAt(0);
                SpawnWaveBatch(NextBatch);
                Crowd.SyncVisuals(*this, TimeSec, bCrowdWpoEnabled);
            }
            Lab.Stats.SampleFrame(Combat ? Combat->GetFlyingShotCount() : 0);
        }
        else Lab.Stats.PreviousFrame = 0;
        return;
    }
#endif

    if (RunState == EZMRogueRunState::RoomExitReady && !bPaused)
    {
        CheckDoorEntry();
        return;
    }

    // Production DOD Crowd tick & ISM sync (runs in both Editor and Shipping)
    if (!bPaused && (RunState == EZMRogueRunState::Combat || RunState == EZMRogueRunState::RoomClearDelay))
    {
        if (Crowd.Num() || Crowd.Pending() || Crowd.DeathGhostCount() > 0)
        {
            Crowd.Tick(*this, Dt, false);
            Crowd.SyncVisuals(*this, TimeSec, bCrowdWpoEnabled);
        }
    }

    if (RunState == EZMRogueRunState::Combat)
    {
        if (!PendingWaveBatches.IsEmpty() && GetAliveEnemyCount() <= 4)
        {
            const FZMPendingWaveBatch NextBatch = PendingWaveBatches[0];
            PendingWaveBatches.RemoveAt(0);
            SpawnWaveBatch(NextBatch);
            Crowd.SyncVisuals(*this, TimeSec, bCrowdWpoEnabled);
            if (AZMPlayerCharacter* Player = GetSlimePlayer())
            {
                PushFloatingText(Player->GetActorLocation() + FVector(0.0, 0.0, 110.0), TEXT("增援怪潮来袭!"), FLinearColor(1.0f, 0.62f, 0.28f), 1.15f);
            }
        }
        else if (GetAliveEnemyCount() == 0 && PendingWaveBatches.IsEmpty())
        {
            RunState = EZMRogueRunState::RoomClearDelay;
            RoomClearDelayRemaining = 0.75f;
        }
    }
    else if (RunState == EZMRogueRunState::RoomClearDelay)
    {
        if (GetAliveEnemyCount() > 0 || !PendingWaveBatches.IsEmpty())
        {
            RunState = EZMRogueRunState::Combat;
            return;
        }
        RoomClearDelayRemaining -= Dt;
        if (RoomClearDelayRemaining <= 0.f)
        {
            if (CurrentRoom == 15 && bLastClearedWasBoss && !bEndlessMode)
            {
                OpenVictoryModal();
            }
            else
            {
                OpenDraftModal(true);
            }
        }
    }
}

void AZMRogueGameMode::ReportBal01() const
{
    if (!bBal01Sandbox) return;
    const auto* Player = GetSlimePlayer();
    const auto* Combat = Player ? Player->GetCombatSystem() : nullptr;
    UE_LOG(LogTemp, Display, TEXT("BAL01 report variant=%d seed=%d meta=%d active=%d room=%d kind=%d state=%d hp_scale=%.3f damage_scale=%.3f wallet=%d minted=%d expected=%.3f alive=%d pending=%d nutrition=%.3f fire_rate=%.3f HP=%.3f maxHP=%.3f shield=%.3f"),
        bBal01V01,Bal01Seed,bBal01FullMeta,IsBal01ActiveForRoom(CurrentRoom),CurrentRoom,
        static_cast<int32>(CurrentRoomKind),static_cast<int32>(RunState),GetRoomHpScale(CurrentRoom),GetEnemyDamageScale(),Gold,
        Bal01GoldMinted,Bal01GoldExpected,GetAliveEnemyCount(),PendingWaveBatches.Num(),
        Combat ? Combat->GetNutrition() : 0.f,Combat ? Combat->BuildStats.GetEffectiveFireRateMultiplier() : 0.f,
        Player ? Player->GetCurrentHealth():0.f, Player ? Player->GetMaxHealth():0.f, Player ? Player->GetCurrentShield():0.f);
}
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
static FAutoConsoleCommandWithWorldAndArgs GBal01Report(TEXT("zm.Bal01.Report"), TEXT("Read-only BAL01 experiment snapshot"),
    FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>&, UWorld* World)
    {
        if (auto* GM = World ? World->GetAuthGameMode<AZMRogueGameMode>() : nullptr) { GM->ReportBal01(); GM->ReportBal02(TEXT("snapshot")); }
    }));
#endif

void AZMRogueGameMode::BeginBal02Room()
{
    if (!bBal02Observe || !bBal01Sandbox || bBal01Refused || CurrentRoom<1 || CurrentRoom>5) return;
    Bal02Room=ZMBal02::Room{};
    Bal02Source=ZMBal02::Source::Other;
    Bal02StartTime=GetWorld()->GetTimeSeconds();
    Bal02StartKills=RunKills;
    bBal02RoomOpen=true;
    const auto* P=GetSlimePlayer();
    auto* C=P?P->GetCombatSystem():nullptr;
    if (C) C->SetBal02ObservationEnabled(true);
    UE_LOG(LogTemp,Display,TEXT("BAL02 begin variant=%d seed=%d room=%d serial=%u kind=%d form=%d hp=%.3f shield=%.3f nutrition=%.3f volume=%.3f global=%.3f fire=%.3f crit_raw=%.3f critd_raw=%.3f upgrades=%d"),
        bBal01V01,Bal01Seed,CurrentRoom,RoomSerial,static_cast<int32>(CurrentRoomKind),C?static_cast<int32>(C->BuildStats.AttackForm):-1,
        P?P->GetCurrentHealth():0.f,P?P->GetCurrentShield():0.f,C?C->GetNutrition():0.f,C?C->GetBal02ObservationVolume():0.f,C?C->GetGlobalDamageMult():0.f,
        C?C->BuildStats.GetEffectiveFireRateMultiplier():0.f,C?C->BuildStats.CritChance:0.f,C?C->BuildStats.CritDamageMultiplier:0.f,OwnedUpgrades.Num());
}
void AZMRogueGameMode::FinishBal02Room(const TCHAR* Outcome)
{
    if (!IsBal02Recording()) return;
    ReportBal02(Outcome);
    bBal02RoomOpen=false;
    if (auto* P=GetSlimePlayer()) if (auto* C=P->GetCombatSystem()) C->SetBal02ObservationEnabled(false);
}
void AZMRogueGameMode::Bal02Cast(ZMBal02::Source S,int32 N) { if(IsBal02Recording()) Bal02Room.Cast(S,N); }
void AZMRogueGameMode::Bal02Emit(ZMBal02::Source S,int32 N) { if(IsBal02Recording()) Bal02Room.Emit(S,N); }
void AZMRogueGameMode::Bal02Land(ZMBal02::Source S) { if(IsBal02Recording()) Bal02Room.Land(S); }
void AZMRogueGameMode::Bal02Hit(float HP,bool Kill) { if(IsBal02Recording()) Bal02Room.Hit(Bal02Source,HP,Kill); }
void AZMRogueGameMode::Bal02Eat(float HP,float MaxHP) { if(IsBal02Recording()) Bal02Room.Eat(Bal02Source,HP,MaxHP); }
void AZMRogueGameMode::Bal02Spawn(bool Pool,bool Boss,float HP) { if(IsBal02Recording()) Bal02Room.Spawn(Pool,Boss,HP); }
void AZMRogueGameMode::Bal02PlayerTaken(float HP,float Shield) { if(IsBal02Recording()) Bal02Room.Taken(HP,Shield); }
void AZMRogueGameMode::Bal02Heal(float HP) { if(IsBal02Recording()) Bal02Room.Heal(HP); }
void AZMRogueGameMode::Bal02Shield(float HP) { if(IsBal02Recording()) Bal02Room.Shield(HP); }
void AZMRogueGameMode::Bal02Tick(float Dt,float Devour,float Hunt) { if(IsBal02Recording()) Bal02Room.Tick(Dt,Devour,Hunt); }
void AZMRogueGameMode::Bal02AuraBatch() { if(IsBal02Recording()) Bal02Room.AuraBatch(GetWorld()->GetTimeSeconds()-Bal02StartTime); }
void AZMRogueGameMode::Bal02BossEvent(const TCHAR* Event,const AZMRogueEnemy& Enemy,float Incoming)
{
    if (!IsBal02Recording()) return;
    UE_LOG(LogTemp,Display,TEXT("BAL02 boss variant=%d seed=%d room=%d serial=%u event=%s t=%.3f source=%d phase=%d hp=%.3f maxhp=%.3f shield=%.3f incoming=%.3f"),
        bBal01V01,Bal01Seed,CurrentRoom,RoomSerial,Event,GetWorld()->GetTimeSeconds()-Bal02StartTime,
        static_cast<int32>(Bal02Source),Enemy.GetBossPhase(),Enemy.GetCurrentHealth(),Enemy.GetMaxHealth(),Enemy.GetBossShield(),Incoming);
}
void AZMRogueGameMode::Bal02BossFirstHit(const AZMRogueEnemy& Enemy,float Incoming)
{
    if (!IsBal02Recording() || Bal02Room.BossFirstHit) return;
    Bal02Room.BossFirstHit=true;
    Bal02BossEvent(TEXT("first_accepted_hit"),Enemy,Incoming);
}
void AZMRogueGameMode::ReportBal02(const TCHAR* Outcome) const
{
    if (!IsBal02Recording()) return;
    const auto& R=Bal02Room;
    const auto* P=GetSlimePlayer();
    int32 DamageKills=0,Eats=0,Hits=0,Attempts=0,PrimaryCasts=0,PrimaryProjectiles=0,PrimaryLanded=0;
    double DamageHP=0,EatenHP=0;
    for(int32 I=0;I<static_cast<int32>(ZMBal02::Source::Count);++I)
    {
        const auto& C=R.Ch[I];
        DamageKills+=C.DamageKills; Eats+=C.Eats; Hits+=C.PositiveHits; Attempts+=C.TargetAttempts;
        DamageHP+=C.DamageHP; EatenHP+=C.EatenHP;
        if(I==static_cast<int32>(ZMBal02::Source::Barrage) || I==static_cast<int32>(ZMBal02::Source::InkShot))
        { PrimaryCasts+=C.CastEvents; PrimaryProjectiles+=C.Projectiles; PrimaryLanded+=C.LandedProjectiles; }
        if(C.CastEvents||C.Projectiles||C.TargetAttempts||C.Eats)
        UE_LOG(LogTemp,Display,TEXT("BAL02 channel variant=%d seed=%d room=%d serial=%u outcome=%s source=%d casts=%d emitted_projectiles=%d landed_projectiles=%d target_attempts=%d positive_hits=%d damage_hp=%.3f damage_kills=%d eats=%d eaten_hp=%.3f max_eat_fraction=%.4f"),
            bBal01V01,Bal01Seed,CurrentRoom,RoomSerial,Outcome,I,C.CastEvents,C.Projectiles,C.LandedProjectiles,C.TargetAttempts,C.PositiveHits,C.DamageHP,C.DamageKills,C.Eats,C.EatenHP,C.MaxEatFraction);
    }
    UE_LOG(LogTemp,Display,TEXT("BAL02 summary variant=%d seed=%d room=%d serial=%u outcome=%s elapsed_game_s=%.3f pool=%d actors=%d bosses=%d spawn_hp=%.3f boss_hp=%.3f primary_casts=%d primary_projectiles=%d primary_landed=%d target_attempts=%d positive_hits=%d damage_hp=%.3f damage_kills=%d eats=%d eaten_hp=%.3f run_kill_delta=%d alive=%d pending=%d"),
        bBal01V01,Bal01Seed,CurrentRoom,RoomSerial,Outcome,GetWorld()->GetTimeSeconds()-Bal02StartTime,
        R.PoolSpawned,R.ActorSpawned,R.BossSpawned,R.SpawnHP,R.BossHP,PrimaryCasts,PrimaryProjectiles,PrimaryLanded,Attempts,Hits,DamageHP,DamageKills,Eats,EatenHP,RunKills-Bal02StartKills,GetAliveEnemyCount(),PendingWaveBatches.Num());
    UE_LOG(LogTemp,Display,TEXT("BAL02 sustain variant=%d seed=%d room=%d serial=%u outcome=%s player_hits=%d hp_lost=%.3f shield_lost=%.3f heal_hp=%.3f shield_gain=%.3f hp=%.3f shield=%.3f tick_s=%.3f frenzy_s=%.3f hunt_s=%.3f aura_batches=%d aura_max_batch=%d aura_min_gap_s=%.3f"),
        bBal01V01,Bal01Seed,CurrentRoom,RoomSerial,Outcome,R.PlayerHits,R.PlayerHPLost,R.ShieldLost,R.HealHP,R.ShieldGained,
        P?P->GetCurrentHealth():0.f,P?P->GetCurrentShield():0.f,R.TickSeconds,R.DevourFrenzySeconds,R.HuntFrenzySeconds,R.AuraBatches,R.AuraMaxBatch,R.MinAuraGap);
}
