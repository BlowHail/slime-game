#include "DragonBloodPoolSim.h"
#include "SlimeFieldBlur.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"

DECLARE_GPU_STAT_NAMED(ZMDragonPool, TEXT("ZMDragonPool"));

namespace
{
    struct FDragonBloodParticleGPU
    {
        FVector3f Pos;
        float Phase;
        FVector3f Vel;
        float Density;
    };
    static_assert(sizeof(FDragonBloodParticleGPU) == 32, "FDragonBloodParticleGPU must be 32 bytes.");

    class FDragonBloodInitCS : public FGlobalShader
    {
    public:
        DECLARE_GLOBAL_SHADER(FDragonBloodInitCS);
        SHADER_USE_PARAMETER_STRUCT(FDragonBloodInitCS, FGlobalShader);

        BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
            SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDragonBloodParticleGPU>, RWParticles)
            SHADER_PARAMETER(int32, NumParticles)
            SHADER_PARAMETER(int32, PoolCount)
            SHADER_PARAMETER(float, PoolRadius)
            SHADER_PARAMETER(float, RestDensity)
            SHADER_PARAMETER(FVector3f, WaterfallCenter)
            SHADER_PARAMETER(float, WaterfallSpreadX)
        END_SHADER_PARAMETER_STRUCT()

        static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
        {
            return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
        }
    };

    class FDragonBloodDensityCS : public FGlobalShader
    {
    public:
        DECLARE_GLOBAL_SHADER(FDragonBloodDensityCS);
        SHADER_USE_PARAMETER_STRUCT(FDragonBloodDensityCS, FGlobalShader);

        BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
            SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDragonBloodParticleGPU>, RWParticles)
            SHADER_PARAMETER(int32, NumParticles)
            SHADER_PARAMETER(int32, PoolCount)
            SHADER_PARAMETER(float, SmoothH)
        END_SHADER_PARAMETER_STRUCT()

        static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
        {
            return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
        }
    };

    class FDragonBloodIntegrateCS : public FGlobalShader
    {
    public:
        DECLARE_GLOBAL_SHADER(FDragonBloodIntegrateCS);
        SHADER_USE_PARAMETER_STRUCT(FDragonBloodIntegrateCS, FGlobalShader);

        BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
            SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDragonBloodParticleGPU>, InParticles)
            SHADER_PARAMETER_RDG_BUFFER_UAV(RWStructuredBuffer<FDragonBloodParticleGPU>, RWParticles)
            SHADER_PARAMETER(int32, NumParticles)
            SHADER_PARAMETER(int32, PoolCount)
            SHADER_PARAMETER(float, DeltaTime)
            SHADER_PARAMETER(float, ElapsedTime)
            SHADER_PARAMETER(float, PoolRadius)
            SHADER_PARAMETER(float, SmoothH)
            SHADER_PARAMETER(float, RestDensity)
            SHADER_PARAMETER(float, PressureStiff)
            SHADER_PARAMETER(float, Viscosity)
            SHADER_PARAMETER(float, SwirlStrength)
            SHADER_PARAMETER(float, SplashStrength)
            SHADER_PARAMETER_ARRAY(FVector4f, Vents, [12])
            SHADER_PARAMETER_ARRAY(FVector4f, Pulses, [12])
            SHADER_PARAMETER(FVector3f, WaterfallCenter)
            SHADER_PARAMETER(float, WaterfallSpreadX)
            SHADER_PARAMETER(FVector4f, PlayerLocalPos)
            SHADER_PARAMETER(FVector4f, PlayerLocalVel)
        END_SHADER_PARAMETER_STRUCT()

        static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
        {
            return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
        }
    };

    class FDragonBloodClearAccumCS : public FGlobalShader
    {
    public:
        DECLARE_GLOBAL_SHADER(FDragonBloodClearAccumCS);
        SHADER_USE_PARAMETER_STRUCT(FDragonBloodClearAccumCS, FGlobalShader);

        BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
            SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<uint>, RWAccumField)
            SHADER_PARAMETER(FIntVector, FieldDim)
        END_SHADER_PARAMETER_STRUCT()

        static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
        {
            return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
        }
    };

    class FDragonBloodSplatCS : public FGlobalShader
    {
    public:
        DECLARE_GLOBAL_SHADER(FDragonBloodSplatCS);
        SHADER_USE_PARAMETER_STRUCT(FDragonBloodSplatCS, FGlobalShader);

        BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
            SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FDragonBloodParticleGPU>, InParticles)
            SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<uint>, RWAccumField)
            SHADER_PARAMETER(int32, NumParticles)
            SHADER_PARAMETER_ARRAY(FVector4f, Vents, [12])
            SHADER_PARAMETER_ARRAY(FVector4f, Pulses, [12])
            SHADER_PARAMETER(FVector3f, WaterfallCenter)
            SHADER_PARAMETER(float, ElapsedTime)
            SHADER_PARAMETER(int32, PoolCount)
            SHADER_PARAMETER(FVector3f, HalfBox)
            SHADER_PARAMETER(FIntVector, FieldDim)
        END_SHADER_PARAMETER_STRUCT()

        static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
        {
            return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
        }
    };

    class FDragonBloodResolveCS : public FGlobalShader
    {
    public:
        DECLARE_GLOBAL_SHADER(FDragonBloodResolveCS);
        SHADER_USE_PARAMETER_STRUCT(FDragonBloodResolveCS, FGlobalShader);

        BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
            SHADER_PARAMETER_RDG_TEXTURE(Texture3D<uint>, InAccumField)
            SHADER_PARAMETER_ARRAY(FVector4f, Vents, [12])
            SHADER_PARAMETER_ARRAY(FVector4f, Pulses, [12])
            SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture3D<float>, RWDensityField)
            SHADER_PARAMETER(FVector3f, HalfBox)
            SHADER_PARAMETER(FIntVector, FieldDim)
            SHADER_PARAMETER(float, PoolRadius)
            SHADER_PARAMETER(float, ElapsedTime)
        END_SHADER_PARAMETER_STRUCT()

        static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& Parameters)
        {
            return IsFeatureLevelSupported(Parameters.Platform, ERHIFeatureLevel::SM5);
        }
    };
}

IMPLEMENT_GLOBAL_SHADER(FDragonBloodInitCS,       "/SlimeShaders/DragonBloodPoolSim.usf", "InitCS",       SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDragonBloodDensityCS,    "/SlimeShaders/DragonBloodPoolSim.usf", "DensityCS",    SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDragonBloodIntegrateCS,  "/SlimeShaders/DragonBloodPoolSim.usf", "IntegrateCS",  SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDragonBloodClearAccumCS, "/SlimeShaders/DragonBloodPoolSim.usf", "ClearAccumCS", SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDragonBloodSplatCS,      "/SlimeShaders/DragonBloodPoolSim.usf", "SplatCS",      SF_Compute);
IMPLEMENT_GLOBAL_SHADER(FDragonBloodResolveCS,    "/SlimeShaders/DragonBloodPoolSim.usf", "ResolveCS",    SF_Compute);

namespace DragonBloodPoolSim
{
    void DispatchPoolSimAndBlur(
        FRDGBuilder& GraphBuilder,
        TRefCountPtr<FRDGPooledBuffer>& InOutParticleBuffer,
        int32& InOutBufferCapacity,
        const FSimDispatchParams& Params)
    {
        if (!Params.OutputDensityRHI.IsValid())
        {
            return;
        }
        RDG_EVENT_SCOPE_STAT(GraphBuilder, ZMDragonPool, "ZMDragonPool");
        const int32 NumP = FMath::Clamp(Params.NumParticles, 64, 4096);
        const int32 PoolN = FMath::Clamp(Params.PoolCount, 32, NumP);
        const FIntVector Dim = Params.FieldDim;
        if (Dim.X <= 0 || Dim.Y <= 0 || Dim.Z <= 0)
        {
            return;
        }

        FGlobalShaderMap* ShaderMap = GetGlobalShaderMap(GMaxRHIFeatureLevel);
        const int32 ParticleGroups = FMath::DivideAndRoundUp(NumP, 64);
        auto BindVents = [&Params](auto* Pass)
        {
            for (int32 I = 0; I < 12; ++I)
            {
                Pass->Vents[I] = Params.Vents[I];
                Pass->Pulses[I] = Params.Pulses[I];
            }
        };

        const bool bNeedInit = Params.bForceReinit || !InOutParticleBuffer.IsValid() || InOutBufferCapacity != NumP;
        FRDGBufferRef ParticleA = nullptr;
        if (bNeedInit)
        {
            ParticleA = GraphBuilder.CreateBuffer(
                FRDGBufferDesc::CreateStructuredDesc(sizeof(FDragonBloodParticleGPU), NumP),
                TEXT("DragonBloodParticlesA"));
            InOutBufferCapacity = NumP;

            auto* InitParams = GraphBuilder.AllocParameters<FDragonBloodInitCS::FParameters>();
            InitParams->RWParticles = GraphBuilder.CreateUAV(ParticleA);
            InitParams->NumParticles = NumP;
            InitParams->PoolCount = PoolN;
            InitParams->PoolRadius = Params.PoolRadius;
            InitParams->RestDensity = Params.RestDensity;
            InitParams->WaterfallCenter = Params.WaterfallCenter;
            InitParams->WaterfallSpreadX = Params.WaterfallSpreadX;

            FComputeShaderUtils::AddPass(
                GraphBuilder,
                RDG_EVENT_NAME("DragonBloodPool_Init"),
                TShaderMapRef<FDragonBloodInitCS>(ShaderMap),
                InitParams,
                FIntVector(ParticleGroups, 1, 1));
        }
        else
        {
            ParticleA = GraphBuilder.RegisterExternalBuffer(InOutParticleBuffer, TEXT("DragonBloodParticlesA"));
        }

        // Pass 1: SPH Density on ParticleA
        {
            auto* DensParams = GraphBuilder.AllocParameters<FDragonBloodDensityCS::FParameters>();
            DensParams->RWParticles = GraphBuilder.CreateUAV(ParticleA);
            DensParams->NumParticles = NumP;
            DensParams->PoolCount = PoolN;
            DensParams->SmoothH = Params.SmoothH;

            FComputeShaderUtils::AddPass(
                GraphBuilder,
                RDG_EVENT_NAME("DragonBloodPool_Density"),
                TShaderMapRef<FDragonBloodDensityCS>(ShaderMap),
                DensParams,
                FIntVector(ParticleGroups, 1, 1));
        }

        // Pass 2: SPH Pressure + Viscosity + Waterfall Integrate -> ParticleB (double buffered, zero read/write hazard!)
        FRDGBufferRef ParticleB = GraphBuilder.CreateBuffer(
            FRDGBufferDesc::CreateStructuredDesc(sizeof(FDragonBloodParticleGPU), NumP),
            TEXT("DragonBloodParticlesB"));
        {
            auto* IntParams = GraphBuilder.AllocParameters<FDragonBloodIntegrateCS::FParameters>();
            IntParams->InParticles = GraphBuilder.CreateSRV(ParticleA);
            IntParams->RWParticles = GraphBuilder.CreateUAV(ParticleB);
            IntParams->NumParticles = NumP;
            IntParams->PoolCount = PoolN;
            IntParams->DeltaTime = Params.DeltaTime;
            IntParams->ElapsedTime = Params.ElapsedTime;
            IntParams->PoolRadius = Params.PoolRadius;
            IntParams->SmoothH = Params.SmoothH;
            IntParams->RestDensity = Params.RestDensity;
            IntParams->PressureStiff = Params.PressureStiff;
            IntParams->Viscosity = Params.Viscosity;
            IntParams->SwirlStrength = Params.SwirlStrength;
            IntParams->SplashStrength = Params.SplashStrength;
            BindVents(IntParams);
            IntParams->WaterfallCenter = Params.WaterfallCenter;
            IntParams->WaterfallSpreadX = Params.WaterfallSpreadX;
            IntParams->PlayerLocalPos = Params.PlayerLocalPos;
            IntParams->PlayerLocalVel = Params.PlayerLocalVel;

            FComputeShaderUtils::AddPass(
                GraphBuilder,
                RDG_EVENT_NAME("DragonBloodPool_Integrate"),
                TShaderMapRef<FDragonBloodIntegrateCS>(ShaderMap),
                IntParams,
                FIntVector(ParticleGroups, 1, 1));
        }

        // Persist ParticleB for next frame
        GraphBuilder.QueueBufferExtraction(ParticleB, &InOutParticleBuffer);

        // Pass 3: Clear transient R32_UINT 3D AccumField
        const FRDGTextureDesc AccumDesc = FRDGTextureDesc::Create3D(
            Dim,
            PF_R32_UINT,
            FClearValueBinding::Black,
            TexCreate_ShaderResource | TexCreate_UAV);
        FRDGTextureRef AccumTex = GraphBuilder.CreateTexture(AccumDesc, TEXT("DragonBloodAccumU32"));

        const FIntVector VolGroups(
            FMath::DivideAndRoundUp(Dim.X, 8),
            FMath::DivideAndRoundUp(Dim.Y, 8),
            FMath::DivideAndRoundUp(Dim.Z, 4));
        {
            auto* ClrParams = GraphBuilder.AllocParameters<FDragonBloodClearAccumCS::FParameters>();
            ClrParams->RWAccumField = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(AccumTex));
            ClrParams->FieldDim = Dim;

            FComputeShaderUtils::AddPass(
                GraphBuilder,
                RDG_EVENT_NAME("DragonBloodPool_ClearAccum"),
                TShaderMapRef<FDragonBloodClearAccumCS>(ShaderMap),
                ClrParams,
                VolGroups);
        }

        // Pass 4: Splat all 1024 particles atomically into AccumTex
        {
            auto* SplatParams = GraphBuilder.AllocParameters<FDragonBloodSplatCS::FParameters>();
            SplatParams->InParticles = GraphBuilder.CreateSRV(ParticleB);
            SplatParams->RWAccumField = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(AccumTex));
            SplatParams->NumParticles = NumP;
            BindVents(SplatParams);
            SplatParams->WaterfallCenter = Params.WaterfallCenter;
            SplatParams->ElapsedTime = Params.ElapsedTime;
            SplatParams->PoolCount = PoolN;
            SplatParams->HalfBox = Params.HalfBox;
            SplatParams->FieldDim = Dim;

            FComputeShaderUtils::AddPass(
                GraphBuilder,
                RDG_EVENT_NAME("DragonBloodPool_Splat"),
                TShaderMapRef<FDragonBloodSplatCS>(ShaderMap),
                SplatParams,
                FIntVector(FMath::DivideAndRoundUp(NumP + 128, 64), 1, 1));
        }

        // Pass 5 + 6: Resolve AccumTex -> RawRDG, then 3D Separable Gaussian Blur directly into OutputDensityRHI!
        const bool bDoBlur = (Params.BlurPasses > 0 && Params.BlurSigma > 0.05f);
        FRDGTextureRef ResolveDstRDG = nullptr;
        if (bDoBlur)
        {
            const FRDGTextureDesc RawDesc = FRDGTextureDesc::Create3D(
                Dim,
                PF_R16F,
                FClearValueBinding::Black,
                TexCreate_ShaderResource | TexCreate_UAV);
            ResolveDstRDG = GraphBuilder.CreateTexture(RawDesc, TEXT("DragonBloodFieldRaw"));
        }
        else
        {
            ResolveDstRDG = GraphBuilder.RegisterExternalTexture(CreateRenderTarget(Params.OutputDensityRHI, TEXT("DragonBloodFieldOut")));
        }

        {
            auto* ResParams = GraphBuilder.AllocParameters<FDragonBloodResolveCS::FParameters>();
            ResParams->InAccumField = AccumTex;
            BindVents(ResParams);
            ResParams->RWDensityField = GraphBuilder.CreateUAV(FRDGTextureUAVDesc(ResolveDstRDG));
            ResParams->HalfBox = Params.HalfBox;
            ResParams->FieldDim = Dim;
            ResParams->PoolRadius = Params.PoolRadius;
            ResParams->ElapsedTime = Params.ElapsedTime;

            FComputeShaderUtils::AddPass(
                GraphBuilder,
                RDG_EVENT_NAME("DragonBloodPool_Resolve"),
                TShaderMapRef<FDragonBloodResolveCS>(ShaderMap),
                ResParams,
                VolGroups);
        }

        if (bDoBlur)
        {
            SlimeFieldBlur::DispatchBlur3D_RDG(
                GraphBuilder,
                ResolveDstRDG,
                Params.OutputDensityRHI,
                Dim,
                Params.BlurSigma,
                Params.BlurPasses, Params.Blocks, true);
        }
        else
        {
            VolumeBlocks::Build(GraphBuilder, ResolveDstRDG, Params.Blocks);
            GraphBuilder.UseExternalAccessMode(ResolveDstRDG, ERHIAccess::SRVMask);
        }
    }
}
