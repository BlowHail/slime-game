#include "ZMPlayerCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "NiagaraComponent.h"
#include "SlimeVolumeComponent.h"
#include "SlimePassage.h"

AZMPlayerCharacter::AZMPlayerCharacter()
{
    // Keep the movement core independent of particle growth, even against a wall.
    GetCapsuleComponent()->InitCapsuleSize(33.373039f, 60.f);
    bUseControllerRotationYaw = false;
    JumpMaxHoldTime = 0.35f;

    UCharacterMovementComponent* Movement = GetCharacterMovement();
    Movement->GravityScale = 2.f;
    Movement->JumpZVelocity = 400.f;
    Movement->MaxWalkSpeed = 800.f;
    Movement->MaxAcceleration = 5000.f;
    Movement->bUseSeparateBrakingFriction = true;
    Movement->BrakingDecelerationWalking = 4000.f;
    Movement->BrakingDecelerationFalling = 1000.f;
    Movement->AirControl = 1.f;
    Movement->AirControlBoostMultiplier = 5.f;
    Movement->bOrientRotationToMovement = true;
    Movement->RotationRate = FRotator(0.f, 600.f, 0.f);
    Movement->SetWalkableFloorAngle(45.f);

    SlimeBody = CreateDefaultSubobject<UNiagaraComponent>(TEXT("SlimeBody"));
    SlimeBody->SetupAttachment(GetCapsuleComponent());
    SlimeBody->SetRelativeLocation(FVector(0, 0, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight()));
    SlimeBody->SetAutoActivate(true);
    SlimeVolumeControl = CreateDefaultSubobject<USlimeVolumeComponent>(TEXT("SlimeVolumeControl"));

    CameraBoom = CreateDefaultSubobject<USpringArmComponent>(TEXT("CameraBoom"));
    CameraBoom->SetupAttachment(GetCapsuleComponent());
    CameraBoom->TargetArmLength = OverheadDistance;
    CameraBoom->bDoCollisionTest = false;
    CameraBoom->ProbeSize = 25.f;
    CameraBoom->SocketOffset.Z = 10.f;
    CameraBoom->TargetOffset.Z = 6.f;
    CameraBoom->bUsePawnControlRotation = true;
    CameraBoom->bEnableCameraLag = true;
    CameraBoom->bEnableCameraRotationLag = false;
    CameraBoom->CameraLagSpeed = 50.f;
    CameraBoom->CameraRotationLagSpeed = 50.f;
    CameraBoom->AddTickPrerequisiteComponent(Movement);
    CameraBoom->AddTickPrerequisiteActor(this);

    FollowCamera = CreateDefaultSubobject<UCameraComponent>(TEXT("FollowCamera"));
    FollowCamera->SetupAttachment(CameraBoom, USpringArmComponent::SocketName);
    FollowCamera->SetFieldOfView(75.f);
}

void AZMPlayerCharacter::BeginPlay()
{
    Super::BeginPlay();
    SetFreeCamera(false);
    SlimeVolumeControl->AddTickPrerequisiteActor(this);
    SlimeBody->SetVariableBool(TEXT("User.Airborne"), GetCharacterMovement()->IsFalling());
    CameraHeight = GroundHeight = GetActorLocation().Z;
    BaseOffsetZ = CameraBoom->TargetOffset.Z;
    OnCharacterMovementUpdated.AddDynamic(this, &AZMPlayerCharacter::UpdateCameraHeight);
}

void AZMPlayerCharacter::SetFreeCamera(bool bEnabled)
{
    CameraBoom->TargetArmLength = bEnabled ? 325.f : OverheadDistance;
    CameraBoom->bDoCollisionTest = bEnabled;
    CameraBoom->bEnableCameraRotationLag = bEnabled;
}

bool AZMPlayerCharacter::CanStandAt(const FVector& Location) const
{
    const auto* Cap = GetCapsuleComponent();
    const float Radius = bCrossing ? NormalRadius * Cap->GetShapeScale() : Cap->GetScaledCapsuleRadius();
    const auto Shape = FCollisionShape::MakeCapsule(Radius, Cap->GetScaledCapsuleHalfHeight());
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SlimeExit), false, this);
    const FCollisionResponseParams Responses(Cap->GetCollisionResponseToChannels());
    const auto Channel = Cap->GetCollisionObjectType();
    // Use normal collision here, including the gate and its host wall.
    if (GetWorld()->OverlapBlockingTestByChannel(Location, FQuat::Identity, Channel, Shape, Query, Responses))
        return false;
    FHitResult Floor;
    return GetWorld()->SweepSingleByChannel(Floor, Location, Location - FVector(0,0,12),
        FQuat::Identity, Channel, Shape, Query, Responses) && GetCharacterMovement()->IsWalkable(Floor);
}

bool AZMPlayerCharacter::TryEnterPassage(const FVector& Input)
{
    if (bCrossing || !GetCharacterMovement()->IsMovingOnGround() || SlimeVolumeControl->ActiveCount <= 0)
        return false;

    UCapsuleComponent* Cap = GetCapsuleComponent();
    TArray<AActor*> Nearby;
    Cap->GetOverlappingActors(Nearby, ASlimePassage::StaticClass());
    for (auto* Actor : Nearby)
    {
        auto* Portal = CastChecked<ASlimePassage>(Actor);
        auto* Zone = Portal->PassageComponent.Get();
        const FVector Start = GetActorLocation();
        FVector Exit;
        if (!Zone->IsOverlappingComponent(Cap) ||
            !Zone->GetRoute(Start, Input, Cap->GetScaledCapsuleRadius(), Cap->GetScaledCapsuleHalfHeight(), Exit) ||
            !CanStandAt(Exit)) continue;

        UPrimitiveComponent* Wall = IsValid(Zone->WallSegment) ? Zone->WallSegment->GetStaticMeshComponent() : nullptr;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(SlimePassage), false, this);
        Query.AddIgnoredComponent(Portal->Gate.Get());
        if (Wall) Query.AddIgnoredComponent(Wall);
        const float TransitRadius = FMath::Min(8.f, Cap->GetUnscaledCapsuleRadius());
        const auto Shape = FCollisionShape::MakeCapsule(TransitRadius * Cap->GetShapeScale(), Cap->GetScaledCapsuleHalfHeight());
        if (GetWorld()->SweepTestByChannel(Start, Exit, FQuat::Identity, Cap->GetCollisionObjectType(),
            Shape, Query, FCollisionResponseParams(Cap->GetCollisionResponseToChannels()))) continue;

        Passage = Zone;
        PassageStart = Start;
        PassageEnd = Exit;
        CrossingSpeed = FMath::Max(50.f, Zone->PassageSpeed);
        NormalRadius = Cap->GetUnscaledCapsuleRadius();
        bCrossing = true;
        bReturning = false;
        StopJumping();
        GetCharacterMovement()->StopMovementImmediately();
        GetCharacterMovement()->DisableMovement();
        for (auto* Part : {static_cast<UPrimitiveComponent*>(Portal->Gate.Get()), Wall})
        {
            if (!Part || Cap->GetMoveIgnoreComponents().Contains(Part)) continue;
            Cap->IgnoreComponentWhenMoving(Part, true);
            IgnoredForPassage.Add(Part);
        }
        // Only the radius changes. The feet and the Niagara simulation stay anchored.
        Cap->SetCapsuleRadius(TransitRadius);
        return true;
    }
    return false;
}

void AZMPlayerCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bCrossing) UpdatePassage(DeltaSeconds);
}

void AZMPlayerCharacter::UpdatePassage(float DeltaSeconds)
{
    const bool bExitFree = Passage.IsValid() && Passage->bPassageEnabled && CanStandAt(PassageEnd);
    if (!bExitFree)
        bReturning = true;
    else if (bReturning && !CanStandAt(PassageStart))
        bReturning = false;

    const FVector Goal = bReturning ? PassageStart : PassageEnd;
    const FVector Next = FMath::VInterpConstantTo(GetActorLocation(), Goal, DeltaSeconds, CrossingSpeed);
    FHitResult Hit;
    SetActorLocation(Next, true, &Hit);
    if (Hit.bBlockingHit)
    {
        // A moving obstacle entered the path. Never teleport through a second wall.
        if (!bReturning) bReturning = true;
        else if (bExitFree && FVector::DotProduct(Hit.Normal, PassageEnd - PassageStart) > 0.0)
            bReturning = false;
        return;
    }
    if (GetActorLocation().Equals(Goal, 0.1) && CanStandAt(Goal)) FinishPassage();
}

void AZMPlayerCharacter::FinishPassage()
{
    auto* Cap = GetCapsuleComponent();
    for (const auto& Part : IgnoredForPassage)
        if (Part.IsValid()) Cap->IgnoreComponentWhenMoving(Part.Get(), false);
    IgnoredForPassage.Reset();
    Cap->SetCapsuleRadius(NormalRadius);
    Passage.Reset();
    bCrossing = false;
    GetCharacterMovement()->SetMovementMode(MOVE_Walking);
}

void AZMPlayerCharacter::OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode)
{
    Super::OnMovementModeChanged(PrevMovementMode, PreviousCustomMode);
    // Both the body simulation and wet trace emitter read this flag.
    if (HasActorBegunPlay())
    {
        SlimeBody->SetVariableBool(TEXT("User.Airborne"), GetCharacterMovement()->IsFalling());
    }
}

void AZMPlayerCharacter::UpdateCameraHeight(float DeltaSeconds, FVector OldLocation, FVector OldVelocity)
{
    // Keep the view near the takeoff height during a short jump. Follow long drops.
    const double Z = GetActorLocation().Z;
    if (GetCharacterMovement()->IsMovingOnGround())
    {
        GroundHeight = Z;
    }
    const double Target = FMath::Clamp(GroundHeight, Z - 200.0, Z + 200.0);
    CameraHeight = FMath::FInterpTo(CameraHeight, Target, DeltaSeconds, 2.f);
    CameraBoom->TargetOffset.Z = BaseOffsetZ + CameraHeight - Z;
}
