#include "GroundMist.h"
#include "GroundMistSim.h"
#include "ZMPlayerCharacter.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/TextureRenderTarget2D.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "ZMFluidInteractionSubsystem.h"
#include "ZMFluidRenderer.h"
#include "UObject/ConstructorHelpers.h"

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
    ViewExtension = UZMFluidInteractionSubsystem::Renderer(GetWorld());
}

void AGroundMist::EndPlay(const EEndPlayReason::Type Reason)
{
    // Retire the render-thread frame before retiring its target. A dormant
    // room can still own a texture even if it stopped ticking the simulation.
    if (ViewExtension) ViewExtension->Remove(GetUniqueID());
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
    const auto* Sample = UZMFluidInteractionSubsystem::FindSample(Pawn);
    const FVector P = Pawn ? (Sample ? Sample->Position : Pawn->GetActorLocation())-Origin : FVector::ZeroVector;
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
            ViewExtension->Remove(GetUniqueID());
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
    const bool bAir = Sample ? !Sample->bGrounded : Pawn->GetCharacterMovement()->IsFalling();
    const bool bReset = !bSimulating || (Sample && Sample->bReset) || FVector::DistSquared2D(P,LastPawn)>FMath::Square(220.);
    if (bReset)
    {
        LastPawn=P;
        LastGroundVelocity=FVector2D::ZeroVector;
        bAirborne=bAir;
        ImpactAge=1.f;
        CombatImpact=FVector4f(0.f,0.f,1.f,0.f);
    }
    ImpactAge+=Dt;
    CombatImpact.Z+=Dt;
    if (!bReset && (Sample ? Sample->bLanded : (bAirborne && !bAir && Pawn->GetCharacterMovement()->IsMovingOnGround())))
    {
        Impact=P;
        ImpactAge=0.f;
        LastPawn=P;
    }
    bAirborne=bAir;
    const FVector Velocity=Sample ? (bReset || Sample->bLanded ? FVector::ZeroVector : Sample->Velocity) : (P-LastPawn)/DeltaSeconds;
    const float Speed=Velocity.Size2D();
    const bool bSlide=Sample ? Sample->bSliding : (Pawn->IsPuddleSliding() || Pawn->IsInPassage());
    const float Fast=FMath::Clamp(Speed/1100.f,0.f,1.f);
    const float Radius=Sample ? FMath::Max(Sample->Radius, bSlide ? 89.f : 42.f+Fast*28.f)
        : (bSlide ? 89.f : 42.f+Fast*28.f);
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
    auto* Output = FlowTexture->GameThread_GetRenderTargetResource();
    if (!Output) return;
    Frame.Region=FVector4f(Size.X,Size.Y,Dt,Clock);
    Frame.Wake=FVector4f(P.X,P.Y,LastPawn.X,LastPawn.Y);
    Frame.Force=FVector4f(Velocity.X,Velocity.Y,Radius,Strength);
    Frame.Landing=FVector4f(Impact.X,Impact.Y,ImpactAge,WakeStrength);
    Frame.CombatImpact=CombatImpact;
    Frame.CombatImpact.W*=WakeStrength;
    Frame.Flow=FVector4f(DriftSpeed,RefillRate,FMath::Max(.15f,WakeLifetime),bReset?1.f:0.f);
    Frame.Release=FVector4f(OriginXY.X,OriginXY.Y,Heading.X*Momentum,Heading.Y*Momentum);
    Frame.Mixing=FVector4f(VelocityDamping,Diffusion,VortexStrength,FrontRadius);
    const float Turn = FVector2D::CrossProduct(Heading, GroundVelocity) *
        FMath::Min(1.f,PreviousSpeed/FMath::Max(Speed,1.f));
    Frame.Vortex=FVector4f(FMath::Max(25.f,VortexRadius),FMath::Max(.2f,VortexLifetime),
        VorticityConfinement,Turn*WakeStrength);

    LastGroundVelocity=GroundVelocity;
    LastPawn=P;
    ViewExtension->SubmitMist(GetUniqueID(), Output, Frame);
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

    CombatImpact = FVector4f(Rel.X, Rel.Y, 0.f, FMath::Clamp(StrengthMultiplier, 0.25f, 3.0f));
}
