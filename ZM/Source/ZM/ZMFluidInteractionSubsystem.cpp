#include "ZMFluidInteractionSubsystem.h"
#include "ZMFluidRenderer.h"
#include "Engine/World.h"
#include "GameFramework/HUD.h"
#include "RenderGraphBuilder.h"
#include "TextureResource.h"
#include "SlimeFieldBlur.h"

static TAutoConsoleVariable<int32> CVarZMFluidEarly(TEXT("zm.Fluid.Early"), 1,
    TEXT("Run mist and pool at family start (0: before base pass)."), ECVF_RenderThreadSafe);

bool UZMFluidInteractionSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    const UWorld* World = Cast<UWorld>(Outer);
    return Super::ShouldCreateSubsystem(Outer) && World && World->IsGameWorld()
        && World->GetNetMode() != NM_DedicatedServer && FApp::CanEverRender();
}

void UZMFluidInteractionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Extension = FSceneViewExtensions::NewExtension<FZMFluidViewExtension>(GetWorld());
#if !UE_BUILD_SHIPPING
    AHUD::OnHUDPostRender.AddUObject(this, &UZMFluidInteractionSubsystem::DrawDebug);
#endif
}

void UZMFluidInteractionSubsystem::Deinitialize()
{
#if !UE_BUILD_SHIPPING
    AHUD::OnHUDPostRender.RemoveAll(this);
#endif
    DisableTrail();
    if (Extension) Extension->Shutdown();
    Extension.Reset();
    Super::Deinitialize();
}

TSharedPtr<FZMFluidViewExtension, ESPMode::ThreadSafe> UZMFluidInteractionSubsystem::Renderer(UWorld* World)
{
    auto* System = World ? World->GetSubsystem<UZMFluidInteractionSubsystem>() : nullptr;
    return System ? System->Extension : nullptr;
}

// GetRenderTargetTexture is render-thread only. Capture the resource in the ordered
// command immediately; never retain a raw resource or UObject for later RDG use.
void FZMFluidViewExtension::SubmitMist(uint32 Id, FTextureRenderTargetResource* Target, GroundMistSim::FFrame Frame)
{
    ENQUEUE_RENDER_COMMAND(ZMMistInput)([Self = SelfRef(), Id, Target, Frame](FRHICommandListImmediate&) mutable
    {
        if (Target) Frame.Texture = Target->GetRenderTargetTexture();
        if (Frame.Texture) Self->Data.Mist.Add(Id, MoveTemp(Frame));
        else Self->Data.Mist.Remove(Id);
    });
}

void FZMFluidViewExtension::SubmitPool(uint32 Id, FTextureRenderTargetResource* Target,
    DragonBloodPoolSim::FSimDispatchParams Frame, FZMVolumeInput Blocks)
{
    ENQUEUE_RENDER_COMMAND(ZMPoolInput)([Self = SelfRef(), Id, Target, Frame, Blocks](FRHICommandListImmediate&) mutable
    {
        auto& Pool = Self->Data.Pools.FindOrAdd(Id);
        if (!Pool) Pool = MakeUnique<FZMFluidFrameData::FPool>();
        if (Target) Frame.OutputDensityRHI = Target->GetRenderTargetTexture();
        Frame.Blocks = Blocks.Resolve();
        Pool->bPending = Frame.OutputDensityRHI.IsValid();
        Pool->Input = MoveTemp(Frame);
    });
}

void FZMFluidViewExtension::SubmitVolume(uint32 Id, FTextureRenderTargetResource* Source,
    FTextureRenderTargetResource* Target, FIntVector Dim, float Sigma, int32 Passes, FZMVolumeInput Blocks)
{
    ENQUEUE_RENDER_COMMAND(ZMVolumeInput)([Self = SelfRef(), Id, Source, Target, Dim, Sigma, Passes, Blocks](FRHICommandListImmediate&)
    {
        if (Source && Source->GetRenderTargetTexture() && (Target || Blocks.Resource))
        {
            Self->Data.Volumes.Add(Id, FZMFluidFrameData::FVolume{
                Source->GetRenderTargetTexture(), Target ? Target->GetRenderTargetTexture() : FTextureRHIRef(),
                Dim, Sigma, Passes, Blocks.Resolve()});
        }
        else Self->Data.Volumes.Remove(Id);
    });
}

void FZMFluidViewExtension::Remove(uint32 Id)
{
    ENQUEUE_RENDER_COMMAND(ZMRemoveFluid)([Self = SelfRef(), Id](FRHICommandListImmediate&)
    {
        Self->Data.Mist.Remove(Id);
        Self->Data.Pools.Remove(Id);
        Self->Data.Volumes.Remove(Id);
    });
}

void FZMFluidViewExtension::Shutdown()
{
    ENQUEUE_RENDER_COMMAND(ZMStopFluid)([Self = SelfRef()](FRHICommandListImmediate&)
    {
        Self->Data = FZMFluidFrameData{};
    });
}

void FZMFluidViewExtension::Advance(FRDGBuilder& Graph)
{
    for (const auto& Entry : Data.Mist) GroundMistSim::Advance(Graph, Entry.Value);
    Data.Mist.Reset();
    for (auto& Entry : Data.Pools)
    {
        auto& Pool = *Entry.Value;
        if (!Pool.bPending) continue;
        DragonBloodPoolSim::DispatchPoolSimAndBlur(Graph, Pool.Particles, Pool.Capacity, Pool.Input);
        Pool.Input.OutputDensityRHI.SafeRelease();
        Pool.Input.Blocks.Texture.SafeRelease();
        Pool.bPending = false;
    }
}

void FZMFluidViewExtension::PreRenderViewFamily_RenderThread(FRDGBuilder& Graph, FSceneViewFamily& Family)
{
    bMainFamily = Family.bIsMainViewFamily && !Family.Views.IsEmpty() && Family.Views[0]->AllowGPUParticleUpdate();
    if (!bMainFamily) return;
    if (Data.Trail.Texture)
    {
        InteractionTrail::Update(Graph, Data.Trail, Data.PreviousCenter, Data.LastTrailTick);
        Data.PreviousCenter = Data.Trail.Center;
        Data.LastTrailTick = Data.Trail.Tick;
        Data.Trail = InteractionTrail::FFrame();
    }
    bLate = CVarZMFluidEarly.GetValueOnRenderThread() == 0;
    if (!bLate) Advance(Graph);
}

void FZMFluidViewExtension::PreRenderBasePass_RenderThread(FRDGBuilder& Graph, bool)
{
    if (!bMainFamily) return;
    bMainFamily = false;
    if (bLate) Advance(Graph);
    for (const auto& Entry : Data.Volumes)
    {
        const auto& P = Entry.Value;
        if (P.Target)
        {
            SlimeFieldBlur::DispatchBlur3D(Graph, P.Source, P.Target, P.Dim, P.Sigma, P.Passes, P.Blocks);
        }
        else if (P.Blocks.Texture)
        {
            auto* Raw = Graph.RegisterExternalTexture(CreateRenderTarget(P.Source, TEXT("SlimeFieldRaw")));
            Graph.UseInternalAccessMode(Raw);
            VolumeBlocks::Build(Graph, Raw, P.Blocks);
            Graph.UseExternalAccessMode(Raw, ERHIAccess::SRVMask);
        }
    }
    Data.Volumes.Reset();
}

void FZMFluidViewExtension::SubmitTrail(FTextureRenderTargetResource* Target, InteractionTrail::FFrame Frame)
{
    ENQUEUE_RENDER_COMMAND(ZMTrailInput)([Self = SelfRef(), Target, Next = MoveTemp(Frame)](FRHICommandListImmediate&) mutable
    {
        auto& Pending = Self->Data.Trail;
        if (Target) Next.Texture = Target->GetRenderTargetTexture();
        if (!Next.Texture || Next.Texture->GetFormat() != PF_FloatRGBA ||
            !EnumHasAnyFlags(Next.Texture->GetFlags(), TexCreate_UAV))
        {
            Pending = InteractionTrail::FFrame();
            return;
        }
        // Retain ordered segments if more than one game tick precedes a main view.
        if (Pending.Texture && Pending.Texture == Next.Texture && !Next.bReset)
        {
            Next.bReset = Pending.bReset;
            const FVector2f Shift = FVector2f(Pending.Center - Next.Center) * Next.Cell;
            const float Age = float(Next.Tick - Pending.Tick) / 1024.f;
            for (auto& Stamp : Pending.Stamps)
            {
                Stamp.A += Shift;
                Stamp.B += Shift;
                Stamp.Strength -= Age;
            }
            for (const auto& Stamp : Next.Stamps)
            {
                if (Pending.Stamps.Num() == InteractionTrail::MaxStamps)
                    Pending.Stamps.RemoveAt(0, 1, EAllowShrinking::No);
                Pending.Stamps.Add(Stamp);
            }
            Next.Stamps = MoveTemp(Pending.Stamps);
        }
        Pending = MoveTemp(Next);
    });
}
