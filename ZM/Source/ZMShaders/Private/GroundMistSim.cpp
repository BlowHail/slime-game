#include "GroundMistSim.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"
#include "RHIStaticStates.h"

DECLARE_GPU_STAT_NAMED(ZMGroundMist, TEXT("ZMGroundMist"));

class FGroundMistCS : public FGlobalShader
{
public:
    DECLARE_GLOBAL_SHADER(FGroundMistCS);
    SHADER_USE_PARAMETER_STRUCT(FGroundMistCS, FGlobalShader);

    class FStage : SHADER_PERMUTATION_INT("MIST_STAGE", 6);
    using FPermutationDomain = TShaderPermutationDomain<FStage>;

    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, History)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, Aux)
        SHADER_PARAMETER_SAMPLER(SamplerState, LinearSampler)
        SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, Result)
        SHADER_PARAMETER(FIntPoint, Grid)
        SHADER_PARAMETER(FVector4f, Region)
        SHADER_PARAMETER(FVector4f, Wake)
        SHADER_PARAMETER(FVector4f, Force)
        SHADER_PARAMETER(FVector4f, Landing)
        SHADER_PARAMETER(FVector4f, CombatImpact)
        SHADER_PARAMETER(FVector4f, Flow)
        SHADER_PARAMETER(FVector4f, Release)
        SHADER_PARAMETER(FVector4f, Mixing)
        SHADER_PARAMETER(FVector4f, Vortex)
    END_SHADER_PARAMETER_STRUCT()

    static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P)
    {
        return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5);
    }
};
IMPLEMENT_GLOBAL_SHADER(FGroundMistCS, "/SlimeShaders/GroundMist.usf", "AdvanceCS", SF_Compute);

void GroundMistSim::Advance(FRDGBuilder& Graph, const FFrame& Frame)
{
    RDG_EVENT_SCOPE_STAT(Graph, ZMGroundMist, "ZMGroundMist");
    FRDGTextureRef State = Graph.RegisterExternalTexture(CreateRenderTarget(Frame.Texture, TEXT("GroundMistState")));
    const FIntPoint Size = State->Desc.Extent;
    const auto Desc = FRDGTextureDesc::Create2D(Size, PF_FloatRGBA, FClearValueBinding::Black, TexCreate_ShaderResource | TexCreate_UAV);
    enum EStage { Predict, Correct, Confine, Divergence, Solve, Project };
    auto Dispatch = [&](EStage Stage, const TCHAR* Name, FRDGTextureRef Input, FRDGTextureRef Second = nullptr)
    {
        FRDGTextureRef Output = Graph.CreateTexture(Desc, Name);
        auto* P = Graph.AllocParameters<FGroundMistCS::FParameters>();
        P->History = Input;
        P->Aux = Second ? Second : Input;
        P->LinearSampler = TStaticSamplerState<SF_Bilinear, AM_Clamp, AM_Clamp>::GetRHI();
        P->Result = Graph.CreateUAV(Output);
        P->Grid = Size;
        P->Region = Frame.Region;
        P->Wake = Frame.Wake;
        P->Force = Frame.Force;
        P->Landing = Frame.Landing;
        P->CombatImpact = Frame.CombatImpact;
        P->Flow = Frame.Flow;
        P->Release = Frame.Release;
        P->Mixing = Frame.Mixing;
        P->Vortex = Frame.Vortex;
        FGroundMistCS::FPermutationDomain Permutation;
        Permutation.Set<FGroundMistCS::FStage>(int32(Stage));
        FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("%s", Name),
            TShaderMapRef<FGroundMistCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel), Permutation), P,
            FComputeShaderUtils::GetGroupCount(Size, FIntPoint(8,8)));
        return Output;
    };

    FRDGTextureRef Prediction = Dispatch(Predict,TEXT("GroundMist_Predict"),State);
    FRDGTextureRef Driven = Dispatch(Correct,TEXT("GroundMist_CorrectAndStir"),State,Prediction);
    FRDGTextureRef Swirl = Dispatch(Confine,TEXT("GroundMist_Confine"),Driven);
    FRDGTextureRef Pressure = Dispatch(Divergence,TEXT("GroundMist_Divergence"),Swirl);
    // RDG reuses the transient allocations after the previous iteration's last read.
    for (int32 I=0; I<16; ++I)
    {
        Pressure = Dispatch(Solve,TEXT("GroundMist_Pressure"),Pressure);
    }
    FRDGTextureRef Next = Dispatch(Project,TEXT("GroundMist_Project"),Swirl,Pressure);
    AddCopyTexturePass(Graph, Next, State);
    Graph.UseExternalAccessMode(State, ERHIAccess::SRVMask);
}
