#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"
#include "ZMRogueTypes.h"
#include "ZMRogueGameMode.generated.h"

class AZMPlayerCharacter;
class AZMRogueEnemy;
class AZMRogueEnemyProjectile;
class AZMRogueHazard;
class AZMRoguePickup;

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

    static constexpr int32 MaxDraftRerolls = 5;

    // --- Run Actions ---
    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void StartNewRun();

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
    void OpenSummaryModal(bool bManualMode);

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void CloseSummaryModal();

    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void CycleMimicCore();

    /** Jumps directly to a specific room number (handy for testing Boss rooms 5 / 10 / 15). */
    UFUNCTION(BlueprintCallable, Category="Rogue|Run")
    void JumpToRoom(int32 RoomNumber);

    // --- Spawning & Combat Callbacks ---
    AZMRogueEnemy* SpawnEnemy(EZMRogueEnemyType Type, const FVector& WorldPos, float HpScale, AZMRogueEnemy* OwnerBoss = nullptr);
    AZMRogueEnemyProjectile* SpawnEnemyProjectile(const FVector& Origin, const FVector& Dir, float SpeedCmPerSec, float Damage, float RadiusCm = 22.f);
    AZMRogueHazard* SpawnBossHazard(EZMRogueHazardKind Kind, const FVector& Origin, float RadiusCm, float Damage, float TelegraphSec, float ActiveSec, float ExtraParam = 0.f);
    void SpawnCoinDrops(const FVector& Origin, EZMRogueEnemyType EnemyType, bool bIsBoss);
    void SpawnCoreDrop(const FVector& Origin, float VolumeValue, float RadiusCm = 20.f);
    void CollectAllGroundCoins();
    void NotifyEnemyDied(AZMRogueEnemy* Enemy, bool bDevoured);
    void AddGold(int32 Amount, const FVector& PopupPos, bool bShowPopup = true);
    void PushFloatingText(const FVector& WorldPos, const FString& Text, const FLinearColor& Color, float Scale = 1.0f);

    // --- Queries ---
    UFUNCTION(BlueprintPure, Category="Rogue|State")
    EZMRogueRunState GetRunState() const { return RunState; }

    UFUNCTION(BlueprintPure, Category="Rogue|State")
    bool IsInputBlockedByModal() const
    {
        return RunState == EZMRogueRunState::Drafting ||
               RunState == EZMRogueRunState::SummaryPaused ||
               RunState == EZMRogueRunState::Dead;
    }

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
    float GetEnemyDamageScale() const { return FMath::Min(2.4f, 1.0f + static_cast<float>(FMath::Max(0, CurrentRoom - 1)) * 0.075f); }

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

    FVector ClampToArena(const FVector& Pos, float PaddingCm = 40.f) const;
    FVector FindSafeSpawnPosition(float MinDistFromPlayerCm = 380.f) const;
    float GetArenaFloorZ() const { return static_cast<float>(ArenaCenter.Z); }

private:
    EZMRogueRunState RunState = EZMRogueRunState::Combat;
    int32 CurrentRoom = 1;
    int32 RunKills = 0;
    int32 Gold = 0;
    int32 DraftRerollsUsed = 0;
    float BestRecallDamage = 0.f;
    float LastRecallDamage = 0.f;
    float RecallBannerRemaining = 0.f;
    float RoomClearDelayRemaining = 0.f;
    float DeathDelayRemaining = 0.f;
    bool bLastClearedWasBoss = false;
    bool bCurrentDraftIsRoomClear = true;
    bool bSummaryManualMode = false;
    bool bDetailedCards = false;
    bool bRunInitialized = false;
    bool bPlayerDelegatesBound = false;
    FVector PlayerStartLocation = FVector::ZeroVector;
    FRandomStream Rng;

    TArray<FZMRogueOwnedUpgrade> OwnedUpgrades;
    TArray<FZMRogueDraftChoice> CurrentDraftChoices;
    TArray<TWeakObjectPtr<AZMRogueEnemy>> ActiveEnemies;
    TArray<TWeakObjectPtr<AZMRogueEnemyProjectile>> ActiveProjectiles;
    TArray<TWeakObjectPtr<AZMRogueHazard>> ActiveHazards;
    TArray<TWeakObjectPtr<AZMRoguePickup>> ActivePickups;
    TArray<FZMRogueFloatingText> FloatingTexts;

    void TryBindPlayerAndStart();
    void ClearArenaEntities(bool bKeepPickups = false);
    void SpawnRoomWave(int32 RoomNum);
    void SpawnBossForRoom(int32 RoomNum);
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
