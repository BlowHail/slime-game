#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "ZMInteractionSamplerComponent.generated.h"

UCLASS(ClassGroup=(ZM), meta=(BlueprintSpawnableComponent))
class ZM_API UZMInteractionSamplerComponent final : public UActorComponent
{
    GENERATED_BODY()
public:
    UZMInteractionSamplerComponent();
    UFUNCTION(BlueprintCallable, Category="Interaction")
    void ResetInteraction() { bDiscontinuous = true; }

    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
private:
    bool bDiscontinuous = true;
};
