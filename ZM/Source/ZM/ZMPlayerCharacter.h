#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "ZMPlayerCharacter.generated.h"

class UCameraComponent;
class UNiagaraComponent;
class USlimeCombatComponent;
class USlimeCombatVfxComponent;
class USlimeVolumeComponent;
class USpringArmComponent;
class USlimePassageComponent;
class UZMInteractionSamplerComponent;

UENUM(BlueprintType)
enum class ESlimeActionState : uint8
{
    Normal UMETA(DisplayName="常态"),
    PuddleSlide UMETA(DisplayName="化滩滑行"),
    PassageCrossing UMETA(DisplayName="通道穿越"),
    Attacking UMETA(DisplayName="拍击"),
    Recalling UMETA(DisplayName="黏液回流"),
    HydroLunge UMETA(DisplayName="蓄压扑砸")
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnSlimePuddleEvent, FVector, Direction);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnSlimeSlapEvent, FVector, Origin, FVector, Direction, float, RadiusCm);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnSlimeRecallEvent, FVector, Origin, float, Volume);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnSlimeActionStateChanged, ESlimeActionState, OldState, ESlimeActionState, NewState);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FOnSlimePlayerDamaged, float, HealthLost, float, ShieldAbsorbed, FVector, HitLocation);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnSlimePlayerDied);

/** Player assembly shared by the slime test map and future playable levels. */
UCLASS()
class ZM_API AZMPlayerCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    AZMPlayerCharacter();
    void PrepareArenaWalking(float DeltaSeconds);
    bool UsesArenaControls() const { return bArenaControls; }
    bool UsesArenaWalking() const
    {
        return bArenaControls && !bCrossing && !IsPuddleSliding() && !IsHydroLunging();
    }
    virtual void TeleportSucceeded(bool bIsATest) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Interaction")
    TObjectPtr<UZMInteractionSamplerComponent> InteractionSampler;
    virtual void Tick(float DeltaSeconds) override;
    void SetFreeCamera(bool bEnabled);

    UFUNCTION(BlueprintCallable, Category="Slime|Action")
    void SetMoveInputVector(const FVector& WorldInput);

    void SetAimDirection(const FVector& WorldAimDir);
    void PreparePuddleMovement(float DeltaSeconds);
    bool TryEnterPassage(const FVector& Input, bool bFromPuddle = false);

    UFUNCTION(BlueprintCallable, Category="Slime|Puddle")
    bool RequestPuddleSlide(const FVector& PreferredDirection);

    UFUNCTION(BlueprintCallable, Category="Slime|Puddle")
    void SetPuddleHeld(bool bHeld);

    /** V0.20.0 Arena Shift Quick-Glide (low-cost +32% walk speed, full move-and-shoot). */
    UFUNCTION(BlueprintCallable, Category="Slime|Puddle")
    void SetGlideHeld(bool bHeld);

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    bool IsQuickGliding() const;

    /** V0.20.0.1 Arena Shift Hades-Dash charge queries & refund helper. */
    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    int32 GetDashCharges() const { return DashCharges; }

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    int32 GetMaxDashCharges() const;

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    float GetDashRechargeAlpha() const;

    void GrantDashCharge(int32 Amount = 1);
    void AdvanceDashRecharge(float BonusSeconds);

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    bool IsPlayerOnTurf() const;

    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    bool RequestAttack(const FVector& AimDir);

    /** Enables zero-latency continuous auto-fire while Attack input is held. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    void SetAttackHeld(bool bHeld);

    /** Begins compressing the slime body for a charged Hydro-Lunge slam (Q / Right-Click). */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    bool BeginLungeCharge();

    /** Releases charged Hydro-Lunge toward AimDir (quick tap launches a snappy short lunge). */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    bool ReleaseLungeCharge(const FVector& AimDir);

    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    void CancelLungeCharge();

    UFUNCTION(BlueprintCallable, Category="Slime|Recall")
    bool RequestRecall();

    UFUNCTION(BlueprintCallable, Category="Slime|Health")
    void HealPlayer(float Amount);

    UFUNCTION(BlueprintCallable, Category="Slime|Health")
    void AddShield(float Amount);

    UFUNCTION(BlueprintCallable, Category="Slime|Health")
    void ClearShield() { CurrentShield = 0.f; }

    /** Re-clamps CurrentHealth and CurrentShield after MaxHealth modifiers change. */
    UFUNCTION(BlueprintCallable, Category="Slime|Health")
    void SyncHealthBounds();

    UFUNCTION(BlueprintCallable, Category="Slime|Health")
    float ApplySlimePlayerDamage(float RawDamage, const FVector& KnockbackImpulse);

    /** Revives player at SpawnLocation keeping current BuildStats and volume (Revive Current Room). */
    UFUNCTION(BlueprintCallable, Category="Slime|Health")
    void RevivePlayer(const FVector& SpawnLocation);

    /** Fully resets player HP, shield, volume, combat fluid, and cooldowns for a fresh Roguelike run. */
    UFUNCTION(BlueprintCallable, Category="Slime|Health")
    void ResetPlayerForNewRun(const FVector& SpawnLocation);
    void StopRoomActions();
    void MarkRoomBoundaryForMovement();
    void SnapRoomCamera();

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    void ResetLabTransientState();
#endif

    void TriggerHitstop(float DurationSeconds);
    void AddCameraPunch(const FVector& PunchOffset);

    UFUNCTION(BlueprintPure, Category="Slime|Action")
    ESlimeActionState GetActionState() const { return ActionState; }

    UFUNCTION(BlueprintPure, Category="Slime|Passage")
    bool IsInPassage() const { return bCrossing; }

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    bool IsPuddleSliding() const { return ActionState == ESlimeActionState::PuddleSlide; }

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    bool IsPuddleHeld() const { return bPuddleHeld; }

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    bool IsPuddleSustained() const;

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    bool IsChargingLunge() const { return bLungeCharging; }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    bool IsHydroLunging() const { return ActionState == ESlimeActionState::HydroLunge; }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetLungeChargeAlpha() const { return LungeChargeAlpha; }

    float GetDevourPreviewPower() const
    {
        return ActionState == ESlimeActionState::HydroLunge ? LungeActivePower :
            (bLungeCharging ? LungeChargeAlpha : InitialLungePower);
    }
    static constexpr float InitialLungePower = 0.08f;
    float GetLungeTravelEstimate(float Charge) const
    {
        return FMath::Lerp(LungeMinSpeed, LungeMaxSpeed, Charge) *
            FMath::Lerp(LungeMinDurationSeconds, LungeMaxDurationSeconds, Charge);
    }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetLungeCooldownRemaining() const { return FMath::Max(0.f, LungeCooldownRemaining); }

    UFUNCTION(BlueprintPure, Category="Slime|Recall")
    float GetRecallCooldownRemaining() const { return FMath::Max(0.f, RecallCooldownRemaining); }

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    bool IsInvulnerable() const;

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    float GetPuddleCooldownRemaining() const { return FMath::Max(0.f, PuddleCooldownRemaining); }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetSlapRadiusCm() const;

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetSlapHalfAngleDeg() const;

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetDevourRadiusCm() const;

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    int32 GetCurrentComboStep() const { return CurrentAttackComboIndex; }

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    USlimeCombatComponent* GetCombatSystem() const { return CombatSystem; }

    UFUNCTION(BlueprintPure, Category="Slime")
    USlimeVolumeComponent* GetSlimeVolumeControl() const { return SlimeVolumeControl; }

    UFUNCTION(BlueprintPure, Category="Slime|Health")
    float GetCurrentHealth() const { return CurrentHealth; }

    UFUNCTION(BlueprintPure, Category="Slime|Health")
    float GetMaxHealth() const;

    UFUNCTION(BlueprintPure, Category="Slime|Health")
    float GetCurrentShield() const { return CurrentShield; }

    UFUNCTION(BlueprintPure, Category="Slime|Health")
    float GetMaxShield() const { return GetMaxHealth() * 0.5f; }

    UFUNCTION(BlueprintPure, Category="Slime|Health")
    bool IsDead() const { return bIsDead; }

    UFUNCTION(BlueprintPure, Category="Slime|Health")
    float GetPostHitInvulnRemaining() const { return FMath::Max(0.f, PostHitInvulnRemaining); }

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    float GetPuddleCooldownDuration() const;

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetLungeCooldownDuration() const;

    UFUNCTION(BlueprintPure, Category="Slime|Recall")
    float GetRecallCooldownDuration() const;

    UFUNCTION(BlueprintPure, Category="Slime|Action")
    FVector GetAimDirection() const { return AimDirection; }

    UFUNCTION(BlueprintPure, Category="Slime|Action")
    float GetMoveInputScale() const;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimePuddleEvent OnPuddleStarted;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimePuddleEvent OnPuddleEnded;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimeSlapEvent OnSlapTriggered;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimeRecallEvent OnRecallRequested;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimeActionStateChanged OnActionStateChanged;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimePlayerDamaged OnPlayerDamaged;

    UPROPERTY(BlueprintAssignable, Category="Slime|Events")
    FOnSlimePlayerDied OnPlayerDied;

    virtual void OnMovementModeChanged(EMovementMode PrevMovementMode, uint8 PreviousCustomMode = 0) override;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Slime")
    TObjectPtr<UNiagaraComponent> SlimeBody;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Slime")
    TObjectPtr<USlimeVolumeComponent> SlimeVolumeControl;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Slime|Combat")
    TObjectPtr<USlimeCombatComponent> CombatSystem;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Slime|Combat")
    TObjectPtr<USlimeCombatVfxComponent> CombatVfx;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
    TObjectPtr<USpringArmComponent> CameraBoom;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Camera")
    TObjectPtr<UCameraComponent> FollowCamera;

    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(Units="cm", ClampMin="100"))
    float OverheadDistance = 580.f;

    UPROPERTY(EditDefaultsOnly, Category="Camera|Arena", meta=(ClampMin="15", ClampMax="65", Units="deg"))
    float ArenaFOV = 25.f;

    bool bArenaControls = false;
    float ArenaBaseSpeed = 650.f;

    UPROPERTY(EditDefaultsOnly, Category="Slime|Arena", meta=(ClampMin="1", ClampMax="40"))
    float GroundResponse = 13.f;

    /** Enable for rooms with a fixed overhead view. Free look always bypasses this framing. */
    UPROPERTY(EditDefaultsOnly, Category="Camera")
    bool bUseMovementFraming = false;

    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(EditCondition="bUseMovementFraming", Units="cm", ClampMin="0", ClampMax="100"))
    float MovementLead = 25.f;

    /** Radius around the projected player position where the view can stay still. */
    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(EditCondition="bUseMovementFraming", Units="cm", ClampMin="0", ClampMax="100"))
    float FramingDeadZone = 55.f;

    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(EditCondition="bUseMovementFraming", Units="s", ClampMin="0", ClampMax="2"))
    float MovementLeadDelay = 0.4f;

    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(EditCondition="bUseMovementFraming", Units="s", ClampMin="0", ClampMax="2"))
    float RecenterDelay = 0.6f;

    /** Return duration is 3 / RecenterSpeed seconds, excluding the initial hold. */
    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(EditCondition="bUseMovementFraming", ClampMin="0.5", ClampMax="20"))
    float RecenterSpeed = 1.2f;

    UPROPERTY(EditDefaultsOnly, Category="Camera", meta=(EditCondition="bUseMovementFraming", ClampMin="0", ClampMax="0.1"))
    float SlideZoomFraction = 0.02f;

    /** Minimum guaranteed burst slide duration when tapping Shift. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0.05", ClampMax="2.0", Units="s"))
    float PuddleDurationSeconds = 0.35f;

    /** Invulnerability window from the start of puddle slide (does not extend infinitely while holding). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0.0", ClampMax="2.0", Units="s"))
    float PuddleInvulnerableSeconds = 0.22f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0.0", ClampMax="5.0", Units="s"))
    float PuddleCooldownSeconds = 0.55f;

    /** Initial burst slide speed. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="400", ClampMax="2500", Units="cm/s"))
    float PuddleSlideSpeed = 1200.f;

    /** Sustained slide speed while continuing to hold Shift past PuddleDurationSeconds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="400", ClampMax="2500", Units="cm/s"))
    float PuddleHoldSlideSpeed = 900.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="720", Units="deg/s"))
    float PuddleSteeringRateDeg = 180.f;

    /** Higher steering responsiveness during sustained hold-slide. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="720", Units="deg/s"))
    float PuddleHoldSteeringRateDeg = 360.f;

    /** Optional maximum hold duration in seconds (0 = unlimited while Shift is held). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="30", Units="s"))
    float PuddleMaxHoldDurationSeconds = 0.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="0.5", Units="s"))
    float PuddleInputBufferSeconds = 0.14f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="100", ClampMax="1600", Units="cm/s"))
    float PuddlePassageSpeed = 760.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="200", ClampMax="1600", Units="cm/s"))
    float PuddleExitSpeedCap = 650.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="20", ClampMax="400", Units="cm"))
    float BaseSlapRadiusCm = 115.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="15", ClampMax="250", Units="cm"))
    float BaseDevourRadiusCm = 58.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0.01", ClampMax="1.0", Units="s"))
    float AttackWindupSeconds = 0.065f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0.01", ClampMax="1.0", Units="s"))
    float AttackActiveSeconds = 0.135f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0.01", ClampMax="1.5", Units="s"))
    float AttackRecoverySeconds = 0.14f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0.0", ClampMax="2.0", Units="s"))
    float AttackCooldownSeconds = 0.08f;

    /** One pending click, including the cooldown at the end of recovery. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0", ClampMax="0.5", Units="s"))
    float AttackInputBufferSeconds = 0.15f;

    /** Window after finishing a slap to advance to the next combo step (L->R, R->L, Heavy Slam). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0.1", ClampMax="3.0", Units="s"))
    float ComboResetSeconds = 0.65f;

    /** Radius multiplier for the 3rd-hit heavy center wave slam. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="1.0", ClampMax="2.0"))
    float HeavySlamRadiusMultiplier = 1.24f;

    /** Pseudopod reach multiplier relative to GetSlapRadiusCm() (keeps 3D fluid neck continuous). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0.4", ClampMax="1.6"))
    float SlapPseudopodReachScale = 0.72f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0.0", ClampMax="1.0"))
    float AttackMoveSpeedScale = 0.25f;

    /** Subtle anchored step-in speed during slap so the body stays planted while the pseudopod whips out. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0.0", ClampMax="800.0", Units="cm/s"))
    float AttackLungeSpeed = 190.f;

    /** Micro camera boom punch on slap impact (multiplied by 1.5 on 3rd-hit heavy slam). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="0.0", ClampMax="60.0", Units="cm"))
    float CameraPunchMagnitudeCm = 14.f;

    /** Half-angle of the slap sweep cone. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Combat", meta=(ClampMin="15", ClampMax="180", Units="deg"))
    float SlapHalfAngleDeg = 65.f;

    /** Optional wireframe combat hitbox debug overlay in non-Shipping builds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Debug")
    bool bDrawCombatDebug = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="0.05", ClampMax="2.0", Units="s"))
    float RecallDurationSeconds = 0.22f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Recall", meta=(ClampMin="0.0", ClampMax="5.0", Units="s"))
    float RecallCooldownSeconds = 0.42f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="0.1", ClampMax="1.5", Units="s"))
    float LungeChargeDurationSeconds = 0.42f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="0.0", ClampMax="3.0", Units="s"))
    float LungeCooldownSeconds = 0.52f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="400", ClampMax="2500", Units="cm/s"))
    float LungeMinSpeed = 1280.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="600", ClampMax="3000", Units="cm/s"))
    float LungeMaxSpeed = 1720.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="0.08", ClampMax="0.8", Units="s"))
    float LungeMinDurationSeconds = 0.16f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lunge", meta=(ClampMin="0.12", ClampMax="1.0", Units="s"))
    float LungeMaxDurationSeconds = 0.28f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Health", meta=(ClampMin="10", ClampMax="1000"))
    float BaseMaxHealth = 100.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Health", meta=(ClampMin="0.0", ClampMax="2.0", Units="s"))
    float PostHitInvulnSeconds = 0.62f;

private:
    bool CanStandAt(const FVector& Location) const;
    float GetArenaGrowthMoveMultiplier() const;
    float ComputeArenaFullWalkSpeed() const;
    void SetActionState(ESlimeActionState NewState);
    void StartPuddleSlide(const FVector& Direction);
    void UpdatePuddleSlide(float DeltaSeconds);
    void EndPuddleSlide();
    void UpdateAttack(float DeltaSeconds);
    void EndAttack(bool bStartCooldown);
    void UpdateHydroLunge(float DeltaSeconds);
    void FinishHydroLunge(bool bTriggerImpact);
    void UpdateRecall(float DeltaSeconds);
    void EndRecall(bool bStartCooldown);
    void UpdatePassage(float DeltaSeconds);
    void FinishPassage();

    ESlimeActionState ActionState = ESlimeActionState::Normal;
    FVector CachedMoveInput = FVector::ZeroVector;
    FVector AimDirection = FVector::ForwardVector;

    FVector PuddleDirection = FVector::ForwardVector;
    float PuddleElapsedSeconds = 0.f;
    bool bSuppressCrossRoomSlideCombat = false;
    float PuddleCooldownRemaining = 0.f;
    float PuddleBufferRemaining = 0.f;
    FVector BufferedPuddleDir = FVector::ZeroVector;
    bool bPuddleHeld = false;
    bool bGlideHeld = false;
    int32 DashCharges = 2;
    float DashRechargeElapsed = 0.f;
    float DashRechargeSeconds = 0.62f;
    bool bPuddleLastFrameStraddled = false;
    int32 PuddleSampleCount = 0;
    FVector PuddlePrevLocation = FVector::ZeroVector;
    float LastMeasuredPuddleSpeed = 0.f;
    float LastUnstraddledPuddleSpeed = 0.f;
    float SavedMaxWalkSpeed = 650.f;
    float SavedMaxAcceleration = 5000.f;
    bool bSavedOrientToMovementForPuddle = true;
    ECollisionResponse SavedPawnResponse = ECR_Block;

    FVector AttackDirection = FVector::ForwardVector;
    float AttackElapsedSeconds = 0.f;
    float AttackCooldownRemaining = 0.f;
    float AttackBufferRemaining = 0.f;
    FVector BufferedAttackDir = FVector::ZeroVector;
    float ComboResetRemaining = 0.f;
    int32 NextComboIndex = 0;
    int32 CurrentAttackComboIndex = 0;
    float CurrentAttackSweepSide = -1.f;
    float CurrentAttackWindup = 0.065f;
    float CurrentAttackActive = 0.135f;
    float CurrentAttackRecovery = 0.14f;
    bool bAttackHitFired = false;
    bool bAttackSquashActive = false;
    bool bAttackHeld = false;
    bool bSavedOrientToMovementForAttack = true;
    FVector CameraPunchOffset = FVector::ZeroVector;

    // Hydro-Lunge state
    FVector LungeDirection = FVector::ForwardVector;
    float LungeChargeAlpha = 0.f;
    float LungeElapsedSeconds = 0.f;
    float LungeActiveDuration = 0.20f;
    float LungeActivePower = 0.f;
    bool bSuppressCrossRoomLungeImpact = false;
    float LungeCooldownRemaining = 0.f;
    bool bLungeCharging = false;
    bool bSavedOrientToMovementForLunge = true;
    ECollisionResponse SavedPawnResponseForLunge = ECR_Block;

    // Health, Shield & Hitstop
    float CurrentHealth = 100.f;
    float CurrentShield = 0.f;
    bool bIsDead = false;
    float PostHitInvulnRemaining = 0.f;
    float HitstopRemaining = 0.f;
    float HitstopCooldownRemaining = 0.f;

    float RecallElapsedSeconds = 0.f;
    float RecallCooldownRemaining = 0.f;

    TWeakObjectPtr<USlimePassageComponent> Passage;
    TArray<TWeakObjectPtr<UPrimitiveComponent>> IgnoredForPassage;
    FVector PassageStart = FVector::ZeroVector;
    FVector PassageEnd = FVector::ZeroVector;
    float NormalRadius = 0.f;
    float CrossingSpeed = 0.f;
    bool bCrossing = false;
    bool bReturning = false;
    bool bCrossingFromPuddle = false;

    UFUNCTION()
    void UpdateCameraHeight(float DeltaSeconds, FVector OldLocation, FVector OldVelocity);

    void UpdateMovementFraming(float DeltaSeconds);
    void ApplyCameraOffset();
    FVector CameraAnchor = FVector::ZeroVector;
    FVector LastFramingPosition = FVector::ZeroVector;
    FVector RecenterOrigin = FVector::ZeroVector;
    FVector LeadHeading = FVector::ZeroVector;
    FVector CameraLead = FVector::ZeroVector;
    float HeadingTime = 0.f;
    float StationaryTime = 0.f;
    float SlideZoomAlpha = 0.f;
    bool bFreeCameraActive = false;
    bool bOverheadInheritsPitch = true;
    float OverheadFOV = 75.f;

    double CameraHeight = 0.0;
    double GroundHeight = 0.0;
    double BaseOffsetZ = 0.0;
};
