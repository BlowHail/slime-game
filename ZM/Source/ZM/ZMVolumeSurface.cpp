#include "ZMVolumeSurface.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/TextureRenderTargetVolume.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "TextureResource.h"

static TAutoConsoleVariable<int32> CVarSlimeVolumeMode(TEXT("zm.Fluid.SlimeMarch"), 2,
    TEXT("Slime first hit: 0 original, 1 skip, 2 bounds, 3 bounds + skip."));
static TAutoConsoleVariable<int32> CVarPoolVolumeMode(TEXT("zm.Fluid.PoolMarch"), 0,
    TEXT("Pool first hit: 0 original, 1 skip, 2 bounds, 3 bounds + skip."));

VolumeBlocks::FRequest FZMVolumeInput::Resolve() const
{
    check(IsInRenderingThread());
    VolumeBlocks::FRequest Result;
    if (Resource)
    {
        Result.Texture = Resource->GetRenderTargetTexture();
        Result.Iso = Iso;
        Result.Mode = Mode;
    }
    return Result;
}

FZMVolumeInput ZMVolumeSurface::Prepare(UStaticMeshComponent* Mesh, UMaterialInterface* Original,
    UMaterialInterface* Variant, TObjectPtr<UMaterialInstanceDynamic>& MID,
    TObjectPtr<UTextureRenderTargetVolume>& Blocks, FIntVector Dim, float Iso, bool bPool, bool bVisible)
{
    FZMVolumeInput Input;
    if (!Mesh || !Original || !MID) return Input;
    int32 Mode = bPool ? CVarPoolVolumeMode.GetValueOnGameThread() : CVarSlimeVolumeMode.GetValueOnGameThread();
    if (!Variant || !bVisible || Mode < 1 || Mode > 3 || !RHIIsTypedUAVStoreSupported(PF_R16F))
        Mode = 0;
    if ((Mode & 2) && !RHIIsTypedUAVLoadSupported(PF_R16F)) Mode &= 1;

    if (Mode)
    {
        const FIntVector N = VolumeBlocks::Grid(Dim);
        if (!Blocks || Blocks->SizeX != N.X || Blocks->SizeY != N.Y || Blocks->SizeZ != N.Z + 1)
        {
            Blocks = NewObject<UTextureRenderTargetVolume>(Mesh);
            Blocks->bSupportsUAV = true;
            Blocks->Filter = TF_Nearest;
            Blocks->Init(N.X, N.Y, N.Z + 1, PF_R16F);
            Blocks->UpdateResourceImmediate(true);
        }
        Input.Resource = Blocks->GameThread_GetRenderTargetResource();
        if (!Input.Resource) Mode = 0;
        Input.Mode = Mode;
        Input.Iso = Iso;
    }
    UMaterialInterface* Parent = Mode ? Variant : Original;
    if (MID->Parent != Parent)
    {
        MID = UMaterialInstanceDynamic::Create(Parent, Mesh);
        Mesh->SetMaterial(0, MID);
        UE_LOG(LogTemp, Display, TEXT("ZM volume %s: %s"), *Mesh->GetOwner()->GetName(), *Parent->GetName());
    }
    if (Mode)
    {
        MID->SetTextureParameterValue(TEXT("ZMBlockMax"), Blocks);
        MID->SetScalarParameterValue(TEXT("ZMVolumeMode"), float(Mode));
    }
    else Blocks = nullptr;
    return Input;
}
