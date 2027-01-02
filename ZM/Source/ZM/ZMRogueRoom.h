#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ZMRogueRoom.generated.h"

class UBoxComponent;
class UStaticMeshComponent;

// Fixed cell or opt-in PLAY01B polygon. The actor origin is the floor center.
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
    FVector Entry() const { return FloorCenter() + EntryOffset; }
    FVector DoorLocation(int32 Side) const;
    bool IsNearGate(const FVector& Position, float Radius) const;
    void SetOpenDoors(int32 Count, uint32 Serial, const FVector& PlayerLocation);
    int32 PollEntrance(const FVector& PlayerLocation, uint32 Serial);

    bool BuildLayout(int32 Index, bool bIncoming, int32 NextLayout, double Bend);
    void SetEntranceOpen(bool bOpen);
    bool HasPassage() const { return NextLayoutIndex != INDEX_NONE; }
    bool HasEntrance() const { return EntranceGate != nullptr; }
    FVector PassagePoint(double Along, double Offset = 0.) const;
    FVector PassageTarget(int32 Side, FVector From) const;
    int32 PassageSide(FVector Position) const;
    double FrontX = 0., RearX = 0., PassageBend = 0.;
    int32 NextLayoutIndex = INDEX_NONE;
    virtual void Tick(float DeltaSeconds) override;
    bool Fits(FVector World, double Radius) const;
    FVector Project(FVector World, double Radius) const;
    bool Navigate(FVector From, FVector Target, double Radius, FVector& Next) const;
    FString LayoutID;
    FVector Extent = FVector(HalfX, HalfY, 0);
    FVector Reward = FVector::ZeroVector;
    TArray<FVector> Anchors;
    int32 Edges[2] = {0,1};
    UPROPERTY() TObjectPtr<class UProceduralMeshComponent> Surface;
private:
    UPROPERTY() TObjectPtr<UStaticMeshComponent> EntranceGate;
    UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Grilles;
    bool bEntranceOpen = false;
    FVector EntryOffset = FVector(-550,0,99);
    FVector Closed[2] = {{918,-300,100},{918,300,100}};
    TArray<FVector> Outline;
    TArray<TArray<FVector>> Islands;
    bool Contains(int32 Side, FVector World) const;
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Lintels[2];
    UPROPERTY() TObjectPtr<UStaticMeshComponent> Gates[2];
    UPROPERTY() TObjectPtr<UStaticMeshComponent> GatePosts[4];
    UPROPERTY() TObjectPtr<UBoxComponent> Thresholds[2];
    bool bInside[2] = {};
    int32 OpenCount = 0;
    uint32 OpenSerial = 0;
};
