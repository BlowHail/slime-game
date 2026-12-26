#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "ZMRogueTypes.h"
#include "ZMRogueHazard.generated.h"

class UStaticMeshComponent;
class UMaterialInstanceDynamic;

/**
 * Ranged enemy crystal projectile (fired by Spitter and Boss 2 Prism Queen).
 * Can be jumped over when airborne!
 */
UCLASS(Blueprintable)
class ZM_API AZMRogueEnemyProjectile : public AActor
{
    GENERATED_BODY()

public:
    AZMRogueEnemyProjectile();
    virtual void Tick(float DeltaSeconds) override;

    void InitProjectile(const FVector& InDir, float InSpeedCmPerSec, float InDamage, float InRadiusCm = 22.f);

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Projectile")
    TObjectPtr<UStaticMeshComponent> OrbMesh;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> OrbMID;

private:
    FVector MoveDir = FVector::ForwardVector;
    float Speed = 680.f;
    float Damage = 10.f;
    float RadiusCm = 22.f;
    float Age = 0.f;
    float MaxLifetime = 3.4f;
};

/**
 * Boss arena hazard actor supporting all 4 V8.0 Boss mechanics:
 * - ShockwaveRing (Boss 1 Juggernaut, jumpable!)
 * - PrismLaser (Boss 2 Prism Queen, telegraph -> lethal beam)
 * - DragonPool (Boss 3 Dragon Core, telegraph -> burning DoT pool)
 * - GroundSlam (Boss 3 Dragon Core, telegraph -> radial slam detonation)
 */
UCLASS(Blueprintable)
class ZM_API AZMRogueHazard : public AActor
{
    GENERATED_BODY()

public:
    AZMRogueHazard();
    virtual void Tick(float DeltaSeconds) override;

    void InitHazard(
        EZMRogueHazardKind InKind,
        float InRadiusCm,
        float InDamage,
        float InTelegraphSec,
        float InActiveSec,
        float InExtraParam = 0.f);

    EZMRogueHazardKind GetHazardKind() const { return Kind; }
    float GetCurrentRadiusCm() const { return CurrentRadiusCm; }
    float GetTargetRadiusCm() const { return TargetRadiusCm; }
    float GetAge() const { return Age; }
    float GetTelegraphSeconds() const { return TelegraphSeconds; }
    float GetActiveSeconds() const { return ActiveSeconds; }
    float GetBeamAngleRad() const { return BeamAngleRad; }
    // Distances to the player center used by both the hit test and the HUD.
    float GetDangerExtent() const
    {
        switch (Kind)
        {
        case EZMRogueHazardKind::ShockwaveRing: return RingThicknessCm * 0.5f + 26.f;
        case EZMRogueHazardKind::PrismLaser: return BeamWidthCm * 0.5f + 26.f;
        case EZMRogueHazardKind::DragonPool: return TargetRadiusCm + 24.f;
        default: return TargetRadiusCm + 28.f;
        }
    }
    bool IsActivePhase() const { return Age >= TelegraphSeconds; }

protected:
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Hazard")
    TObjectPtr<UStaticMeshComponent> AreaMesh;

    UPROPERTY(Transient)
    TObjectPtr<UMaterialInstanceDynamic> AreaMID;

private:
    EZMRogueHazardKind Kind = EZMRogueHazardKind::DragonPool;
    float CurrentRadiusCm = 80.f;
    float TargetRadiusCm = 140.f;
    float MaxRadiusCm = 920.f;
    float ExpandSpeedCmPerSec = 480.f;
    float RingThicknessCm = 42.f;
    float BeamAngleRad = 0.f;
    float BeamWidthCm = 42.f;
    float Damage = 16.f;
    float TelegraphSeconds = 0.85f;
    float ActiveSeconds = 1.0f;
    float Age = 0.f;
    float DamageTickAccum = 0.f;
    bool bTriggeredOnce = false;
    float GroundZ = 0.f;

    void UpdateVisuals();
};
