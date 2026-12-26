#pragma once
#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GroundMist.generated.h"

class FZMFluidViewExtension;
class UTextureRenderTarget2D;
class UMaterialInstanceDynamic;

/** One horizontal flow field per floor, shaded as a depth-clipped volume. */
UCLASS(Blueprintable)
class ZM_API AGroundMist : public AActor
{
    GENERATED_BODY()
public:
    AGroundMist();
    virtual void Tick(float DeltaSeconds) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Mist")
    TObjectPtr<UStaticMeshComponent> BoundsMesh;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist")
    TObjectPtr<UMaterialInterface> MistMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist")
    FVector2D FloorSize = FVector2D(2000,2000);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist", meta=(ClampMin="0",ClampMax="3"))
    float Density = 0.8f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist", meta=(ClampMin="10",ClampMax="80",Units="cm"))
    float LayerHeight = 42.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist")
    FLinearColor MistTint = FLinearColor(.24f,.36f,.46f,1.f);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0",ClampMax="80"))
    float DriftSpeed = 18.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0",ClampMax="2"))
    float WakeStrength = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0.15",ClampMax="4",Units="s"))
    float WakeLifetime = 1.1f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0.1",ClampMax="4"))
    float RefillRate = .85f;

    /** Fraction of lost horizontal speed released into the fog at a stop or turn. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0",ClampMax="1.5"))
    float StopInertia = .45f;

    /** Rate at which local motion returns to the room's ambient drift (per second). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0.2",ClampMax="6"))
    float VelocityDamping = 1.38f;

    /** Horizontal mixing of neighboring cells, in square cm per second. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0",ClampMax="500"))
    float Diffusion = 115.f;

    /** Strength of local shear from the moving body and turns. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0",ClampMax="2"))
    float VortexStrength = .2f;

    /** Width of the flow disturbance at slide speed. Walking affects a smaller area. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="35",ClampMax="165",Units="cm"))
    float VortexRadius = 55.f;

    /** Decay time for rotating wakes, in seconds. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0.3",ClampMax="5",Units="s"))
    float VortexLifetime = .9f;

    /** Small-scale spin restored after advection. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0",ClampMax="4"))
    float VorticityConfinement = .45f;

    /** Softens density changes and widens the fade near the room walls. Does not affect velocity. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist", meta=(ClampMin="0",ClampMax="1"))
    float EdgeSoftness = .7f;

    /** Contrast of the fine tracer carried with the fog. Changes density only. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Flow", meta=(ClampMin="0",ClampMax="2"))
    float FilamentContrast = .55f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Quality", meta=(ClampMin="64",ClampMax="384"))
    int32 Resolution = 224;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Quality", meta=(ClampMin="4",ClampMax="24"))
    int32 RaySteps = 10;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Quality", meta=(ClampMin="500",ClampMax="2400",Units="cm"))
    float ActivationDistance = 1250.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Heat")
    bool bPoolSteam = false;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mist|Heat")
    FVector2D PoolOffset = FVector2D(-60,-547);

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Transient, Category="Mist")
    bool bSimulating = false;

    /** Injects a radial shockwave impulse into the mist flow field from combat slams or recalls. */
    UFUNCTION(BlueprintCallable, Category="Mist|Flow")
    void TriggerCombatImpact(const FVector& WorldLocation, float StrengthMultiplier = 1.0f);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTarget2D> FlowTexture;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> MistMID;
    TSharedPtr<FZMFluidViewExtension, ESPMode::ThreadSafe> ViewExtension;
    FVector LastPawn = FVector::ZeroVector;
    FVector2D LastGroundVelocity = FVector2D::ZeroVector;
    FVector Impact = FVector::ZeroVector;
    float ImpactAge = 1.f;
    // Combat can fire just before a landing in the same game tick.
    FVector4f CombatImpact = FVector4f(0.f, 0.f, 1.f, 0.f);
    float Clock = 0.f;
    bool bAirborne = false;
};
