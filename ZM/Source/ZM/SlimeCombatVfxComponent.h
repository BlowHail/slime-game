#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SlimeCombatVfxComponent.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;
class UStaticMeshComponent;

/** Lightweight color-matched liquid slap arc, recall ripple, and ballistic splash droplet pool. */
UCLASS(ClassGroup=(Slime), meta=(BlueprintSpawnableComponent))
class ZM_API USlimeCombatVfxComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    USlimeCombatVfxComponent();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX")
    TObjectPtr<UMaterialInterface> SlapArcMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX")
    TObjectPtr<UMaterialInterface> DropletMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX")
    TObjectPtr<UStaticMesh> PlaneMesh;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX")
    TObjectPtr<UStaticMesh> SphereMesh;

    void PlaySlapArc(const FVector& Origin, const FVector& Direction, float RadiusCm, float SweepSide,
        float HalfAngleDeg, float DurationSeconds, const FLinearColor& GelColor, const FLinearColor& CoreGlowColor);

    void PlayRecallPulse(const FVector& Origin, float RadiusCm, float DurationSeconds,
        const FLinearColor& GelColor, const FLinearColor& CoreGlowColor);

    void SpawnSlapSplash(const FVector& Origin, const FVector& Direction, float RadiusCm, float SweepSide,
        float HalfAngleDeg, int32 Count, const FLinearColor& GelColor, const FLinearColor& CoreGlowColor);

    void SpawnRecallDroplets(const FVector& Origin, float RadiusCm, int32 Count,
        const FLinearColor& GelColor, const FLinearColor& CoreGlowColor);

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;

private:
    struct FDroplet
    {
        FVector Pos = FVector::ZeroVector;
        FVector Vel = FVector::ZeroVector;
        FVector TargetPos = FVector::ZeroVector;
        float FloorZ = 0.f;
        float Age = 0.f;
        float Lifetime = 0.f;
        float BaseScale = 0.1f;
        bool bSplat = false;
        bool bInwardRecall = false;
    };

    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> ArcMesh;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ArcMID;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> DropletISM;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> DropletMID;

    bool bArcActive = false;
    float ArcElapsed = 0.f;
    float ArcDuration = 0.22f;

    TArray<FDroplet> Droplets;
    FRandomStream Rng;

    void EnsureComponents();
    void UpdateArc(float Dt);
    void UpdateDroplets(float Dt);
};
