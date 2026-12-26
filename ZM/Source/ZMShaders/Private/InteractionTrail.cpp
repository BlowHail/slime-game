#include "InteractionTrail.h"
#include "GlobalShader.h"
#include "ShaderParameterStruct.h"
#include "RenderGraphBuilder.h"
#include "RenderGraphUtils.h"

DECLARE_GPU_STAT_NAMED(ZMInteractionTrail, TEXT("ZMInteractionTrail"));

class FZMInteractionTrailCS : public FGlobalShader
{
public:
    DECLARE_GLOBAL_SHADER(FZMInteractionTrailCS);
    SHADER_USE_PARAMETER_STRUCT(FZMInteractionTrailCS, FGlobalShader);
    class FSeparateInput : SHADER_PERMUTATION_BOOL("SEPARATE_INPUT");
    using FPermutationDomain = TShaderPermutationDomain<FSeparateInput>;

    BEGIN_SHADER_PARAMETER_STRUCT(FParameters, )
        SHADER_PARAMETER_RDG_TEXTURE_UAV(RWTexture2D<float4>, Trail)
        SHADER_PARAMETER_RDG_TEXTURE(Texture2D<float4>, History)
        SHADER_PARAMETER_RDG_BUFFER_SRV(StructuredBuffer<FZMStamp>, Stamps)
        SHADER_PARAMETER(FIntPoint, Center)
        SHADER_PARAMETER(FIntPoint, PreviousCenter)
        SHADER_PARAMETER(int32, GridSize)
        SHADER_PARAMETER(int32, NumStamps)
        SHADER_PARAMETER(int32, ResetTrail)
        SHADER_PARAMETER(float, Cell)
        SHADER_PARAMETER(float, BaseZ)
        SHADER_PARAMETER(float, LayerGap)
        SHADER_PARAMETER(float, Decay)
    END_SHADER_PARAMETER_STRUCT()

    static bool ShouldCompilePermutation(const FGlobalShaderPermutationParameters& P)
    {
        return IsFeatureLevelSupported(P.Platform, ERHIFeatureLevel::SM5);
    }
};

IMPLEMENT_GLOBAL_SHADER(FZMInteractionTrailCS, "/SlimeShaders/InteractionTrail.usf", "TrailUpdateCS", SF_Compute);

void InteractionTrail::Update(FRDGBuilder& Graph, const FFrame& Frame, FIntPoint PreviousCenter, int64 LastTick)
{
    if (!Frame.Texture || !RHIIsTypedUAVStoreSupported(PF_FloatRGBA)) return;
    RDG_EVENT_SCOPE_STAT(Graph, ZMInteractionTrail, "ZMInteractionTrail");
    FRDGTextureRef Target = Graph.RegisterExternalTexture(CreateRenderTarget(Frame.Texture, TEXT("ZMTrail")));
    Graph.UseInternalAccessMode(Target);
    const bool bSeparate = !RHIIsTypedUAVLoadSupported(PF_FloatRGBA);
    FZMInteractionTrailCS::FPermutationDomain Permutation;
    Permutation.Set<FZMInteractionTrailCS::FSeparateInput>(bSeparate);
    auto* P = Graph.AllocParameters<FZMInteractionTrailCS::FParameters>();
    P->Trail = Graph.CreateUAV(Target);
    P->History = nullptr;
    if (bSeparate)
    {
        P->History = Graph.CreateTexture(FRDGTextureDesc::Create2D(Target->Desc.Extent, PF_FloatRGBA,
            FClearValueBinding::Black, TexCreate_ShaderResource), TEXT("ZMTrailHistory"));
        AddCopyTexturePass(Graph, Target, P->History);
    }
    P->Center = Frame.Center;
    P->PreviousCenter = PreviousCenter;
    P->Cell = Frame.Cell;
    P->BaseZ = Frame.BaseZ;
    P->LayerGap = Frame.LayerGap;
    P->GridSize = Target->Desc.Extent.X;
    P->ResetTrail = Frame.bReset ? 1 : 0;
    P->Decay = float(FMath::Clamp<int64>(Frame.Tick - LastTick, 0, 1024)) / 1024.f;
    P->NumStamps = Frame.Stamps.Num();
    const FStamp Empty{};
    P->Stamps = Graph.CreateSRV(CreateStructuredBuffer(Graph, TEXT("ZMTrailStamps"), sizeof(FStamp),
        FMath::Max(1, P->NumStamps), P->NumStamps ? Frame.Stamps.GetData() : &Empty,
        FMath::Max(1, P->NumStamps) * sizeof(FStamp)));
    FComputeShaderUtils::AddPass(Graph, RDG_EVENT_NAME("TrailUpdateCS %dx%d %d stamps", P->GridSize, P->GridSize, P->NumStamps),
        TShaderMapRef<FZMInteractionTrailCS>(GetGlobalShaderMap(GMaxRHIFeatureLevel), Permutation), P,
        FComputeShaderUtils::GetGroupCount(Target->Desc.Extent, FIntPoint(8,8)));
    Graph.UseExternalAccessMode(Target, ERHIAccess::SRVMask);
}
