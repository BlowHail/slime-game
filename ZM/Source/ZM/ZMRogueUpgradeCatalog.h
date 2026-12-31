#pragma once

#include "CoreMinimal.h"
#include "SlimeBuildStats.h"
#include "ZMRogueTypes.h"

class AZMPlayerCharacter;

/**
 * Complete V8.0 + V0.16.0 + V0.17.0 Roguelike upgrade catalog:
 * - 8 Opening Core Resonances (4 archetypes x 2 variants, drawn 3-of-4 at run start)
 * - 30 Main Pool Upgrades (22 V8.0 + 8 mechanism cards) + 4 Evolutions + 3 Endless Fallbacks
 * - Archetype weighting (3x primary, 1.5x synergy, pre-Boss evolution guarantee, cross-archetype slot)
 */
class ZM_API FZMRogueUpgradeCatalog
{
public:
    static const TArray<FZMRogueUpgradeDef>& GetOpeningPool();
    static const TArray<FZMRogueUpgradeDef>& GetMainPool();
    static const TArray<FZMRogueUpgradeDef>& GetFallbackPool();
    static const FZMRogueUpgradeDef* FindById(FName UpgradeId);

    static const TCHAR* GetArchetypeDisplayName(EZMRogueArchetype Archetype);

    /** Draws 3 distinct opening core resonances (from 4 archetypes, 1 random variant each, zero curses). */
    static TArray<FZMRogueDraftChoice> RollOpeningResonances(FRandomStream& Rng);

    /** Returns the display name of the first owned upgrade or active mimic core that synergizes with Def. */
    static FString FindSynergySource(
        const FZMRogueUpgradeDef& Def,
        const TArray<FZMRogueOwnedUpgrade>& Owned,
        ESlimeMimicCore ActiveCore);

    /** True if all evolution/card prerequisites are satisfied by Owned upgrades or OpeningId. */
    static bool ArePrerequisitesMet(
        const FZMRogueUpgradeDef& Def,
        const TArray<FZMRogueOwnedUpgrade>& Owned,
        FName OpeningResonanceId);

    /** True if UpgradeId exists and has not reached its MaxStacks cap in Owned. */
    static bool CanApplyUpgrade(
        FName UpgradeId,
        const TArray<FZMRogueOwnedUpgrade>& Owned,
        const FSlimeBuildStats* CurrentStats = nullptr);

    static FZMRogueUpgradeDef DescribeForBal01(const FZMRogueUpgradeDef& Def, int32 ExistingStacks);

    /** Weighted 3-choice roll respecting stack limits, prerequisites, archetype weights, and pre-Boss evolutions. */
    static TArray<FZMRogueDraftChoice> RollDraftChoices(
        int32 Count,
        int32 CurrentRoom,
        bool bIsBossReward,
        bool bIsRoomClear,
        const TArray<FZMRogueOwnedUpgrade>& Owned,
        ESlimeMimicCore ActiveCore,
        FRandomStream& Rng,
        EZMRogueArchetype PrimaryArchetype = EZMRogueArchetype::None,
        FName OpeningResonanceId = NAME_None,
        const FSlimeBuildStats* CurrentStats = nullptr);

    /** Dedicated shop draw: 70% Primary Archetype / 20% Universal / 10% Cross-Archetype with clean fallback. */
    static TOptional<FZMRogueDraftChoice> RollShopCard(
        int32 CurrentRoom,
        const TArray<FZMRogueOwnedUpgrade>& Owned,
        ESlimeMimicCore ActiveCore,
        FRandomStream& Rng,
        EZMRogueArchetype PrimaryArchetype = EZMRogueArchetype::None,
        FName OpeningResonanceId = NAME_None,
        const FSlimeBuildStats* CurrentStats = nullptr);

    /** Applies the selected upgrade or opening resonance to BuildStats and immediate player resources. */
    static bool ApplyUpgrade(
        FName UpgradeId,
        FSlimeBuildStats& Build,
        AZMPlayerCharacter* Player,
        TArray<FZMRogueOwnedUpgrade>& InOutOwned);
};
