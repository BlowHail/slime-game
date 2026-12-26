#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ZMFluidInteractionSubsystem.generated.h"

class FZMFluidViewExtension;
class AZMPlayerCharacter;
class AHUD;
class UCanvas;
class UMaterialParameterCollection;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UTextureRenderTarget2D;

struct FZMInteractionSnapshot
{
    FVector Position = FVector::ZeroVector;
    FVector Contact = FVector::ZeroVector;
    FVector Velocity = FVector::ZeroVector;
    uint64 Frame = 0;
    float Radius = 0;
    float Volume = 0;
    float Puddle = 0;
    bool bGrounded = false;
    bool bSliding = false;
    bool bPassage = false;
    bool bReset = false;
    bool bLanded = false;
};

// Game and PIE worlds have independent simulation state, including streamed rooms.
UCLASS()
class ZM_API UZMFluidInteractionSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    UZMFluidInteractionSubsystem();
    void Sample(AZMPlayerCharacter& Player, float Dt, bool bReset);
    void Forget(const AActor* Owner);
    static const FZMInteractionSnapshot* FindSample(const APawn* Player);
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    static TSharedPtr<FZMFluidViewExtension, ESPMode::ThreadSafe> Renderer(UWorld* World);

private:
    void DrawDebug(AHUD* HUD, UCanvas* Canvas);
    void DisableTrail();
    UPROPERTY() TObjectPtr<UMaterialParameterCollection> Parameters;
    UPROPERTY() TObjectPtr<UTextureRenderTarget2D> Trail;
    UPROPERTY() TObjectPtr<UMaterialInterface> DebugMaterial;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DebugMID;
    TWeakObjectPtr<AActor> Source;
    FZMInteractionSnapshot Current;
    double Clock = 0;
    double LastStampTime = 0;
    float BaseZ = 0;
    float Lifetime = 2.f;
    bool bTrailEnabled = false;
    bool bHistory = false;
    int32 LastSize = 0;
    FIntVector LastOrigin = FIntVector::ZeroValue;
    TSharedPtr<FZMFluidViewExtension, ESPMode::ThreadSafe> Extension;
};
