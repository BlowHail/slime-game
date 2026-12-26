#pragma once
#include "CoreMinimal.h"
#include "RHI.h"
#include "RenderGraphFwd.h"

namespace InteractionTrail
{
    struct FStamp
    {
        FVector2f A, B;
        float ZA, ZB, RadiusA, RadiusB;
        FVector2f Velocity;
        float Strength;
        uint32 Flags;
    };
    static_assert(sizeof(FStamp) == 48);
    static constexpr int32 MaxStamps = 16;

    struct FFrame
    {
        FTextureRHIRef Texture;
        FIntPoint Center = FIntPoint::ZeroValue;
        float Cell = 8.f;
        float BaseZ = 0.f;
        float LayerGap = 24.f;
        int64 Tick = 0;
        bool bReset = false;
        TArray<FStamp, TInlineAllocator<MaxStamps>> Stamps;
    };

    ZMSHADERS_API void Update(FRDGBuilder& Graph, const FFrame& Frame, FIntPoint PreviousCenter, int64 LastTick);
}
