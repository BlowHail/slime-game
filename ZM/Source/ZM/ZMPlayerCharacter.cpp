#include "ZMPlayerCharacter.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/SpringArmComponent.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/App.h"
#include "NiagaraComponent.h"
#include "SlimeCombatComponent.h"
#include "SlimeCombatVfxComponent.h"
#include "SlimePassage.h"
#include "SlimeVolumeComponent.h"
#include "ZMCombatAudioSubsystem.h"
#include "ZMInteractionSamplerComponent.h"
#include "ZMRogueGameMode.h"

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
    CombatSystem = CreateDefaultSubobject<USlimeCombatComponent>(TEXT("CombatSystem"));
    InteractionSampler = CreateDefaultSubobject<UZMInteractionSamplerComponent>(TEXT("InteractionSampler"));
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

void AZMPlayerCharacter::TeleportSucceeded(bool bIsATest)
{
    Super::TeleportSucceeded(bIsATest);
    if (!bIsATest && InteractionSampler) InteractionSampler->ResetInteraction();
}

void AZMPlayerCharacter::BeginPlay()
{
    Super::BeginPlay();
    bArenaControls = GetWorld()->GetAuthGameMode<AZMRogueGameMode>() != nullptr;
    if (bArenaControls)
    {
        // Preserve the width of the old camera at the player while narrowing the lens.
        OverheadDistance *= FMath::Tan(FMath::DegreesToRadians(FollowCamera->FieldOfView * 0.5f))
            / FMath::Tan(FMath::DegreesToRadians(ArenaFOV * 0.5f));
        FollowCamera->SetFieldOfView(ArenaFOV);
        CameraBoom->bInheritPitch = false;
        FRotator View = CameraBoom->GetRelativeRotation();
        View.Pitch = -50.f;
        CameraBoom->SetRelativeRotation(View);
        CameraBoom->bEnableCameraLag = false;
        bUseMovementFraming = false;
        ArenaBaseSpeed = GetCharacterMovement()->MaxWalkSpeed;
        // V0.20.0 Hades-style E-Dash: crisp 0.22s invulnerable burst (~246 cm), 2 charges, 0.14s cadence.
        PuddleDurationSeconds = 0.22f;
        PuddleInvulnerableSeconds = PuddleDurationSeconds;
        PuddleCooldownSeconds = 0.14f;
        PuddleSlideSpeed = 1120.f;
        PuddleHoldSlideSpeed = 1120.f;
        PuddleSteeringRateDeg = 320.f;
        PuddleHoldSteeringRateDeg = 320.f;
        DashRechargeSeconds = 0.62f;
        DashCharges = GetMaxDashCharges();
        DashRechargeElapsed = 0.f;
    }
    SetFreeCamera(false);
    CurrentHealth = GetMaxHealth();
    SlimeVolumeControl->AddTickPrerequisiteActor(this);
    SlimeBody->SetVariableBool(TEXT("User.Airborne"), GetCharacterMovement()->IsFalling());
    CameraHeight = GroundHeight = GetActorLocation().Z;
    BaseOffsetZ = CameraBoom->TargetOffset.Z;
    OnCharacterMovementUpdated.AddDynamic(this, &AZMPlayerCharacter::UpdateCameraHeight);
}

void AZMPlayerCharacter::EndPlay(const EEndPlayReason::Type Reason)
{
    if (HitstopRemaining > 0.f && GetWorld())
    {
        UGameplayStatics::SetGlobalTimeDilation(GetWorld(), 1.f);
        HitstopRemaining = 0.f;
    }
    Super::EndPlay(Reason);
}

void AZMPlayerCharacter::SetFreeCamera(bool bEnabled)
{
    // The fixed overhead rig uses a narrow lens and ignores control pitch.
    // Keep free look independent and restore the actual per-blueprint settings.
    if (bEnabled != bFreeCameraActive)
    {
        if (bEnabled)
        {
            bOverheadInheritsPitch = CameraBoom->bInheritPitch;
            OverheadFOV = FollowCamera->FieldOfView;
        }
        CameraBoom->bInheritPitch = bEnabled || bOverheadInheritsPitch;
        FollowCamera->SetFieldOfView(bEnabled ? 75.f : OverheadFOV);
    }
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
    const bool bPuddleIFrame = (IsPuddleSliding() || bCrossingFromPuddle) && PuddleElapsedSeconds < PuddleInvulnerableSeconds;
    const bool bLungeIFrame = (ActionState == ESlimeActionState::HydroLunge);
    return bPuddleIFrame || bLungeIFrame || PostHitInvulnRemaining > 0.f;
}

bool AZMPlayerCharacter::IsPuddleSustained() const
{
    return ActionState == ESlimeActionState::PuddleSlide && PuddleElapsedSeconds >= PuddleDurationSeconds && bPuddleHeld;
}

void AZMPlayerCharacter::SetPuddleHeld(bool bHeld)
{
    bPuddleHeld = bHeld;
}

void AZMPlayerCharacter::SetAttackHeld(bool bHeld)
{
    bAttackHeld = bHeld;
}

float AZMPlayerCharacter::GetMaxHealth() const
{
    const float Bonus = CombatSystem ? FMath::Max(0.f, CombatSystem->BuildStats.BonusMaxHealth) : 0.f;
    const float Mult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.MaxHealthMultiplier, 0.55f, 3.f) : 1.f;
    return FMath::Max(45.f, FMath::RoundToFloat((BaseMaxHealth + Bonus) * Mult));
}

void AZMPlayerCharacter::HealPlayer(float Amount)
{
    if (bIsDead || Amount <= 0.f) return;
    const float MaxHp = GetMaxHealth();
    const float Missing = FMath::Max(0.f, MaxHp - CurrentHealth);
    const float AppliedHeal = FMath::Min(Amount, Missing);
    CurrentHealth = FMath::Clamp(CurrentHealth + AppliedHeal, 0.f, MaxHp);

    // V0.20.1 Overheal Gel Capacitor: converts overflow healing into Gel Shield.
    const float Overflow = Amount - AppliedHeal;
    if (Overflow > 0.f && CombatSystem && CombatSystem->BuildStats.OverhealShieldStacks > 0)
    {
        const float Ratio = FMath::Min(1.0f, 0.50f + 0.25f * static_cast<float>(CombatSystem->BuildStats.OverhealShieldStacks));
        AddShield(Overflow * Ratio);
    }
}

void AZMPlayerCharacter::AddShield(float Amount)
{
    if (bIsDead || Amount <= 0.f) return;
    CurrentShield = FMath::Clamp(CurrentShield + Amount, 0.f, GetMaxShield());
}

void AZMPlayerCharacter::SyncHealthBounds()
{
    const float MaxHp = GetMaxHealth();
    CurrentHealth = FMath::Clamp(CurrentHealth, 0.f, MaxHp);
    CurrentShield = FMath::Clamp(CurrentShield, 0.f, MaxHp * 0.5f);
}

float AZMPlayerCharacter::ApplySlimePlayerDamage(float RawDamage, const FVector& KnockbackImpulse)
{
    if (bIsDead || RawDamage <= 0.f || IsInvulnerable()) return 0.f;
    const float TakenMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.DamageTakenMultiplier, 0.5f, 2.5f) : 1.f;
    float Remaining = FMath::Max(1.f, FMath::RoundToFloat(RawDamage * TakenMult));
    float Absorbed = 0.f;
    if (CurrentShield > 0.f)
    {
        Absorbed = FMath::Min(CurrentShield, Remaining);
        CurrentShield -= Absorbed;
        Remaining -= Absorbed;
    }

    CurrentHealth = FMath::Max(0.f, CurrentHealth - Remaining);
    const float ExtraInvuln = CombatSystem ? FMath::Max(0.f, CombatSystem->BuildStats.InvulnBonusSeconds) : 0.f;
    PostHitInvulnRemaining = FMath::Max(0.f, PostHitInvulnSeconds + ExtraInvuln);
    if (!KnockbackImpulse.IsNearlyZero())
    {
        LaunchCharacter(FVector(KnockbackImpulse.X, KnockbackImpulse.Y, 80.0), false, false);
    }
    AddCameraPunch(-KnockbackImpulse.GetSafeNormal2D() * 14.0 + FVector(0.0, 0.0, -5.0));
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::PlayerHit, 1.0f, 1.0f);
    OnPlayerDamaged.Broadcast(Remaining, Absorbed, GetActorLocation());

    if (CurrentHealth <= 0.f)
    {
        bIsDead = true;
        bAttackHeld = false;
        bPuddleHeld = false;
        bGlideHeld = false;
        CancelLungeCharge();
        if (ActionState == ESlimeActionState::PuddleSlide) EndPuddleSlide();
        if (ActionState == ESlimeActionState::HydroLunge) FinishHydroLunge(false);
        if (ActionState == ESlimeActionState::Attacking) EndAttack(false);
        if (ActionState == ESlimeActionState::Recalling) EndRecall(false);
        if (CombatVfx)
        {
            const FLinearColor Gel = SlimeVolumeControl ? SlimeVolumeControl->GelColor : FLinearColor(0.98f, 0.34f, 0.025f);
            const FLinearColor Core = SlimeVolumeControl ? SlimeVolumeControl->CoreGlowColor : FLinearColor(1.00f, 0.62f, 0.10f);
            CombatVfx->SpawnImpactSplash(GetActorLocation(), FVector::UpVector, 180.f, 26, true, Gel, Core);
        }
        TriggerHitstop(0.045f);
        OnPlayerDied.Broadcast();
    }
    return Remaining + Absorbed;
}

void AZMPlayerCharacter::MarkRoomBoundaryForMovement()
{
    // Keep locomotion and held inputs intact while the room swaps. A movement
    // skill already in flight can't start a second set of procs in the new room.
    bSuppressCrossRoomSlideCombat = IsPuddleSliding() || bCrossingFromPuddle;
    bSuppressCrossRoomLungeImpact = IsHydroLunging();
}

void AZMPlayerCharacter::StopRoomActions()
{
    bAttackHeld = bPuddleHeld = false;
    SetGlideHeld(false);
    CancelLungeCharge();
    if (ActionState == ESlimeActionState::PuddleSlide) EndPuddleSlide();
    if (ActionState == ESlimeActionState::HydroLunge) FinishHydroLunge(false);
    if (ActionState == ESlimeActionState::Attacking) EndAttack(false);
    if (ActionState == ESlimeActionState::Recalling) EndRecall(false);
    AttackBufferRemaining = PuddleBufferRemaining = ComboResetRemaining = 0.f;
    NextComboIndex = CurrentAttackComboIndex = 0;
    if (HitstopRemaining > 0.f) UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
    HitstopRemaining = HitstopCooldownRemaining = 0.f;
    CachedMoveInput = FVector::ZeroVector;
    ConsumeMovementInputVector();
    StopJumping();
    auto* Movement = GetCharacterMovement();
    Movement->ClearAccumulatedForces();
    Movement->StopMovementImmediately();
    Movement->SetMovementMode(MOVE_Walking);
}

void AZMPlayerCharacter::SnapRoomCamera()
{
    CameraPunchOffset = FVector::ZeroVector;
    CameraHeight = GroundHeight = GetActorLocation().Z;
    SetFreeCamera(bFreeCameraActive);
    ApplyCameraOffset();
    if (InteractionSampler) InteractionSampler->ResetInteraction();
}

void AZMPlayerCharacter::RevivePlayer(const FVector& SpawnLocation)
{
    bIsDead = false;
    bAttackHeld = false;
    bPuddleHeld = false;
    bGlideHeld = false;
    DashCharges = GetMaxDashCharges();
    DashRechargeElapsed = 0.f;
    CancelLungeCharge();
    if (ActionState == ESlimeActionState::PuddleSlide) EndPuddleSlide();
    if (ActionState == ESlimeActionState::HydroLunge) FinishHydroLunge(false);
    if (ActionState == ESlimeActionState::Attacking) EndAttack(false);
    if (ActionState == ESlimeActionState::Recalling) EndRecall(false);

    SetActorLocation(SpawnLocation, false, nullptr, ETeleportType::TeleportPhysics);
    if (UCharacterMovementComponent* Movement = GetCharacterMovement())
    {
        Movement->StopMovementImmediately();
    }
    CurrentHealth = GetMaxHealth();
    CurrentShield = 0.f;
    PostHitInvulnRemaining = 1.2f;
    PuddleCooldownRemaining = 0.f;
    AttackCooldownRemaining = 0.f;
    LungeCooldownRemaining = 0.f;
    RecallCooldownRemaining = 0.f;
    if (CombatSystem)
    {
        CombatSystem->ClearAllFieldFluid();
    }
    SetActionState(ESlimeActionState::Normal);
}

void AZMPlayerCharacter::ResetPlayerForNewRun(const FVector& SpawnLocation)
{
    if (CombatSystem)
    {
        CombatSystem->ResetBuildStats();
    }
    if (SlimeVolumeControl)
    {
        SlimeVolumeControl->SetSlimeVolume(1.0f);
    }
    RevivePlayer(SpawnLocation);
    PostHitInvulnRemaining = 0.f;
}

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
void AZMPlayerCharacter::ResetLabTransientState()
{
    // Replay can be pressed on the very frame of a kill or during a buffered input.
    if (HitstopRemaining > 0.f) UGameplayStatics::SetGlobalTimeDilation(this, 1.f);
    HitstopRemaining = HitstopCooldownRemaining = 0.f;
    CameraPunchOffset = FVector::ZeroVector;
    AttackBufferRemaining = PuddleBufferRemaining = ComboResetRemaining = 0.f;
    NextComboIndex = CurrentAttackComboIndex = 0;
    CachedMoveInput = FVector::ZeroVector;
    bGlideHeld = false;
    DashCharges = GetMaxDashCharges();
    DashRechargeElapsed = 0.f;
    ConsumeMovementInputVector();
    StopJumping();
    if (auto* Movement = GetCharacterMovement())
    {
        Movement->ClearAccumulatedForces();
        Movement->SetMovementMode(MOVE_Walking);
    }
}
#endif

void AZMPlayerCharacter::SetGlideHeld(bool bHeld)
{
    bGlideHeld = bHeld;
    if (bArenaControls && SlimeVolumeControl && !IsPuddleSliding() && !bCrossing)
    {
        SlimeVolumeControl->SetPuddleTarget(IsQuickGliding() ? 0.32f : 0.f);
    }
}

bool AZMPlayerCharacter::IsQuickGliding() const
{
    return bArenaControls && bGlideHeld && !bIsDead && !bCrossing && !IsPuddleSliding() && !IsHydroLunging();
}

int32 AZMPlayerCharacter::GetMaxDashCharges() const
{
    return CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.MaxDashCharges, 1, 4) : 2;
}

float AZMPlayerCharacter::GetDashRechargeAlpha() const
{
    const int32 MaxCharges = GetMaxDashCharges();
    if (DashCharges >= MaxCharges) return 1.f;
    const float CdMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.PuddleCooldownMultiplier, 0.35f, 2.f) : 1.f;
    const float ReqTime = FMath::Max(0.18f, DashRechargeSeconds * CdMult);
    return FMath::Clamp(DashRechargeElapsed / ReqTime, 0.f, 1.f);
}

void AZMPlayerCharacter::GrantDashCharge(int32 Amount)
{
    if (!bArenaControls || Amount <= 0) return;
    const int32 MaxCharges = GetMaxDashCharges();
    DashCharges = FMath::Min(MaxCharges, DashCharges + Amount);
    if (DashCharges >= MaxCharges) DashRechargeElapsed = 0.f;
}

void AZMPlayerCharacter::AdvanceDashRecharge(float BonusSeconds)
{
    if (!bArenaControls || BonusSeconds <= 0.f) return;
    const int32 MaxCharges = GetMaxDashCharges();
    if (DashCharges >= MaxCharges) return;
    const float CdMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.PuddleCooldownMultiplier, 0.35f, 2.f) : 1.f;
    const float ReqTime = FMath::Max(0.18f, DashRechargeSeconds * CdMult);
    DashRechargeElapsed += BonusSeconds;
    while (DashRechargeElapsed >= ReqTime && DashCharges < MaxCharges)
    {
        DashRechargeElapsed -= ReqTime;
        ++DashCharges;
    }
    if (DashCharges >= MaxCharges) DashRechargeElapsed = 0.f;
}

bool AZMPlayerCharacter::IsPlayerOnTurf() const
{
    return bArenaControls && CombatSystem && CombatSystem->IsPlayerOnTurf();
}

float AZMPlayerCharacter::GetPuddleCooldownDuration() const
{
    const float CdMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.PuddleCooldownMultiplier, 0.35f, 2.f) : 1.f;
    return PuddleCooldownSeconds * CdMult;
}

float AZMPlayerCharacter::GetLungeCooldownDuration() const
{
    const float CdMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.LungeCooldownMultiplier, 0.35f, 2.f) : 1.f;
    return LungeCooldownSeconds * CdMult;
}

float AZMPlayerCharacter::GetRecallCooldownDuration() const
{
    const float CdMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.RecallCooldownMultiplier, 0.35f, 2.f) : 1.f;
    return RecallCooldownSeconds * CdMult;
}

void AZMPlayerCharacter::TriggerHitstop(float DurationSeconds)
{
    if (DurationSeconds <= 0.f || !GetWorld() || HitstopCooldownRemaining > 0.f) return;
    HitstopRemaining = FMath::Max(HitstopRemaining, FMath::Clamp(DurationSeconds, 0.01f, 0.055f));
    HitstopCooldownRemaining = 0.26f;
    UGameplayStatics::SetGlobalTimeDilation(GetWorld(), 0.08f);
}

void AZMPlayerCharacter::AddCameraPunch(const FVector& PunchOffset)
{
    CameraPunchOffset = (CameraPunchOffset + PunchOffset).GetClampedToMaxSize(36.0);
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

void AZMPlayerCharacter::PrepareArenaWalking(float DeltaSeconds)
{
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    if (!UsesArenaWalking() || !Movement->IsMovingOnGround() || DeltaSeconds <= 0.f) return;

    // Filter once, after all input actions, before CharacterMovement sweeps.
    // Use its post-collision velocity so a blocked direction never stores momentum.
    const FVector Input = ConsumeMovementInputVector().GetClampedToMaxSize2D(1.0);
    const float TargetSpeed = ArenaBaseSpeed * GetMoveInputScale();
    const float Alpha = 1.f - FMath::Pow(1.f - GroundResponse / 60.f, DeltaSeconds * 60.f);
    FVector Next = FMath::Lerp(Movement->Velocity, Input * TargetSpeed, Alpha);
    Next.Z = 0;
    if (Input.IsNearlyZero() && Next.SizeSquared2D() < 1.0) Next = FVector::ZeroVector;

    // Encode the filtered speed as the analog cap too, to avoid a second
    // acceleration pass. Keep full input available above the base walk speed.
    Movement->MaxWalkSpeed = FMath::Max(ArenaBaseSpeed, TargetSpeed);
    Movement->Velocity.X = Next.X;
    Movement->Velocity.Y = Next.Y;
    AddMovementInput(Next.GetSafeNormal2D(), FMath::Min(1.f, float(Next.Size2D()) / Movement->MaxWalkSpeed));
}

float AZMPlayerCharacter::GetArenaGrowthMoveMultiplier() const
{
    constexpr float BonusPerVolume = 0.10f;
    constexpr float MaxGrowthBonus = 0.20f;
    const float BaseVolume = SlimeVolumeControl ? SlimeVolumeControl->GetBaseVolume() : 1.f;
    return 1.f + FMath::Clamp((BaseVolume - 1.f) * BonusPerVolume, 0.f, MaxGrowthBonus);
}

float AZMPlayerCharacter::ComputeArenaFullWalkSpeed() const
{
    const float BuildMoveMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.MoveSpeedMultiplier, 0.5f, 1.6f) : 1.f;
    const float FrenzyMult = CombatSystem ? (CombatSystem->GetFrenzyMoveSpeedMultiplier() * CombatSystem->GetHuntFrenzyMoveSpeedMultiplier()) : 1.f;
    const float TurfMult = IsPlayerOnTurf() ? 1.22f : 1.f;
    return ArenaBaseSpeed * BuildMoveMult * GetArenaGrowthMoveMultiplier() * FrenzyMult * TurfMult;
}

float AZMPlayerCharacter::GetMoveInputScale() const
{
    if (bIsDead) return 0.f;
    const float BuildMoveMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.MoveSpeedMultiplier, 0.5f, 1.6f) : 1.f;
    if (UsesArenaWalking())
    {
        constexpr float ChargeMoveScale = 0.70f;
        const float ActionScale = bLungeCharging ? ChargeMoveScale : 1.f;
        const float FrenzyScale = CombatSystem ? (CombatSystem->GetFrenzyMoveSpeedMultiplier() * CombatSystem->GetHuntFrenzyMoveSpeedMultiplier()) : 1.f;
        const float TurfScale = IsPlayerOnTurf() ? 1.22f : 1.f;
        return BuildMoveMult * GetArenaGrowthMoveMultiplier() * ActionScale * FrenzyScale * TurfScale;
    }
    switch (ActionState)
    {
    case ESlimeActionState::PuddleSlide:
    case ESlimeActionState::PassageCrossing:
    case ESlimeActionState::HydroLunge:
        return 0.f;
    case ESlimeActionState::Attacking:
        return 0.85f * BuildMoveMult;
    case ESlimeActionState::Recalling:
        return 0.65f * BuildMoveMult;
    default:
        return (bLungeCharging ? 0.48f : (bAttackHeld ? 0.88f : 1.f)) * BuildMoveMult;
    }
}

bool AZMPlayerCharacter::RequestPuddleSlide(const FVector& PreferredDirection)
{
    if (const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && !GM->CanPuddleSlide()) return false;
    if (bIsDead || !SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0 || bCrossing)
        return false;

    FVector Dir = PreferredDirection.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = CachedMoveInput.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = AimDirection.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = GetActorForwardVector().GetSafeNormal2D();

    const bool bGrounded = GetCharacterMovement()->IsMovingOnGround();
    const bool bNoDashCharge = bArenaControls && DashCharges <= 0;
    if (ActionState == ESlimeActionState::PuddleSlide || PuddleCooldownRemaining > 0.f || bNoDashCharge || !bGrounded)
    {
        // Buffer early input during jump landing or tail of cooldown.
        if (PuddleInputBufferSeconds > 0.f)
        {
            PuddleBufferRemaining = PuddleInputBufferSeconds;
            BufferedPuddleDir = Dir;
        }
        return false;
    }

    // Hades-style responsive dodge cancel out of attack, recall, or lunge charge.
    CancelLungeCharge();
    if (ActionState == ESlimeActionState::HydroLunge)
    {
        return false;
    }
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
    bSuppressCrossRoomSlideCombat = false;
    AttackBufferRemaining = 0.f;
    if (bArenaControls)
    {
        DashCharges = FMath::Max(0, DashCharges - 1);
    }
    PuddleDirection = Direction.GetSafeNormal2D();
    if (PuddleDirection.IsNearlyZero()) PuddleDirection = GetActorForwardVector().GetSafeNormal2D();
    PuddlePrevLocation = GetActorLocation();
    PuddleSampleCount = 0;
    bPuddleLastFrameStraddled = false;
    LastMeasuredPuddleSpeed = PuddleSlideSpeed;
    LastUnstraddledPuddleSpeed = PuddleSlideSpeed;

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
    if (CombatSystem)
    {
        CombatSystem->TickPuddleCombat(PuddleDirection, true);
    }

    SetActionState(ESlimeActionState::PuddleSlide);
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::PuddleSlide, 1.0f, 0.95f);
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

    // Measure actual post-collision displacement speed before overwriting velocity for this frame.
    const FVector CurLoc = GetActorLocation();
    if (PuddleSampleCount > 0)
    {
        const float ActualDispSpeed = static_cast<float>((CurLoc - PuddlePrevLocation).Size2D()) / FMath::Max(DeltaSeconds, 1e-4f);
        LastMeasuredPuddleSpeed = ActualDispSpeed;
        if (!bPuddleLastFrameStraddled)
        {
            LastUnstraddledPuddleSpeed = ActualDispSpeed;
        }
    }
    PuddlePrevLocation = CurLoc;
    ++PuddleSampleCount;

    // Weight a frame straddling the end of a burst by the time spent at each speed.
    const bool bAllowHoldExtension = !bArenaControls && bPuddleHeld;
    float SlideDt = bAllowHoldExtension ? DeltaSeconds : FMath::Min(DeltaSeconds, PuddleDurationSeconds - PuddleElapsedSeconds);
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
    bPuddleLastFrameStraddled = (!bAllowHoldExtension && SlideDt < DeltaSeconds - UE_SMALL_NUMBER);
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

    if (CombatSystem && !bSuppressCrossRoomSlideCombat)
    {
        CombatSystem->TickPuddleCombat(PuddleDirection, false);
    }

    const bool bReachedMinDuration = PuddleElapsedSeconds + UE_SMALL_NUMBER >= PuddleDurationSeconds;
    const bool bReachedMaxDuration = PuddleMaxHoldDurationSeconds > 0.f && PuddleElapsedSeconds >= PuddleMaxHoldDurationSeconds;
    if (bReachedMaxDuration || (bReachedMinDuration && (bArenaControls || !bPuddleHeld)))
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

    float EffectiveExitCap = PuddleExitSpeedCap;
    const float InputMag = FMath::Clamp(static_cast<float>(CachedMoveInput.Size2D()), 0.f, 1.f);
    const FVector MoveDir = CachedMoveInput.GetSafeNormal2D();
    const bool bKeepForwardMomentum = bArenaControls && !bCrossing && !bIsDead &&
        InputMag > 0.5f && FVector::DotProduct(MoveDir, PuddleDirection) > 0.7f;
    if (bKeepForwardMomentum)
    {
        const float DesiredWalkSpeed = ComputeArenaFullWalkSpeed() * InputMag;
        EffectiveExitCap = DesiredWalkSpeed;
        Movement->MaxWalkSpeed = FMath::Max(SavedMaxWalkSpeed, EffectiveExitCap);
    }

    FVector Horiz(Movement->Velocity.X, Movement->Velocity.Y, 0.0);
    const float CurrentSpeed = static_cast<float>(Horiz.Size());
    const float MeasuredSpeed = (PuddleSampleCount > 1) ? LastMeasuredPuddleSpeed : CurrentSpeed;
    if (bKeepForwardMomentum)
    {
        // Cap by real post-collision displacement speed so wall-pinned slides NEVER receive a free exit boost.
        float CarrySpeed = FMath::Min(CurrentSpeed, MeasuredSpeed);
        if (bPuddleLastFrameStraddled && MeasuredSpeed > 15.f)
        {
            CarrySpeed = FMath::Max(CarrySpeed, LastUnstraddledPuddleSpeed);
        }
        const float FinalSpeed = FMath::Min(CarrySpeed, EffectiveExitCap);
        if (FinalSpeed > 1.f && CurrentSpeed > 1.f)
        {
            Horiz = Horiz.GetSafeNormal() * FinalSpeed;
            Movement->Velocity.X = Horiz.X;
            Movement->Velocity.Y = Horiz.Y;
        }
        else
        {
            Movement->Velocity.X = 0.0;
            Movement->Velocity.Y = 0.0;
        }
    }
    else if (CurrentSpeed > EffectiveExitCap)
    {
        Horiz = Horiz.GetSafeNormal() * EffectiveExitCap;
        Movement->Velocity.X = Horiz.X;
        Movement->Velocity.Y = Horiz.Y;
    }
    bPuddleLastFrameStraddled = false;
    PuddleSampleCount = 0;
    LastMeasuredPuddleSpeed = 0.f;
    LastUnstraddledPuddleSpeed = 0.f;

    if (CombatSystem && !bSuppressCrossRoomSlideCombat)
    {
        CombatSystem->OnPuddleSlideEnded(PuddleDirection);
    }
    bSuppressCrossRoomSlideCombat = false;
    const float CdMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.PuddleCooldownMultiplier, 0.25f, 2.f) : 1.f;
    PuddleCooldownRemaining = PuddleCooldownSeconds * CdMult;
    if (SlimeVolumeControl)
    {
        SlimeVolumeControl->SetPuddleTarget(IsQuickGliding() ? 0.32f : 0.f);
    }

    OnPuddleEnded.Broadcast(PuddleDirection);
    SetActionState(ESlimeActionState::Normal);
}

bool AZMPlayerCharacter::RequestAttack(const FVector& AimDir)
{
    if (const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM &&
        (GM->UsesLegacyExitControls() || GM->IsInputBlockedByModal())) return false;
    if (bIsDead || bCrossing || ActionState == ESlimeActionState::HydroLunge || bLungeCharging ||
        !SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0 || !CombatSystem)
    {
        return false;
    }

    FVector Dir = AimDir.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = AimDirection.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = GetActorForwardVector().GetSafeNormal2D();
    AimDirection = Dir;

    // Puddle-Break Special: attacking during Puddle Slide cancels into a piercing 3D crystal spear!
    if (ActionState == ESlimeActionState::PuddleSlide)
    {
        EndPuddleSlide();
        SetActorRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));
        const bool bHitAny = CombatSystem->ExecutePuddleBreakSpike(Dir);

        AttackDirection = Dir;
        AttackElapsedSeconds = 0.f;
        CurrentAttackComboIndex = 2;
        CurrentAttackRecovery = 0.18f;
        bSavedOrientToMovementForAttack = GetCharacterMovement()->bOrientRotationToMovement;
        GetCharacterMovement()->bOrientRotationToMovement = false;
        GetCharacterMovement()->Velocity.X = Dir.X * 420.0;
        GetCharacterMovement()->Velocity.Y = Dir.Y * 420.0;
        if (bHitAny)
        {
            TriggerHitstop(0.042f);
        }
        AddCameraPunch(Dir * (CameraPunchMagnitudeCm * 1.45) + FVector(0.0, 0.0, -7.0));
        OnSlapTriggered.Broadcast(GetActorLocation(), Dir, CombatSystem->PuddleBreakSpikeLengthCm);
        SetActionState(ESlimeActionState::Attacking);
        return true;
    }

    if (ActionState != ESlimeActionState::Normal && ActionState != ESlimeActionState::Attacking)
    {
        return false;
    }

    // Plan A: Zero-latency axial viscous cast (no 2D fan, no waiting for release).
    int32 ComboFired = 0;
    bool bHeavy = false;
    if (!CombatSystem->TryFireViscousCast(Dir, ComboFired, bHeavy))
    {
        return false;
    }

    AttackDirection = Dir;
    AttackElapsedSeconds = 0.f;
    CurrentAttackComboIndex = ComboFired;
    NextComboIndex = (ComboFired + 1) % 3;
    CurrentAttackRecovery = bHeavy ? 0.18f : 0.12f;
    bAttackHitFired = true;

    if (ActionState != ESlimeActionState::Attacking)
    {
        bSavedOrientToMovementForAttack = GetCharacterMovement()->bOrientRotationToMovement;
        GetCharacterMovement()->bOrientRotationToMovement = false;
        SetActionState(ESlimeActionState::Attacking);
    }
    SetActorRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));

    // 普通射击仅在非竞技场使用物理后坐力；竞技场保留视觉形变与镜头反馈以支持全速走射。
    if (!bArenaControls && GetCharacterMovement()->IsMovingOnGround())
    {
        const double Recoil = bHeavy ? 140.0 : 65.0;
        GetCharacterMovement()->Velocity.X -= Dir.X * Recoil;
        GetCharacterMovement()->Velocity.Y -= Dir.Y * Recoil;
    }
    if (CameraPunchMagnitudeCm > 0.1f)
    {
        const float Punch = CameraPunchMagnitudeCm * (bHeavy ? 0.95f : 0.45f);
        AddCameraPunch(Dir * Punch + FVector(0.0, 0.0, bHeavy ? -5.0 : -2.0));
    }
    OnSlapTriggered.Broadcast(GetActorLocation(), Dir, bHeavy ? CombatSystem->HeavyCastRangeCm : CombatSystem->BaseCastRangeCm);
    return true;
}

void AZMPlayerCharacter::UpdateAttack(float DeltaSeconds)
{
    AttackElapsedSeconds += DeltaSeconds;
    SetActorRotation(FRotator(0.f, AttackDirection.Rotation().Yaw, 0.f));

    // Subtle in-voxel-box fluid recoil/projection pulse (never clips the voxel box boundary).
    const float PulseDur = FMath::Max(0.06f, CurrentAttackRecovery);
    const float T = FMath::Clamp(AttackElapsedSeconds / PulseDur, 0.f, 1.f);
    const float Phase = FMath::Sin((1.f - T) * PI) * (CurrentAttackComboIndex == 2 ? 0.65f : 0.42f);
    if (SlimeVolumeControl)
    {
        SlimeVolumeControl->SetSlapDeform(AttackDirection, 0.f, Phase, 0.f, CurrentAttackComboIndex == 2 ? 62.f : 44.f);
    }

    if (AttackElapsedSeconds >= PulseDur)
    {
        EndAttack(true);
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
    SetActionState(ESlimeActionState::Normal);
}

bool AZMPlayerCharacter::BeginLungeCharge()
{
    if (const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM &&
        (GM->UsesLegacyExitControls() || GM->IsInputBlockedByModal())) return false;
    if (bIsDead || bCrossing || ActionState == ESlimeActionState::HydroLunge || LungeCooldownRemaining > 0.f ||
        !SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0)
    {
        return false;
    }
    if (ActionState == ESlimeActionState::PuddleSlide) EndPuddleSlide();
    if (ActionState == ESlimeActionState::Attacking) EndAttack(false);

    bLungeCharging = true;
    LungeChargeAlpha = InitialLungePower;
    return true;
}

void AZMPlayerCharacter::CancelLungeCharge()
{
    if (!bLungeCharging) return;
    bLungeCharging = false;
    LungeChargeAlpha = 0.f;
    if (SlimeVolumeControl && ActionState != ESlimeActionState::Attacking)
    {
        SlimeVolumeControl->ClearSlapDeform();
    }
}

bool AZMPlayerCharacter::ReleaseLungeCharge(const FVector& AimDir)
{
    if (!bLungeCharging) return false;
    const float Power = FMath::Clamp(LungeChargeAlpha, 0.f, 1.f);
    bLungeCharging = false;
    LungeChargeAlpha = 0.f;

    if (bCrossing || !SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0)
    {
        if (SlimeVolumeControl) SlimeVolumeControl->ClearSlapDeform();
        return false;
    }

    FVector Dir = AimDir.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = AimDirection.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = GetActorForwardVector().GetSafeNormal2D();

    LungeDirection = Dir;
    LungeActivePower = Power;
    bSuppressCrossRoomLungeImpact = false;
    LungeElapsedSeconds = 0.f;
    LungeActiveDuration = FMath::Lerp(LungeMinDurationSeconds, LungeMaxDurationSeconds, Power);

    UCharacterMovementComponent* Movement = GetCharacterMovement();
    UCapsuleComponent* Cap = GetCapsuleComponent();
    bSavedOrientToMovementForLunge = Movement->bOrientRotationToMovement;
    SavedPawnResponseForLunge = Cap->GetCollisionResponseToChannel(ECC_Pawn);
    Movement->bOrientRotationToMovement = false;
    Cap->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);

    SetActorRotation(FRotator(0.f, Dir.Rotation().Yaw, 0.f));
    const float Speed = FMath::Lerp(LungeMinSpeed, LungeMaxSpeed, Power);
    Movement->Velocity = Dir * Speed + FVector(0.0, 0.0, FMath::Lerp(180.0, 320.0, Power));

    if (SlimeVolumeControl)
    {
        SlimeVolumeControl->SetSlapDeform(Dir, 0.f, 0.85f, 0.f, 56.f);
    }

    SetActionState(ESlimeActionState::HydroLunge);
    return true;
}

void AZMPlayerCharacter::UpdateHydroLunge(float DeltaSeconds)
{
    LungeElapsedSeconds += DeltaSeconds;
    const float Speed = FMath::Lerp(LungeMinSpeed, LungeMaxSpeed, LungeActivePower);
    UCharacterMovementComponent* Movement = GetCharacterMovement();
    Movement->Velocity.X = LungeDirection.X * Speed;
    Movement->Velocity.Y = LungeDirection.Y * Speed;
    SetActorRotation(FRotator(0.f, LungeDirection.Rotation().Yaw, 0.f));

    // Early impact if slamming directly into a combat target.
    bool bCollidedTarget = false;
    if (LungeElapsedSeconds > 0.04f && GetWorld())
    {
        TArray<FOverlapResult> Overlaps;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeLungeContact), false, this);
        FCollisionObjectQueryParams ObjParams;
        ObjParams.AddObjectTypesToQuery(ECC_Pawn);
        if (GetWorld()->OverlapMultiByObjectType(Overlaps, GetActorLocation(), FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(64.f), Params))
        {
            for (const FOverlapResult& Ov : Overlaps)
            {
                if (IsValid(Ov.GetActor()) && Ov.GetActor() != this)
                {
                    bCollidedTarget = true;
                    break;
                }
            }
        }
        if (auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); !bCollidedTarget && GM && GM->Crowd.Num())
        {
            TArray<FZMCombatHit> Hits;
            GM->Crowd.Sweep(*GM, GetActorLocation(), GetActorLocation(), 64.f, 0, false, Hits);
            bCollidedTarget = !Hits.IsEmpty();
        }
    }

    if (bCollidedTarget || LungeElapsedSeconds >= LungeActiveDuration)
    {
        FinishHydroLunge(true);
    }
}

void AZMPlayerCharacter::FinishHydroLunge(bool bTriggerImpact)
{
    if (ActionState != ESlimeActionState::HydroLunge) return;

    UCharacterMovementComponent* Movement = GetCharacterMovement();
    UCapsuleComponent* Cap = GetCapsuleComponent();
    Cap->SetCollisionResponseToChannel(ECC_Pawn, SavedPawnResponseForLunge);
    Movement->bOrientRotationToMovement = bSavedOrientToMovementForLunge;
    Movement->Velocity.X *= 0.28;
    Movement->Velocity.Y *= 0.28;

    if (SlimeVolumeControl)
    {
        SlimeVolumeControl->ClearSlapDeform();
    }

    if (bTriggerImpact && CombatSystem && !bSuppressCrossRoomLungeImpact)
    {
        float GainedVol = 0.f;
        float GainedHeal = 0.f;
        const bool bDevoured = CombatSystem->ExecuteHydroLungeImpact(LungeActivePower, GainedVol, GainedHeal);
        if (GainedHeal > 0.f) HealPlayer(GainedHeal);
        AddCameraPunch(LungeDirection * FMath::Lerp(14.0, 24.0, LungeActivePower) + FVector(0.0, 0.0, -10.0));
        if (bDevoured)
        {
            TriggerHitstop(0.048f);
        }
    }

    bSuppressCrossRoomLungeImpact = false;
    const float CdMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.LungeCooldownMultiplier, 0.25f, 2.f) : 1.f;
    LungeCooldownRemaining = LungeCooldownSeconds * CdMult;
    SetActionState(ESlimeActionState::Normal);
}

bool AZMPlayerCharacter::RequestRecall()
{
    if (const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM &&
        (GM->UsesLegacyExitControls() || GM->IsInputBlockedByModal())) return false;
    if (bIsDead || bCrossing || ActionState == ESlimeActionState::HydroLunge || ActionState == ESlimeActionState::Recalling ||
        RecallCooldownRemaining > 0.f || !CombatSystem || CombatSystem->HasRecallInFlight() || CombatSystem->GetReadyRecallBlobCount() == 0 ||
        !SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0)
    {
        return false;
    }

    if (ActionState == ESlimeActionState::PuddleSlide) EndPuddleSlide();
    if (bArenaControls)
    {
        // Returning droplets own their flight. Neither attacks nor charge
        // should have to wait for the recall animation to complete.
        RecallCooldownRemaining = GetRecallCooldownDuration();
    }
    else
    {
        CancelLungeCharge();
        if (ActionState == ESlimeActionState::Attacking) EndAttack(false);
        AttackBufferRemaining = 0.f;
        RecallElapsedSeconds = 0.f;
        SetActionState(ESlimeActionState::Recalling);
    }
    const float Vol = SlimeVolumeControl->GetCurrentVolume();
    OnRecallRequested.Broadcast(GetActorLocation(), Vol);

    const int32 RecalledBlobs = CombatSystem->TriggerViolentRecall();
    if (RecalledBlobs > 0)
    {
        AddCameraPunch(FVector(0.0, 0.0, -7.5));
        TriggerHitstop(0.026f);
    }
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
        const float CdMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.RecallCooldownMultiplier, 0.25f, 2.f) : 1.f;
        RecallCooldownRemaining = RecallCooldownSeconds * CdMult;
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
    if (bCrossing || ActionState == ESlimeActionState::HydroLunge ||
        !GetCharacterMovement()->IsMovingOnGround() || !SlimeVolumeControl || SlimeVolumeControl->ActiveCount <= 0)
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
        CancelLungeCharge();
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

    // Recover global hitstop using real unscaled frame time so dilation never stalls.
    const float RealDt = static_cast<float>(FApp::GetDeltaTime());
    if (HitstopCooldownRemaining > 0.f)
    {
        HitstopCooldownRemaining = FMath::Max(0.f, HitstopCooldownRemaining - RealDt);
    }
    if (HitstopRemaining > 0.f)
    {
        HitstopRemaining = FMath::Max(0.f, HitstopRemaining - RealDt);
        if (HitstopRemaining <= 0.f && GetWorld())
        {
            UGameplayStatics::SetGlobalTimeDilation(GetWorld(), 1.f);
        }
    }

    // Cooldowns and action windows follow game time even when a frame takes over 50 ms.
    const float SafeDt = FMath::Max(0.f, DeltaSeconds);
    if (PuddleCooldownRemaining > 0.f) PuddleCooldownRemaining = FMath::Max(0.f, PuddleCooldownRemaining - SafeDt);
    if (bArenaControls)
    {
        const int32 MaxCharges = GetMaxDashCharges();
        if (DashCharges > MaxCharges) DashCharges = MaxCharges;
        if (DashCharges < MaxCharges && ActionState != ESlimeActionState::PuddleSlide)
        {
            const float CdMult = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.PuddleCooldownMultiplier, 0.35f, 2.f) : 1.f;
            const float ReqTime = FMath::Max(0.18f, DashRechargeSeconds * CdMult);
            DashRechargeElapsed += SafeDt;
            while (DashRechargeElapsed >= ReqTime && DashCharges < MaxCharges)
            {
                DashRechargeElapsed -= ReqTime;
                ++DashCharges;
            }
            if (DashCharges >= MaxCharges) DashRechargeElapsed = 0.f;
        }
        else if (DashCharges >= MaxCharges)
        {
            DashRechargeElapsed = 0.f;
        }
    }
    if (AttackCooldownRemaining > 0.f) AttackCooldownRemaining = FMath::Max(0.f, AttackCooldownRemaining - SafeDt);
    if (LungeCooldownRemaining > 0.f) LungeCooldownRemaining = FMath::Max(0.f, LungeCooldownRemaining - SafeDt);
    if (RecallCooldownRemaining > 0.f) RecallCooldownRemaining = FMath::Max(0.f, RecallCooldownRemaining - SafeDt);
    if (PostHitInvulnRemaining > 0.f) PostHitInvulnRemaining = FMath::Max(0.f, PostHitInvulnRemaining - SafeDt);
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
    else if (ActionState == ESlimeActionState::HydroLunge)
    {
        UpdateHydroLunge(SafeDt);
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

    // Hydro-Lunge compression charge (coils the 3D fluid body backward inside the voxel box).
    if (bLungeCharging && !bCrossing && ActionState == ESlimeActionState::Normal)
    {
        const float ChargeSpeed = CombatSystem ? FMath::Clamp(CombatSystem->BuildStats.LungeChargeSpeedMultiplier, 0.5f, 3.f) : 1.f;
        const float ChargeDur = FMath::Max(0.08f, LungeChargeDurationSeconds);
        LungeChargeAlpha = FMath::Clamp(LungeChargeAlpha + (SafeDt * ChargeSpeed) / ChargeDur, 0.f, 1.f);
        if (!AimDirection.IsNearlyZero())
        {
            SetActorRotation(FRotator(0.f, AimDirection.Rotation().Yaw, 0.f));
        }
        if (SlimeVolumeControl)
        {
            SlimeVolumeControl->SetSlapDeform(AimDirection, 0.f, -LungeChargeAlpha, 0.f, 36.f);
        }
    }

    // Continuous zero-latency auto-fire while Attack (LMB) is held.
    if (bAttackHeld && !bCrossing && !bLungeCharging &&
        (ActionState == ESlimeActionState::Normal || ActionState == ESlimeActionState::Attacking) &&
        CombatSystem && CombatSystem->GetCastCooldownRemaining() <= 0.f)
    {
        RequestAttack(AimDirection);
    }

    if (PuddleBufferRemaining > 0.f)
    {
        PuddleBufferRemaining = FMath::Max(0.f, PuddleBufferRemaining - SafeDt);
        const bool bHasCharge = !bArenaControls || DashCharges > 0;
        if (!bCrossing && ActionState != ESlimeActionState::PuddleSlide && ActionState != ESlimeActionState::HydroLunge &&
            PuddleCooldownRemaining <= 0.f && bHasCharge && GetCharacterMovement()->IsMovingOnGround() &&
            SlimeVolumeControl && SlimeVolumeControl->ActiveCount > 0)
        {
            const FVector Dir = CachedMoveInput.SizeSquared2D() > 0.04 ? CachedMoveInput : BufferedPuddleDir;
            RequestPuddleSlide(Dir);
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
