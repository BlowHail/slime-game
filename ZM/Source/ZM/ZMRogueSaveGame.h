#pragma once

#include "CoreMinimal.h"
#include "GameFramework/SaveGame.h"
#include "ZMRogueTypes.h"
#include "ZMRogueSaveGame.generated.h"

/**
 * Persistent meta-progression save for Slime Knight Roguelike mode.
 * Includes schema versioning, primary/backup slot isolation, and Dev vs Shipping slot separation.
 */
UCLASS()
class ZM_API UZMRogueSaveGame : public USaveGame
{
    GENERATED_BODY()

public:
    static constexpr int32 CurrentSaveVersion = 1;
    static constexpr int32 DefaultUserIndex = 0;

    static FString GetPrimarySlotName(bool bIsolatedPlaytest = false);
    static FString GetBackupSlotName(bool bIsolatedPlaytest = false);

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 SaveVersion = CurrentSaveVersion;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 BestRoomReached = 1;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 TotalRunsPlayed = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 TotalVictories = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 TotalKillsAllTime = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 BestRecallDamageAllTime = 0;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    TArray<EZMRogueArchetype> ClearedArchetypes;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 LifetimeEssence = 0;

    // Permanent meta-talents purchased with LifetimeEssence (take effect on next run)
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 MetaHealthLevel = 0; // 0..5 (+8 MaxHP per level)

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 MetaGoldLevel = 0; // 0..5 (+12 Starting Gold per level)

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Rogue|Meta")
    int32 MetaDiscountLevel = 0; // 0..3 (-10% Shop & Reroll cost per level)

    static constexpr int32 MaxMetaHealthLevel = 5;
    static constexpr int32 MaxMetaGoldLevel = 5;
    static constexpr int32 MaxMetaDiscountLevel = 3;
    /** V0.20.7 Playable opening Core Forms: BarrageShot (Barrage), InkSplatter (Slide), MawDevour (Devour). */
    static constexpr int32 PlayableCoreFormCount = 3;

    bool IsSchemaCompatible() const { return SaveVersion >= 1 && SaveVersion <= CurrentSaveVersion; }

    /** Counts cleared playable Core Forms (Barrage / Slide(Ink) / Devour) while keeping legacy Recall entries intact. */
    UFUNCTION(BlueprintPure, Category="Rogue|Meta")
    int32 GetClearedCoreFormCount() const
    {
        int32 Count = 0;
        if (ClearedArchetypes.Contains(EZMRogueArchetype::Barrage)) ++Count;
        if (ClearedArchetypes.Contains(EZMRogueArchetype::Slide)) ++Count;
        if (ClearedArchetypes.Contains(EZMRogueArchetype::Devour)) ++Count;
        return Count;
    }

    int32 GetMetaTalentCost(int32 CurrentLevel) const { return 20 + CurrentLevel * 20; }
    float GetShopDiscountMultiplier() const { return FMath::Clamp(1.f - MetaDiscountLevel * 0.10f, 0.65f, 1.f); }
    float GetBonusStartingMaxHealth() const { return static_cast<float>(FMath::Clamp(MetaHealthLevel, 0, MaxMetaHealthLevel)) * 8.f; }
    int32 GetBonusStartingGold() const { return FMath::Clamp(MetaGoldLevel, 0, MaxMetaGoldLevel) * 12; }
};
