#include "ZMPlayerCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "NiagaraComponent.h"
#include "SlimeCombatVfxComponent.h"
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
    Movement->MaxWalkSpeed = 650.f;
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
    CombatVfx = CreateDefaultSubobject<USlimeCombatVfxComponent>(TEXT("CombatVfx"));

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
    bFreeCameraActive = bEnabled;
    CameraAnchor = LastFramingPosition = RecenterOrigin = GetActorLocation();
    LeadHeading = FVector::ZeroVector;
    HeadingTime = 0.f;
    StationaryTime = RecenterDelay + 3.f / FMath::Max(0.5f, RecenterSpeed);
    SlideZoomAlpha = 0.f;
    CameraLead = FVector::ZeroVector;
    CameraBoom->TargetArmLength = bEnabled ? 325.f : OverheadDistance;
    CameraBoom->bDoCollisionTest = bEnabled;
    CameraBoom->bEnableCameraRotationLag = bEnabled;
}

void AZMPlayerCharacter::SetMoveInputVector(const FVector& WorldInput)
{
    CachedMoveInput = FVector(WorldInput.X, WorldInput.Y, 0.0);
}

void AZMPlayerCharacter::SetAimDirection(const FVector& WorldAimDir)
{
    const FVector Dir = WorldAimDir.GetSafeNormal2D();
    if (!Dir.IsNearlyZero())
    {
        AimDirection = Dir;
    }
}

void AZMPlayerCharacter::SetActionState(ESlimeActionState NewState)
{
    if (ActionState == NewState) return;
    const ESlimeActionState OldState = ActionState;
    ActionState = NewState;
    OnActionStateChanged.Broadcast(OldState, NewState);
}

bool AZMPlayerCharacter::IsInvulnerable() const
{
    return (IsPuddleSliding() || bCrossingFromPuddle) && PuddleElapsedSeconds < PuddleInvulnerableSeconds;
}

bool AZMPlayerCharacter::IsPuddleSustained() const
{
    return ActionState == ESlimeActionState::PuddleSlide && PuddleElapsedSeconds >= PuddleDurationSeconds && bPuddleHeld;
}

void AZMPlayerCharacter::SetPuddleHeld(bool bHeld)
{
    bPuddleHeld = bHeld;
}

float AZMPlayerCharacter::GetSlapRadiusCm() const
{
    if (!SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0) return 0.f;
    const float Scale = FMath::Pow(FMath::Max(SlimeVolumeControl->GetCurrentVolume(), 0.05f), 1.f / 3.f);
    const bool bHeavy = ActionState == ESlimeActionState::Attacking && CurrentAttackComboIndex == 2;
    return BaseSlapRadiusCm * Scale * (bHeavy ? HeavySlamRadiusMultiplier : 1.f);
}

float AZMPlayerCharacter::GetSlapHalfAngleDeg() const
{
    const bool bHeavy = ActionState == ESlimeActionState::Attacking && CurrentAttackComboIndex == 2;
    return FMath::Clamp(bHeavy ? FMath::Min(115.f, SlapHalfAngleDeg * 1.25f) : SlapHalfAngleDeg, 20.f, 150.f);
}

float AZMPlayerCharacter::GetDevourRadiusCm() const
{
    if (!SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0) return 0.f;
    const float Scale = FMath::Pow(FMath::Max(SlimeVolumeControl->GetCurrentVolume(), 0.05f), 1.f / 3.f);
    return BaseDevourRadiusCm * Scale;
}

float AZMPlayerCharacter::GetMoveInputScale() const
{
    switch (ActionState)
    {
    case ESlimeActionState::PuddleSlide:
    case ESlimeActionState::PassageCrossing:
        return 0.f;
    case ESlimeActionState::Attacking:
        return FMath::Clamp(AttackMoveSpeedScale, 0.f, 1.f);
    case ESlimeActionState::Recalling:
        return 0.5f;
    default:
        return 1.f;
    }
}

bool AZMPlayerCharacter::RequestPuddleSlide(const FVector& PreferredDirection)
{
    if (!SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0 || bCrossing)
        return false;

    FVector Dir = PreferredDirection.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = CachedMoveInput.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = AimDirection.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = GetActorForwardVector().GetSafeNormal2D();

    const bool bGrounded = GetCharacterMovement()->IsMovingOnGround();
    if (ActionState == ESlimeActionState::PuddleSlide || PuddleCooldownRemaining > 0.f || !bGrounded)
    {
        // Buffer early input during jump landing or tail of cooldown.
        if (PuddleInputBufferSeconds > 0.f)
        {
            PuddleBufferRemaining = PuddleInputBufferSeconds;
            BufferedPuddleDir = Dir;
        }
        return false;
    }

    // Hades-style responsive dodge cancel out of attack or recall.
    if (ActionState == ESlimeActionState::Attacking)
    {
        EndAttack(true);
    }
    else if (ActionState == ESlimeActionState::Recalling)
    {
        EndRecall(true);
    }

    StartPuddleSlide(Dir);
    return true;
}

void AZMPlayerCharacter::StartPuddleSlide(const FVector& Direction)
{
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    UCapsuleComponent* Cap = GetCapsuleComponent();

    PuddleBufferRemaining = 0.f;
    PuddleElapsedSeconds = 0.f;
    AttackBufferRemaining = 0.f;
    PuddleDirection = Direction.GetSafeNormal2D();
    if (PuddleDirection.IsNearlyZero()) PuddleDirection = GetActorForwardVector().GetSafeNormal2D();

    StopJumping();
    SavedMaxWalkSpeed = Movement->MaxWalkSpeed;
    SavedMaxAcceleration = Movement->MaxAcceleration;
    bSavedOrientToMovementForPuddle = Movement->bOrientRotationToMovement;
    SavedPawnResponse = Cap->GetCollisionResponseToChannel(ECC_Pawn);

    // Pass through enemy pawns while still respecting walls, gates, and abyss barriers.
    Cap->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
    Movement->bOrientRotationToMovement = false;
    Movement->MaxWalkSpeed = PuddleSlideSpeed;
    Movement->MaxAcceleration = FMath::Max(SavedMaxAcceleration, 16000.f);
    SetActorRotation(FRotator(0.f, PuddleDirection.Rotation().Yaw, 0.f));
    Movement->Velocity.X = PuddleDirection.X * PuddleSlideSpeed;
    Movement->Velocity.Y = PuddleDirection.Y * PuddleSlideSpeed;

    if (SlimeVolumeControl)
    {
        SlimeVolumeControl->SetPuddleTarget(1.f);
    }

    SetActionState(ESlimeActionState::PuddleSlide);
    OnPuddleStarted.Broadcast(PuddleDirection);
}

void AZMPlayerCharacter::PreparePuddleMovement(float DeltaSeconds)
{
    if (!IsPuddleSliding() || DeltaSeconds <= 0.f) return;
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (!SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0 || !Movement->IsMovingOnGround())
    {
        EndPuddleSlide();
        return;
    }

    // Weight a frame straddling the end of a burst by the time spent at each speed.
    float SlideDt = bPuddleHeld ? DeltaSeconds : FMath::Min(DeltaSeconds, PuddleDurationSeconds - PuddleElapsedSeconds);
    if (PuddleMaxHoldDurationSeconds > 0.f)
        SlideDt = FMath::Min(SlideDt, PuddleMaxHoldDurationSeconds - PuddleElapsedSeconds);
    if (SlideDt <= UE_SMALL_NUMBER)
    {
        EndPuddleSlide();
        return;
    }
    const float BurstDt = FMath::Clamp(PuddleDurationSeconds - PuddleElapsedSeconds, 0.f, SlideDt);
    const float HoldDt = SlideDt - BurstDt;
    const float Speed = (PuddleSlideSpeed * BurstDt + PuddleHoldSlideSpeed * HoldDt) / DeltaSeconds;
    Movement->MaxWalkSpeed = Speed;

    if (CachedMoveInput.SizeSquared2D() > 0.04)
    {
        const FRotator CurrentRot(0.f, PuddleDirection.Rotation().Yaw, 0.f);
        const FRotator DesiredRot(0.f, CachedMoveInput.GetSafeNormal2D().Rotation().Yaw, 0.f);
        const float SteerDegrees = BurstDt * PuddleSteeringRateDeg + HoldDt * PuddleHoldSteeringRateDeg;
        const FRotator Steered = FMath::RInterpConstantTo(CurrentRot, DesiredRot, 1.f, SteerDegrees);
        PuddleDirection = Steered.Vector().GetSafeNormal2D();
    }

    SetActorRotation(FRotator(0.f, PuddleDirection.Rotation().Yaw, 0.f));

    ConsumeMovementInputVector();
    Movement->Velocity.X = PuddleDirection.X * Speed;
    Movement->Velocity.Y = PuddleDirection.Y * Speed;
    AddMovementInput(PuddleDirection, 1.f);
}

void AZMPlayerCharacter::UpdatePuddleSlide(float DeltaSeconds)
{
    PuddleElapsedSeconds += DeltaSeconds;
    if (!SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0 || !GetCharacterMovement()->IsMovingOnGround())
    {
        EndPuddleSlide();
        return;
    }
    if (TryEnterPassage(PuddleDirection, true)) return;
    const bool bReachedMinDuration = PuddleElapsedSeconds + UE_SMALL_NUMBER >= PuddleDurationSeconds;
    const bool bReachedMaxDuration = PuddleMaxHoldDurationSeconds > 0.f && PuddleElapsedSeconds >= PuddleMaxHoldDurationSeconds;
    if (bReachedMaxDuration || (bReachedMinDuration && !bPuddleHeld))
    {
        EndPuddleSlide();
    }
}

void AZMPlayerCharacter::EndPuddleSlide()
{
    if (!IsPuddleSliding() && !bCrossingFromPuddle) return;
    bCrossingFromPuddle = false;

    UCharacterMovementComponent* Movement = GetCharacterMovement();
    UCapsuleComponent* Cap = GetCapsuleComponent();

    Cap->SetCollisionResponseToChannel(ECC_Pawn, SavedPawnResponse);
    Movement->MaxWalkSpeed = SavedMaxWalkSpeed;
    Movement->MaxAcceleration = SavedMaxAcceleration;
    Movement->bOrientRotationToMovement = bSavedOrientToMovementForPuddle;

    FVector Horiz(Movement->Velocity.X, Movement->Velocity.Y, 0.0);
    if (Horiz.Size() > PuddleExitSpeedCap)
    {
        Horiz = Horiz.GetSafeNormal() * PuddleExitSpeedCap;
        Movement->Velocity.X = Horiz.X;
        Movement->Velocity.Y = Horiz.Y;
    }

    PuddleCooldownRemaining = PuddleCooldownSeconds;
    if (SlimeVolumeControl)
    {
        SlimeVolumeControl->SetPuddleTarget(0.f);
    }

    OnPuddleEnded.Broadcast(PuddleDirection);
    SetActionState(ESlimeActionState::Normal);
}

bool AZMPlayerCharacter::RequestAttack(const FVector& AimDir)
{
    if ((ActionState != ESlimeActionState::Normal && ActionState != ESlimeActionState::Attacking) ||
        !SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0)
    {
        return false;
    }

    FVector Dir = AimDir.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = AimDirection.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = GetActorForwardVector().GetSafeNormal2D();

    if (ActionState == ESlimeActionState::Attacking || AttackCooldownRemaining > 0.f)
    {
        const float UntilReady = ActionState == ESlimeActionState::Attacking
            ? CurrentAttackWindup + CurrentAttackActive + CurrentAttackRecovery - AttackElapsedSeconds + AttackCooldownSeconds
            : AttackCooldownRemaining;
        if (AttackInputBufferSeconds <= 0.f || UntilReady > AttackInputBufferSeconds + UE_SMALL_NUMBER) return false;
        BufferedAttackDir = Dir;
        AttackBufferRemaining = AttackInputBufferSeconds;
        return true;
    }
    AttackBufferRemaining = 0.f;
    AimDirection = Dir;
    AttackDirection = Dir;
    AttackElapsedSeconds = 0.f;
    bAttackHitFired = false;
    bAttackSquashActive = false;

    CurrentAttackComboIndex = ComboResetRemaining > 0.f ? NextComboIndex : 0;
    // Hit 0: L->R whip (-1), Hit 1: R->L whip (+1), Hit 2: Heavy center broad wave slam (0)
    CurrentAttackSweepSide = CurrentAttackComboIndex == 0 ? -1.f : (CurrentAttackComboIndex == 1 ? 1.f : 0.f);
    const bool bHeavy = CurrentAttackComboIndex == 2;
    CurrentAttackWindup = bHeavy ? AttackWindupSeconds * 1.35f : AttackWindupSeconds;
    CurrentAttackActive = bHeavy ? AttackActiveSeconds * 1.15f : AttackActiveSeconds;
    CurrentAttackRecovery = bHeavy ? AttackRecoverySeconds * 1.25f : AttackRecoverySeconds;

    UCharacterMovementComponent* Movement = GetCharacterMovement();
    bSavedOrientToMovementForAttack = Movement->bOrientRotationToMovement;
    Movement->bOrientRotationToMovement = false;
    SetActorRotation(FRotator(0.f, AttackDirection.Rotation().Yaw, 0.f));

    SetActionState(ESlimeActionState::Attacking);
    return true;
}

void AZMPlayerCharacter::UpdateAttack(float DeltaSeconds)
{
    AttackElapsedSeconds += DeltaSeconds;
    SetActorRotation(FRotator(0.f, AttackDirection.Rotation().Yaw, 0.f));

    const bool bHeavy = CurrentAttackComboIndex == 2;
    const float ActiveEnd = CurrentAttackWindup + CurrentAttackActive;
    const float TotalDuration = ActiveEnd + CurrentAttackRecovery;
    const float EffectiveRadius = GetSlapRadiusCm();
    const float PseudopodReach = FMath::Clamp(EffectiveRadius * SlapPseudopodReachScale, 40.f, 155.f);

    // Compute smooth 3D Niagara pseudopod deformation phase: coil back (-1) -> whip strike (+1) -> viscous retract (0)
    float Phase = 0.f;
    float Sweep = -1.f;
    if (AttackElapsedSeconds < CurrentAttackWindup)
    {
        const float W = FMath::Clamp(AttackElapsedSeconds / FMath::Max(0.01f, CurrentAttackWindup), 0.f, 1.f);
        Phase = -FMath::Sin(W * (PI * 0.5f));
        Sweep = -1.f;
    }
    else if (AttackElapsedSeconds < ActiveEnd)
    {
        const float T = FMath::Clamp((AttackElapsedSeconds - CurrentAttackWindup) / FMath::Max(0.01f, CurrentAttackActive), 0.f, 1.f);
        Phase = FMath::Clamp(FMath::Lerp(0.15f, 1.0f, FMath::Clamp(T / 0.18f, 0.f, 1.f)), 0.f, 1.f);
        Sweep = FMath::Lerp(-1.f, 1.f, FMath::InterpEaseOut(0.f, 1.f, T, 1.6f));
    }
    else
    {
        const float R = FMath::Clamp((AttackElapsedSeconds - ActiveEnd) / FMath::Max(0.01f, CurrentAttackRecovery), 0.f, 1.f);
        Phase = FMath::InterpEaseInOut(1.f, 0.f, R, 1.8f);
        Sweep = 1.f;
    }

    if (SlimeVolumeControl)
    {
        SlimeVolumeControl->SetSlapDeform(AttackDirection, CurrentAttackSweepSide, Phase, Sweep, PseudopodReach);
    }

    if (!bAttackHitFired && AttackElapsedSeconds >= CurrentAttackWindup)
    {
        bAttackHitFired = true;
        NextComboIndex = (CurrentAttackComboIndex + 1) % 3;
        const float HalfA = GetSlapHalfAngleDeg();
        OnSlapTriggered.Broadcast(GetActorLocation(), AttackDirection, EffectiveRadius);

        const float HalfH = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
        const FVector FootOrigin = GetActorLocation() - FVector(0.0, 0.0, HalfH);
        if (CombatVfx && SlimeVolumeControl)
        {
            const float ArcDur = bHeavy ? 0.28f : 0.22f;
            CombatVfx->PlaySlapArc(FootOrigin, AttackDirection, EffectiveRadius, CurrentAttackSweepSide,
                HalfA, ArcDur, SlimeVolumeControl->GelColor, SlimeVolumeControl->CoreGlowColor);
            CombatVfx->SpawnSlapSplash(FootOrigin, AttackDirection, EffectiveRadius, CurrentAttackSweepSide,
                HalfA, bHeavy ? 28 : 18, SlimeVolumeControl->GelColor, SlimeVolumeControl->CoreGlowColor);
        }

        if (CameraPunchMagnitudeCm > 0.1f)
        {
            const float Punch = CameraPunchMagnitudeCm * (bHeavy ? 1.55f : 1.0f);
            CameraPunchOffset = AttackDirection * Punch + FVector(0.0, 0.0, bHeavy ? -9.0 : -4.5);
        }

        // Subtle anchored step-in on strike frame (keeps the rear body planted while pseudopod whips out).
        if (AttackLungeSpeed > 0.f && GetCharacterMovement()->IsMovingOnGround())
        {
            const float StepSpd = AttackLungeSpeed * (bHeavy ? 1.25f : 1.0f);
            FVector& Vel = GetCharacterMovement()->Velocity;
            Vel.X = AttackDirection.X * StepSpd;
            Vel.Y = AttackDirection.Y * StepSpd;
        }

#if !UE_BUILD_SHIPPING
        if (bDrawCombatDebug && GetWorld() && EffectiveRadius > 1.f)
        {
            const FVector Origin = FootOrigin + FVector(0.0, 0.0, 5.0);
            const FColor ArcColor(255, 195, 55);
            const float BaseYaw = AttackDirection.Rotation().Yaw;
            const float HalfArc = HalfA;
            constexpr int32 Segments = 14;
            FVector PrevPt = Origin;
            for (int32 I = 0; I <= Segments; ++I)
            {
                const float Alpha = static_cast<float>(I) / Segments;
                const float Yaw = BaseYaw - HalfArc + (2.f * HalfArc * Alpha);
                const FVector Dir = FRotator(0.f, Yaw, 0.f).Vector();
                const FVector Pt = Origin + Dir * EffectiveRadius;
                if (I == 0 || I == Segments)
                {
                    DrawDebugLine(GetWorld(), Origin, Pt, ArcColor, false, 0.24f, 0, 3.0f);
                }
                if (I > 0)
                {
                    DrawDebugLine(GetWorld(), PrevPt, Pt, ArcColor, false, 0.24f, 0, 3.5f);
                }
                PrevPt = Pt;
            }
            DrawDebugDirectionalArrow(GetWorld(), Origin, Origin + AttackDirection * EffectiveRadius, 28.f, FColor(255, 240, 140), false, 0.24f, 0, 3.0f);
        }
#endif
    }

    if (AttackElapsedSeconds >= TotalDuration)
    {
        EndAttack(true);
        AttackCooldownRemaining = FMath::Max(0.f, AttackCooldownRemaining - (AttackElapsedSeconds - TotalDuration));
    }
}

void AZMPlayerCharacter::EndAttack(bool bStartCooldown)
{
    if (ActionState != ESlimeActionState::Attacking) return;
    if (SlimeVolumeControl)
    {
        SlimeVolumeControl->ClearSlapDeform();
    }
    GetCharacterMovement()->bOrientRotationToMovement = bSavedOrientToMovementForAttack;
    if (bStartCooldown)
    {
        AttackCooldownRemaining = AttackCooldownSeconds;
        if (bAttackHitFired) ComboResetRemaining = ComboResetSeconds;
    }
    SetActionState(ESlimeActionState::Normal);
}

bool AZMPlayerCharacter::RequestRecall()
{
    if (ActionState != ESlimeActionState::Normal || RecallCooldownRemaining > 0.f ||
        !SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0)
    {
        return false;
    }

    AttackBufferRemaining = 0.f;
    RecallElapsedSeconds = 0.f;
    SetActionState(ESlimeActionState::Recalling);
    const float Vol = SlimeVolumeControl->GetCurrentVolume();
    OnRecallRequested.Broadcast(GetActorLocation(), Vol);

    const float HalfH = GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    const FVector FootOrigin = GetActorLocation() - FVector(0.0, 0.0, HalfH);
    const float OuterR = FMath::Max(180.f, GetSlapRadiusCm() * 1.75f);
    if (CombatVfx)
    {
        CombatVfx->PlayRecallPulse(FootOrigin, OuterR, 0.34f, SlimeVolumeControl->GelColor, SlimeVolumeControl->CoreGlowColor);
        CombatVfx->SpawnRecallDroplets(FootOrigin, OuterR, 18, SlimeVolumeControl->GelColor, SlimeVolumeControl->CoreGlowColor);
    }
#if !UE_BUILD_SHIPPING
    if (bDrawCombatDebug && GetWorld())
    {
        const FVector Origin = FootOrigin + FVector(0.0, 0.0, 5.0);
        DrawDebugCircle(GetWorld(), Origin, OuterR, 32, FColor(60, 235, 175), false, 0.28f, 0, 3.0f, FVector(1,0,0), FVector(0,1,0), false);
        DrawDebugCircle(GetWorld(), Origin, OuterR * 0.55f, 24, FColor(255, 210, 80), false, 0.22f, 0, 2.5f, FVector(1,0,0), FVector(0,1,0), false);
    }
#endif
    return true;
}

void AZMPlayerCharacter::UpdateRecall(float DeltaSeconds)
{
    RecallElapsedSeconds += DeltaSeconds;
    if (RecallElapsedSeconds >= RecallDurationSeconds)
    {
        EndRecall(true);
    }
}

void AZMPlayerCharacter::EndRecall(bool bStartCooldown)
{
    if (ActionState != ESlimeActionState::Recalling) return;
    if (bStartCooldown)
    {
        RecallCooldownRemaining = RecallCooldownSeconds;
    }
    SetActionState(ESlimeActionState::Normal);
}

bool AZMPlayerCharacter::CanStandAt(const FVector& Location) const
{
    const auto* Cap = GetCapsuleComponent();
    const float Radius = bCrossing ? NormalRadius * Cap->GetShapeScale() : Cap->GetScaledCapsuleRadius();
    const auto Shape = FCollisionShape::MakeCapsule(Radius, Cap->GetScaledCapsuleHalfHeight());
    const FCollisionQueryParams Query(SCENE_QUERY_STAT(SlimeExit), false, this);
    FCollisionResponseContainer ResponseContainer = Cap->GetCollisionResponseToChannels();
    if (ActionState == ESlimeActionState::PuddleSlide)
    {
        ResponseContainer.SetResponse(ECC_Pawn, SavedPawnResponse);
    }
    const FCollisionResponseParams Responses(ResponseContainer);
    const auto Channel = Cap->GetCollisionObjectType();
    // Use normal collision here, including the gate and its host wall.
    if (GetWorld()->OverlapBlockingTestByChannel(Location, FQuat::Identity, Channel, Shape, Query, Responses))
        return false;
    FHitResult Floor;
    return GetWorld()->SweepSingleByChannel(Floor, Location, Location - FVector(0,0,12),
        FQuat::Identity, Channel, Shape, Query, Responses) && GetCharacterMovement()->IsWalkable(Floor);
}

bool AZMPlayerCharacter::TryEnterPassage(const FVector& Input, bool bFromPuddle)
{
    if (bCrossing || !GetCharacterMovement()->IsMovingOnGround() || !SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0)
        return false;

    const bool bPuddleActive = bFromPuddle || ActionState == ESlimeActionState::PuddleSlide;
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
            !Zone->GetRoute(Start, Input, Cap->GetScaledCapsuleRadius(), Cap->GetScaledCapsuleHalfHeight(), Exit, bPuddleActive) ||
            !CanStandAt(Exit)) continue;

        UPrimitiveComponent* Wall = IsValid(Zone->WallSegment) ? Zone->WallSegment->GetStaticMeshComponent() : nullptr;
        FCollisionQueryParams Query(SCENE_QUERY_STAT(SlimePassage), false, this);
        Query.AddIgnoredComponent(Portal->Gate.Get());
        if (Wall) Query.AddIgnoredComponent(Wall);
        const float TransitRadius = FMath::Min(8.f, Cap->GetUnscaledCapsuleRadius());
        const auto Shape = FCollisionShape::MakeCapsule(TransitRadius * Cap->GetShapeScale(), Cap->GetScaledCapsuleHalfHeight());
        FCollisionResponseContainer SweepContainer = Cap->GetCollisionResponseToChannels();
        if (ActionState == ESlimeActionState::PuddleSlide)
        {
            SweepContainer.SetResponse(ECC_Pawn, SavedPawnResponse);
        }
        if (GetWorld()->SweepTestByChannel(Start, Exit, FQuat::Identity, Cap->GetCollisionObjectType(),
            Shape, Query, FCollisionResponseParams(SweepContainer))) continue;

        AttackBufferRemaining = 0.f;
        if (ActionState == ESlimeActionState::PuddleSlide)
        {
            // Restore pawn blocking for transit. Preserve the original slide clock and saved settings.
            Cap->SetCollisionResponseToChannel(ECC_Pawn, SavedPawnResponse);
        }
        else if (ActionState == ESlimeActionState::Attacking)
        {
            EndAttack(true);
        }
        else if (ActionState == ESlimeActionState::Recalling)
        {
            EndRecall(true);
        }

        Passage = Zone;
        PassageStart = Start;
        PassageEnd = Exit;
        bCrossingFromPuddle = bPuddleActive;
        CrossingSpeed = bCrossingFromPuddle ? FMath::Max(Zone->PassageSpeed, PuddlePassageSpeed) : FMath::Max(50.f, Zone->PassageSpeed);
        NormalRadius = Cap->GetUnscaledCapsuleRadius();
        bCrossing = true;
        bReturning = false;
        if (bCrossingFromPuddle && SlimeVolumeControl)
        {
            SlimeVolumeControl->SetPuddleTarget(1.f);
        }
        SetActionState(ESlimeActionState::PassageCrossing);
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
    // Cooldowns and action windows follow game time even when a frame takes over 50 ms.
    const float SafeDt = FMath::Max(0.f, DeltaSeconds);
    if (PuddleCooldownRemaining > 0.f) PuddleCooldownRemaining = FMath::Max(0.f, PuddleCooldownRemaining - SafeDt);
    if (AttackCooldownRemaining > 0.f) AttackCooldownRemaining = FMath::Max(0.f, AttackCooldownRemaining - SafeDt);
    if (RecallCooldownRemaining > 0.f) RecallCooldownRemaining = FMath::Max(0.f, RecallCooldownRemaining - SafeDt);
    if (ComboResetRemaining > 0.f && ActionState != ESlimeActionState::Attacking)
    {
        ComboResetRemaining = FMath::Max(0.f, ComboResetRemaining - SafeDt);
    }
    if (!CameraPunchOffset.IsNearlyZero(0.05))
    {
        CameraPunchOffset = FMath::VInterpTo(CameraPunchOffset, FVector::ZeroVector, SafeDt, 20.f);
        if (CameraPunchOffset.IsNearlyZero(0.05)) CameraPunchOffset = FVector::ZeroVector;
    }

    if (bCrossing)
    {
        if (bCrossingFromPuddle) PuddleElapsedSeconds += SafeDt;
        UpdatePassage(SafeDt);
    }
    else if (IsPuddleSliding())
    {
        UpdatePuddleSlide(SafeDt);
    }
    else if (ActionState == ESlimeActionState::Attacking)
    {
        UpdateAttack(SafeDt);
    }
    else if (ActionState == ESlimeActionState::Recalling)
    {
        UpdateRecall(SafeDt);
    }

    if (PuddleBufferRemaining > 0.f)
    {
        PuddleBufferRemaining = FMath::Max(0.f, PuddleBufferRemaining - SafeDt);
        if (!bCrossing && ActionState != ESlimeActionState::PuddleSlide && PuddleCooldownRemaining <= 0.f &&
            GetCharacterMovement()->IsMovingOnGround() && SlimeVolumeControl && SlimeVolumeControl->ActiveCount > 0)
        {
            const FVector Dir = CachedMoveInput.SizeSquared2D() > 0.04 ? CachedMoveInput : BufferedPuddleDir;
            RequestPuddleSlide(Dir);
        }
    }

    if (AttackBufferRemaining > 0.f)
    {
        if (ActionState == ESlimeActionState::Normal && AttackCooldownRemaining <= UE_SMALL_NUMBER)
        {
            AttackCooldownRemaining = 0.f;
            AttackBufferRemaining = 0.f;
            RequestAttack(BufferedAttackDir);
        }
        else
        {
            AttackBufferRemaining = FMath::Max(0.f, AttackBufferRemaining - SafeDt);
        }
    }

    if (bUseMovementFraming && !bFreeCameraActive)
        UpdateMovementFraming(SafeDt);
    ApplyCameraOffset();
}

void AZMPlayerCharacter::UpdateMovementFraming(float DeltaSeconds)
{
    const FVector Position = GetActorLocation();
    const FVector Velocity = GetVelocity();
    const double Speed = Velocity.Size2D();
    const bool bSliding = IsPuddleSliding() || (bCrossing && bCrossingFromPuddle);
    const bool bMoving = bCrossing || Speed > 2.0;
    const double Travel = FVector::Dist2D(Position, LastFramingPosition);
    LastFramingPosition = Position;
    const float ReturnDuration = 3.f / FMath::Max(0.5f, RecenterSpeed);
    // Detect relocations from player travel, independent of any remaining camera lag.
    if (Travel > FramingDeadZone + MovementLead + 1.f + Speed * DeltaSeconds)
    {
        CameraAnchor = RecenterOrigin = Position;
        CameraLead = LeadHeading = FVector::ZeroVector;
        HeadingTime = 0.f;
        StationaryTime = RecenterDelay + ReturnDuration;
    }

    // Count only sustained travel in the intended direction. Braking and pushing
    // into a wall cannot qualify, even when move input is still held.
    const FVector Heading = Velocity.GetSafeNormal2D();
    const FVector Intent = bSliding ? PuddleDirection : CachedMoveInput.GetSafeNormal2D();
    const bool bTravelling = !bCrossing && Speed > 65.0 && FVector::DotProduct(Heading, Intent) > 0.5;
    if (!bTravelling || FVector::DotProduct(Heading, LeadHeading) < 0.65)
    {
        HeadingTime = 0.f;
        LeadHeading = bTravelling ? Heading : FVector::ZeroVector;
    }
    if (bTravelling)
        HeadingTime = FMath::Min(HeadingTime + DeltaSeconds, MovementLeadDelay + 1.f);

    const bool bConfirmed = bTravelling && HeadingTime >= MovementLeadDelay;
    const bool bReversing = FVector::DotProduct(CameraLead, Heading) < 0.0;
    const bool bClearOldLead = bReversing && CameraLead.SizeSquared2D() > 0.25;
    const double Weight = FMath::SmoothStep(65.0, 625.0, Speed);
    const FVector LeadTarget = bConfirmed && !bClearOldLead ? Heading * (MovementLead * Weight) : FVector::ZeroVector;
    const float LeadRate = bReversing ? 11.f : 5.f;
    CameraLead += (LeadTarget - CameraLead) * (1.f - FMath::Exp(-LeadRate * DeltaSeconds));
    if (CameraLead.IsNearlyZero(0.01)) CameraLead = FVector::ZeroVector;

    // PreviousDesiredLoc is the lagged focus before the boom length and socket
    // offset are applied. Never bake slide zoom or an attack impulse into the hold.
    FVector Focus = CameraBoom->PreviousDesiredLoc;
    Focus.Z = Position.Z;
    const bool bCanBrake = CameraBoom->bEnableCameraLag && CameraBoom->CameraLagSpeed > 0.f
        && CameraPunchOffset.IsNearlyZero() && ActionState != ESlimeActionState::Attacking;
    CameraAnchor.Z = Position.Z;
    if (bMoving)
    {
        StationaryTime = 0.f;
        const FVector Target = Position + CameraLead;
        const FVector Desired = Target + (CameraAnchor - Target).GetClampedToMaxSize(FramingDeadZone);
        // Follow new travel and ease out the prior stop's excess lag separately.
        // A limit based only on travel accumulates lag with every short step.
        const FVector Correction = Desired - CameraAnchor;
        const double CatchUp = Correction.Size() * (1.f - FMath::Exp(-24.f * DeltaSeconds));
        CameraAnchor += Correction.GetClampedToMaxSize(Travel + CatchUp);
        if (bCanBrake && !bSliding && !bCrossing && CachedMoveInput.IsNearlyZero())
        {
            // Taper the spring's remaining travel as the character brakes.
            CameraAnchor = Focus + (CameraAnchor - Focus).GetClampedToMaxSize(Speed / CameraBoom->CameraLagSpeed);
        }
    }
    else
    {
        if (StationaryTime == 0.f)
        {
            RecenterOrigin = bCanBrake ? Focus : CameraAnchor;
        }
        StationaryTime = FMath::Min(StationaryTime + DeltaSeconds, RecenterDelay + ReturnDuration);
        const float Alpha = FMath::SmoothStep(RecenterDelay, RecenterDelay + ReturnDuration, StationaryTime);
        CameraAnchor = FMath::Lerp(RecenterOrigin, Position, Alpha);
        CameraAnchor.Z = Position.Z;
    }

    const float ZoomRate = bSliding ? 8.f : 5.f;
    SlideZoomAlpha += ((bSliding ? 1.f : 0.f) - SlideZoomAlpha) * (1.f - FMath::Exp(-ZoomRate * DeltaSeconds));
    if (SlideZoomAlpha < 0.0001f) SlideZoomAlpha = 0.f;
    CameraBoom->TargetArmLength = OverheadDistance * (1.f + SlideZoomFraction * SlideZoomAlpha);
}

void AZMPlayerCharacter::ApplyCameraOffset()
{
    const FVector Position = GetActorLocation();
    CameraBoom->TargetOffset = CameraPunchOffset;
    if (bUseMovementFraming && !bFreeCameraActive)
    {
        CameraBoom->TargetOffset.X += CameraAnchor.X - Position.X;
        CameraBoom->TargetOffset.Y += CameraAnchor.Y - Position.Y;
    }
    CameraBoom->TargetOffset.Z += BaseOffsetZ + CameraHeight - Position.Z;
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
    if (bCrossingFromPuddle)
    {
        const bool bTimeLeft = PuddleMaxHoldDurationSeconds <= 0.f || PuddleElapsedSeconds < PuddleMaxHoldDurationSeconds;
        if (!bReturning && bPuddleHeld && bTimeLeft && SlimeVolumeControl && SlimeVolumeControl->ActiveCount > 0)
        {
            bCrossingFromPuddle = false;
            Cap->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
            SetActionState(ESlimeActionState::PuddleSlide);
            return;
        }
        EndPuddleSlide();
        return;
    }
    SetActionState(ESlimeActionState::Normal);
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
    ApplyCameraOffset();
}
