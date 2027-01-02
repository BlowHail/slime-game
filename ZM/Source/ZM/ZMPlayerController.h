#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "ZMPlayerController.generated.h"

class AZMRogueGameMode;
class UInputAction;
class UInputMappingContext;
struct FInputActionValue;
enum class EZMRogueRunState : uint8;

/** Owns the local player's Enhanced Input context across pawn changes. */
UCLASS()
class ZM_API AZMPlayerController : public APlayerController
{
    GENERATED_BODY()

protected:
    virtual void SetupInputComponent() override;
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void PlayerTick(float DeltaTime) override;
    virtual void PreProcessInput(float DeltaTime, bool bGamePaused) override;
    virtual void PostProcessInput(float DeltaTime, bool bGamePaused) override;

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

    UPROPERTY(EditDefaultsOnly, Category="Input")
    TObjectPtr<UInputAction> PuddleAction;

    UPROPERTY(EditDefaultsOnly, Category="Input")
    TObjectPtr<UInputAction> AttackAction;

    UPROPERTY(EditDefaultsOnly, Category="Input")
    TObjectPtr<UInputAction> RecallAction;

    /** Optional Enhanced Input action for Hydro-Lunge (Q and RightMouseButton also work automatically). */
    UPROPERTY(EditDefaultsOnly, Category="Input")
    TObjectPtr<UInputAction> LungeAction;

    /** Allow Right Mouse Button to trigger Hydro-Lunge alongside Q. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
    bool bEnableRightMouseLunge = true;

    /** Free look pitch for the development camera. */
    UPROPERTY(EditDefaultsOnly, Category="Camera")
    float InitialPitch = -13.f;

    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(ClampMin="45", ClampMax="65", Units="deg"))
    float OverheadAngle = 57.f;

public:
    using APlayerController::InputKey;
    virtual bool InputKey(const FInputKeyEventArgs& Params) override;

    UFUNCTION(BlueprintPure, Category="Slime|Input")
    bool GetCursorGroundDirection(FVector& OutDirection) const;

    UFUNCTION(BlueprintPure, Category="Slime|Input")
    bool GetAimDirectionAtScreen(FVector2D ScreenPosition, FVector& OutDirection) const;

    bool ShowArenaReticle() const;
    virtual EMouseCursor::Type GetMouseCursor() const override;

private:
    void ApplyCameraMode();
    void ToggleFreeLook(FKey Key, FInputActionValue Value);
    bool bFreeLook = false;
    bool bAttackHeldFromAction = false;
    bool bLungeHeldFromKey = false;
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    bool bLabToggleHeld = false;
#endif
    float OverheadYaw = 0.f;
    FVector LastMoveInput = FVector::ZeroVector;
    TOptional<FVector> ExitWalkTarget;
    int32 ExitWalkSide = INDEX_NONE;
    TOptional<EZMRogueRunState> RogueModalStateAtInputStart;
    TWeakObjectPtr<AZMRogueGameMode> RogueModalGMAtInputStart;
    // Physical presses are accumulated before the engine's input tick. Only
    // the same GM/state may consume them, once, regardless of focus flushes.
    uint32 PendingRogueShortcutPresses = 0;
    uint32 RogueShortcutPressesThisInput = 0;
    TOptional<EZMRogueRunState> PendingRogueShortcutState;
    TWeakObjectPtr<AZMRogueGameMode> PendingRogueShortcutGM;
    void BeginExitWalk(const class AZMRogueGameMode& GM);

    FVector ResolveAimDirection(const class AZMPlayerCharacter* Slime) const;

    void Move(const FInputActionValue& Value);
    void StopMove();
    void Look(const FInputActionValue& Value);
    void StartJump();
    void EndJump();
    void StartPuddle();
    void StopPuddle();
    void StartAttack();
    void StopAttack();
    void StartLunge();
    void StopLunge();
    void StartRecall();
    void TogglePause();
};
