#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ZMPlayerController.generated.h"

class UInputAction;
class UInputMappingContext;
struct FInputActionValue;

/** Owns the local player's Enhanced Input context across pawn changes. */
UCLASS()
class ZM_API AZMPlayerController : public APlayerController
{
    GENERATED_BODY()

protected:
    virtual void SetupInputComponent() override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    UPROPERTY(EditDefaultsOnly, Category="Input")
    TObjectPtr<UInputMappingContext> PlayerMapping;

    UPROPERTY(EditDefaultsOnly, Category="Input")
    TObjectPtr<UInputAction> MoveAction;

    UPROPERTY(EditDefaultsOnly, Category="Input")
    TObjectPtr<UInputAction> LookAction;

    UPROPERTY(EditDefaultsOnly, Category="Input")
    TObjectPtr<UInputAction> JumpAction;

    UPROPERTY(EditDefaultsOnly, Category="Input")
    TObjectPtr<UInputAction> PauseAction;

    /** Free look pitch for the development camera. */
    UPROPERTY(EditDefaultsOnly, Category="Camera")
    float InitialPitch = -13.f;

    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(ClampMin="45", ClampMax="55", Units="deg"))
    float OverheadAngle = 45.f;

private:
    void ApplyCameraMode();
    void ToggleFreeLook(FKey Key, FInputActionValue Value);
    bool bFreeLook = false;
    float OverheadYaw = 0.f;

    void Move(const FInputActionValue& Value);
    void Look(const FInputActionValue& Value);
    void StartJump();
    void EndJump();
    void TogglePause();
};
