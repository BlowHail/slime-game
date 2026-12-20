#pragma once

#include "CoreMinimal.h"
#include "RHI.h"
#include "RenderGraphFwd.h"

class FRDGBuilder;

namespace SlimeFieldBlur
{
    ZMSHADERS_API void DispatchBlur3D(
        FRDGBuilder& GraphBuilder,
        FTextureRHIRef SrcRHI,
        FTextureRHIRef DstRHI,
        FIntVector Dim,
        float SigmaVoxels,
        int32 Passes = 1);

    ZMSHADERS_API void DispatchBlur3D_RDG(
        FRDGBuilder& GraphBuilder,
        FRDGTextureRef SrcRDG,
        FTextureRHIRef DstRHI,
        FIntVector Dim,
        float SigmaVoxels,
        int32 Passes = 1);
}
