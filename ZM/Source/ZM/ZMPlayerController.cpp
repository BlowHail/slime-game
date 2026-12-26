#include "ZMPlayerController.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueGameMode.h"
#include "ZMRogueEnemy.h"
#include "SlimeCombatComponent.h"
#include "Engine/World.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Components/CapsuleComponent.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/Character.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"

void AZMPlayerController::BeginPlay()
{
    Super::BeginPlay();
    if (!IsLocalPlayerController()) return;

    OverheadYaw = GetControlRotation().Yaw;
    ApplyCameraMode();
    if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
    {
        if (ensure(PlayerMapping)) Input->AddMappingContext(PlayerMapping, 0);
    }
}

void AZMPlayerController::PlayerTick(float DeltaTime)
{
    Super::PlayerTick(DeltaTime);
    // Enhanced Input has settled for this frame, and character movement hasn't run yet.
    AZMPlayerCharacter* Slime = Cast<AZMPlayerCharacter>(GetPawn());
    if (Slime && Slime->IsPuddleSliding())
    {
        Slime->PreparePuddleMovement(DeltaTime);
    }
    else if (Slime && Slime->UsesArenaWalking())
    {
        Slime->PrepareArenaWalking(DeltaTime);
    }
    if (!IsLocalPlayerController() || !Slime) return;

    AZMRogueGameMode* RogueGM = GetWorld() ? Cast<AZMRogueGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;

    // Roguelike modal & utility hotkeys (only active when AZMRogueGameMode is running).
    if (RogueGM)
    {
        const EZMRogueRunState State = RogueGM->GetRunState();
        if (State == EZMRogueRunState::Drafting)
        {
            if (WasInputKeyJustPressed(EKeys::One) || WasInputKeyJustPressed(EKeys::NumPadOne)) RogueGM->SelectDraftChoice(0);
            else if (WasInputKeyJustPressed(EKeys::Two) || WasInputKeyJustPressed(EKeys::NumPadTwo)) RogueGM->SelectDraftChoice(1);
            else if (WasInputKeyJustPressed(EKeys::Three) || WasInputKeyJustPressed(EKeys::NumPadThree)) RogueGM->SelectDraftChoice(2);
            else if (WasInputKeyJustPressed(EKeys::R)) RogueGM->RerollDraftChoices();
        }
        else if (State == EZMRogueRunState::SummaryPaused)
        {
            if (WasInputKeyJustPressed(EKeys::Tab) || WasInputKeyJustPressed(EKeys::Escape)) RogueGM->CloseSummaryModal();
            else if (WasInputKeyJustPressed(EKeys::R)) RogueGM->StartNewRun();
        }
        else if (State == EZMRogueRunState::Dead)
        {
            if (WasInputKeyJustPressed(EKeys::R) || WasInputKeyJustPressed(EKeys::Enter)) RogueGM->StartNewRun();
        }
        else
        {
            if (WasInputKeyJustPressed(EKeys::Tab)) RogueGM->OpenSummaryModal(true);
            else if (WasInputKeyJustPressed(EKeys::M)) RogueGM->CycleMimicCore();
            else if (WasInputKeyJustPressed(EKeys::F6)) RogueGM->TriggerTestDraft();
            else if (WasInputKeyJustPressed(EKeys::F7))
            {
                const int32 NextBossRoom = ((RogueGM->GetCurrentRoom() / 5) + 1) * 5;
                RogueGM->JumpToRoom(NextBossRoom);
            }
        }

        if (RogueGM->IsInputBlockedByModal() || Slime->IsDead())
        {
            Slime->SetAttackHeld(false);
            Slime->SetPuddleHeld(false);
            Slime->CancelLungeCharge();
            bLungeHeldFromKey = false;
            return;
        }
    }

    if (!bFreeLook)
    {
        FVector AimDir;
        if (GetCursorGroundDirection(AimDir))
        {
            Slime->SetAimDirection(AimDir);
        }
    }

    // Keep LMB hold-to-auto-fire responsive even when IA_Attack uses a Pressed-only trigger.
    const bool bLmbHeld = IsInputKeyDown(EKeys::LeftMouseButton);
    Slime->SetAttackHeld(bAttackHeldFromAction || bLmbHeld);

    // Zero-asset fallback for Hydro-Lunge charge/release (Q key + optional Right Mouse Button).
    if (!UGameplayStatics::IsGamePaused(this))
    {
        const bool bKeyDown = IsInputKeyDown(EKeys::Q) || (bEnableRightMouseLunge && IsInputKeyDown(EKeys::RightMouseButton));
        if (bKeyDown && !bLungeHeldFromKey)
        {
            bLungeHeldFromKey = true;
            Slime->BeginLungeCharge();
        }
        else if (!bKeyDown && bLungeHeldFromKey)
        {
            bLungeHeldFromKey = false;
            Slime->ReleaseLungeCharge(ResolveAimDirection(Slime));
        }
    }
}

void AZMPlayerController::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
    {
        if (PlayerMapping) Input->RemoveMappingContext(PlayerMapping);
    }
    Super::EndPlay(Reason);
}

void AZMPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();
    auto* Input = Cast<UEnhancedInputComponent>(InputComponent);
    if (!ensure(Input && MoveAction && LookAction && JumpAction && PauseAction)) return;

    Input->BindAction(MoveAction, ETriggerEvent::Triggered, this, &ThisClass::Move);
    Input->BindAction(MoveAction, ETriggerEvent::Completed, this, &ThisClass::StopMove);
    Input->BindAction(MoveAction, ETriggerEvent::Canceled, this, &ThisClass::StopMove);
    Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &ThisClass::Look);
    Input->BindAction(JumpAction, ETriggerEvent::Started, this, &ThisClass::StartJump);
    Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &ThisClass::EndJump);
    Input->BindAction(JumpAction, ETriggerEvent::Canceled, this, &ThisClass::EndJump);
    Input->BindAction(PauseAction, ETriggerEvent::Triggered, this, &ThisClass::TogglePause);
    if (PuddleAction)
    {
        Input->BindAction(PuddleAction, ETriggerEvent::Started, this, &ThisClass::StartPuddle);
        Input->BindAction(PuddleAction, ETriggerEvent::Completed, this, &ThisClass::StopPuddle);
        Input->BindAction(PuddleAction, ETriggerEvent::Canceled, this, &ThisClass::StopPuddle);
    }
    if (AttackAction)
    {
        Input->BindAction(AttackAction, ETriggerEvent::Started, this, &ThisClass::StartAttack);
        Input->BindAction(AttackAction, ETriggerEvent::Completed, this, &ThisClass::StopAttack);
        Input->BindAction(AttackAction, ETriggerEvent::Canceled, this, &ThisClass::StopAttack);
    }
    if (LungeAction)
    {
        Input->BindAction(LungeAction, ETriggerEvent::Started, this, &ThisClass::StartLunge);
        Input->BindAction(LungeAction, ETriggerEvent::Completed, this, &ThisClass::StopLunge);
        Input->BindAction(LungeAction, ETriggerEvent::Canceled, this, &ThisClass::StopLunge);
    }
    if (RecallAction) Input->BindAction(RecallAction, ETriggerEvent::Started, this, &ThisClass::StartRecall);
#if !UE_BUILD_SHIPPING
    // F4 is reserved by the engine for Detail Lighting.
    Input->BindDebugKey(FInputChord(EKeys::V), IE_Pressed, this, &ThisClass::ToggleFreeLook, false);
#endif
}

FVector AZMPlayerController::ResolveAimDirection(const AZMPlayerCharacter* Slime) const
{
    FVector AimDir;
    if (GetCursorGroundDirection(AimDir))
    {
        return AimDir;
    }
    if (Slime)
    {
        AimDir = Slime->GetAimDirection();
        if (AimDir.SizeSquared2D() >= 0.04) return AimDir;
    }
    if (LastMoveInput.SizeSquared2D() >= 0.04) return LastMoveInput.GetSafeNormal2D();
    return Slime ? Slime->GetActorForwardVector().GetSafeNormal2D() : FVector::ForwardVector;
}

bool AZMPlayerController::ShowArenaReticle() const
{
    const auto* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AZMRogueGameMode>() : nullptr;
    const auto* Slime = Cast<AZMPlayerCharacter>(GetPawn());
    return GM && !bFreeLook && Slime && !Slime->IsDead() && !GM->IsInputBlockedByModal();
}

EMouseCursor::Type AZMPlayerController::GetMouseCursor() const
{
    return ShowArenaReticle() ? EMouseCursor::None : Super::GetMouseCursor();
}

bool AZMPlayerController::GetCursorGroundDirection(FVector& OutDirection) const
{
    float X, Y;
    return GetMousePosition(X, Y) && GetAimDirectionAtScreen(FVector2D(X, Y), OutDirection);
}

bool AZMPlayerController::GetAimDirectionAtScreen(FVector2D ScreenPosition, FVector& OutDirection) const
{
    const APawn* Controlled = GetPawn();
    if (!Controlled) return false;

    FVector RayOrigin, RayDir;
    if (!DeprojectScreenPositionToWorld(ScreenPosition.X, ScreenPosition.Y, RayOrigin, RayDir)
        || FMath::Abs(RayDir.Z) < 1e-4) return false;

    const AZMPlayerCharacter* Slime = Cast<AZMPlayerCharacter>(Controlled);
    const bool bArena = !bFreeLook && Slime && Slime->GetCombatSystem()
        && GetWorld()->GetAuthGameMode<AZMRogueGameMode>();
    double PlaneZ = Controlled->GetActorLocation().Z;
    if (bArena)
    {
        // Only correct parallax for a live capsule actually under this pixel.
        // There is no nearest-enemy search, lock or projectile steering.
        PlaneZ = Slime->GetCombatSystem()->GetOwnerBodyCenter().Z;
        FHitResult Hit;
        if (GetWorld()->LineTraceSingleByObjectType(Hit, RayOrigin, RayOrigin + RayDir * 20000.0,
            FCollisionObjectQueryParams(ECC_Pawn), FCollisionQueryParams(SCENE_QUERY_STAT(SlimeAim), false, Controlled)))
        {
            const auto* Enemy = Cast<AZMRogueEnemy>(Hit.GetActor());
            if (Enemy && Enemy->GetCurrentHealth() > 0.f)
            {
                OutDirection = (Enemy->GetActorLocation() - Controlled->GetActorLocation()).GetSafeNormal2D();
                if (!OutDirection.IsNearlyZero()) return true;
            }
        }
    }
    else if (const auto* Char = Cast<ACharacter>(Controlled); Char && Char->GetCapsuleComponent())
    {
        PlaneZ -= Char->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
    }

    const double T = (PlaneZ - RayOrigin.Z) / RayDir.Z;
    if (T <= 0.0) return false;
    FVector Delta = RayOrigin + RayDir * T - Controlled->GetActorLocation();
    Delta.Z = 0.0;
    if (Delta.SizeSquared2D() <= 16.0) return false;
    OutDirection = Delta.GetSafeNormal2D();
    return true;
}

void AZMPlayerController::ApplyCameraMode()
{
    SetControlRotation(FRotator(bFreeLook ? InitialPitch : -FMath::Clamp(OverheadAngle,45.f,65.f), OverheadYaw, 0.f));
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn())) Slime->SetFreeCamera(bFreeLook);

    bShowMouseCursor = !bFreeLook;
    bEnableClickEvents = false;
    bEnableMouseOverEvents = false;
    if (bFreeLook)
    {
        SetInputMode(FInputModeGameOnly());
    }
    else
    {
        FInputModeGameAndUI Mode;
        Mode.SetHideCursorDuringCapture(false);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(Mode);
    }
}

void AZMPlayerController::ToggleFreeLook(FKey Key, FInputActionValue Value)
{
    bFreeLook = !bFreeLook;
    ApplyCameraMode();
}

void AZMPlayerController::Move(const FInputActionValue& Value)
{
    if (APawn* Controlled = GetPawn())
    {
        const FVector2D Axes = Value.Get<FVector2D>();
        const FRotationMatrix Facing(FRotator(0.f, bFreeLook ? GetControlRotation().Yaw : OverheadYaw, 0.f));
        const FVector MoveVector = Facing.GetUnitAxis(EAxis::X)*Axes.Y + Facing.GetUnitAxis(EAxis::Y)*Axes.X;
        LastMoveInput = MoveVector;
        if (auto* Slime = Cast<AZMPlayerCharacter>(Controlled))
        {
            Slime->SetMoveInputVector(MoveVector);
            if (Slime->IsInPassage() || Slime->IsPuddleSliding() || Slime->IsHydroLunging()) return;
            if (Slime->TryEnterPassage(MoveVector, false)) return;
            const float Scale = Slime->GetMoveInputScale();
            if (Scale <= 0.f) return;
            // Arena speed modifiers belong to MaxSpeed. Values above one
            // would be clamped away on the input vector.
            if (Slime->UsesArenaWalking())
                Controlled->AddMovementInput(MoveVector.GetClampedToMaxSize(1.0));
            else
                Controlled->AddMovementInput(MoveVector, Scale);
            return;
        }
        Controlled->AddMovementInput(MoveVector);
    }
}

void AZMPlayerController::StopMove()
{
    LastMoveInput = FVector::ZeroVector;
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->SetMoveInputVector(FVector::ZeroVector);
    }
}

void AZMPlayerController::Look(const FInputActionValue& Value)
{
    if (!bFreeLook) return;
    const FVector2D Axes = Value.Get<FVector2D>();
    AddYawInput(Axes.X);
    AddPitchInput(Axes.Y);
}

void AZMPlayerController::StartJump()
{
    if (const auto* Slime = Cast<AZMPlayerCharacter>(GetPawn());
        Slime && (Slime->IsInPassage() || Slime->IsPuddleSliding() || Slime->IsHydroLunging()))
    {
        return;
    }
    if (ACharacter* PlayerCharacter = GetCharacter()) PlayerCharacter->Jump();
}

void AZMPlayerController::EndJump()
{
    if (ACharacter* PlayerCharacter = GetCharacter()) PlayerCharacter->StopJumping();
}

void AZMPlayerController::StartPuddle()
{
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->SetPuddleHeld(true);
        FVector Dir = FVector::ZeroVector;
        if (MoveAction)
        {
            if (const auto* EnhancedInput = Cast<UEnhancedPlayerInput>(PlayerInput))
            {
                const FVector2D Axes = EnhancedInput->GetActionValue(MoveAction).Get<FVector2D>();
                if (Axes.SizeSquared() > 0.04f)
                {
                    const FRotationMatrix Facing(FRotator(0.f, bFreeLook ? GetControlRotation().Yaw : OverheadYaw, 0.f));
                    Dir = Facing.GetUnitAxis(EAxis::X) * Axes.Y + Facing.GetUnitAxis(EAxis::Y) * Axes.X;
                    LastMoveInput = Dir;
                    Slime->SetMoveInputVector(Dir);
                }
            }
        }
        if (Dir.SizeSquared2D() < 0.04)
        {
            Dir = LastMoveInput;
        }
        if (Dir.SizeSquared2D() < 0.04)
        {
            if (!GetCursorGroundDirection(Dir))
            {
                Dir = Slime->GetAimDirection();
            }
        }
        Slime->RequestPuddleSlide(Dir);
    }
}

void AZMPlayerController::StopPuddle()
{
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->SetPuddleHeld(false);
    }
}

void AZMPlayerController::StartAttack()
{
    bAttackHeldFromAction = true;
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->SetAttackHeld(true);
        Slime->RequestAttack(ResolveAimDirection(Slime));
    }
}

void AZMPlayerController::StopAttack()
{
    bAttackHeldFromAction = false;
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->SetAttackHeld(false);
    }
}

void AZMPlayerController::StartLunge()
{
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->BeginLungeCharge();
    }
}

void AZMPlayerController::StopLunge()
{
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->ReleaseLungeCharge(ResolveAimDirection(Slime));
    }
}

void AZMPlayerController::StartRecall()
{
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->RequestRecall();
    }
}

void AZMPlayerController::TogglePause()
{
    EndJump();
    StopPuddle();
    StopAttack();
    bLungeHeldFromKey = false;
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->CancelLungeCharge();
    }
    if (AZMRogueGameMode* RogueGM = GetWorld() ? Cast<AZMRogueGameMode>(GetWorld()->GetAuthGameMode()) : nullptr)
    {
        const EZMRogueRunState State = RogueGM->GetRunState();
        if (State == EZMRogueRunState::SummaryPaused)
        {
            RogueGM->CloseSummaryModal();
            return;
        }
        if (State == EZMRogueRunState::Combat || State == EZMRogueRunState::RoomClearDelay)
        {
            RogueGM->OpenSummaryModal(true);
            return;
        }
        return;
    }
    SetPause(!UGameplayStatics::IsGamePaused(this));
}
