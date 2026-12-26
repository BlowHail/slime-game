#pragma once

#include "CoreMinimal.h"
#include "RHI.h"

class FRDGBuilder;

namespace GroundMistSim
{
    struct FFrame
    {
        FFrame() = default;
        FTextureRHIRef Texture;
        FVector4f Region;   // dimensions in cm, delta time, local clock
        FVector4f Wake;     // current and previous local XY
        FVector4f Force;    // XY velocity, wake radius and strength
        FVector4f Landing;  // impact origin, age, strength
        FVector4f CombatImpact; // independent local XY, age, strength
        FVector4f Flow;     // drift, decay, wake persistence, initialize
        FVector4f Release;  // center XY and horizontal impulse in cm/s
        FVector4f Mixing;   // damping, diffusion, vortex strength, release radius
        FVector4f Vortex;   // wake width, lifetime, confinement, signed turn impulse
    };

    ZMSHADERS_API void Advance(FRDGBuilder& Graph, const FFrame& Frame);
}
