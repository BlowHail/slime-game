#include "ZMRogueRoom.h"

#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

AZMRogueRoom::AZMRogueRoom()
{
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("FloorCenter"));
    RootComponent->SetMobility(EComponentMobility::Static);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    auto Block = [this](FName Name, FVector Center, FVector Size, bool bSolid)
    {
        auto* Mesh = CreateDefaultSubobject<UStaticMeshComponent>(Name);
        Mesh->SetupAttachment(RootComponent);
        Mesh->SetMobility(bSolid ? EComponentMobility::Static : EComponentMobility::Movable);
        Mesh->SetStaticMesh(Cube.Object);
        Mesh->SetRelativeLocation(Center);
        Mesh->SetRelativeScale3D(Size / 100.);
        Mesh->SetCollisionProfileName(bSolid ? TEXT("BlockAll") : TEXT("NoCollision"));
        Mesh->SetCanEverAffectNavigation(false);
        return Mesh;
    };

    // Continuous outer collision stops overshoot even while a gate is open.
    Block(TEXT("North"), {HalfX+24,0,70}, {40,2*HalfY+80,160}, true);
    // Keep the full collision wall, but don't occlude the pawn on the camera side.
    auto* South = Block(TEXT("South"), {-HalfX-24,0,70}, {40,2*HalfY+80,160}, true);
    South->SetHiddenInGame(true);
    South->SetCastShadow(false);
    Block(TEXT("SouthTrim"), {-HalfX-24,0,5}, {40,2*HalfY+80,30}, false);
    Block(TEXT("West"), {0,-HalfY-24,70}, {2*HalfX+8,40,160}, true);
    Block(TEXT("East"), {0,HalfY+24,70}, {2*HalfX+8,40,160}, true);
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const FString Name = Side ? TEXT("Right") : TEXT("Left");
        const double Y = Side ? 300 : -300;
        GatePosts[2*Side] = Block(*(Name+TEXT("PostA")), {925,Y-132,108}, {62,26,216}, true);
        GatePosts[2*Side+1] = Block(*(Name+TEXT("PostB")), {925,Y+132,108}, {62,26,216}, true);
        Block(*(Name+TEXT("Lintel")), {925,Y,218}, {62,290,24}, true);
        Gates[Side] = Block(*(Name+TEXT("Gate")), {918,Y,100}, {34,238,200}, false);
        Thresholds[Side] = CreateDefaultSubobject<UBoxComponent>(*(Name+TEXT("Threshold")));
        Thresholds[Side]->SetupAttachment(RootComponent);
        Thresholds[Side]->SetMobility(EComponentMobility::Static);
        Thresholds[Side]->SetRelativeLocation({864,Y,105});
        Thresholds[Side]->InitBoxExtent({88,107,125});
        Thresholds[Side]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    }
}

FVector AZMRogueRoom::DoorLocation(int32 Side) const
{
    return Thresholds[Side]->GetComponentLocation();
}

bool AZMRogueRoom::IsNearGate(const FVector& Position, float Radius) const
{
    // The solid posts extend beyond the gate slab, so their outer faces
    // can trap the pawn even when it is outside the original gate radius.
    const auto IsNearSolid = [&](const UStaticMeshComponent* Mesh)
    {
        return IsValid(Mesh) && Mesh->IsQueryCollisionEnabled() &&
            Mesh->Bounds.GetBox().ComputeSquaredDistanceToPoint(Position) <= FMath::Square(Radius);
    };
    for (const auto& Gate : Gates)
        if (IsNearSolid(Gate.Get())) return true;
    for (const auto& Post : GatePosts)
        if (IsNearSolid(Post.Get())) return true;
    return false;
}

void AZMRogueRoom::SetOpenDoors(int32 Count, uint32 Serial, const FVector& PlayerLocation)
{
    OpenCount = FMath::Clamp(Count, 0, 2);
    OpenSerial = Serial;
    for (int32 Side = 0; Side < 2; ++Side)
    {
        const bool bOpen = Side < OpenCount;
        auto* Gate = Gates[Side].Get();
        Gate->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        Gate->SetRelativeLocation(FVector(918, Side ? 300 : -300, bOpen ? -95 : 100));
        if (!bOpen)
        {
            Gate->SetCollisionResponseToAllChannels(ECR_Block);
            Gate->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        }
        if (auto* Mat = Gate->CreateDynamicMaterialInstance(0))
            Mat->SetVectorParameterValue(TEXT("Color"), bOpen ? FLinearColor(.05f,.95f,.62f) : FLinearColor(.8f,.12f,.06f));
        bInside[Side] = Thresholds[Side]->Bounds.GetBox().IsInside(PlayerLocation);
    }
}

// Sample the authoritative pawn once per frame, outside movement/physics callbacks.
// Standing on the threshold when the reward opens must not choose a route.
int32 AZMRogueRoom::PollEntrance(const FVector& PlayerLocation, uint32 Serial)
{
    if (Serial != OpenSerial) return INDEX_NONE;
    for (int32 Side = 0; Side < OpenCount; ++Side)
    {
        const bool bNow = Thresholds[Side]->Bounds.GetBox().IsInside(PlayerLocation);
        const bool bEntered = bNow && !bInside[Side];
        bInside[Side] = bNow;
        if (bEntered) return Side;
    }
    return INDEX_NONE;
}
