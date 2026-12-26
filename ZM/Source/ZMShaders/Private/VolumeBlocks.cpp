#include "VolumeBlocks.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"

DECLARE_GPU_STAT_NAMED(ZMVolumeBlocks, TEXT("ZMVolumeBlocks"));

class FZMBuildBlocksCS : public FGlobalShader
{
public:
    DECLARE_GLOBAL_SHADER(FZMBuildBlocksCS);
    SHADER_USE_PARAMETER_STRUCT(FZMBuildBlocksCS, FGlobalShader);
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture3D<float>, Density)
        SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<float>, BlockMax)
        SHADER_PARAMETER(FIntVector, FieldSize)
    END_SHADER_PARAMETER_STRUCT()
    static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P)
    {
        return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5);
    }
};
IMPLEMENT_GLOBAL_SHADER(FZMBuildBlocksCS, "/SlimeShaders/VolumeBlocks.usf", "BuildBlocksCS", SF_Compute);

class FZMBuildBoundsCS : public FGlobalShader
{
public:
    DECLARE_GLOBAL_SHADER(FZMBuildBoundsCS);
    SHADER_USE_PARAMETER_STRUCT(FZMBuildBoundsCS, FGlobalShader);
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<float>, BlockMax)
        SHADER_PARAMETER(FIntVector, FieldSize)
        SHADER_PARAMETER(float, Cutoff)
    END_SHADER_PARAMETER_STRUCT()
    static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P)
    {
        return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5);
    }
};
IMPLEMENT_GLOBAL_SHADER(FZMBuildBoundsCS, "/SlimeShaders/VolumeBlocks.usf", "BuildBoundsCS", SF_Compute);

void VolumeBlocks::Build(FRDGBuilder& Graph, FRDGTextureRef Density, const FRequest& Request)
{
    if (!Request.Texture || !Request.Mode) return;
    const FIntVector Size = Density->Desc.GetSize();
    const FIntVector N = Grid(Size);
    RDG_EVENT_SCOPE_STAT(Graph, ZMVolumeBlocks, "ZMVolumeBlocks");
    FRDGTextureRef Blocks = Graph.RegisterExternalTexture(CreateRenderTarget(Request.Texture, TEXT("ZMBlockMax")));
    Graph.UseInternalAccessMode(Blocks);
    auto* P = Graph.AllocParameters<FZMBuildBlocksCS::FParameters>();
    P->Density = Density;
    P->FieldSize = Size;
    P->BlockMax = Graph.CreateUAV(Blocks);
    FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("BlockMax %dx%dx%d", N.X, N.Y, N.Z),
        TShaderMapRef<FZMBuildBlocksCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), P, N);
    if (Request.Mode & 2)
    {
        auto* B = Graph.AllocParameters<FZMBuildBoundsCS::FParameters>();
        B->BlockMax = P->BlockMax;
        B->FieldSize = Size;
        B->Cutoff = Request.Iso - 1.e-5f;
        FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("VolumeBounds"),
            TShaderMapRef<FZMBuildBoundsCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel)), B, FIntVector(1,1,1));
    }
    Graph.UseExternalAccessMode(Blocks, ERHIAccess::SRVMask);
}
