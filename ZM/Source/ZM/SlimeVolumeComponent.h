#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SlimeVolumeComponent.generated.h"

class UNiagaraComponent;
class AHUD;
class UCanvas;
class UDecalComponent;
class UDirectionalLightComponent;
class USkyLightComponent;
struct FSlimeGpuSample;
class FZMFluidViewExtension;

UENUM(BlueprintType)
enum class ESlimeColorPreset : uint8
{
    /** Custom manual values in Slime|Jelly. */
    Custom UMETA(DisplayName="Custom"),
    /** Plan A: Crystal-clear aqua-jade water glass (冰泉水琉璃). */
    AquaCrystal UMETA(DisplayName="Aqua Crystal (冰泉水琉璃)"),
    /** Plan C: Crystal dragon-blood amber-ruby glass (龙血琥珀琉璃). */
    DragonBloodAmber UMETA(DisplayName="Dragon-Blood Amber (龙血琥珀琉璃)"),
    /** Deeper translucent emerald-jade with slightly stronger internal silk currents. */
    EmeraldJade UMETA(DisplayName="Emerald Jade (深翠玉琉璃)")
};

/** Volume 1 is the original 2,000-particle slime. Fixed pool for the lifetime of this component. */
UCLASS(ClassGroup=(Slime), meta=(BlueprintSpawnableComponent))
class ZM_API USlimeVolumeComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    USlimeVolumeComponent();

    /** Quick optical color preset (shares the exact same crystal-glass shader). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly")
    ESlimeColorPreset ColorPreset = ESlimeColorPreset::AquaCrystal;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(HideAlphaChannel))
    FLinearColor GelColor = FLinearColor(0.04f, 0.90f, 0.84f);

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="1"))
    float GelOpacity = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="0.1"))
    float Absorption = 0.0040f;

    /** Hair-thin glass edge catchlight on lit grazing angles. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="3"))
    float RimStrength = 0.22f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="4"))
    float GlossStrength = 1.25f;

    /** Razor-polished wet glass GGX roughness. Specular AA widens it automatically on ripples. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0.012", ClampMax="0.45"))
    float SpecularRoughness = 0.016f;

    /** Kept very low for crystal clarity (avoid cloudy diffuse washout). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="2"))
    float ScatterStrength = 0.03f;

    /** Focused directional optical lens light gathering inside the lower curved body. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="3"))
    float CoreGlowStrength = 0.30f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(HideAlphaChannel))
    FLinearColor CoreGlowColor = FLinearColor(0.34f, 1.00f, 0.96f);

    /** Linear RGB absorption coefficients, multiplied by Absorption per cm. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(HideAlphaChannel))
    FLinearColor AbsorptionColor = FLinearColor(2.10f, 0.20f, 0.24f);

    /** Scales screen-space chromatic refraction through the glass body. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="2"))
    float RefractionStrength = 0.42f;

    /** Subtle delicate internal silk currents (kept low by default for pure crystal clarity). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="3"))
    float InternalFlowStrength = 0.04f;

    /** Idle animation rate for internal currents and bubbles. Zero freezes idle drift. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="3"))
    float InternalFlowSpeed = 0.48f;

    /** How strongly actor movement gently churns internal currents (viscous, capped). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="1"))
    float FlowAdvectScale = 0.055f;

    /** Fraction of the 3D refractive internal micro-bubbles to show. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="1"))
    float BubbleDensity = 0.42f;

    /** Dielectric glass Fresnel exponent (keeps center ~96% clear, edges reflective). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0.5", ClampMax="10"))
    float FresnelPower = 4.6f;

    /** Intensity of crisp high-contrast sky/ground reflection on the glass skin. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="3"))
    float ReflectionStrength = 1.00f;

    /** Intensity of subtle floor caustics strictly nested inside the dark cast shadow. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="3"))
    float CausticsStrength = 0.28f;

    /** Opacity of the grounded contact shadow & AO decal beneath the slime. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="1"))
    float ShadowStrength = 0.76f;

    /** Intensity of delicate transmitted colored light inside the dark cast shadow. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Jelly", meta=(ClampMin="0", ClampMax="3"))
    float TransmittedLightStrength = 0.44f;

    /** Read scene DirectionalLight and SkyLight automatically instead of hardcoded constants. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lighting")
    bool bUseSceneLights = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lighting", meta=(ClampMin="0", ClampMax="4"))
    float SceneLightScale = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lighting", meta=(ClampMin="0", ClampMax="4"))
    float SkyLightScale = 1.0f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lighting", meta=(HideAlphaChannel))
    FLinearColor GroundBounceColor = FLinearColor(0.18f, 0.24f, 0.28f);

    /** Hide inherited non-slime shadows/blob decals on the owner actor (e.g. BP_Bot). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Lighting")
    bool bHideLegacyOwnerShadows = true;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|Surface")
    TObjectPtr<class UMaterialInterface> SurfaceMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|Surface")
    TObjectPtr<class UMaterialInterface> ContactShadowMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|Surface")
    TObjectPtr<class UMaterialInterface> ContactCausticsMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|Surface")
    TObjectPtr<class UStaticMesh> SurfaceBox;

    /** 0 = 96x96x64, 1 = 128x128x80, 2 = 160x160x96. Applied at BeginPlay. */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|Surface", meta=(ClampMin="0", ClampMax="2"))
    int32 DensityQuality = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="8", ClampMax="13.7"))
    float DensityRadius = 11.43f;

    /** Additional Gaussian-equivalent filter radius in cm. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0", ClampMax="5"))
    float DensitySmoothRadius = 3.4f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0", ClampMax="1"))
    float DensitySmoothStrength = 0.85f;

    /** Equivalent passes merged into one normalized splat kernel. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0", ClampMax="3"))
    int32 SurfaceSmoothIterations = 2;

    /** True 3D separable Gaussian blur sigma in voxels applied to the density volume RT. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0", ClampMax="2.5"))
    float FieldBlurSigma = 1.35f;

    /** Number of 3D separable blur passes (0 disables compute blur). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0", ClampMax="2"))
    int32 FieldBlurPasses = 1;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0.1", ClampMax="4"))
    float DensityStrength = 1.000f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0.01", ClampMax="2"))
    float IsoThreshold = 0.360f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0", ClampMax="1"))
    float SmoothStrength = 0.550f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0", ClampMax="1"))
    float NormalSmoothStrength = 0.45f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0.1", ClampMax="1.3"))
    float NormalStrength = 1.000f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="0.6", ClampMax="6"))
    float RayStepSize = 2.000f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Surface", meta=(ClampMin="16", ClampMax="512"))
    int32 MaxRaySteps = 280;

    /** Fixed dispatch width. ActiveCount may be zero. */
    static constexpr int32 MaxSlots = 8000;
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Slime")
    int32 PoolCapacity = 8000;

    /** Requested volume. Zero releases all active slots without resetting the Niagara system. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime", meta=(ClampMin="0", ClampMax="4"))
    float SlimeVolume = 1.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime", meta=(ClampMin="0.01"))
    float VolumePerSecond = 2.f;

    /** Target Niagara MoveFlatten during puddle slide (clamped to shader max 0.60). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="0.60"))
    float PuddleMoveFlatten = 0.60f;

    /** Target Niagara FrontFlatten during puddle slide (clamped to shader max 0.55). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="0.55"))
    float PuddleFrontFlatten = 0.55f;

    /** Target Niagara TrailLength during puddle slide (clamped to shader max 110 cm). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="110", Units="cm"))
    float PuddleTrailLength = 104.f;

    /** Target Niagara GravityStrength during puddle slide to press body flat onto floor. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="980"))
    float PuddleGravityStrength = 980.f;

    /** Target Niagara GroundSettling during puddle slide. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="1"))
    float PuddleGroundSettling = 1.0f;

    /** Lower ShapeRetention lets the dome collapse into a flat puddle without springy bounce. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="0", ClampMax="1"))
    float PuddleShapeRetention = 0.35f;

    /** Interpolation speed into puddle flatten state. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="1", ClampMax="60"))
    float PuddleBlendInSpeed = 18.f;

    /** Viscous recovery speed out of puddle flatten state (no elastic bounce). */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Puddle", meta=(ClampMin="1", ClampMax="30"))
    float PuddleBlendOutSpeed = 7.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Debug")
    bool bShowDebugPanel = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Debug")
    bool bEnableDebugKeys = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Slime|Debug", meta=(ClampMin="0.0005"))
    float TestVolumeStep = 0.125f;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Slime")
    int32 ActiveCount = 0;

    UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category="Slime")
    int32 TargetCount = 0;

    UFUNCTION(BlueprintCallable, Category="Slime")
    void SetSlimeVolume(float NewVolume);

    /** Permanently increases base volume (e.g. after devouring an enemy or crystal core). */
    UFUNCTION(BlueprintCallable, Category="Slime")
    void AddPermanentVolume(float DeltaVolume);

    /** Temporarily lends out body mass to active combat globs/puddles without altering base SlimeVolume. */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    void SetCombatOutMass(float OutMassVolume);

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetCombatOutMass() const { return CombatOutMass; }

    UFUNCTION(BlueprintPure, Category="Slime")
    float GetBaseVolume() const { return SlimeVolume; }

    /** Apply a curated crystal-glass color preset (updates color, absorption, and floor tint). */
    UFUNCTION(BlueprintCallable, Category="Slime|Jelly")
    void ApplyColorPreset(ESlimeColorPreset NewPreset);

    UFUNCTION(BlueprintPure, Category="Slime")
    float GetCurrentVolume() const { return ActiveCount / 2000.f; }

    /** Set desired puddle flattening weight [0..1]; smoothly modulates existing NS_Slime parameters. */
    UFUNCTION(BlueprintCallable, Category="Slime|Puddle")
    void SetPuddleTarget(float InTargetAlpha);

    UFUNCTION(BlueprintPure, Category="Slime|Puddle")
    float GetPuddleAlpha() const { return CurrentPuddleAlpha; }

    /** Drive 3D Niagara pseudopod whip deformation (Phase: -1 windup .. +1 strike, 0 neutral). */
    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    void SetSlapDeform(const FVector& AimDir, float SweepSide, float Phase, float SweepProgress, float ReachCm);

    UFUNCTION(BlueprintCallable, Category="Slime|Combat")
    void ClearSlapDeform();

    // Only the owner of the material trail suppresses Niagara's legacy wet traces.
    void SetGroundFilmActive(bool bActive);

    UFUNCTION(BlueprintPure, Category="Slime|Combat")
    float GetSlapPhase() const { return CurrentSlapPhase; }

protected:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
    virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
#if WITH_EDITOR
    virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
#endif

private:
    UPROPERTY(Transient)
    TObjectPtr<UNiagaraComponent> Body;
    int32 Capacity = 0;
    int32 UploadedTargetCount = INDEX_NONE;
    bool bGroundFilmActive = false;
    float LegacyResidueLifetime = 1.85f;
    bool bPanelKeyDown = false;
    bool bModeKeyDown = false;
    bool bTimingKeyDown = false;
    bool bPausedByPool = false;
    bool bHiddenByPool = false;

    UPROPERTY(Transient) TObjectPtr<class UStaticMeshComponent> Surface;
    UPROPERTY(Transient) TObjectPtr<class UTextureRenderTargetVolume> DensityTexture;
    UPROPERTY(Transient) TObjectPtr<class UTextureRenderTargetVolume> BlurredDensityTexture;
    UPROPERTY() TObjectPtr<class UMaterialInterface> BlockMaterial;
    UPROPERTY(Transient) TObjectPtr<class UTextureRenderTargetVolume> BlockTexture;
    UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> SurfaceMID;

    UPROPERTY(Transient) TObjectPtr<UDecalComponent> ContactShadowDecal;
    UPROPERTY(Transient) TObjectPtr<UDecalComponent> ContactCausticsDecal;
    UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> ContactShadowMID;
    UPROPERTY(Transient) TObjectPtr<class UMaterialInstanceDynamic> ContactCausticsMID;

    TSharedPtr<FZMFluidViewExtension, ESPMode::ThreadSafe> BlurViewExtension;
    FIntVector FieldDim = FIntVector(128, 128, 80);
    bool bBoundBlurredTexture = false;

    TWeakObjectPtr<UDirectionalLightComponent> CachedDirLight;
    TWeakObjectPtr<USkyLightComponent> CachedSkyLight;
    bool bLightsSearched = false;

    FVector PreviousFootPos = FVector::ZeroVector;
    bool bHasPreviousFoot = false;
    FVector SmoothedVelocity = FVector::ZeroVector;
    FVector FlowOffset = FVector::ZeroVector;
    FVector LastFlowDir = FVector(1.f, 0.f, 0.f);

    uint8 PreviewMode = 3;
    int32 LastPreview = -1;
    float PreviousSurfaceValues[25] = {};
    FLinearColor PreviousGelColor;
    FLinearColor PreviousAbsorptionColor;
    FLinearColor PreviousCoreGlowColor;
    FLinearColor PreviousGroundBounceColor;
    bool bSurfaceSynced = false;

    void CreateSurface();
    void CreateContactDecals();
    void HideLegacyOwnerShadows();
    void FindSceneLights();
    void UpdateFlowState(float Dt);
    void SyncSurface(float Dt);
    void SyncLightingAndDecals(bool bVisible, float BodyScale);
    void SyncBlurState(bool bEnableBlur, float Iso);

    float EmptySeconds = 0.f;
    double LastSampleTime = 0.;
    double FrameMs = 0.;
    double GpuMs = 0.;
    TSharedPtr<FSlimeGpuSample> GpuSample;
    void UpdatePoolSleep(float Dt);
    void UpdateDebugTiming();
    double SmoothedCount = 0.;
    float RepeatDelay = 0.f;
    int32 LastDirection = 0;
    void Upload();
    void HandleKeys(float Dt);
    void DrawDebugPanel(AHUD* HUD, UCanvas* Canvas);

    struct FPuddleParamBaseline
    {
        float MoveFlatten = 0.f;      bool bHasMoveFlatten = false;
        float FrontFlatten = 0.f;     bool bHasFrontFlatten = false;
        float TrailLength = 0.f;      bool bHasTrailLength = false;
        float GravityStrength = 0.f;  bool bHasGravityStrength = false;
        float GroundSettling = 0.f;   bool bHasGroundSettling = false;
        float ShapeRetention = 0.f;   bool bHasShapeRetention = false;
    };
    FPuddleParamBaseline PuddleBaseline;
    float TargetPuddleAlpha = 0.f;
    float CurrentPuddleAlpha = 0.f;
    float AppliedPuddleAlpha = -1.f;
    float CurrentSlapPhase = 0.f;
    float CombatOutMass = 0.f;
    bool bSlapDeformDirty = false;
    void CachePuddleBaseline();
    void UpdatePuddleVisual(float Dt);
};
