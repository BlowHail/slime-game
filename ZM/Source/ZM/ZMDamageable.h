#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "SlimeBuildStats.h"
#include "ZMDamageable.generated.h"

UINTERFACE(MinimalAPI, Blueprintable)
class UZMDamageable : public UInterface
{
    GENERATED_BODY()
};

/**
 * Combat contract implemented by enemies and destructibles so Plan A slime combat
 * (viscous globs, puddle coating, violent recall shred, and devour) can interact
 * cleanly with both C++ and Blueprint actors.
 */
class ZM_API IZMDamageable
{
    GENERATED_BODY()

public:
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Slime|Combat")
    bool IsTargetAlive() const;

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Slime|Combat")
    float GetTargetRadiusCm() const;

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Slime|Combat")
    float ReceiveSlimeDamage(const FSlimeDamageInfo& DamageInfo);

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Slime|Combat")
    void OnSlimeCoated(int32 NewCoatCount);

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Slime|Combat")
    void OnSlimeCoatRemoved(int32 NewCoatCount);

    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Slime|Combat")
    bool CanBeDevoured(float DevourHpThreshold, bool bCanEatHeavy) const;

    /** Consumes the target via Hydro-Lunge devour; returns the slime volume gained. */
    UFUNCTION(BlueprintNativeEvent, BlueprintCallable, Category="Slime|Combat")
    float ConsumeByDevour(AActor* Devourer);
};
