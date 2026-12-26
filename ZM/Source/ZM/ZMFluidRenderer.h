#pragma once

#include "SceneViewExtension.h"
#include "DragonBloodPoolSim.h"
#include "GroundMistSim.h"
#include "InteractionTrail.h"
#include "ZMVolumeSurface.h"

class FTextureRenderTargetResource;

struct FZMFluidFrameData
{
    struct FVolume
    {
        FTextureRHIRef Source, Target;
        FIntVector Dim;
        float Sigma;
        int32 Passes;
        VolumeBlocks::FRequest Blocks;
    };
    struct FPool
    {
        DragonBloodPoolSim::FSimDispatchParams Input;
        TRefCountPtr<FRDGPooledBuffer> Particles;
        int32 Capacity = 0;
        bool bPending = false;
    };

    TMap<uint32, GroundMistSim::FFrame> Mist;
    TMap<uint32, FVolume> Volumes;
    // Extraction destinations must stay at stable addresses until RDG executes.
    TMap<uint32, TUniquePtr<FPool>> Pools;
    InteractionTrail::FFrame Trail;
    FIntPoint PreviousCenter = FIntPoint::ZeroValue;
    int64 LastTrailTick = 0;
};

class FZMFluidViewExtension final : public FWorldSceneViewExtension
{
public:
    FZMFluidViewExtension(const FAutoRegister& Reg, UWorld* World)
        : FWorldSceneViewExtension(Reg, World) {}

    void SubmitMist(uint32 Id, FTextureRenderTargetResource* Target, GroundMistSim::FFrame Frame);
    void SubmitPool(uint32 Id, FTextureRenderTargetResource* Target, DragonBloodPoolSim::FSimDispatchParams Frame, FZMVolumeInput Blocks = {});
    void SubmitVolume(uint32 Id, FTextureRenderTargetResource* Source, FTextureRenderTargetResource* Target,
                    FIntVector Dim, float Sigma, int32 Passes, FZMVolumeInput Blocks);
    void Remove(uint32 Id);
    void SubmitTrail(FTextureRenderTargetResource* Target, InteractionTrail::FFrame Frame);
    void Shutdown();
    virtual void SetupViewFamily(FSceneViewFamily&) override {}
    virtual void SetupView(FSceneViewFamily&, FSceneView&) override {}
    virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}
    virtual void PreRenderViewFamily_RenderThread(FRDGBuilder&, FSceneViewFamily&) override;
    virtual void PreRenderBasePass_RenderThread(FRDGBuilder&, bool) override;

private:
    TSharedRef<FZMFluidViewExtension, ESPMode::ThreadSafe> SelfRef()
    {
        return StaticCastSharedRef<FZMFluidViewExtension>(AsShared());
    }
    void Advance(FRDGBuilder& Graph);
    FZMFluidFrameData Data; // render thread only
    bool bMainFamily = false;
    bool bLate = false;
};
