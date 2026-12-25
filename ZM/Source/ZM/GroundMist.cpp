#include "GroundMist.h"
#include "GroundMistSim.h"
#include "ZMPlayerCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "SceneViewExtension.h"
#include "UObject/ConstructorHelpers.h"

class FGroundMistViewExtension final : public FWorldSceneViewExtension
{
public:
    FGroundMistViewExtension(const FAutoRegister& Reg, UWorld* World) : FWorldSceneViewExtension(Reg,World) {}
    virtual void SetupViewFamily(FSceneViewFamily&) override {}
    virtual void SetupView(FSceneViewFamily&, FSceneView&) override {}
    virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}

    void Submit(const GroundMistSim::FFrame& Frame)
    {
        auto Self = StaticCastSharedRef<FGroundMistViewExtension>(AsShared());
        ENQUEUE_RENDER_COMMAND(MistFrame)([Self,Frame](FRHICommandListImmediate&)
        {
            Self->Pending = Frame;
        });
    }
    virtual void PreRenderBasePass_RenderThread(FRDGBuilder& Graph, bool) override
    {
        if (Pending.Texture.IsValid())
        {
            GroundMistSim::Advance(Graph, Pending);
            Pending.Texture.SafeRelease();
        }
    }
private:
    GroundMistSim::FFrame Pending{};
};

AGroundMist::AGroundMist()
{
    PrimaryActorTick.bCanEverTick = true;
    PrimaryActorTick.TickGroup = TG_PostUpdateWork;
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("MistOrigin"));
    BoundsMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("MistVolume"));
    BoundsMesh->SetupAttachment(RootComponent);
    static ConstructorHelpers::FObjectFinder<UStaticMesh> Cube(TEXT("/Engine/BasicShapes/Cube.Cube"));
    BoundsMesh->SetStaticMesh(Cube.Object);
    BoundsMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BoundsMesh->SetGenerateOverlapEvents(false);
    BoundsMesh->SetCanEverAffectNavigation(false);
    BoundsMesh->SetCastShadow(false);
    BoundsMesh->SetVisibility(false);
    BoundsMesh->SetTranslucentSortPriority(-1);
}

void AGroundMist::BeginPlay()
{
    Super::BeginPlay();
    if (!MistMaterial || GetNetMode()==NM_DedicatedServer)
    {
        SetActorTickEnabled(false);
        return;
    }
    MistMID = UMaterialInstanceDynamic::Create(MistMaterial, this);
    BoundsMesh->SetMaterial(0, MistMID);
    // Composite the hot plumes and embers over the translucent liquid.
    BoundsMesh->SetTranslucentSortPriority(bPoolSteam ? 1 : -1);
    const FVector Location = GetActorLocation();
    Clock = FMath::Fmod(FMath::Abs(Location.X*.018 + Location.Y*.009), 120.);
    ViewExtension = FSceneViewExtensions::NewExtension<FGroundMistViewExtension>(GetWorld());
}

void AGroundMist::EndPlay(const EEndPlayReason::Type Reason)
{
    // Retire the render-thread frame before retiring its target. A dormant
    // room can still own a texture even if it stopped ticking the simulation.
    if (ViewExtension) ViewExtension->Submit({});
    ViewExtension.Reset();
    bSimulating=false;
    BoundsMesh->SetVisibility(false);
    if (MistMID)
    {
        BoundsMesh->SetMaterial(0,nullptr);
        MistMID->ClearParameterValues();
        MistMID=nullptr;
    }
    if (FlowTexture)
    {
        FlowTexture->ReleaseResource();
        FlowTexture=nullptr;
    }
    Super::EndPlay(Reason);
}

void AGroundMist::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (!ViewExtension || !MistMID) return;
    APlayerController* PC = GetWorld()->GetFirstPlayerController();
    AZMPlayerCharacter* Pawn = PC ? Cast<AZMPlayerCharacter>(PC->GetPawn()) : nullptr;
    const FVector Origin = GetActorLocation();
    const FVector Size(FMath::Max(100.,FloorSize.X), FMath::Max(100.,FloorSize.Y), bPoolSteam ? 235. : LayerHeight * 2.2);
    const FVector P = Pawn ? Pawn->GetActorLocation()-Origin : FVector::ZeroVector;
    const double DX = FMath::Max(0., FMath::Abs(P.X)-Size.X*.5);
    const double DY = FMath::Max(0., FMath::Abs(P.Y)-Size.Y*.5);
    bool bVisible = Pawn && Density>0 && DX*DX+DY*DY < FMath::Square(ActivationDistance);
    if (bVisible && DX+DY>0.)
    {
        int32 W,H;
        PC->GetViewportSize(W,H);
        FBox2D Screen(ForceInit);
        for (int32 I=0; I<8; ++I)
        {
            FVector2D Point;
            const FVector Corner((I&1)?.5:-.5,(I&2)?.5:-.5,(I&4)?1.:0.);
            if (PC->ProjectWorldLocationToScreen(Origin+Size*Corner,Point))
                Screen += Point;
        }
        bVisible = !W || !H || (Screen.bIsValid && Screen.Intersect(FBox2D(FVector2D(-8,-8), FVector2D(W+8,H+8))));
    }
    if (!bVisible)
    {
        if (bSimulating)
        {
            BoundsMesh->SetVisibility(false);
            ViewExtension->Submit({});
            bSimulating = false;
        }
        return;
    }

    const int32 N = FMath::Clamp(Resolution,64,384);
    const int32 Width = FMath::Max(32,FMath::RoundToInt(N*Size.X/Size.GetMax()));
    const int32 Height = FMath::Max(32,FMath::RoundToInt(N*Size.Y/Size.GetMax()));
    if (!FlowTexture || FlowTexture->SizeX!=Width || FlowTexture->SizeY!=Height)
    {
        FlowTexture=NewObject<UTextureRenderTarget2D>(this);
        FlowTexture->ClearColor=FLinearColor::Black;
        FlowTexture->Filter=TF_Bilinear;
        FlowTexture->AddressX=FlowTexture->AddressY=TA_Clamp;
        FlowTexture->InitCustomFormat(Width,Height,PF_FloatRGBA,true);
        FlowTexture->UpdateResourceImmediate(true);
        MistMID->SetTextureParameterValue(TEXT("MistField"),FlowTexture);
        bSimulating=false;
    }
    const float Dt = FMath::Min(DeltaSeconds,.05f);
    if (Dt <= 0.f) return;
    Clock+=Dt;
    const bool bAir = Pawn->GetCharacterMovement()->IsFalling();
    const bool bReset = !bSimulating || FVector::DistSquared2D(P,LastPawn)>FMath::Square(220.);
    if (bReset)
    {
        LastPawn=P;
        LastGroundVelocity=FVector2D::ZeroVector;
        bAirborne=bAir;
        ImpactAge=1.f;
    }
    ImpactAge+=Dt;
    if (bAirborne && !bAir && Pawn->GetCharacterMovement()->IsMovingOnGround())
    {
        Impact=P;
        ImpactAge=0.f;
        ImpactStrength=1.f;
    }
    bAirborne=bAir;
    const FVector Velocity=(P-LastPawn)/DeltaSeconds;
    const float Speed=Velocity.Size2D();
    const bool bSlide=Pawn->IsPuddleSliding() || Pawn->IsInPassage();
    const float Fast=FMath::Clamp(Speed/1100.f,0.f,1.f);
    const float Radius=bSlide ? 89.f : 42.f+Fast*28.f;
    const float Strength=bAir ? 0.f : WakeStrength * (bSlide ? 1.18f : .83f);

    // Release only the momentum lost along the OLD direction. Integrating
    // speed differences gives the same kick over one or several braking ticks.
    const FVector2D GroundVelocity = bAir ? FVector2D::ZeroVector : FVector2D(Velocity.X,Velocity.Y);
    const FVector2D Heading = LastGroundVelocity.GetSafeNormal();
    const float PreviousSpeed = LastGroundVelocity.Size();
    const float KeptSpeed = FMath::Max(0., FVector2D::DotProduct(Heading,GroundVelocity));
    const float LostSpeed = bAir ? 0.f : FMath::Max(0.f,PreviousSpeed-KeptSpeed);
    const float Momentum = LostSpeed * FMath::SmoothStep(30.f,190.f,PreviousSpeed) * StopInertia * WakeStrength;
    const float FrontRadius = 58.f+FMath::Clamp(PreviousSpeed*.05f,0.f,55.f);
    const FVector2D OriginXY = FVector2D(P.X,P.Y)+Heading*(FrontRadius*.88f);

    GroundMistSim::FFrame Frame{};
    Frame.Texture=FlowTexture->GameThread_GetRenderTargetResource()->GetRenderTargetTexture();
    if (!Frame.Texture.IsValid()) return;
    Frame.Region=FVector4f(Size.X,Size.Y,Dt,Clock);
    Frame.Wake=FVector4f(P.X,P.Y,LastPawn.X,LastPawn.Y);
    Frame.Force=FVector4f(Velocity.X,Velocity.Y,Radius,Strength);
    Frame.Landing=FVector4f(Impact.X,Impact.Y,ImpactAge,WakeStrength * ImpactStrength);
    Frame.Flow=FVector4f(DriftSpeed,RefillRate,FMath::Max(.15f,WakeLifetime),bReset?1.f:0.f);
    Frame.Release=FVector4f(OriginXY.X,OriginXY.Y,Heading.X*Momentum,Heading.Y*Momentum);
    Frame.Mixing=FVector4f(VelocityDamping,Diffusion,VortexStrength,FrontRadius);
    const float Turn = FVector2D::CrossProduct(Heading, GroundVelocity) *
        FMath::Min(1.f,PreviousSpeed/FMath::Max(Speed,1.f));
    Frame.Vortex=FVector4f(FMath::Max(25.f,VortexRadius),FMath::Max(.2f,VortexLifetime),
        VorticityConfinement,Turn*WakeStrength);

    LastGroundVelocity=GroundVelocity;
    LastPawn=P;
    ViewExtension->Submit(Frame);
    BoundsMesh->SetRelativeLocation(FVector(0,0,Size.Z*.5));
    BoundsMesh->SetRelativeScale3D(Size*.01);
    MistMID->SetVectorParameterValue(TEXT("MistSize"),FLinearColor(Size.X,Size.Y,Size.Z));
    MistMID->SetVectorParameterValue(TEXT("MistOrigin"),FLinearColor(Origin.X,Origin.Y,Origin.Z));
    MistMID->SetVectorParameterValue(TEXT("MistTint"),MistTint);
    MistMID->SetVectorParameterValue(TEXT("HeatSource"),FLinearColor(PoolOffset.X,PoolOffset.Y,bPoolSteam?1.f:0.f));
    MistMID->SetScalarParameterValue(TEXT("MistDepth"),LayerHeight);
    MistMID->SetScalarParameterValue(TEXT("MistDensity"),Density);
    MistMID->SetScalarParameterValue(TEXT("MistSteps"),FMath::Clamp(RaySteps,4,24));
    MistMID->SetScalarParameterValue(TEXT("MistTime"),Clock);
    MistMID->SetScalarParameterValue(TEXT("FilamentContrast"),FilamentContrast);
    MistMID->SetScalarParameterValue(TEXT("EdgeSoftness"),EdgeSoftness);
    BoundsMesh->SetVisibility(true);
    bSimulating=true;
}

void AGroundMist::TriggerCombatImpact(const FVector& WorldLocation, float StrengthMultiplier)
{
    if (!bSimulating) return;
    const FVector Rel = WorldLocation - GetActorLocation();
    const double HalfX = FMath::Max(100.0, FloorSize.X) * 0.5 + 150.0;
    const double HalfY = FMath::Max(100.0, FloorSize.Y) * 0.5 + 150.0;
    if (FMath::Abs(Rel.X) > HalfX || FMath::Abs(Rel.Y) > HalfY) return;

    Impact = Rel;
    ImpactAge = 0.f;
    ImpactStrength = FMath::Clamp(StrengthMultiplier, 0.25f, 3.0f);
}
