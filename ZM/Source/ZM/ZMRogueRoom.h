#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ZMRogueRoom.generated.h"

class UBoxComponent;
class UStaticMeshComponent;

// One fixed, axis-aligned whitebox cell. The actor origin is the floor center.
UCLASS()
class ZM_API AZMRogueRoom : public AActor
{
    GENERATED_BODY()

public:
    AZMRogueRoom();

    UPROPERTY(EditInstanceOnly, Category="Room", meta=(ClampMin="1"))
    int32 RoomIndex = 1;

    static constexpr float HalfX = 950.f;
    static constexpr float HalfY = 680.f;
    FVector FloorCenter() const { return GetActorLocation(); }
    FVector Entry() const { return FloorCenter() + FVector(-550, 0, 99); }
    FVector DoorLocation(int32 Side) const;
    bool IsNearGate(const FVector& Position, float Radius) const;
    void SetOpenDoors(int32 Count, uint32 Serial, const FVector& PlayerLocation);
    int32 PollEntrance(const FVector& PlayerLocation, uint32 Serial);

private:
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Gates[2];
    UPROPERTY() TObjectPtr<UStaticMeshComponent> GatePosts[4];
    UPROPERTY() TObjectPtr<UBoxComponent> Thresholds[2];
    bool bInside[2] = {};
    int32 OpenCount = 0;
    uint32 OpenSerial = 0;
};
