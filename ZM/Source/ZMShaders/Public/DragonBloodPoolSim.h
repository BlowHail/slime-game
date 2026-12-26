#pragma once

#include "CoreMinimal.h"
#include "RHI.h"
#include "VolumeBlocks.h"
#include "RenderGraphResources.h"

class FRDGBuilder;

namespace DragonBloodPoolSim
{
    struct FSimDispatchParams
    {
        FSimDispatchParams() = default;
        FTextureRHIRef OutputDensityRHI;
        VolumeBlocks::FRequest Blocks;
        FIntVector FieldDim = FIntVector(96, 96, 48);
        int32 NumParticles = 1024;
        int32 PoolCount = 880;
        float DeltaTime = 0.016f;
        float ElapsedTime = 0.f;
        float PoolRadius = 336.f;
        float SmoothH = 56.f;
        float RestDensity = 2.4f;
        float PressureStiff = 240.f;
        float Viscosity = 0.35f;
        float SwirlStrength = 1.0f;
        float SplashStrength = 1.0f;
        // xy = vent location, z = crown height, w = radius. Pulse packs
        // burst intensity, seconds since rupture, jet height and seed.
        FVector4f Vents[12];
        FVector4f Pulses[12];
        FVector3f HalfBox = FVector3f(360.f, 360.f, 120.f);
        FVector3f WaterfallCenter = FVector3f(0.f, -17.f, 214.f);
        float WaterfallSpreadX = 38.f;
        FVector4f PlayerLocalPos = FVector4f(0.f, 0.f, 0.f, 0.f);
        FVector4f PlayerLocalVel = FVector4f(0.f, 0.f, 0.f, 0.f);
        float BlurSigma = 1.25f;
        int32 BlurPasses = 1;
        bool bForceReinit = false;
    };

    ZMSHADERS_API void DispatchPoolSimAndBlur(
        FRDGBuilder& GraphBuilder,
        TRefCountPtr<FRDGPooledBuffer>& InOutParticleBuffer,
        int32& InOutBufferCapacity,
        const FSimDispatchParams& Params);
}
