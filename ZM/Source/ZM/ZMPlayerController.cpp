#include "ZMPlayerController.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueGameMode.h"
#include "ZMRogueRoom.h"
#include "ZMRogueEnemy.h"
#include "ZMRogueModalHotkeys.h"
#include "SlimeCombatComponent.h"
#include "Engine/World.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "UnrealClient.h"
#include "Widgets/SViewport.h"
#include "GameFramework/Character.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Kismet/GameplayStatics.h"

DEFINE_LOG_CATEGORY_STATIC(LogZMRogueModalInput, Log, All);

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

namespace
{
    ZMRogueModalHotkeys::EShortcutKey GetRogueShortcutKey(const FKey& Key)
    {
        using K = ZMRogueModalHotkeys::EShortcutKey;
        if (Key == EKeys::One || Key == EKeys::NumPadOne) return K::Choice1;
        if (Key == EKeys::Two || Key == EKeys::NumPadTwo) return K::Choice2;
        if (Key == EKeys::Three || Key == EKeys::NumPadThree) return K::Choice3;
        if (Key == EKeys::Four || Key == EKeys::NumPadFour) return K::Choice4;
        if (Key == EKeys::R) return K::R;
        if (Key == EKeys::Enter) return K::Enter;
        if (Key == EKeys::SpaceBar) return K::Space;
        if (Key == EKeys::Escape) return K::Escape;
        if (Key == EKeys::Tab) return K::Tab;
        return K::None;
    }
}

bool AZMPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
    // Preserve normal PlayerInput/device processing exactly once, but report
    // ownership of polled shortcuts to Slate. A false return for an unmapped
    // Tab otherwise lets Slate navigate to an overlay button.
    const bool bHandled = Super::InputKey(Params);
    auto* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AZMRogueGameMode>() : nullptr;
    if (!IsLocalPlayerController() || !PlayerInput || !GM || !Cast<AZMPlayerCharacter>(GetPawn()))
        return bHandled;

    using namespace ZMRogueModalHotkeys;
    const EShortcutKey Key = GetRogueShortcutKey(Params.Key);
    if (!OwnsKey(GM->IsInputBlockedByModal(), Key)) return bHandled;
    const ULocalPlayer* Local = GetLocalPlayer();
    const UGameViewportClient* Viewport = Local ? Local->ViewportClient.Get() : nullptr;
    // Same viewport + platform-user routing as UGameViewportClient and the
    // engine's controller input filter. Never claim another user's key or
    // editor/console input that did not reach this game viewport.
    if (!Viewport || !Params.Viewport || Params.Viewport->GetClient() != Viewport ||
        !GEngine || GEngine->GetLocalPlayerFromInputDevice(Viewport, Params.InputDevice) != Local)
        return bHandled;

    if (Params.Event == IE_Pressed)
    {
        const EZMRogueRunState State = GM->GetRunState();
        if (PendingRogueShortcutGM.Get() != GM || !PendingRogueShortcutState.IsSet() ||
            PendingRogueShortcutState.GetValue() != State)
        {
            PendingRogueShortcutPresses = 0;
            PendingRogueShortcutGM = GM;
            PendingRogueShortcutState = State;
        }
        PendingRogueShortcutPresses = RecordPhysicalPress(PendingRogueShortcutPresses, Key, true);
    }
    if (UE_LOG_ACTIVE(LogZMRogueModalInput, Verbose))
    {
        const TSharedPtr<SWidget> Focused = FSlateApplication::IsInitialized()
            ? FSlateApplication::Get().GetKeyboardFocusedWidget() : nullptr;
        UE_LOG(LogZMRogueModalInput, Verbose, TEXT("R02_KEY_ROUTE state=%d key=%s event=%d super=%d claimed=1 focus=%s"),
            static_cast<int32>(GM->GetRunState()), *Params.Key.GetFName().ToString(),
            static_cast<int32>(Params.Event), bHandled ? 1 : 0,
            Focused.IsValid() ? *Focused->GetTypeAsString() : TEXT("None"));
    }
    return true;
}

void AZMPlayerController::PreProcessInput(float DeltaTime, bool bGamePaused)
{
    Super::PreProcessInput(DeltaTime, bGamePaused);
    RogueModalStateAtInputStart.Reset();
    RogueModalGMAtInputStart.Reset();
    RogueShortcutPressesThisInput = 0;
    if (auto* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AZMRogueGameMode>() : nullptr;
        IsLocalPlayerController() && Cast<AZMPlayerCharacter>(GetPawn()) && GM)
    {
        const EZMRogueRunState State = GM->GetRunState();
        if (PendingRogueShortcutGM.Get() == GM && PendingRogueShortcutState.IsSet() &&
            PendingRogueShortcutState.GetValue() == State)
            RogueShortcutPressesThisInput = PendingRogueShortcutPresses;
        if (GM->IsInputBlockedByModal())
        {
            RogueModalStateAtInputStart = State;
            RogueModalGMAtInputStart = GM;
        }
    }
    PendingRogueShortcutPresses = 0;
    PendingRogueShortcutState.Reset();
    PendingRogueShortcutGM.Reset();
}

void AZMPlayerController::PostProcessInput(float DeltaTime, bool bGamePaused)
{
    Super::PostProcessInput(DeltaTime, bGamePaused);
    // UE's pause tick calls TickPlayerInput, but not PlayerTick. Its
    // PostProcessInput runs after Enhanced Input delegates even while paused.
    // Use the physical presses captured at the viewport, not synthetic pressed
    // states that PlayerInput can reconcile after a focus flush.
    if (!RogueModalStateAtInputStart.IsSet()) return;
    auto* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AZMRogueGameMode>() : nullptr;
    auto* Slime = Cast<AZMPlayerCharacter>(GetPawn());
    if (!IsLocalPlayerController() || !GM || !Slime || RogueModalGMAtInputStart.Get() != GM) return;

    // Don't carry pre-modal attack/charge state or a previous auto-walk
    // target into the resumed frame (especially a newly opened physical door).
    ExitWalkTarget.Reset();
    bAttackHeldFromAction = bLungeHeldFromKey = false;
    Slime->SetAttackHeld(false);
    Slime->SetPuddleHeld(false);
    Slime->SetGlideHeld(false);
    Slime->CancelLungeCharge();
    // An Enhanced Input delegate (e.g. PauseAction) may already have handled
    // this key. Never reinterpret the same press in a newly opened modal.
    if (GM->GetRunState() != RogueModalStateAtInputStart.GetValue()) return;

    using namespace ZMRogueModalHotkeys;
    EMode Mode = EMode::None;
    switch (GM->GetRunState())
    {
    case EZMRogueRunState::OpeningDraft: Mode = EMode::OpeningDraft; break;
    case EZMRogueRunState::Drafting: Mode = EMode::Draft; break;
    case EZMRogueRunState::RouteChoice: Mode = EMode::Route; break;
    case EZMRogueRunState::Shop: Mode = EMode::Shop; break;
    case EZMRogueRunState::Victory: Mode = EMode::Victory; break;
    case EZMRogueRunState::SummaryPaused: Mode = EMode::Summary; break;
    case EZMRogueRunState::Dead: Mode = EMode::Dead; break;
    default: return;
    }
    const FPressed Keys = DecodePressed(RogueShortcutPressesThisInput);
    const FCommand Command = Resolve(Mode, Keys);
    if (Command.Action != EAction::None)
        UE_LOG(LogZMRogueModalInput, Verbose, TEXT("R02_MODAL_INPUT paused=%d mode=%d action=%d index=%d"),
            bGamePaused ? 1 : 0, static_cast<int32>(Mode), static_cast<int32>(Command.Action), Command.Index);
    switch (Command.Action)
    {
    case EAction::DraftChoice: GM->SelectDraftChoice(Command.Index); break;
    case EAction::DraftReroll: GM->RerollDraftChoices(); break;
    case EAction::RouteChoice: GM->SelectRouteOption(Command.Index); break;
    case EAction::Purchase: GM->PurchaseShopOffer(Command.Index); break;
    case EAction::ShopReroll: GM->RerollShopOffers(); break;
    case EAction::LeaveShop: GM->LeaveShop(); break;
    case EAction::ContinueEndless: GM->ContinueEndlessMode(); break;
    case EAction::Restart: GM->StartNewRun(); break;
    case EAction::CloseSummary: GM->CloseSummaryModal(); break;
    default: break;
    }
}

void AZMPlayerController::PlayerTick(float DeltaTime)
{
    Super::PlayerTick(DeltaTime);
    // Enhanced Input has settled for this frame, and character movement hasn't run yet.
    AZMPlayerCharacter* Slime = Cast<AZMPlayerCharacter>(GetPawn());
    auto* RogueGM = GetWorld() ? GetWorld()->GetAuthGameMode<AZMRogueGameMode>() : nullptr;
    if (Slime && ExitWalkTarget.IsSet() && RogueGM && RogueGM->GetRunState() == EZMRogueRunState::RoomExitReady)
    {
        if (auto* Room = RogueGM->ActiveRoom(); Room && ExitWalkSide != INDEX_NONE)
        {
            if (RogueGM->PassageRoute() != INDEX_NONE) ExitWalkSide = RogueGM->PassageRoute();
            ExitWalkTarget = Room->PassageTarget(ExitWalkSide, Slime->GetActorLocation());
        }
        const FVector Delta = ExitWalkTarget.GetValue() - Slime->GetActorLocation();
        if (ExitWalkSide == INDEX_NONE && Delta.SizeSquared2D() < FMath::Square(24.0)) ExitWalkTarget.Reset();
        else Slime->AddMovementInput(Delta.GetSafeNormal2D());
    }
    if (Slime && Slime->IsPuddleSliding())
    {
        Slime->PreparePuddleMovement(DeltaTime);
    }
    else if (Slime && Slime->UsesArenaWalking())
    {
        Slime->PrepareArenaWalking(DeltaTime);
    }
    if (!IsLocalPlayerController() || !Slime) return;

    // Roguelike modal & utility hotkeys (only active when AZMRogueGameMode is running).
    if (RogueGM)
    {
        if (RogueGM->IsWalkingToExit())
        {
            bAttackHeldFromAction = bLungeHeldFromKey = false;
            Slime->SetAttackHeld(false);
            return; // Keep movement, suppress modal shortcuts and combat polling.
        }
        ExitWalkTarget.Reset();
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        const bool bLabKey = IsInputKeyDown(EKeys::K) || WasInputKeyJustPressed(EKeys::K);
        if (bLabKey && !bLabToggleHeld && !RogueModalStateAtInputStart.IsSet()) RogueGM->LabCommand(TEXT("Toggle"));
        bLabToggleHeld = bLabKey;
#endif
        if (!RogueGM->IsInputBlockedByModal() && !RogueModalStateAtInputStart.IsSet())
        {
            if (ZMRogueModalHotkeys::WasPressed(RogueShortcutPressesThisInput, ZMRogueModalHotkeys::EShortcutKey::Tab))
                RogueGM->OpenSummaryModal(true);
            else if (WasInputKeyJustPressed(EKeys::M)) RogueGM->CycleMimicCore();
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
            else if (WasInputKeyJustPressed(EKeys::F6)) RogueGM->TriggerTestDraft();
            else if (WasInputKeyJustPressed(EKeys::F8)) RogueGM->TriggerTestShop();
            else if (WasInputKeyJustPressed(EKeys::F7))
            {
                const int32 NextBossRoom = ((RogueGM->GetCurrentRoom() / 5) + 1) * 5;
                RogueGM->JumpToRoom(NextBossRoom);
            }
#endif
        }

        if (RogueGM->IsInputBlockedByModal() || RogueModalStateAtInputStart.IsSet() || Slime->IsDead())
        {
            bAttackHeldFromAction = false;
            Slime->SetAttackHeld(false);
            Slime->SetPuddleHeld(false);
            Slime->SetGlideHeld(false);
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
        FVector Center = FVector::ZeroVector;
        float Best = 2.f;
        auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>();
        const FVector End = RayOrigin + RayDir * 20000.0;
        FCollisionQueryParams AimParams(SCENE_QUERY_STAT(SlimeAim), false, Controlled);

        // Respect solid walls/pillars so aim parallax never snaps through scenery.
        float WallMaxTime = 1.0f;
        FHitResult WallHit;
        if (GetWorld()->LineTraceSingleByObjectType(WallHit, RayOrigin, End,
            FCollisionObjectQueryParams(ECC_WorldStatic), AimParams) && WallHit.bBlockingHit)
        {
            WallMaxTime = WallHit.Time;
        }

        if (GetWorld()->LineTraceSingleByObjectType(Hit, RayOrigin, End, FCollisionObjectQueryParams(ECC_Pawn), AimParams))
        {
            const auto* Enemy = Cast<AZMRogueEnemy>(Hit.GetActor());
            if (Enemy && Enemy->GetCurrentHealth() > 0.f && Hit.Time <= WallMaxTime)
            {
                Center = Enemy->GetActorLocation();
                Best = Hit.Time;
            }
        }
        if (GM && GM->Crowd.Num())
        {
            // Clip the camera ray to the crawler vertical height slab so the 2D spatial grid
            // only visits 1-2 cells instead of scanning the whole arena on every aim query.
            const double FloorZ = GM->GetArenaFloorZ();
            const double TopZ = FloorZ + 2.0 * static_cast<double>(FZMCrawler::HalfHeight) + 4.0;
            const double TTop = (TopZ - RayOrigin.Z) / (End.Z - RayOrigin.Z);
            const double TBot = (FloorZ - 4.0 - RayOrigin.Z) / (End.Z - RayOrigin.Z);
            const double TMin = FMath::Clamp(FMath::Min(TTop, TBot), 0.0, static_cast<double>(WallMaxTime));
            const double TMax = FMath::Clamp(FMath::Max(TTop, TBot), 0.0, static_cast<double>(WallMaxTime));
            if (TMax > TMin + 1e-6)
            {
                const FVector SegA = FMath::Lerp(RayOrigin, End, TMin);
                const FVector SegB = FMath::Lerp(RayOrigin, End, TMax);
                TArray<FZMCombatHit> Hits;
                GM->Crowd.Sweep(*GM, SegA, SegB, 0, 0, false, Hits);
                for (const auto& H : Hits)
                {
                    const float FullT = static_cast<float>(FMath::Lerp(TMin, TMax, static_cast<double>(H.Time)));
                    if (FullT >= Best) continue;
                    Best = FullT;
                    Center = H.Target.Position();
                }
            }
        }
        if (Best <= 1.f)
        {
            OutDirection = (Center - Controlled->GetActorLocation()).GetSafeNormal2D();
            if (!OutDirection.IsNearlyZero()) return true;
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
        if (GetWorld() && GetWorld()->GetAuthGameMode<AZMRogueGameMode>())
            if (UGameViewportClient* Viewport = GetWorld()->GetGameViewport())
                Mode.SetWidgetToFocus(Viewport->GetGameViewportWidget());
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
        if (!MoveVector.IsNearlyZero()) ExitWalkTarget.Reset();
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
    const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>();
    if (GM && (!GM->CanPuddleSlide() || RogueModalStateAtInputStart.IsSet())) return;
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
        if (Dir.SizeSquared2D() < 0.04 && GM && GM->IsWalkingToExit() && ExitWalkTarget.IsSet())
        {
            Dir = (ExitWalkTarget.GetValue() - Slime->GetActorLocation()).GetSafeNormal2D();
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

void AZMPlayerController::BeginExitWalk(const AZMRogueGameMode& GM)
{
    // Only project the cursor to this floor. Clicking a label cannot submit a route.
    if (GM.GetRunState() != EZMRogueRunState::RoomExitReady || bFreeLook) return;
    int32 Width, Height;
    GetViewportSize(Width, Height);
    float X, Y;
    if (!GetMousePosition(X, Y) || Y < 14.f + 4.6f * FMath::Clamp(Width / 80.f, 11.f, 18.f)) return;
    FVector Origin, Ray;
    if (!DeprojectScreenPositionToWorld(X, Y, Origin, Ray) || Ray.Z >= -KINDA_SMALL_NUMBER) return;
    const FVector Target = Origin + Ray * ((GM.GetArenaFloorZ() - Origin.Z) / Ray.Z);
    ExitWalkSide = INDEX_NONE;
    if (auto* Room = GM.ActiveRoom(); Room && Room->HasPassage())
    {
        ExitWalkSide = GM.PassageRoute();
        if (ExitWalkSide == INDEX_NONE)
        {
            const double Along = Target.X - Room->PassagePoint(0).X;
            const int32 Side = Target.Y < Room->PassagePoint(Along).Y ? 0 : 1;
            if (GM.GetCurrentRouteOptions().IsValidIndex(Side) &&
                (Along >= 0. || FVector::Dist2D(Target,Room->DoorLocation(Side)) < 142.))
                ExitWalkSide = Side;
        }
        if (ExitWalkSide != INDEX_NONE && GetPawn())
        {
            ExitWalkTarget = Room->PassageTarget(ExitWalkSide,GetPawn()->GetActorLocation());
            return;
        }
    }
    ExitWalkTarget = GM.ClampToArena(Target, 62.f);
}

void AZMPlayerController::StartAttack()
{
    if (const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->IsWalkingToExit())
    {
        BeginExitWalk(*GM);
        return;
    }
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
    if (const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->IsWalkingToExit()) return;
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->BeginLungeCharge();
    }
}

void AZMPlayerController::StopLunge()
{
    if (const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->IsWalkingToExit()) return;
    if (auto* Slime = Cast<AZMPlayerCharacter>(GetPawn()))
    {
        Slime->ReleaseLungeCharge(ResolveAimDirection(Slime));
    }
}

void AZMPlayerController::StartRecall()
{
    if (const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->IsWalkingToExit()) return;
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
        Slime->SetGlideHeld(false);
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
