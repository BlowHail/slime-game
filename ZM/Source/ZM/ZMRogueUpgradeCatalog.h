#pragma once

#include "CoreMinimal.h"
#include "SlimeBuildStats.h"
#include "ZMRogueTypes.h"

class AZMPlayerCharacter;

/**
 * Complete V8.0 Roguelike upgrade catalog (22 core upgrades + 3 endless fallbacks;
 * puddle curse omitted per current UE design). Handles weighted draft rolling,
 * synergy detection, stack caps, and stat mutation.
 */
class ZM_API FZMRogueUpgradeCatalog
{
public:
    static const TArray<FZMRogueUpgradeDef>& GetMainPool();
    static const TArray<FZMRogueUpgradeDef>& GetFallbackPool();
    static const FZMRogueUpgradeDef* FindById(FName UpgradeId);

    /** Returns the display name of the first owned upgrade or active mimic core that synergizes with Def. */
    static FString FindSynergySource(
        const FZMRogueUpgradeDef& Def,
        const TArray<FZMRogueOwnedUpgrade>& Owned,
        ESlimeMimicCore ActiveCore);

    /** Weighted 3-choice roll respecting stack limits, curse caps, room progress, and Boss reward bonuses. */
    static TArray<FZMRogueDraftChoice> RollDraftChoices(
        int32 Count,
        int32 CurrentRoom,
        bool bIsBossReward,
        bool bIsRoomClear,
        const TArray<FZMRogueOwnedUpgrade>& Owned,
        ESlimeMimicCore ActiveCore,
        FRandomStream& Rng);

    /** Applies the selected upgrade to BuildStats and immediate player resources (HP/Shield/Volume). */
    static bool ApplyUpgrade(
        FName UpgradeId,
        FSlimeBuildStats& Build,
        AZMPlayerCharacter* Player,
        TArray<FZMRogueOwnedUpgrade>& InOutOwned);
};
