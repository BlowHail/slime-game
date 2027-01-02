#pragma once
#include "CoreMinimal.h"

class AZMRogueRoom;
class UWorld;
struct FRandomStream;

namespace ZMFirstZone
{
    void LightCavern(UWorld* World, double FloorZ);
    void DressRoom(AZMRogueRoom& Room, int32 Index, FRandomStream& Random);
}
