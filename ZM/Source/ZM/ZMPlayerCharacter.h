#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "ZMPlayerCharacter.generated.h"

class UCameraComponent;
class UNiagaraComponent;
class USlimeVolumeComponent;
class USpringArmComponent;
class USlimePassageComponent;

/** Player assembly shared by the slime test map and future playable levels. */
UCLASS()
class ZM_API AZMPlayerCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    AZMPlayerCharacter();
    virtual void Tick(float DeltaSeconds) override;
    void SetFreeCamera(bool bEnabled);
    bool TryEnterPassage(const FVector& Input);

    UFUNCTION(BlueprintPure, Category="Slime|Passage")
    bool IsInPassage() const { return bCrossing; }

    virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;

protected:
    virtual void BeginPlay() override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Slime")
    TObjectPtr<UNiagaraComponent> SlimeBody;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Slime")
    TObjectPtr<USlimeVolumeComponent> SlimeVolumeControl;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
    TObjectPtr<USpringArmComponent> CameraBoom;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
    TObjectPtr<UCameraComponent> FollowCamera;

    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(Units="cm", ClampMin="100"))
    float OverheadDistance = 580.f;

private:
    bool CanStandAt(const FVector& Location) const;
    void UpdatePassage(float DeltaSeconds);
    void FinishPassage();
    TWeakObjectPtr<USlimePassageComponent> Passage;
    TArray<TWeakObjectPtr<UPrimitiveComponent>> IgnoredForPassage;
    FVector PassageStart = FVector::ZeroVector;
    FVector PassageEnd = FVector::ZeroVector;
    float NormalRadius = 0.f;
    float CrossingSpeed = 0.f;
    bool bCrossing = false;
    bool bReturning = false;

    UFUNCTION()
    void UpdateCameraHeight(float DeltaSeconds, FVector OldLocation, FVector OldVelocity);

    double CameraHeight = 0.0;
    double GroundHeight = 0.0;
    double BaseOffsetZ = 0.0;
};
