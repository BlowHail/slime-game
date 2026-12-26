#include "ZMInteractionSamplerComponent.h"
#include "ZMFluidInteractionSubsystem.h"
#include "ZMPlayerCharacter.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"

UZMInteractionSamplerComponent::UZMInteractionSamplerComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UZMInteractionSamplerComponent::BeginPlay()
{
    Super::BeginPlay();
    auto* Player = Cast<AZMPlayerCharacter>(GetOwner());
    if (!Player || GetNetMode() == NM_DedicatedServer)
    {
        SetComponentTickEnabled(false);
        return;
    }
    AddTickPrerequisiteActor(Player);
    AddTickPrerequisiteComponent(Player->GetCharacterMovement());
}

void UZMInteractionSamplerComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(Dt, TickType, TickFunction);
    if (Dt <= 0) return;
    auto* System = GetWorld()->GetSubsystem<UZMFluidInteractionSubsystem>();
    if (!System) return;
    auto* PC = GetWorld()->GetFirstPlayerController();
    if (!PC || PC->GetPawn() != GetOwner())
    {
        System->Forget(GetOwner());
        bDiscontinuous = true;
        return;
    }
    System->Sample(*CastChecked<AZMPlayerCharacter>(GetOwner()), Dt, bDiscontinuous);
    bDiscontinuous = false;
}

void UZMInteractionSamplerComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    if (auto* System = GetWorld()->GetSubsystem<UZMFluidInteractionSubsystem>())
        System->Forget(GetOwner());
    Super::EndPlay(Reason);
}
