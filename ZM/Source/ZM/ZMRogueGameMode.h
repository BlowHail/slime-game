#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ZMRogueTypes.h"
#include "ZMRogueLab.h"
#include "ZMCrowd.h"
#include "ZMBal02Telemetry.h"
#include "ZMBal02Tune.h"
#include "ZMRogueGameMode.generated.h"

class AZMPlayerCharacter;
class AZMRogueEnemy;
class AZMRogueEnemyProjectile;
class AZMRogueHazard;
class AZMRoguePickup;
class AZMRogueRoom;
class UInstancedStaticMeshComponent;
class UMaterialInterface;
class UStaticMesh;
class UZMRogueSaveGame;

struct FZMPendingWaveBatch
{
    int32 Swarmers = 0;
    int32 Spitters = 0;
    int32 Golems = 0;
    float HpScale = 1.f;
    float SwarmerHpScale = 1.f;
};

/**
 * Self-contained single-arena Roguelike GameMode (Route A) porting the web V8.0 loop:
 * Room waves -> Boss every 5 rooms -> Gold & Crystal Core drops -> 3-choice Draft with paid Rerolls ->
 * Run Summary / Death / Revive Current Room / Restart.
 */
UCLASS(Blueprintable)
class ZM_API AZMRogueGameMode : public AGameModeBase
{
    GENERATED_BODY()

public:
    AZMRogueGameMode();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    FZMRogueLab Lab;
    void LabCommand(FName Action, int32 Value = 0);
    FString LabReport() const;
    int32 GetEnemyShotCount() const { return ActiveProjectiles.Num(); }
#endif

    // --- Arena Configuration (cm) ---
    /** If true, auto-centers arena around the player's initial spawn location. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rogue|Arena")
    bool bAutoCenterOnPlayerSpawn = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rogue|Arena")
    FVector ArenaCenter = FVector::ZeroVector;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rogue|Arena", meta=(ClampMin="400", ClampMax="4000", Units="cm"))
    float ArenaHalfExtentX = 950.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rogue|Arena", meta=(ClampMin="400", ClampMax="4000", Units="cm"))
    float ArenaHalfExtentY = 680.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rogue|Arena")
    bool bAutoStartRunOnBeginPlay = true;

    /** Spawns 4 invisible perimeter walls aligned with ArenaHalfExtentX/Y so players stay inside enemy pursuit bounds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rogue|Arena")
    bool bEnableArenaBoundaryWalls = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rogue|Run")
    bool bEnableOpeningDraft = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Rogue|Crowd")
    bool bCrowdWpoEnabled = true;

    static constexpr int32 MaxDraftRerolls = 5;
    static constexpr float PickupMergeRadiusCm = 140.f;
    static constexpr int32 MaxActiveCoinPickups = 40;
    static constexpr int32 MaxActiveCorePickups = 24;

    // --- Run Actions ---
    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void StartNewRun();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void OpenOpeningDraft();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void ReviveCurrentRoom();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void OpenDraftModal(bool bIsRoomClear);

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    bool SelectDraftChoice(int32 ChoiceIndex);

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    bool RerollDraftChoices();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void TriggerTestDraft();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void TriggerTestShop();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void OpenRouteChoiceModal(int32 NextRoomNum);

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    bool SelectRouteOption(int32 OptionIndex);

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void OpenShopModal(int32 TargetNextRoom, EZMRogueRoomKind TargetNextKind, bool bAdvanceOnLeave = true);

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    bool PurchaseShopOffer(int32 OfferIndex);

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    bool RerollShopOffers();

    UFUNCTION(BlueprintPure, Category="Rogue|Run")
    int32 GetShopRerollCost() const;

    UFUNCTION(BlueprintPure, Category="Rogue|Run")
    int32 GetShopRerollsUsed() const { return ShopRerollsUsed; }

    static constexpr int32 MaxShopRerolls = 3;

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void LeaveShop();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void OpenVictoryModal();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void ContinueEndlessMode();

    UFUNCTION(BlueprintCallable, Category="Rogue|Meta")
    bool PurchaseMetaTalent(int32 TalentIndex);

    UFUNCTION(BlueprintCallable, Category="Rogue|Meta")
    bool SaveMetaProgress();

    UFUNCTION(BlueprintPure, Category="Rogue|Meta")
    bool IsMetaSaveReadOnly() const { return MetaSaveState == EMetaSaveState::CorruptedReadOnly; }

    UFUNCTION(BlueprintPure, Category="Rogue|Meta")
    bool IsRunTaintedByDevTools() const { return bRunTaintedByDevTools; }

    UFUNCTION(BlueprintPure, Category="Rogue|Run")
    float GetCurrentRoomGoldMultiplier() const;

    UFUNCTION(BlueprintPure, Category="Rogue|Run")
    bool CanPurchaseShopOffer(int32 OfferIndex) const;

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void OpenSummaryModal(bool bManualMode);

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void CloseSummaryModal();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void CycleMimicCore();

    /** Jumps directly to a specific room number (handy for testing Boss rooms 5 / 10 / 15). */
    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void JumpToRoom(int32 RoomNumber);

    FZMCrowd Crowd;
    float EnemyRandom(float Low, float High);
    FVector ClearSpawn(FVector Pos, float Radius) const;
    void ResolveEnemyDeath(const FVector& Loc, EZMRogueEnemyType Type, bool bIsBoss, bool bDevoured, AZMRogueEnemy* Enemy, float RewardScale = 1.f);
    void VacuumDevourCores();
    void AwardDevourGold(const FVector& Loc, EZMRogueEnemyType Type, float RewardScale = 1.f);
    void ShowDamage(FZMCombatTarget Target, FVector HitLocation, float AppliedDamage, bool bIsCrit, bool bIsRecall, bool bTriggeredShred);
    void SubmitCrowdVisuals(const TArray<FZMCrawler>& Slots, const TArray<int32>& Active, const TArray<FZMDeathGhost>& Ghosts, float TimeSec, bool bUseWpo);
    int32 GetCrowdVisualInstanceCount() const;

    // --- Spawning & Combat Callbacks ---
    AZMRogueEnemy* SpawnEnemy(EZMRogueEnemyType Type, const FVector& WorldPos, float HpScale, AZMRogueEnemy* OwnerBoss = nullptr);
    AZMRogueEnemyProjectile* SpawnEnemyProjectile(const FVector& Origin, const FVector& Dir, float SpeedCmPerSec, float Damage, float RadiusCm = 22.f);
    AZMRogueHazard* SpawnBossHazard(EZMRogueHazardKind Kind, const FVector& Origin, float RadiusCm, float Damage, float TelegraphSec, float ActiveSec, float ExtraParam = 0.f);
    void SpawnCoinDrops(const FVector& Origin, EZMRogueEnemyType EnemyType, bool bIsBoss, float RewardScale = 1.f);
    void SpawnCoreDrop(const FVector& Origin, float VolumeValue, float RadiusCm = 20.f);
    void CollectAllGroundCoins();
    void NotifyEnemyDied(AZMRogueEnemy* Enemy, bool bDevoured);
    void AddGold(int32 Amount, const FVector& PopupPos, bool bShowPopup = true);
    void PushFloatingText(const FVector& WorldPos, const FString& Text, const FLinearColor& Color, float Scale = 1.0f);

    bool IsWalkingToExit() const
    {
        return RunState == EZMRogueRunState::RoomExitReady || RunState == EZMRogueRunState::RoomTransition;
    }
    AZMRogueRoom* ActiveRoom() const;

    // --- Queries ---
    UFUNCTION(BlueprintPure, Category="Rogue|State")
    EZMRogueRunState GetRunState() const { return RunState; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    bool IsInputBlockedByModal() const
    {
        return RunState == EZMRogueRunState::OpeningDraft ||
               RunState == EZMRogueRunState::Drafting ||
               RunState == EZMRogueRunState::RouteChoice ||
               RunState == EZMRogueRunState::Shop ||
               RunState == EZMRogueRunState::Victory ||
               RunState == EZMRogueRunState::SummaryPaused ||
               RunState == EZMRogueRunState::Dead;
    }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    EZMRogueRoomKind GetCurrentRoomKind() const { return CurrentRoomKind; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    bool IsEndlessMode() const { return bEndlessMode; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetPendingNextRoom() const { return PendingNextRoom; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetRunEssenceEarned() const { return LastRunEssenceEarned; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetCommittedRunEssence() const { return CommittedRunEssence; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetCommittedRunKills() const { return CommittedRunKills; }

    UFUNCTION(BlueprintPure, Category="Rogue|Meta")
    UZMRogueSaveGame* GetMetaSave() const { return MetaSave; }

    const TArray<FZMRogueShopOffer>& GetCurrentShopOffers() const { return CurrentShopOffers; }
    const TArray<FZMRogueRouteOption>& GetCurrentRouteOptions() const { return CurrentRouteOptions; }
    static const TCHAR* GetRoomKindDisplayName(EZMRogueRoomKind Kind);

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    EZMRogueArchetype GetPrimaryArchetype() const { return PrimaryArchetype; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    FName GetOpeningResonanceId() const { return OpeningResonanceId; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetPendingWaveEnemyCount() const;

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetActivePickupCount() const { return ActivePickups.Num(); }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetCurrentRoom() const { return CurrentRoom; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    bool IsBossRoom(int32 RoomNum) const { return RoomNum > 0 && (RoomNum % 5 == 0); }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetGold() const { return Gold; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetRunKills() const { return RunKills; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetBestRecallDamage() const { return FMath::RoundToInt(BestRecallDamage); }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetLastRecallDamage() const { return FMath::RoundToInt(LastRecallDamage); }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    bool IsRecallBannerActive() const { return RecallBannerRemaining > 0.f; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetDraftRerollsUsed() const { return DraftRerollsUsed; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetRerollCost() const;

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetAliveEnemyCount() const;

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    int32 GetAliveBossEggCount() const;

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    float GetEnemyDamageScale() const;
    bool IsBal01ActiveForRoom(int32 Room) const;
    bool IsBal01Sandbox() const { return bBal01Sandbox; }
    bool IsBal02Recording() const { return bBal02RoomOpen && bBal02Observe && bBal01Sandbox && CurrentRoom>=1 && CurrentRoom<=5; }
    bool IsBal02TuneActiveForRoom(int32 Room) const
    {
        return ZMBal02Tune::Active(bBal01Sandbox,bBal01V01,bBal02Observe,bBal02TuneRequested,bBal01Refused,Room);
    }
    ZMBal02::Source GetBal02Source() const { return Bal02Source; }
    void SetBal02Source(ZMBal02::Source S) { Bal02Source=S; }
    void Bal02Cast(ZMBal02::Source S,int32 ProjectileCount);
    void Bal02Emit(ZMBal02::Source S,int32 ProjectileCount);
    void Bal02Land(ZMBal02::Source S);
    void Bal02Hit(float RemovedHP,bool bKilled);
    void Bal02Eat(float RemovedHP,float MaxHP);
    void Bal02Spawn(bool bPool,bool bBoss,float MaxHP);
    void Bal02PlayerTaken(float HP,float Shield);
    void Bal02Heal(float HP);
    void Bal02Shield(float HP);
    void Bal02Tick(float Dt,float Devour,float Hunt);
    void Bal02AuraBatch();
    void Bal02BossEvent(const TCHAR* Event,const AZMRogueEnemy& Enemy,float Incoming=0.f);
    void Bal02BossFirstHit(const AZMRogueEnemy& Enemy,float Incoming);
    void ReportBal02(const TCHAR* Outcome) const;
    void FinishBal02Room(const TCHAR* Outcome);
    void ReportBal01() const;

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    float GetRoomHpScale(int32 RoomNum) const;

    AZMRogueEnemy* GetActiveBoss() const;
    AZMPlayerCharacter* GetSlimePlayer() const;
    const TArray<TWeakObjectPtr<AZMRogueHazard>>& GetActiveHazards() const { return ActiveHazards; }
    const TArray<TWeakObjectPtr<AZMRogueEnemy>>& GetActiveEnemies() const { return ActiveEnemies; }
    const TArray<FZMRogueOwnedUpgrade>& GetOwnedUpgrades() const { return OwnedUpgrades; }
    const TArray<FZMRogueDraftChoice>& GetCurrentDraftChoices() const { return CurrentDraftChoices; }
    const TArray<FZMRogueFloatingText>& GetFloatingTexts() const { return FloatingTexts; }

    bool IsDetailedCardsEnabled() const { return bDetailedCards; }
    void SetDetailedCardsEnabled(bool bEnabled) { bDetailedCards = bEnabled; }
    bool IsLastClearedBoss() const { return bLastClearedWasBoss; }
    bool IsSummaryManualMode() const { return bSummaryManualMode; }
    bool IsDraftRoomClear() const { return bCurrentDraftIsRoomClear; }

    UFUNCTION(BlueprintPure, Category="Rogue|Arena")
    bool IsInsideArenaBounds(const FVector& Pos, float PaddingCm = 0.f) const;

    FVector ClampToArena(const FVector& Pos, float PaddingCm = 40.f) const;
    FVector FindSafeSpawnPosition(float MinDistFromPlayerCm = 380.f) const;
    float GetArenaFloorZ() const { return static_cast<float>(ArenaCenter.Z); }

private:
    enum class EMetaSaveState : uint8
    {
        Unloaded,
        Fresh,
        Loaded,
        CorruptedReadOnly
    };

    EZMRogueRunState RunState = EZMRogueRunState::Combat;
    EZMRogueRoomKind CurrentRoomKind = EZMRogueRoomKind::Standard;
    EZMRogueRoomKind PendingNextRoomKind = EZMRogueRoomKind::Standard;
    EZMRogueArchetype PrimaryArchetype = EZMRogueArchetype::None;
    FName OpeningResonanceId = NAME_None;
    int32 CurrentRoom = 1;
    int32 PendingNextRoom = 2;
    int32 RunKills = 0;
    int32 CommittedRunKills = 0;
    int32 CommittedRunEssence = 0;
    int32 Gold = 0;
    // Never serialized; set only by explicit standalone test-map launch.
    bool bBal01Sandbox = false;
    bool bBal02Observe = false;
    bool bBal02TuneRequested = false;
    bool bBal02RoomOpen = false;
    int32 Bal02StartKills = 0;
    double Bal02StartTime = 0.;
    ZMBal02::Source Bal02Source = ZMBal02::Source::Other;
    ZMBal02::Room Bal02Room;
    void BeginBal02Room();
    bool bBal01Refused = false;
    bool bBal01V01 = false;
    bool bBal01FullMeta = false;
    int32 Bal01Seed = 4316;
    double Bal01GoldExpected = 0.0;
    double Bal01GoldOffset = 0.0;
    int32 Bal01GoldMinted = 0;
    int32 Bal01RoomStartGold = 0;
    double Bal01RoomStartTime = 0.;
    int32 AllocateBal01Gold(EZMRogueEnemyType Type, bool bBoss, float RewardScale);
    int32 DraftRerollsUsed = 0;
    int32 ShopRerollsUsed = 0;
    int32 LastRunEssenceEarned = 0;
    float ActiveRunDiscountMultiplier = 1.0f;
    float BestRecallDamage = 0.f;
    float LastRecallDamage = 0.f;
    float RecallBannerRemaining = 0.f;
    float RoomClearDelayRemaining = 0.f;
    float DeathDelayRemaining = 0.f;
    bool bLastClearedWasBoss = false;
    bool bLastClearedWasElite = false;
    bool bCurrentDraftIsRoomClear = true;
    bool bShopAdvanceOnLeave = true;
    bool bEndlessMode = false;
    bool bVictoryRewardCommitted = false;
    bool bRunTaintedByDevTools = false;
    bool bSummaryManualMode = false;
    bool bDetailedCards = false;
    bool bRunInitialized = false;
    bool bPlayerDelegatesBound = false;
    EMetaSaveState MetaSaveState = EMetaSaveState::Unloaded;
    FVector PlayerStartLocation = FVector::ZeroVector;
    FRandomStream Rng;

    bool IsHighTierDraftReward() const { return bCurrentDraftIsRoomClear && (bLastClearedWasBoss || bLastClearedWasElite); }
    void BuildShopOffers();

    TArray<FZMPendingWaveBatch> PendingWaveBatches;
    TArray<FZMRogueOwnedUpgrade> OwnedUpgrades;
    TArray<FZMRogueDraftChoice> CurrentDraftChoices;
    TArray<FZMRogueShopOffer> CurrentShopOffers;
    TArray<FZMRogueRouteOption> CurrentRouteOptions;
    TArray<TWeakObjectPtr<AZMRogueEnemy>> ActiveEnemies;
    TArray<TWeakObjectPtr<AZMRogueEnemyProjectile>> ActiveProjectiles;
    TArray<TWeakObjectPtr<AZMRogueHazard>> ActiveHazards;
    TArray<TWeakObjectPtr<AZMRoguePickup>> ActivePickups;
    TArray<FZMRogueFloatingText> FloatingTexts;

    UPROPERTY(Transient)
    TObjectPtr<UZMRogueSaveGame> MetaSave = nullptr;

    void EnsureMetaSaveLoaded();
    static bool WriteMetaSlots(UZMRogueSaveGame& Save, const FString& PrimarySlot, const FString& BackupSlot, bool bRotate);
    void ApplyMetaTalentsToRun();
    void CommitRunProgressToMeta(bool bVictory);

    UPROPERTY(Transient)
    TObjectPtr<AActor> CrowdVisualHost = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<AActor> ArenaBoundaryHost = nullptr;

    UPROPERTY(Transient)
    TObjectPtr<UInstancedStaticMeshComponent> CrowdISM = nullptr;

    UPROPERTY()
    TObjectPtr<UStaticMesh> CrowdMesh = nullptr;

    UPROPERTY()
    TObjectPtr<UMaterialInterface> CrowdMaterial = nullptr;

    static constexpr int32 CrowdStride = 7;
    TArray<FTransform> CrowdPoses, CrowdPrevious;
    TArray<float> CrowdData;
    bool bSubmittedWpo = false;

    // The logical room number survives cycling through the physical cells.
    UPROPERTY(Transient) TArray<TObjectPtr<AZMRogueRoom>> Rooms;
    uint32 RoomSerial = 0;
    int32 LockedOption = INDEX_NONE;
    void BindRoom(AZMRogueRoom& Room);
    void PrepareExits();
    void CheckDoorEntry();
    bool EnterPendingRoom(EZMRogueRoomKind Kind);
    AZMRogueRoom* Destination() const;

    void EnsureCrowdVisuals();
    void ClearCrowdVisuals();
    void EnsureArenaBoundaryWalls();
    void TryBindPlayerAndStart();
    void ExitLabToRunState();
    void ResetRunState();
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    void StartLabWave();
#endif
    void ClearArenaEntities(bool bKeepPickups = false);
    void SpawnRoomWave(int32 RoomNum);
    void SpawnWaveBatch(const FZMPendingWaveBatch& Batch);
    void SpawnBossForRoom(int32 RoomNum);
    bool TryMergePickup(EZMRoguePickupKind Kind, const FVector& Origin, float ExtraValue);
    void SetCombatPaused(bool bPaused);
    void PruneDeadReferences();

    UFUNCTION()
    void HandlePlayerDamaged(float HealthLost, float ShieldAbsorbed, FVector HitLocation);

    UFUNCTION()
    void HandlePlayerDied();

    UFUNCTION()
    void HandleSlimeDamageDealt(AActor* Target, FVector HitLocation, float AppliedDamage, bool bIsCrit, bool bIsRecall, bool bTriggeredShred);

    UFUNCTION()
    void HandleSlimeRecallStarted(int32 ReadyBlobCount);

    UFUNCTION()
    void HandleSlimeRecallCompleted(int32 RecalledBlobs, float TotalRecallDamage);

    UFUNCTION()
    void HandleSlimeEnemyDevoured(AActor* DevouredActor, float VolumeGained);
};

class FZMBal02SourceScope
{
public:
    FZMBal02SourceScope(AZMRogueGameMode* InGM,ZMBal02::Source S)
        : GM(InGM && InGM->IsBal02Recording() ? InGM : nullptr)
    { if(GM) { Prior=GM->GetBal02Source(); GM->SetBal02Source(S); } }
    ~FZMBal02SourceScope() { if(GM) GM->SetBal02Source(Prior); }
    FZMBal02SourceScope(const FZMBal02SourceScope&)=delete;
    FZMBal02SourceScope& operator=(const FZMBal02SourceScope&)=delete;
private:
    AZMRogueGameMode* GM=nullptr;
    ZMBal02::Source Prior=ZMBal02::Source::Other;
};
