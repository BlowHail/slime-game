#include "ZMPlayerController.h"
#include "ZMPlayerCharacter.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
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
    SetInputMode(FInputModeGameOnly());
    if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
    {
        if (ensure(PlayerMapping)) Input->AddMappingContext(PlayerMapping, 0);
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
    Input->BindAction(LookAction, ETriggerEvent::Triggered, this, &ThisClass::Look);
    Input->BindAction(JumpAction, ETriggerEvent::Started, this, &ThisClass::StartJump);
    Input->BindAction(JumpAction, ETriggerEvent::Completed, this, &ThisClass::EndJump);
    Input->BindAction(JumpAction, ETriggerEvent::Canceled, this, &ThisClass::EndJump);
    Input->BindAction(PauseAction, ETriggerEvent::Triggered, this, &ThisClass::TogglePause);
#if !UE_BUILD_SHIPPING
    // F4 is reserved by the engine for Detail Lighting.
    Input->BindDebugKey(FInputChord(EKeys::V), IE_Pressed, this, &ThisClass::ToggleFreeLook, false);
#endif
}

void AZMPlayerController::ApplyCameraMode()
{
    SetControlRotation(FRotator(bFreeLook ? InitialPitch : -FMath::Clamp(OverheadAngle,45.f,55.f), OverheadYaw, 0.f));
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn())) Slime->SetFreeCamera(bFreeLook);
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
        if (auto* Slime = Cast<AZMPlayerCharacter>(Controlled))
        {
            if (Slime->IsInPassage() || Slime->TryEnterPassage(MoveVector)) return;
        }
        Controlled->AddMovementInput(MoveVector);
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
    if (const auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()); Slime && Slime->IsInPassage()) return;
    if (ACharacter* PlayerCharacter = GetCharacter()) PlayerCharacter->Jump();
}

void AZMPlayerController::EndJump()
{
    if (ACharacter* PlayerCharacter = GetCharacter()) PlayerCharacter->StopJumping();
}

void AZMPlayerController::TogglePause()
{
    EndJump();
    SetPause(!UGameplayStatics::IsGamePaused(this));
}
