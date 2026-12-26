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
    FVector TailOffset = FVector::ZeroVector;
    float Pull = 0.f;
    float Pulse = 0.f;
    bool bGel = false;
};

/** Single 3D stretched liquid launch tether connecting two world points. */
struct FSlimeVisualThread
{
    FVector Start = FVector::ZeroVector;
    FVector End = FVector::ZeroVector;
    float ThicknessCm = 8.f;
};

/**
 * Pure 3D volumetric fluid combat VFX pool (zero 2D ground fan planes).
 * Renders flying slime globs, grounded puddles, enemy-attached globs, returning
 * droplets, puddle-break crystal spears, urchin spines, and ballistic splash droplets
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

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Gel")
    TObjectPtr<UStaticMesh> GelMesh;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Gel")
    TObjectPtr<UMaterialInterface> GelMaterial;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|VFX|Gel", meta=(ClampMin="0", ClampMax="1.4"))
    float TailStretch = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|VFX|Gel", meta=(ClampMin="0", ClampMax="1.5"))
    float TailInertia = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|VFX|Gel", meta=(ClampMin="0.25", ClampMax="2.0"))
    float FilamentWidth = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|VFX|Gel", meta=(ClampMin="100", Units="cm"))
    // Prologue camera arm is 2100 cm. Include the far side of a normal cast.
    float DetailDistance = 3000.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|VFX|Gel", meta=(ClampMin="1", ClampMax="36"))
    int32 DetailCount = 12;

    bool UseGel() const;
    void PrepareGelDetail(int32 MovingCount);
    bool ShowGelDetail(const FVector& Position) const;
    void ShedGelDrops(const FVector& Origin, const FVector& Velocity);
    void AppendFilament(TArray<FSlimeVisualBlob>& Out, const FVector& A, const FVector& B,
        float Radius, float Neck) const;
    void AppendImpact(TArray<FSlimeVisualBlob>& Out, const FVector& Position, float Radius, float Age,
        bool bAttached, const FVector& Normal) const;
    void AppendReturn(TArray<FSlimeVisualBlob>& Out, const FVector& Position, const FVector& OwnerCenter,
        float Radius, float Lift, bool bAttached, const FVector& Velocity) const;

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
        bool bShed = false;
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

    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> GelISM;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GelMID;

    FVector ViewOrigin = FVector::ZeroVector;
    bool bFullDetail = false;
    TArray<FTransform> Transforms;
    TArray<FTransform> GelTransforms;
    TArray<float> GelData;
    void SubmitInstances(UInstancedStaticMeshComponent* Pool, const TArray<FTransform>& Poses,
        TConstArrayView<float> Custom = {});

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
