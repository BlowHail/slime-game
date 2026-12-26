#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "DragonBloodPool.generated.h"

class UStaticMeshComponent;
class UStaticMesh;
class UMaterialInterface;
class UMaterialInstanceDynamic;
class UTextureRenderTargetVolume;
class UDirectionalLightComponent;
class USkyLightComponent;
class FZMFluidViewExtension;

/**
 * Simplified 1024-particle GPU SPH fluid + pouring bloodfall simulation for the Dragon-Blood Pool.
 * Reuses the slime's 3D density volume -> SlimeFieldBlur -> volumetric raymarch pipeline at ~0.35-0.8 ms GPU,
 * and automatically sleeps (0.00 ms) when the player leaves the room.
 */
UCLASS(Blueprintable)
class ZM_API ADragonBloodPool : public AActor
{
    GENERATED_BODY()
public:
    ADragonBloodPool();

    /** Total simulated GPU fluid particles (pool + pouring bloodfall). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="128", ClampMax="2048"))
    int32 ParticleCount = 1024;

    /** Particles reserved for the 3 pouring bloodfall streams from Mother Dragon Igna's jaw. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="0", ClampMax="512"))
    int32 WaterfallCount = 144;

    /** Inner liquid radius matching the carved stone pool basin (cm). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="80", ClampMax="600"))
    float PoolRadius = 336.f;

    /** Half extents of the 3D density raymarch box (cm). Box Z spans [0 .. 2*HalfBox.Z] from actor origin. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid")
    FVector HalfBox = FVector(360.0, 360.0, 120.0);

    /** Pool-local center of Mother Dragon's 3 pouring bloodfall nozzles (cm). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid")
    FVector WaterfallCenter = FVector(0.0, -17.0, 214.0);

    /** Horizontal spacing between the 3 bloodfall streams (cm). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="0", ClampMax="120"))
    float WaterfallSpreadX = 38.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="24", ClampMax="120"))
    float SmoothH = 56.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="0.5", ClampMax="8"))
    float RestDensity = 2.4f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="20", ClampMax="800"))
    float PressureStiff = 240.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="0", ClampMax="0.85"))
    float Viscosity = 0.54f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="0", ClampMax="3"))
    float SwirlStrength = 1.25f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="0", ClampMax="3"))
    float SplashStrength = 1.35f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Boiling", meta=(ClampMin="0.0",ClampMax="2"))
    float BoilStrength = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Boiling", meta=(ClampMin="15",ClampMax="105",Units="cm"))
    float BubbleRadius = 78.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Boiling", meta=(ClampMin="0",ClampMax="165",Units="cm"))
    float JetHeight = 126.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Boiling", meta=(ClampMin="0",ClampMax="4"))
    float FirelightStrength = 1.f;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="DragonBlood|Boiling")
    TObjectPtr<class UPointLightComponent> Firelight;

    /** Auto-sleep simulation and hide surface box when player is farther than this distance (cm). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Fluid", meta=(ClampMin="600", ClampMax="6000"))
    float SleepDistance = 1950.f;

    /** 3D density volume resolution (default 96x96x48 = 442K voxels, ~3x lighter than slime). */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="DragonBlood|Volume")
    FIntVector FieldDim = FIntVector(96, 96, 48);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Volume", meta=(ClampMin="0", ClampMax="2.5"))
    float FieldBlurSigma = 1.30f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Volume", meta=(ClampMin="0", ClampMax="2"))
    int32 FieldBlurPasses = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="0.05", ClampMax="1.5"))
    float IsoThreshold = 0.28f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="1.0", ClampMax="8.0"))
    float RayStepSize = 3.2f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="24", ClampMax="160"))
    int32 MaxRaySteps = 84;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(HideAlphaChannel))
    FLinearColor GelColor = FLinearColor(0.98f, 0.30f, 0.025f);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(HideAlphaChannel))
    FLinearColor AbsorptionColor = FLinearColor(0.26f, 2.05f, 4.65f);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="0.001", ClampMax="0.1"))
    float Absorption = 0.017f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(HideAlphaChannel))
    FLinearColor MoltenGlowColor = FLinearColor(1.00f, 0.44f, 0.045f);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="0", ClampMax="5"))
    float MoltenGlowStrength = 1.35f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="0", ClampMax="2"))
    float RefractionStrength = 0.72f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="1.0", ClampMax="8.0"))
    float FresnelPower = 4.2f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="0", ClampMax="3"))
    float ReflectionStrength = 0.90f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="0", ClampMax="4"))
    float GlossStrength = 1.45f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics", meta=(ClampMin="0.015", ClampMax="0.35"))
    float SpecularRoughness = 0.030f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="DragonBlood|Optics")
    TObjectPtr<UMaterialInterface> SurfaceMaterial;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="DragonBlood")
    TObjectPtr<UStaticMeshComponent> SurfaceMesh;

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void Tick(float DeltaTime) override;

private:
    void FindSceneLights();
    void SyncMaterial(bool bActive);

    UPROPERTY(Transient)
    TObjectPtr<UTextureRenderTargetVolume> OutputDensityTexture;

    UPROPERTY() TObjectPtr<class UMaterialInterface> BlockMaterial;
    UPROPERTY(Transient) TObjectPtr<class UTextureRenderTargetVolume> BlockTexture;
    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> SurfaceMID;

    TSharedPtr<FZMFluidViewExtension, ESPMode::ThreadSafe> SimViewExtension;
    TWeakObjectPtr<UDirectionalLightComponent> CachedDirLight;
    TWeakObjectPtr<USkyLightComponent> CachedSkyLight;

    float ElapsedSeconds = 0.f;
    bool bLightsSearched = false;
    bool bIsSleeping = false;
};
