#pragma once

#include "CoreMinimal.h"
#include "VolumeBlocks.h"

class FTextureRenderTargetResource;
class UTextureRenderTargetVolume;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMeshComponent;

// A short-lived game-thread binding. Only the queued command resolves RHI.
struct FZMVolumeInput
{
    FTextureRenderTargetResource* Resource = nullptr;
    float Iso = 0.f;
    int32 Mode = 0;
    VolumeBlocks::FRequest Resolve() const;
};

namespace ZMVolumeSurface
{
    // Each component owns its own MID and block maxima. Custom materials
    // keep their original graph. Only the two stock surfaces have a variant.
    FZMVolumeInput Prepare(UStaticMeshComponent* Mesh, UMaterialInterface* Original, UMaterialInterface* Variant,
        TObjectPtr<UMaterialInstanceDynamic>& MID, TObjectPtr<UTextureRenderTargetVolume>& Blocks,
        FIntVector Dim, float Iso, bool bPool, bool bVisible);
}
