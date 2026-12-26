#include "SlimeFieldBlur.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"
#include "ShaderCore.h"
#include "Misc/Paths.h"
#include "Modules/ModuleManager.h"

DECLARE_GPU_STAT_NAMED(ZMSlimeBlur, TEXT("ZMSlimeBlur"));

class FSlimeFieldBlurCS : public FGlobalShader
{
public:
    DECLARE_GLOBAL_SHADER(FSlimeFieldBlurCS);
    SHADER_USE_PARAMETER_STRUCT(FSlimeFieldBlurCS, FGlobalShader);

    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture3D<float>, SrcField)
        SHADER_PARAMETER_SAMPLER(SamplerState, SrcSampler)
        SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<float>, DstField)
        SHADER_PARAMETER(FIntVector, Dim)
        SHADER_PARAMETER(FVector3f, InvDim)
        SHADER_PARAMETER(FIntVector, Axis)
        SHADER_PARAMETER(FVector4f, BlurParams0)
        SHADER_PARAMETER(FVector4f, BlurParams1)
    END_SHADER_PARAMETER_STRUCT()

    static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
    {
        return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
    }
};

IMPLEMENT_GLOBAL_SHADER(FSlimeFieldBlurCS, "/SlimeShaders/SlimeFieldBlur.usf", "MainCS", SF_Compute);

static TAutoConsoleVariable<int32> CVarZMBlurMode(TEXT("zm.Fluid.BlurMode"), 1,
    TEXT("Gaussian blur: 0 original X/Y/Z, 1 fused XY then Z, 2 fused XYZ."), ECVF_RenderThreadSafe);
static TAutoConsoleVariable<int32> CVarZMPoolBlurMode(TEXT("zm.Fluid.PoolBlurMode"), -1,
    TEXT("Pool blur override. -1 follows zm.Fluid.BlurMode."), ECVF_RenderThreadSafe);

class FZMVolumeFusedCS : public FGlobalShader
{
public:
    DECLARE_GLOBAL_SHADER(FZMVolumeFusedCS);
    SHADER_USE_PARAMETER_STRUCT(FZMVolumeFusedCS, FGlobalShader);
    class FFuseZ : SHADER_PERMUTATION_BOOL("FUSE_Z");
    using FPermutationDomain = TShaderPermutationDomain<FFuseZ>;
    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture3D<float>, SrcField)
        SHADER_PARAMETER_SAMPLER(SamplerState, SrcSampler)
        SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<float>, DstField)
        SHADER_PARAMETER(FIntVector, Dim)
        SHADER_PARAMETER(FVector3f, InvDim)
        SHADER_PARAMETER(FVector4f, BlurParams0)
        SHADER_PARAMETER(FVector4f, BlurParams1)
    END_SHADER_PARAMETER_STRUCT()
    static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P)
    {
        return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5);
    }
};
IMPLEMENT_GLOBAL_SHADER(FZMVolumeFusedCS, "/SlimeShaders/SlimeFieldFused.usf", "FusedCS", SF_Compute);

class FZMShadersModule : public IModuleInterface
{
public:
    virtual void StartupModule() override
    {
        const FString ShaderDir = FPaths::Combine(FPaths::ProjectDir(), TEXT("Shaders"));
        if (FPaths::DirectoryExists(ShaderDir))
        {
            AddShaderSourceDirectoryMapping(TEXT("/SlimeShaders"), ShaderDir);
        }
    }
};

IMPLEMENT_MODULE(FZMShadersModule, ZMShaders);

namespace SlimeFieldBlur
{
    static void AddAxisPass(
        FRDGBuilder& GraphBuilder,
        const TShaderMapRef<FSlimeFieldBlurCS>& Shader,
        FRDGTextureRef Src,
        FRDGTextureRef Dst,
        FIntVector Dim,
        FIntVector Axis,
        const FVector4f& Params0,
        const FVector4f& Params1,
        const TCHAR* PassName)
    {
        auto* PassParams = GraphBuilder.AllocParameters<FSlimeFieldBlurCS::FParameters>();
        PassParams->SrcField = Src;
        PassParams->SrcSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
        PassParams->DstField = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(Dst));
        PassParams->Dim = Dim;
        PassParams->InvDim = FVector3f(1.f / FMath::Max(1, Dim.X), 1.f / FMath::Max(1, Dim.Y), 1.f / FMath::Max(1, Dim.Z));
        PassParams->Axis = Axis;
        PassParams->BlurParams0 = Params0;
        PassParams->BlurParams1 = Params1;

        const FIntVector GroupCount(
            FMath::DivideAndRoundUp(Dim.X, 8),
            FMath::DivideAndRoundUp(Dim.Y, 8),
            FMath::DivideAndRoundUp(Dim.Z, 4));

        FComputeShaderUtils::AddPass(
            GraphBuilder,
            RDG_EVENT_NAME("SlimeFieldBlur_%s", PassName),
            Shader,
            PassParams,
            GroupCount);
    }

    static void AddFusedPass(FRDGBuilder& Graph, FRDGTextureRef Src, FRDGTextureRef Dst,
        FIntVector Dim, const FVector4f& Params0, const FVector4f& Params1, bool bXYZ)
    {
        FZMVolumeFusedCS::FPermutationDomain Permutation;
        Permutation.Set<FZMVolumeFusedCS::FFuseZ>(bXYZ);
        auto* P = Graph.AllocParameters<FZMVolumeFusedCS::FParameters>();
        P->SrcField = Src;
        P->SrcSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp, AM_Clamp>::GetRHI();
        P->DstField = Graph.CreateUAV(Dst);
        P->Dim = Dim;
        P->InvDim = FVector3f(1.f / Dim.X, 1.f / Dim.Y, 1.f / Dim.Z);
        P->BlurParams0 = Params0;
        P->BlurParams1 = Params1;
        const FIntVector Group = bXYZ ? FIntVector(8, 8, 8) : FIntVector(16, 16, 1);
        FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("SlimeFieldBlur_%s", bXYZ ? TEXT("XYZ") : TEXT("XY")),
            TShaderMapRef<FZMVolumeFusedCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel), Permutation), P,
            FComputeShaderUtils::GetGroupCount(Dim, Group));
    }

    void DispatchBlur3D_RDG(
        FRDGBuilder& GraphBuilder,
        FRDGTextureRef SrcRDG,
        FTextureRHIRef DstRHI,
        FIntVector Dim,
        float SigmaVoxels,
        int32 Passes, const VolumeBlocks::FRequest& Blocks, bool bPool)
    {
        if (!SrcRDG || !DstRHI.IsValid() || Dim.X <= 0 || Dim.Y <= 0 || Dim.Z <= 0)
        {
            return;
        }

        const float Sigma = FMath::Clamp(SigmaVoxels, 0.2f, 2.5f);
        const float InvTwoSigma2 = 0.5f / (Sigma * Sigma);
        float G[5];
        for (int32 K = 0; K < 5; ++K)
        {
            G[K] = FMath::Exp(-float(K * K) * InvTwoSigma2);
        }
        const float Sum = G[0] + 2.f * (G[1] + G[2] + G[3] + G[4]);
        const float W0 = G[0] / Sum;
        const float W1 = G[1] / Sum;
        const float W2 = G[2] / Sum;
        const float W3 = G[3] / Sum;
        const float W4 = G[4] / Sum;

        const float WA = W1 + W2;
        const float OffA = WA > 1e-6f ? (1.f * W1 + 2.f * W2) / WA : 1.f;
        const float WB = W3 + W4;
        const float OffB = WB > 1e-6f ? (3.f * W3 + 4.f * W4) / WB : 3.f;

        const FVector4f Params0(W0, WA, OffA, WB);
        const FVector4f Params1(OffB, 0.f, 0.f, 0.f);

        FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(GMaxRHIFeatureLevel);
        TShaderMapRef<FSlimeFieldBlurCS> ComputeShader(ShaderMap);

        FRDGTextureRef DstRDG = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(DstRHI, TEXT("SlimeFieldBlurred")));

        const FRDGTextureDesc TempDesc = FRDGTextureDesc::Create3D(
            Dim,
            PF_R16F,
            FClearValueBinding::Black,
            TexCreate_ShaderResource | TexCreate_UAV);
        const int32 NumPasses = FMath::Clamp(Passes, 1, 2);
        const int32 PoolMode = CVarZMPoolBlurMode.GetValueOnRenderThread();
        const int32 Mode = bPool && PoolMode >= 0 ? PoolMode : CVarZMBlurMode.GetValueOnRenderThread();
        FRDGTextureRef TempRDG = (Mode == 2 && NumPasses == 1) ? nullptr :
            GraphBuilder.CreateTexture(TempDesc, TEXT("SlimeFieldBlurTemp"));
        for (int32 PassIdx = 0; PassIdx < NumPasses; ++PassIdx)
        {
            if (Mode == 2)
            {
                // Two rounds ping-pong through a single transient volume, never in place.
                AddFusedPass(GraphBuilder, PassIdx == 0 ? SrcRDG : TempRDG,
                    PassIdx + 1 == NumPasses ? DstRDG : TempRDG, Dim, Params0, Params1, true);
                continue;
            }
            FRDGTextureRef IterIn = (PassIdx == 0) ? SrcRDG : DstRDG;
            if (Mode == 1)
            {
                AddFusedPass(GraphBuilder, IterIn, TempRDG, Dim, Params0, Params1, false);
                AddAxisPass(GraphBuilder, ComputeShader, TempRDG, DstRDG, Dim, FIntVector(0, 0, 1), Params0, Params1, TEXT("Z"));
                continue;
            }
            if (PassIdx > 0)
            {
                FRDGTextureRef Temp2RDG = GraphBuilder.CreateTexture(TempDesc, TEXT("SlimeFieldBlurTemp2"));
                AddAxisPass(GraphBuilder, ComputeShader, IterIn, Temp2RDG, Dim, FIntVector(1, 0, 0), Params0, Params1, TEXT("X2"));
                AddAxisPass(GraphBuilder, ComputeShader, Temp2RDG, TempRDG, Dim, FIntVector(0, 1, 0), Params0, Params1, TEXT("Y2"));
                AddAxisPass(GraphBuilder, ComputeShader, TempRDG, DstRDG, Dim, FIntVector(0, 0, 1), Params0, Params1, TEXT("Z2"));
            }
            else
            {
                AddAxisPass(GraphBuilder, ComputeShader, IterIn, DstRDG, Dim, FIntVector(1, 0, 0), Params0, Params1, TEXT("X"));
                AddAxisPass(GraphBuilder, ComputeShader, DstRDG, TempRDG, Dim, FIntVector(0, 1, 0), Params0, Params1, TEXT("Y"));
                AddAxisPass(GraphBuilder, ComputeShader, TempRDG, DstRDG, Dim, FIntVector(0, 0, 1), Params0, Params1, TEXT("Z"));
            }
        }

        VolumeBlocks::Build(GraphBuilder, DstRDG, Blocks);
        GraphBuilder.UseExternalAccessMode(DstRDG, ERHIAccess::SRVMask);
    }

    void DispatchBlur3D(
        FRDGBuilder& GraphBuilder,
        FTextureRHIRef SrcRHI,
        FTextureRHIRef DstRHI,
        FIntVector Dim,
        float SigmaVoxels,
        int32 Passes, const VolumeBlocks::FRequest& Blocks)
    {
        if (!SrcRHI.IsValid() || !DstRHI.IsValid() || Dim.X <= 0 || Dim.Y <= 0 || Dim.Z <= 0)
        {
            return;
        }
        RDG_EVENT_SCOPE_STAT(GraphBuilder, ZMSlimeBlur, "ZMSlimeBlur");
        FRDGTextureRef SrcRDG = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(SrcRHI, TEXT("SlimeFieldRaw")));
        DispatchBlur3D_RDG(GraphBuilder, SrcRDG, DstRHI, Dim, SigmaVoxels, Passes, Blocks);
    }
}
