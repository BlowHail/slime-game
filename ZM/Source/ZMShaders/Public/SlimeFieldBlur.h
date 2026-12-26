#pragma once

#include "CoreMinimal.h"
#include "RHI.h"
#include "VolumeBlocks.h"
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
        int32 Passes, const VolumeBlocks::FRequest& Blocks);

    ZMSHADERS_API void DispatchBlur3D_RDG(
        FRDGBuilder& GraphBuilder,
        FRDGTextureRef SrcRDG,
        FTextureRHIRef DstRHI,
        FIntVector Dim,
        float SigmaVoxels,
        int32 Passes, const VolumeBlocks::FRequest& Blocks, bool bPool = false);
}
