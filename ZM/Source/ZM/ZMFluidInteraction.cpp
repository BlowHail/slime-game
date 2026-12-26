#include "ZMFluidInteractionSubsystem.h"
#include "ZMFluidRenderer.h"
#include "ZMPlayerCharacter.h"
#include "SlimeVolumeComponent.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/HUD.h"
#include "Engine/World.h"
#include "Engine/Canvas.h"
#include "GameFramework/PlayerController.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Materials/MaterialParameterCollection.h"
#include "Materials/MaterialParameterCollectionInstance.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "UObject/ConstructorHelpers.h"

namespace
{
    // The RT is an asset shared between PIE worlds. Only its owner publishes a valid window.
    TWeakObjectPtr<UZMFluidInteractionSubsystem> TrailOwner;
    TAutoConsoleVariable<int32> SharedInput(TEXT("zm.Fluid.SharedInput"), 1, TEXT("Use the post-movement player sample for mist and pool."));
    TAutoConsoleVariable<int32> TrailOn(TEXT("zm.Fluid.Trail"), 1, TEXT("Enable the player's rolling trail."));
    TAutoConsoleVariable<int32> ResidueOn(TEXT("zm.Fluid.Residue"), 1, TEXT("1 ground film, 0 legacy Niagara wet trace."));
    TAutoConsoleVariable<float> TrailLife(TEXT("zm.Fluid.Lifetime"), 2.f, TEXT("Trail lifetime in game seconds (0.1 to 30)."));
    TAutoConsoleVariable<float> HeightTolerance(TEXT("zm.Fluid.HeightTolerance"), 12.f, TEXT("Same-floor tolerance in cm."));
    TAutoConsoleVariable<int32> DebugView(TEXT("zm.Fluid.Debug"), 0, TEXT("0 off, 1 coverage, 2 height, 3 XY velocity, 4 full window."));
    constexpr float WindowSize = 4096.f;
}

UZMFluidInteractionSubsystem::UZMFluidInteractionSubsystem()
{
    if (!IsRunningDedicatedServer())
    {
        static ConstructorHelpers::FObjectFinder<UMaterialParameterCollection> MPC(TEXT("/Game/ZM/Core/Interaction/MPC_FluidInteraction.MPC_FluidInteraction"));
        static ConstructorHelpers::FObjectFinder<UTextureRenderTarget2D> RT(TEXT("/Game/ZM/Core/Interaction/RT_InteractionTrail.RT_InteractionTrail"));
        static ConstructorHelpers::FObjectFinder<UMaterialInterface> Debug(TEXT("/Game/ZM/Core/Interaction/M_InteractionDebug.M_InteractionDebug"));
        Parameters = MPC.Object;
        Trail = RT.Object;
        DebugMaterial = Debug.Object;
    }
}

const FZMInteractionSnapshot* UZMFluidInteractionSubsystem::FindSample(const APawn* Player)
{
    if (!Player || !SharedInput.GetValueOnGameThread()) return nullptr;
    const auto* System = Player->GetWorld()->GetSubsystem<UZMFluidInteractionSubsystem>();
    return System && System->Source.Get() == Player && System->Current.Frame == GFrameCounter
        ? &System->Current : nullptr;
}

void UZMFluidInteractionSubsystem::DisableTrail()
{
    if (TrailOwner.Get() == this)
    {
        if (Extension) Extension->SubmitTrail(nullptr, InteractionTrail::FFrame());
        TrailOwner.Reset();
    }
    bTrailEnabled = bHistory = false;
}

void UZMFluidInteractionSubsystem::Forget(const AActor* Owner)
{
    if (Source.Get() != Owner) return;
    if (AActor* Previous = Source.Get())
    {
        if (auto* Body = Previous->FindComponentByClass<USlimeVolumeComponent>())
            Body->SetGroundFilmActive(false);
    }
    Source.Reset();
    DisableTrail();
    if (Parameters)
    {
        if (auto* MPC = GetWorld()->GetParameterCollectionInstance(Parameters))
        {
            for (const FName Name : {FName("SlimePositionWS"), FName("SlimeContactWS"), FName("SlimeVelocityWS"),
                FName("SlimeShape"), FName("SlimeResidue"), FName("TrailParams")})
                MPC->SetVectorParameterValue(Name, FLinearColor::Transparent);
        }
    }
}

void UZMFluidInteractionSubsystem::Sample(AZMPlayerCharacter& Player, float Dt, bool bReset)
{
    const auto* Move = Player.GetCharacterMovement();
    auto* Volume = Player.FindComponentByClass<USlimeVolumeComponent>();
    if (!Move || !Volume || !Extension) return;
    if (Source.IsValid() && Source.Get() != &Player) Forget(Source.Get());
    const FZMInteractionSnapshot Prev = Current;
    const FVector Position = Player.GetActorLocation();
    const FVector Delta = Position - Prev.Position;
    // PIE can render editor frames without advancing this world. GFrameCounter
    // identifies this sample to consumers, but gaps are not teleports.
    bReset |= Source.Get() != &Player || LastOrigin != GetWorld()->OriginLocation ||
        Dt > .25f || Delta.Size() > FMath::Max(100.f, 2400.f * Dt);
    LastOrigin = GetWorld()->OriginLocation;
    Source = &Player;
    Current.Frame = GFrameCounter;
    Current.Position = Position;
    Current.Velocity = bReset ? FVector::ZeroVector : Delta / Dt;
    Current.bPassage = Player.IsInPassage();
    Current.bSliding = Current.bPassage || Player.IsPuddleSliding();
    Current.Volume = Volume->GetCurrentVolume();
    Current.Puddle = Volume->GetPuddleAlpha();
    Current.Radius = FMath::Lerp(42.f, 89.f, Current.Puddle) * FMath::Clamp(FMath::Pow(Current.Volume, 1.f/3.f), .25f, 1.6f);
    Current.Contact = Move->GetActorFeetLocation();
    // Passage traversal disables CharacterMovement but preserves the supported foot plane.
    const bool bFloor = Move->IsMovingOnGround() && Move->CurrentFloor.IsWalkableFloor();
    if (Current.bPassage && Prev.bGrounded && !bReset)
        Current.Contact.Z = Prev.Contact.Z + Delta.Z;
    else if (bFloor)
    {
        const FHitResult& Hit = Move->CurrentFloor.HitResult;
        const FVector N = Hit.ImpactNormal;
        if (N.Z > .1) Current.Contact.Z -= FVector::DotProduct(Current.Contact - Hit.ImpactPoint, N) / N.Z;
    }
    Current.bGrounded = Current.Volume > 0.f && (bFloor || Current.bPassage);
    Current.bReset = bReset;
    Current.bLanded = !bReset && Current.bGrounded && !Prev.bGrounded && !Current.bPassage;
    if (!Parameters) return;
    auto* MPC = GetWorld()->GetParameterCollectionInstance(Parameters);
    if (!MPC) return;
    auto Publish = [MPC](FName Key, const FVector& V, float W)
    {
        MPC->SetVectorParameterValue(Key, FLinearColor(V.X,V.Y,V.Z,W));
    };
    Publish(TEXT("SlimePositionWS"), Position, 1);
    Publish(TEXT("SlimeContactWS"), Current.Contact, Current.bGrounded ? 1.f : 0.f);
    Publish(TEXT("SlimeVelocityWS"), Current.Velocity, Current.Velocity.Size2D());
    MPC->SetVectorParameterValue(TEXT("SlimeShape"), FLinearColor(Current.Radius,Current.Puddle,Current.Volume,Current.bPassage ? 1.f : 0.f));

    const int32 N = Trail ? Trail->SizeX : 0;
    const bool bCanWrite = TrailOn.GetValueOnGameThread() && Trail && N >= 8 && N == Trail->SizeY &&
        FMath::IsPowerOfTwo(N) && Trail->GetFormat() == PF_FloatRGBA && Trail->bSupportsUAV &&
        RHIIsTypedUAVStoreSupported(PF_FloatRGBA) && (!TrailOwner.IsValid() || TrailOwner.Get() == this);
    auto* Resource = bCanWrite ? Trail->GameThread_GetRenderTargetResource() : nullptr;
    const bool bUseFilm = Resource && ResidueOn.GetValueOnGameThread() != 0;
    Volume->SetGroundFilmActive(bUseFilm);
    FLinearColor Dye = Volume->GelColor;
    Dye.A = bUseFilm ? 1.f : 0.f;
    MPC->SetVectorParameterValue(TEXT("SlimeResidue"), Dye);
    if (!Resource)
    {
        if (bTrailEnabled) DisableTrail();
        MPC->SetVectorParameterValue(TEXT("TrailParams"), FLinearColor::Transparent);
        return;
    }
    TrailOwner = this;
    const float NewLife = FMath::Clamp(TrailLife.GetValueOnGameThread(), .1f, 30.f);
    const bool bRestart = bReset || !bTrailEnabled || LastSize != N || Lifetime != NewLife;
    if (bRestart)
    {
        BaseZ = float(Current.Contact.Z);
        bHistory = false;
        Clock = 0;
        LastSize = N;
        Lifetime = NewLife;
    }
    Clock += Dt;
    bTrailEnabled = true;
    const float Cell = WindowSize / N;
    const FIntPoint Center(FMath::FloorToInt(Position.X / Cell), FMath::FloorToInt(Position.Y / Cell));
    const FVector2D Origin(double(Center.X) * Cell, double(Center.Y) * Cell);
    const float Tol = FMath::Max(.1f, HeightTolerance.GetValueOnGameThread());
    MPC->SetVectorParameterValue(TEXT("TrailWindow"), FLinearColor(Origin.X, Origin.Y, WindowSize/2, 1.f/WindowSize));
    MPC->SetVectorParameterValue(TEXT("TrailParams"), FLinearColor(Lifetime, Cell, Tol, 1));
    MPC->SetScalarParameterValue(TEXT("TrailBaseZ"), BaseZ);

    // Deposit only along a supported segment. A stationary spawn, teleport
    // or first landing has no travel direction and must not stamp a disc.
    const bool bStamp = !bRestart && Prev.bGrounded && Current.bGrounded && Delta.SizeSquared2D() > .0001;
    const bool bExpired = bHistory && Clock - LastStampTime >= Lifetime;
    if (!bRestart && !bStamp && !bHistory) return;
    InteractionTrail::FFrame Frame;
    Frame.Center = Center;
    Frame.Cell = Cell;
    Frame.BaseZ = BaseZ;
    Frame.LayerGap = 2 * Tol;
    Frame.Tick = FMath::FloorToInt64(1024.0 * Clock / Lifetime);
    Frame.bReset = bRestart || bExpired || !bHistory;
    if (bExpired) bHistory = false;
    if (bStamp)
    {
        const auto& From = Prev;
        // Preserve the full simulation footprint in SlimeShape. Only the deposited
        // film uses a narrower core, widening with movement and flattening.
        auto TrailRadius = [](const FZMInteractionSnapshot& S)
        {
            const float Run = FMath::Clamp(float(S.Velocity.Size2D()) / 650.f, 0.f, 1.f);
            return S.Radius * FMath::Lerp(0.54f + 0.13f * Run, 0.82f, S.Puddle);
        };
        Frame.Stamps.Add(InteractionTrail::FStamp{
            FVector2f(FVector2D(From.Contact) - Origin), FVector2f(FVector2D(Current.Contact) - Origin),
            float(From.Contact.Z), float(Current.Contact.Z), TrailRadius(From), TrailRadius(Current),
            FVector2f(Current.Velocity.X,Current.Velocity.Y), 1.f,
            1u | (Current.bLanded ? 2u : 0u) | (Current.bPassage ? 4u : 0u)});
        LastStampTime = Clock;
        bHistory = true;
    }
    Extension->SubmitTrail(Resource, MoveTemp(Frame));
}

void UZMFluidInteractionSubsystem::DrawDebug(AHUD* HUD, UCanvas* Canvas)
{
#if !UE_BUILD_SHIPPING
    const int32 Mode = DebugView.GetValueOnGameThread();
    if (Mode <= 0 || !HUD || !Canvas || !DebugMaterial || !bTrailEnabled ||
        HUD->GetOwningPlayerController() != GetWorld()->GetFirstPlayerController()) return;
    if (!DebugMID) DebugMID = UMaterialInstanceDynamic::Create(DebugMaterial,this);
    DebugMID->SetScalarParameterValue(TEXT("View"), Mode == 4 ? 1.f : float(Mode));
    DebugMID->SetScalarParameterValue(TEXT("Zoom"), Mode == 4 ? 1.f : 3.f);
    const float Size = FMath::Min(400.f, Canvas->SizeY * .65f);
    HUD->DrawMaterial(DebugMID, 12, 32, Size, Size, 0, 0, 1, 1);
    HUD->DrawText(FString::Printf(TEXT("Trail %d   R %.0f   Z %.1f   %.0f cm/s"), Mode, Current.Radius,
        Current.Contact.Z, Current.Velocity.Size2D()), FLinearColor::White, 12, 10);
#endif
}
