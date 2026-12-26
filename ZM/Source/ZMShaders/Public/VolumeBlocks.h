#pragma once
#include "CoreMinimal.h"
#include "RenderGraphFwd.h"
#include "RHI.h"

namespace VolumeBlocks
{
    inline FIntVector Grid(FIntVector Size)
    {
        return FIntVector::DivideAndRoundUp(Size, 8);
    }

    // Modes 1/2/3 use block skipping, bounds, or both respectively.
    struct FRequest
    {
        FTextureRHIRef Texture;
        float Iso = 0.f;
        int32 Mode = 0;
    };

    ZMSHADERS_API void Build(FRDGBuilder& Graph, FRDGTextureRef Density, const FRequest& Request);
}
