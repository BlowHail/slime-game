#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "SlimeWhipVisualMode.h"
#include "SlimeCombatVfxComponent.generated.h"

class UInstancedStaticMeshComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UStaticMesh;

// Integer part (nearest) of the eighth float in M_GelDropBarrage. Zero is
// reserved for the original field, return and launch filament deformation.
enum class EZMGelProfile : uint8
{
    Light = 1, Heavy, Ink, Prism, Contact,
    // V0.21.3b.2, in sync with GelDrop.ush. Fractional part drives the liquid core.
    Liquid = 6, DoubleCore, Paint, Crystal, Burst, Bead, Strand, Recall, Split, Settled,
    // V0.21.3b.3. Mirrored in ActiveGel.ush, with a signed phase per instance.
    Aqua = 16, Amber, Iris, Bud, Needle, Pearl, Honey, Dye, Dew,
    Ribbon, Caramel, Streak, Stream, Pool, Gather, Bloom, Petal
};

/** Single 3D fluid glob/puddle instance submitted by USlimeCombatComponent each tick. */
struct FSlimeVisualBlob
{
    FVector Location = FVector::ZeroVector;
    FQuat Rotation = FQuat::Identity;
    FVector Scale3D = FVector(0.2f);
    FVector TailOffset = FVector::ZeroVector;
    FVector FrameTravel = FVector::ZeroVector;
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

/** Single 3D ground acid trail ribbon segment submitted from CPU acid trail. */
struct FSlimeVisualAcidSegment
{
    FVector Start = FVector::ZeroVector;
    FVector End = FVector::ZeroVector;
    float RadiusCm = 78.f;
    float Alpha = 1.f;
};

/** V0.20.0 Single glossy 3D Splatoon-style slime turf cell instance. */
struct FSlimeVisualTurfPatch
{
    FVector Location = FVector::ZeroVector;
    float RadiusCm = 34.f;
    float Alpha = 1.f;
    float YawDeg = 0.f;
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

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Gel")
    TObjectPtr<UMaterialInterface> BarrageMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Gel")
    TObjectPtr<UMaterialInterface> LiquidMaterial;

    /** V0.20.2 Custom HLSL VFX materials (organic ink turf, crescent slash, shock ring, glowing arc bolt). */
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Materials")
    TObjectPtr<UMaterialInterface> TurfInkMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Materials")
    TObjectPtr<UMaterialInterface> WetTurfMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Materials")
    TObjectPtr<UMaterialInterface> SlashArcMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Materials")
    TObjectPtr<UMaterialInterface> SlashArc3cMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Materials")
    TObjectPtr<UMaterialInterface> ShockRingMaterial;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Slime|VFX|Materials")
    TObjectPtr<UMaterialInterface> ArcBoltMaterial;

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
    bool UseBarrage() const;
    bool UseLiquid() const;
    bool UseActiveGel() const;
    void AppendActiveGel(TArray<FSlimeVisualBlob>& Out, FSlimeVisualBlob& Head, EZMGelProfile Profile,
        float Radius, float Age, float Phase, const FVector& TailDirection, bool bSplit) const;
    void PrepareGelDetail(int32 MovingCount, float Dt);
    void ShapeBarrage(FSlimeVisualBlob& Drop, EZMGelProfile Profile, float Radius, const FVector& Velocity,
        const FVector& TailDirection, float Age, float Phase, float FlightLeft, float Rate) const;
    void AppendLiquidDetails(TArray<FSlimeVisualBlob>& Out, FSlimeVisualBlob& Drop, EZMGelProfile Profile,
        float Radius, float Age, float Phase, const FVector& TailDirection, bool bSplit) const;
    void ShowGelContact(const FVector& Point, const FVector& Normal, float Radius, EZMGelProfile Profile);
    void ResetGelContacts();
    void ClearRoomEffects();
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

    /** Updates 3D glowing ground acid ribbons (replaces 2D HUD debug lines, zero particles). */
    void UpdateAcidTrailVisuals(const TArray<FSlimeVisualAcidSegment>& InSegments);

    /** V0.20.0 Updates glossy Splatoon-style ground slime turf patches (legacy fallback). */
    void UpdateTurfVisuals(const TArray<FSlimeVisualTurfPatch>& InPatches);

    void ShowTurfImpact(const FVector& RelativePosition, const FVector& Direction, float RadiusCm);

    /** False keeps the latest mask dirty for a retry without blocking the game thread. */
    bool UpdateTurfInkTexture(const FVector& GridOrigin, float WorldWidthCm, float WorldHeightCm, float FloorZ,
        int32 TexW, int32 TexH, const TArray<uint8>& MaskBytes, bool bAnyActive, bool bRebindEmpty = false);

    UFUNCTION(BlueprintPure, Category="Slime|VFX")
    int32 GetAcidTrailInstanceCount() const;

    UFUNCTION(BlueprintPure, Category="Slime|VFX")
    int32 GetTurfInstanceCount() const;

    bool HasTurfOverlay() const;
    void ResetTurfPulses();

    bool UseWhip3c() const;

    /** V0.20.2 / V0.21.3c Spawns a sweeping HLSL crescent slash arc (SweepSign: +1 L->R, -1 R->L, 0 = 360 Chomp). */
    void SpawnWhipCleaveVisual(const FVector& Origin, const FVector& Direction, float RadiusCm, float HalfAngleDeg,
        const FLinearColor& GelColor, const FLinearColor& CoreGlowColor, float SweepSign = 1.f, bool bDidHit = true);

    /** V0.21.3c Spawns localized directional liquid splashes at actual hit world positions (zero splash on whiff). */
    void SpawnWhipHitSplashes(TConstArrayView<FVector> HitPositions, const FVector& Origin);

    /** V0.21.3c Spawns short inward-converging absorption droplets from a confirmed devour world snapshot. */
    void SpawnDevourAbsorption(const FVector& DevourLoc);

    /** V0.20.2 Spawns an expanding additive HLSL liquid shockwave ring on the arena floor. */
    void SpawnShockRing(const FVector& Center, float RadiusCm, const FLinearColor& Color, float DurationSeconds = 0.28f);

    /** V0.20.1 Spawns a jagged electric corrosive arc lightning bolt between two world points. */
    void SpawnArcBolt(const FVector& Start, const FVector& End, float DurationSeconds = 0.16f);

    UFUNCTION(BlueprintPure, Category="Slime|VFX")
    int32 GetArcBoltInstanceCount() const;

#if WITH_EDITOR
    struct FSlashArcAuditInfo
    {
        uint64 Serial = 0;
        FVector Origin = FVector::ZeroVector;
        FVector Direction = FVector::ForwardVector;
        float RadiusCm = 0.f;
        float HalfAngleRad = 0.f;
        float SweepSign = 0.f;
        float Age = 0.f;
        float Lifetime = 0.f;
        FLinearColor Color = FLinearColor::Black;
    };
    int32 GetSlashArcActiveCount() const { return SlashArcs.Num(); }
    int32 GetShockRingActiveCount() const { return ShockRings.Num(); }
    int32 GetDropletActiveCount() const { return Droplets.Num(); }
    void GetSlashArcAuditList(TArray<FSlashArcAuditInfo>& OutList) const;
    FLinearColor GetLastSyncedGelColor() const { return LastGelColor; }
    FLinearColor GetLastSyncedCoreColor() const { return LastCoreGlowColor; }
    FString GetSlashArcActiveMaterialName() const;
    int32 GetSlashArcRequestedMode() const;
    int32 GetSlashArcEffectiveMode() const { return static_cast<int32>(EffectiveSlashArcMode); }
    bool IsSlashArcVisible() const;
    int32 GetSlashArcVisibleInstanceCount() const;
    uint64 GetLastSlashArcSerial() const { return SlashArcSerialCounter; }
    void RefreshSlashArcAuditSelection() { SelectSlashArcMaterial(); }
#endif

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
    struct FGelContact
    {
        FVector Point;
        FQuat Rotation;
        float Radius;
        double Start;
        EZMGelProfile Profile;
        bool bPetals;
    };
    TArray<FGelContact> GelContacts;
    void PushGel(const FSlimeVisualBlob& Blob, bool bWithMotion);
    void AppendBloom(const FGelContact& Contact, float Time);
    float BarrageDetail = 1.f;
    float LiquidDetailDistance = 3000.f;
    float SatelliteDetail = 1.f;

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

    struct FArcBoltVfx
    {
        FVector Start = FVector::ZeroVector;
        FVector End = FVector::ZeroVector;
        float Age = 0.f;
        float Lifetime = 0.16f;
        float Seed = 0.f;
    };

    struct FSlashArcVfx
    {
#if WITH_EDITOR
        uint64 AuditSerial = 0;
#endif
        FVector Origin = FVector::ZeroVector;
        FVector Direction = FVector::ForwardVector;
        float RadiusCm = 240.f;
        float HalfAngleRad = 1.15f;
        float SweepSign = 1.f;
        FLinearColor Color = FLinearColor(1.0f, 0.35f, 0.16f);
        float Age = 0.f;
        float Lifetime = 0.20f;
    };

    struct FShockRingVfx
    {
        FVector Center = FVector::ZeroVector;
        float RadiusCm = 180.f;
        FLinearColor Color = FLinearColor(0.25f, 0.96f, 0.72f);
        float Age = 0.f;
        float Lifetime = 0.28f;
    };

    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> DropletISM;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> BlobISM;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> ThreadISM;
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> SpikeISM;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> SharedFluidMID;

    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> GelISM;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> GelMID;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> BarrageMID;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LiquidMID;

    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> AcidTrailISM;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> AcidTrailMID;
    TArray<FTransform> AcidTransforms;

    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> TurfPatchISM;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> TurfPatchMID;
    TArray<FTransform> TurfTransforms;

    // V0.20.2 Single-drawcall organic HLSL Splatoon Ink Overlay Plane + dynamic G8 texture
    // Each in-flight upload owns both the region and bytes through RHI cleanup.
    static constexpr int32 TurfUploadRingSize = 4;
    UPROPERTY(Transient) TObjectPtr<UStaticMeshComponent> TurfOverlayMesh;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> TurfInkMID;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> WetTurfMID;
    void SelectTurfMaterial();
    void HideTurfOverlay();
    // Three local pulses in the existing draw call. No particles or extra texture uploads.
    struct FTurfPulse
    {
        FVector2D Center = FVector2D::ZeroVector;
        float Start = -1.f;
    };
    FTurfPulse TurfPulses[3];
    UPROPERTY(Transient) TObjectPtr<UTexture2D> TurfMaskTex;
    struct FTurfUpload;
    TSharedPtr<FTurfUpload, ESPMode::ThreadSafe> TurfUploads[TurfUploadRingSize];
    int32 TurfUploadSlot = 0;
    int32 TurfTexW = 0;
    int32 TurfTexH = 0;
    bool bTurfOverlayActive = false;

    // V0.20.2 HLSL Crescent Slash Arcs & Expanding Shockwave Rings
    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> SlashArcISM;
    SlimeWhipVisualMode::EMode ResolveSlashArcMode() const;
    SlimeWhipVisualMode::EMode EffectiveSlashArcMode = SlimeWhipVisualMode::EMode::Hidden;
    void ClearSlashArcInstances();
    void SelectSlashArcMaterial();
#if WITH_EDITOR
    uint64 SlashArcSerialCounter = 0;
#endif
    TArray<FTransform> SlashArcTransforms;
    TArray<float> SlashArcData;
    TArray<FSlashArcVfx> SlashArcs;

    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> ShockRingISM;
    TArray<FTransform> ShockRingTransforms;
    TArray<float> ShockRingData;
    TArray<FShockRingVfx> ShockRings;

    UPROPERTY(Transient) TObjectPtr<UInstancedStaticMeshComponent> ArcBoltISM;
    UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> ArcBoltMID;
    TArray<FTransform> ArcBoltTransforms;
    TArray<FArcBoltVfx> ArcBolts;

    FVector ViewOrigin = FVector::ZeroVector;
    bool bFullDetail = false;
    TArray<FTransform> Transforms;
    TArray<FTransform> GelTransforms;
    TArray<FTransform> GelPrevious;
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
    void UpdateArcBolts(float Dt);
    void UpdateSlashArcs(float Dt);
    void UpdateShockRings(float Dt);
};
