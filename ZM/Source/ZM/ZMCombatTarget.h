#pragma once

#include "CoreMinimal.h"

class AZMRogueGameMode;
struct FZMCrawler;

// Actor identity uses the engine's weak serial. A pooled target instead retains
// the owning world through its game mode, a stable slot and a per-spawn serial.
struct FZMCombatTarget
{
    FZMCombatTarget() = default;
    FZMCombatTarget(AActor* Actor);
    FZMCombatTarget(AZMRogueGameMode& GM, int32 Index, uint64 SpawnSerial);
    bool IsPool() const { return Slot != INDEX_NONE; }
    AActor* Actor() const;
    AZMRogueGameMode* Arena() const;
    FZMCrawler* Resolve() const;
    FVector Position() const;
    bool IsValid() const;
    bool IsStale() const;
    void Reset() { *this = FZMCombatTarget(); }
    explicit operator bool() const { return IsValid(); }
    bool operator==(const FZMCombatTarget& B) const
    {
        return Owner.HasSameIndexAndSerialNumber(B.Owner) && Slot == B.Slot && Serial == B.Serial;
    }
    friend uint32 GetTypeHash(const FZMCombatTarget& Key)
    {
        return HashCombineFast(GetTypeHash(Key.Owner), HashCombineFast(GetTypeHash(Key.Slot), GetTypeHash(Key.Serial)));
    }

private:
    friend class FZMCrowd;
    TWeakObjectPtr<AActor> Owner;
    int32 Slot = INDEX_NONE;
    uint64 Serial = 0;
};

struct FZMCombatHit
{
    FZMCombatTarget Target;
    FVector ImpactPoint = FVector::ZeroVector;
    FVector ImpactNormal = FVector::ZeroVector;
    float Time = 1.f;
    bool bStartPenetrating = false;
};
