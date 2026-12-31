#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ZMRogueTypes.h"
#include "ZMRoguePickup.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * Magnetic combat drop: Gold Coin (for draft rerolls) or Evolution Crystal Core (permanent volume + heal).
 */
UCLASS(Blueprintable)
class ZM_API AZMRoguePickup : public AActor
{
    GENERATED_BODY()

public:
    AZMRoguePickup();

    virtual void Tick(float DeltaSeconds) override;

    void InitPickup(EZMRoguePickupKind InKind, float InValue, const FVector& InitialVelocity, float InRadiusCm = 18.f);

    /** Absorbs this pickup immediately (used by Hydro-Lunge slam radius or room-clear coin magnet). */
    void CollectImmediate(class AZMPlayerCharacter* Player, class AZMRogueGameMode* GameMode, bool bSilent = false);

    /** Merges extra value into this pickup (V0.15.4 regional pickup merging to cap actor count in dense waves). */
    void MergeValue(float ExtraValue);
    void MoveUncollectedCore(const FVector& Location);

    EZMRoguePickupKind GetPickupKind() const { return Kind; }
    float GetPickupValue() const { return Value; }
    bool IsCollected() const { return bCollected; }

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Pickup")
    TObjectPtr<UStaticMeshComponent> VisualMesh;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> VisualMID;

private:
    EZMRoguePickupKind Kind = EZMRoguePickupKind::Coin;
    float Value = 2.f;
    float RadiusCm = 18.f;
    FVector HorizontalVelocity = FVector::ZeroVector;
    float Age = 0.f;
    float SpinSeed = 0.f;
    float BaseZ = 0.f;
    bool bCollected = false;
};
