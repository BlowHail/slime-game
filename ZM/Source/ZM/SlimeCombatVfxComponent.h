#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SlimeCombatVfxComponent.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

/** Single 3D fluid glob/puddle instance submitted by USlimeCombatComponent each tick. */
struct FSlimeVisualBlob
{
    FVector Location = FVector::ZeroVector;
    FQuat Rotation = FQuat::Identity;
    FVector Scale3D = FVector(0.2f);
};

/** Single 3D stretched liquid tether/recall thread connecting two world points. */
struct FSlimeVisualThread
{
    FVector Start = FVector::ZeroVector;
    FVector End = FVector::ZeroVector;
    float ThicknessCm = 8.f;
};

/**
 * Pure 3D volumetric fluid combat VFX pool (zero 2D ground fan planes).
 * Renders flying slime globs, grounded puddles, enemy-attached globs, taut recall
 * threads, puddle-break crystal spears, urchin spines, and ballistic splash droplets
 * using color-synced instanced 3D meshes.
 */
UCLASS(ClassGroup=(Slime), meta=(BlueprintSpawnableComponent))
class ZM_API USlimeCombatVfxComponent : public UActorComponent
{
    GENERATED_BODY()

public:
    USlimeCombatVfxComponent();

    /** Kept only for Blueprint asset serialization compatibility (no longer rendered). */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Legacy")
    TObjectPtr<UMaterialInterface> SlapArcMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX")
    TObjectPtr<UMaterialInterface> DropletMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX")
    TObjectPtr<UStaticMesh> PlaneMesh;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX")
    TObjectPtr<UStaticMesh> SphereMesh;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX")
    TObjectPtr<UStaticMesh> CylinderMesh;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX")
    TObjectPtr<UStaticMesh> ConeMesh;

    /** Syncs fluid optical colors across all instanced combat VFX pools. */
    void SyncFluidColors(const FLinearColor& GelColor, const FLinearColor& CoreGlowColor);

    /** Updates active 3D glob/puddle and elastic thread instances for the current frame. */
    void UpdateFieldVisuals(const TArray<FSlimeVisualBlob>& InBlobs, const TArray<FSlimeVisualThread>& InThreads,
        const FLinearColor& GelColor, const FLinearColor& CoreGlowColor);

    /** Spawns a piercing 3D crystal fluid spear (puddle-break thrust or urchin spine burst). */
    void SpawnCrystalSpike(const FVector& Origin, const FVector& Direction, float LengthCm, float WidthCm,
        float DurationSeconds, const FLinearColor& GelColor, const FLinearColor& CoreGlowColor);

    /** Spawns directional ballistic splash droplets or a 360-degree impact crown splash. */
    void SpawnImpactSplash(const FVector& Origin, const FVector& Direction, float RadiusCm, int32 Count,
        bool bCrown360, const FLinearColor& GelColor, const FLinearColor& CoreGlowColor);

    /** Spawns inward-converging droplets during violent recall. */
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

    struct FSpikeVfx
    {
        FVector Origin = FVector::ZeroVector;
        FVector Direction = FVector::ForwardVector;
        float LengthCm = 180.f;
        float WidthCm = 34.f;
        float Age = 0.f;
        float Lifetime = 0.22f;
    };

    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> DropletISM;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> BlobISM;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> ThreadISM;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> SpikeISM;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SharedFluidMID;

    FLinearColor LastGelColor = FLinearColor::Transparent;
    FLinearColor LastCoreGlowColor = FLinearColor::Transparent;
    bool bColorsSynced = false;

    TArray<FDroplet> Droplets;
    TArray<FSpikeVfx> Spikes;
    FRandomStream Rng;

    void EnsureComponents();
    void UpdateDroplets(float Dt);
    void UpdateSpikes(float Dt);
};
