#include "SlimeCombatComponent.h"

#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GroundMist.h"
#include "Kismet/GameplayStatics.h"
#include "SlimeCombatVfxComponent.h"
#include "SlimeVolumeComponent.h"
#include "ZMDamageable.h"
#include "ZMPlayerCharacter.h"

USlimeCombatComponent::USlimeCombatComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

void USlimeCombatComponent::BeginPlay()
{
    Super::BeginPlay();
    SyncMassAndVisuals();
}

void USlimeCombatComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    ClearAllFieldFluid();
    Super::EndPlay(Reason);
}

USlimeVolumeComponent* USlimeCombatComponent::GetVolumeComponent() const
{
    return GetOwner() ? GetOwner()->FindComponentByClass<USlimeVolumeComponent>() : nullptr;
}

USlimeCombatVfxComponent* USlimeCombatComponent::GetVfxComponent() const
{
    return GetOwner() ? GetOwner()->FindComponentByClass<USlimeCombatVfxComponent>() : nullptr;
}

FVector USlimeCombatComponent::GetOwnerFootLocation() const
{
    const AActor* Owner = GetOwner();
    if (!Owner) return FVector::ZeroVector;
    if (const ACharacter* Char = Cast<ACharacter>(Owner); Char && Char->GetCapsuleComponent())
    {
        return Owner->GetActorLocation() - FVector(0.0, 0.0, Char->GetCapsuleComponent()->GetScaledCapsuleHalfHeight());
    }
    return Owner->GetActorLocation();
}

FVector USlimeCombatComponent::GetOwnerBodyCenter() const
{
    return GetOwnerFootLocation() + FVector(0.0, 0.0, 26.0);
}

float USlimeCombatComponent::GetActiveVolumeSafe() const
{
    const USlimeVolumeComponent* Vol = GetVolumeComponent();
    return Vol ? FMath::Max(0.25f, Vol->GetCurrentVolume()) : 1.0f;
}

float USlimeCombatComponent::GetGlobalDamageMult() const
{
    return BuildStats.GetGlobalDamageMultiplier(GetActiveVolumeSafe());
}

void USlimeCombatComponent::GetFluidColors(FLinearColor& OutGel, FLinearColor& OutCore) const
{
    if (const USlimeVolumeComponent* Vol = GetVolumeComponent())
    {
        OutGel = Vol->GelColor;
        OutCore = Vol->CoreGlowColor;
    }
    else
    {
        OutGel = FLinearColor(0.98f, 0.34f, 0.025f);
        OutCore = FLinearColor(1.00f, 0.62f, 0.10f);
    }
}

void USlimeCombatComponent::SetMimicCore(ESlimeMimicCore NewCore)
{
    MimicCore = NewCore;
    if (MimicCore != ESlimeMimicCore::PickaxeScythe)
    {
        bPickaxeOut = false;
        for (FSlimeProjectile& P : Projectiles) P.bHasPickaxe = false;
        for (FSlimeFieldBlob& B : FieldBlobs) B.bHasPickaxe = false;
    }
}

int32 USlimeCombatComponent::GetReadyRecallBlobCount() const
{
    int32 Count = 0;
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        if (!B.bRecalling) ++Count;
    }
    return Count;
}

float USlimeCombatComponent::GetOutMassVolume() const
{
    float Total = 0.f;
    for (const FSlimeProjectile& P : Projectiles) Total += P.Mass;
    for (const FSlimeFieldBlob& B : FieldBlobs) Total += B.Mass;
    return Total;
}

bool USlimeCombatComponent::IsValidCombatTarget(AActor* Actor) const
{
    if (!IsValid(Actor) || Actor == GetOwner()) return false;
    if (Actor->GetClass()->ImplementsInterface(UZMDamageable::StaticClass()))
    {
        return IZMDamageable::Execute_IsTargetAlive(Actor);
    }
    // Fallback for generic enemy Pawns placed in test maps before implementing IZMDamageable.
    if (const APawn* OtherPawn = Cast<APawn>(Actor))
    {
        return OtherPawn != GetOwner() && !OtherPawn->IsPlayerControlled();
    }
    return false;
}

float USlimeCombatComponent::ApplyCombatDamage(AActor* Target, float BaseDamage, const FVector& HitDir, float KnockbackSpeed,
    const FVector& HitLoc, bool bIsCrit, bool bIsRecall, bool bTriggeredShred, float StunSec, float BurnDps)
{
    if (!IsValid(Target) || BaseDamage <= 0.f) return 0.f;

    const float CritProb = FMath::Clamp(BuildStats.CritChance, 0.f, 0.65f);
    const bool bRolledCrit = (CritProb > 0.f) && (FMath::FRand() < CritProb);
    const float CritMult = bRolledCrit ? FMath::Clamp(BuildStats.CritDamageMultiplier, 1.25f, 2.8f) : 1.0f;
    const float FinalDamage = BaseDamage * GetGlobalDamageMult() * CritMult;
    const FVector SafeDir = HitDir.GetSafeNormal2D();

    if (Target->GetClass()->ImplementsInterface(UZMDamageable::StaticClass()))
    {
        FSlimeDamageInfo Info;
        Info.Damage = FinalDamage;
        Info.Impulse = SafeDir * KnockbackSpeed;
        Info.HitLocation = HitLoc;
        Info.StunSeconds = StunSec;
        Info.BurnDamagePerSecond = BurnDps;
        Info.BurnDurationSeconds = BurnDps > 0.f ? 3.0f : 0.f;
        Info.bIsCrit = bIsCrit || bRolledCrit;
        Info.bIsRecallHit = bIsRecall;
        Info.bTriggeredArmorShred = bTriggeredShred;
        Info.InstigatorActor = GetOwner();
        return IZMDamageable::Execute_ReceiveSlimeDamage(Target, Info);
    }

    AController* InstigatorCtrl = nullptr;
    if (const APawn* OwnerPawn = Cast<APawn>(GetOwner()))
    {
        InstigatorCtrl = OwnerPawn->GetController();
    }
    return UGameplayStatics::ApplyDamage(Target, FinalDamage, InstigatorCtrl, GetOwner(), nullptr);
}

bool USlimeCombatComponent::TraceGroundZ(const FVector& QueryPos, float& OutGroundZ) const
{
    UWorld* World = GetWorld();
    if (!World) return false;
    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeBlobFloor), false, GetOwner());
    const FVector Start = QueryPos + FVector(0.0, 0.0, 90.0);
    const FVector End = QueryPos - FVector(0.0, 0.0, 220.0);
    if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, Params))
    {
        OutGroundZ = static_cast<float>(Hit.ImpactPoint.Z);
        return true;
    }
    OutGroundZ = static_cast<float>(GetOwnerFootLocation().Z);
    return false;
}

void USlimeCombatComponent::DecrementTargetCoat(AActor* Target)
{
    if (!Target) return;
    if (int32* Count = TargetCoatCounts.Find(Target))
    {
        *Count = FMath::Max(0, *Count - 1);
        const int32 Updated = *Count;
        if (Updated <= 0) TargetCoatCounts.Remove(Target);
        if (IsValid(Target) && Target->GetClass()->ImplementsInterface(UZMDamageable::StaticClass()))
        {
            IZMDamageable::Execute_OnSlimeCoatRemoved(Target, Updated);
        }
    }
}

void USlimeCombatComponent::EnforceBlobCap()
{
    const int32 Limit = FMath::Clamp(BuildStats.MaxActiveBlobs, 2, 24);
    while (FieldBlobs.Num() >= Limit)
    {
        int32 RemoveIdx = INDEX_NONE;
        for (int32 I = 0; I < FieldBlobs.Num(); ++I)
        {
            if (!FieldBlobs[I].bRecalling)
            {
                RemoveIdx = I;
                break;
            }
        }
        if (RemoveIdx == INDEX_NONE) break;

        if (AActor* OldTarget = FieldBlobs[RemoveIdx].AttachedTarget.Get())
        {
            DecrementTargetCoat(OldTarget);
        }
        if (FieldBlobs[RemoveIdx].bHasPickaxe)
        {
            bPickaxeOut = false;
        }
        FieldBlobs.RemoveAt(RemoveIdx);
    }
}

void USlimeCombatComponent::SpawnFieldBlob(const FVector& WorldPos, float RadiusCm, float Mass, AActor* AttachTarget, bool bHasPickaxe)
{
    EnforceBlobCap();

    FSlimeFieldBlob B;
    B.RadiusCm = FMath::Clamp(RadiusCm, 12.f, 45.f);
    B.Mass = FMath::Max(0.f, Mass);
    B.Age = 0.f;
    B.bHasPickaxe = bHasPickaxe;
    B.bRecalling = false;
    B.RecallTensionRemaining = 0.f;

    if (IsValid(AttachTarget) && IsValidCombatTarget(AttachTarget))
    {
        B.AttachedTarget = AttachTarget;
        const FVector TargetLoc = AttachTarget->GetActorLocation();
        FVector Offset = WorldPos - TargetLoc;
        Offset.Z = FMath::Clamp(Offset.Z, -18.0, 26.0);
        const double MaxR = 26.0;
        if (Offset.Size2D() > MaxR)
        {
            const FVector Flat = Offset.GetSafeNormal2D() * MaxR;
            Offset.X = Flat.X;
            Offset.Y = Flat.Y;
        }
        B.AttachLocalOffset = Offset;
        B.Pos = TargetLoc + Offset;
        B.Lifetime = AttachedBlobLifetimeSeconds;

        int32& Count = TargetCoatCounts.FindOrAdd(AttachTarget);
        Count += 1;
        if (AttachTarget->GetClass()->ImplementsInterface(UZMDamageable::StaticClass()))
        {
            IZMDamageable::Execute_OnSlimeCoated(AttachTarget, Count);
        }
    }
    else
    {
        float FloorZ = static_cast<float>(GetOwnerFootLocation().Z);
        TraceGroundZ(WorldPos, FloorZ);
        B.Pos = FVector(WorldPos.X, WorldPos.Y, static_cast<double>(FloorZ) + 4.0);
        B.Lifetime = GroundBlobLifetimeSeconds;
    }

    FieldBlobs.Add(MoveTemp(B));
}

void USlimeCombatComponent::NotifyNearbyGroundMist(const FVector& WorldPos, float StrengthScale)
{
    UWorld* World = GetWorld();
    if (!World) return;
    for (TActorIterator<AGroundMist> It(World); It; ++It)
    {
        AGroundMist* Mist = *It;
        if (IsValid(Mist))
        {
            Mist->TriggerCombatImpact(WorldPos, StrengthScale);
        }
    }
}

bool USlimeCombatComponent::TryFireViscousCast(const FVector& AimDir, int32& OutComboStepFired, bool& bOutWasHeavy)
{
    if (CastCooldownRemaining > 0.f || !GetOwner()) return false;

    const USlimeVolumeComponent* Vol = GetVolumeComponent();
    if (Vol && Vol->ActiveCount <= 0) return false;

    FVector Dir = AimDir.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = GetOwner()->GetActorForwardVector().GetSafeNormal2D();

    const int32 Step = ComboResetRemaining > 0.f ? NextComboStep : 0;
    const bool bHeavy = (Step == 2);
    OutComboStepFired = Step;
    bOutWasHeavy = bHeavy;

    const float VolScale = FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
    const float Speed = BaseProjectileSpeed * FMath::Clamp(BuildStats.ProjectileSpeedMultiplier, 0.5f, 2.2f) * (bHeavy ? 0.92f : 1.06f);
    const float Range = (bHeavy ? HeavyCastRangeCm : BaseCastRangeCm) * FMath::Clamp(BuildStats.ProjectileRangeMultiplier, 0.5f, 1.9f) * (0.85f + 0.22f * VolScale);
    const float BaseRadius = (bHeavy ? 24.f : 17.f) * (0.82f + 0.24f * VolScale);
    const float BaseMass = (bHeavy ? HeavyBlobMass : LightBlobMass) * FMath::Clamp(BuildStats.MassCostMultiplier, 0.25f, 2.5f);

    const int32 Count = bHeavy ? FMath::Clamp(BuildStats.HeavySplitCount, 1, 7) : 1;
    const float BaseYaw = static_cast<float>(Dir.Rotation().Yaw);
    const float SpreadDeg = Count > 1 ? FMath::Min(30.f, static_cast<float>(Count - 1) * 6.5f) : 0.f;
    const FVector Origin = GetOwnerBodyCenter() + Dir * (10.0 * static_cast<double>(VolScale));

    for (int32 K = 0; K < Count; ++K)
    {
        const bool bCenter = (K == Count / 2);
        const bool bLaunchPickaxe = (MimicCore == ESlimeMimicCore::PickaxeScythe && bHeavy && bCenter && !bPickaxeOut);
        if (bLaunchPickaxe) bPickaxeOut = true;

        float Yaw = BaseYaw;
        if (Count > 1)
        {
            Yaw = BaseYaw - SpreadDeg * 0.5f + (SpreadDeg * static_cast<float>(K)) / static_cast<float>(Count - 1);
        }
        else
        {
            Yaw += (Step == 0 ? -0.6f : (Step == 1 ? 0.6f : 0.f));
        }
        const FVector ShotDir = FRotator(0.f, Yaw, 0.f).Vector();

        const float RawShotBase = bHeavy ? (Count > 1 ? HeavyCastDamage * 0.85f : HeavyCastDamage) : LightCastDamage;
        FSlimeProjectile P;
        P.Pos = Origin;
        P.Vel = ShotDir * Speed;
        P.RadiusCm = Count > 1 ? BaseRadius * 0.88f : BaseRadius;
        P.Mass = BaseMass / FMath::Sqrt(static_cast<float>(Count));
        P.Damage = BuildStats.GetEffectiveCastDamage(RawShotBase, bHeavy, 0);
        P.TraveledCm = 0.f;
        P.MaxRangeCm = Range;
        P.BouncesLeft = FMath::Clamp(BuildStats.ProjectileBounces, 0, 3);
        P.bIsHeavy = bHeavy;
        P.bHasPickaxe = bLaunchPickaxe;
        P.bTetherAlive = bCenter;
        Projectiles.Add(MoveTemp(P));
    }

    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        FLinearColor Gel, Core;
        GetFluidColors(Gel, Core);
        Vfx->SpawnImpactSplash(GetOwnerFootLocation() + Dir * 26.0, Dir, bHeavy ? 95.f : 65.f, bHeavy ? 8 : 4, false, Gel, Core);
    }

    NextComboStep = (Step + 1) % 3;
    ComboResetRemaining = ComboResetSeconds;
    const float BaseCd = bHeavy ? HeavyCastCooldownSeconds : LightCastCooldownSeconds;
    CastCooldownRemaining = BaseCd / BuildStats.GetEffectiveFireRateMultiplier();

    OnCastFired.Broadcast(Origin, Dir, Step);
    SyncMassAndVisuals();
    return true;
}

bool USlimeCombatComponent::ExecutePuddleBreakSpike(const FVector& AimDir)
{
    UWorld* World = GetWorld();
    if (!World || !GetOwner()) return false;

    FVector Dir = AimDir.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = GetOwner()->GetActorForwardVector().GetSafeNormal2D();

    const float VolScale = FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
    const float Length = PuddleBreakSpikeLengthCm * (0.85f + 0.25f * VolScale);
    const float Width = PuddleBreakSpikeWidthCm * (0.90f + 0.18f * VolScale);
    const FVector FootOrigin = GetOwnerFootLocation();
    const FVector Start = FootOrigin + FVector(0.0, 0.0, 26.0);
    const FVector End = Start + Dir * static_cast<double>(Length);

    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);
    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        Vfx->SpawnCrystalSpike(FootOrigin, Dir, Length, Width, 0.24f, Gel, Core);
    }

    TArray<FHitResult> Hits;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimePuddleSpike), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

    TSet<TWeakObjectPtr<AActor>> HitSet;
    bool bHitAny = false;
    if (World->SweepMultiByObjectType(Hits, Start, End, FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(Width * 0.65f), Params))
    {
        for (const FHitResult& H : Hits)
        {
            AActor* Target = H.GetActor();
            if (!IsValidCombatTarget(Target) || HitSet.Contains(Target)) continue;
            HitSet.Add(Target);
            bHitAny = true;

            ApplyCombatDamage(Target, PuddleBreakSpikeDamage, Dir, 680.f, H.ImpactPoint, true, false, false, 0.2f, 0.f);
            SpawnFieldBlob(H.ImpactPoint, 20.f, LightBlobMass * BuildStats.MassCostMultiplier, Target, false);
            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->SpawnImpactSplash(H.ImpactPoint, Dir, 110.f, 10, false, Gel, Core);
            }
        }
    }

    // Leave a forward ground puddle at the spear tip.
    SpawnFieldBlob(FootOrigin + Dir * (static_cast<double>(Length) * 0.78), 24.f, LightBlobMass * BuildStats.MassCostMultiplier, nullptr, false);
    NotifyNearbyGroundMist(FootOrigin + Dir * 90.0, 1.25f);
    CastCooldownRemaining = (HeavyCastCooldownSeconds * 0.9f) / FMath::Clamp(BuildStats.FireRateMultiplier, 0.25f, 4.f);
    SyncMassAndVisuals();
    return bHitAny;
}

void USlimeCombatComponent::TickPuddleCombat(float Dt, const FVector& SlideDir, bool bResetHitList)
{
    if (bResetHitList)
    {
        PuddleSlideHitActors.Reset();
        PuddleTrailTimer = 0.04f;
    }

    UWorld* World = GetWorld();
    if (!World || !GetOwner()) return;

    const FVector FootPos = GetOwnerFootLocation();
    const FVector SafeDir = SlideDir.GetSafeNormal2D();

    PuddleTrailTimer -= Dt;
    if (PuddleTrailTimer <= 0.f)
    {
        PuddleTrailTimer = FMath::Max(0.05f, PuddleTrailIntervalSeconds);
        SpawnFieldBlob(FootPos - SafeDir * 28.0, 20.f, (LightBlobMass * 0.85f) * BuildStats.MassCostMultiplier, nullptr, false);
    }

    // Coat any enemies passed through while puddle-sliding.
    TArray<FOverlapResult> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimePuddleCoat), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    const float CoatRadius = 56.f * FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);

    if (World->OverlapMultiByObjectType(Overlaps, FootPos + FVector(0.0, 0.0, 28.0), FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(CoatRadius), Params))
    {
        FLinearColor Gel, Core;
        GetFluidColors(Gel, Core);

        for (const FOverlapResult& Ov : Overlaps)
        {
            AActor* Target = Ov.GetActor();
            if (!IsValidCombatTarget(Target) || PuddleSlideHitActors.Contains(Target)) continue;
            PuddleSlideHitActors.Add(Target);

            const FVector TargetLoc = Target->GetActorLocation();
            SpawnFieldBlob(TargetLoc, 19.f, LightBlobMass * BuildStats.MassCostMultiplier, Target, false);
            if (BuildStats.bPuddleDoubleCoat)
            {
                SpawnFieldBlob(TargetLoc + FVector(16.0, -12.0, 6.0), 18.f, (LightBlobMass * 0.85f) * BuildStats.MassCostMultiplier, Target, false);
            }
            const float SlideDmg = PuddleContactDamage * FMath::Clamp(BuildStats.PuddleDamageMultiplier, 0.5f, 5.f);
            ApplyCombatDamage(Target, SlideDmg, SafeDir, 160.f, TargetLoc, BuildStats.PuddleDamageMultiplier > 1.5f, false, false, 0.f, 0.f);

            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->SpawnImpactSplash(TargetLoc, SafeDir, 85.f, 6, false, Gel, Core);
            }
        }
    }
}

bool USlimeCombatComponent::ExecuteHydroLungeImpact(float ChargePower, float& OutVolumeGained, float& OutHealGained)
{
    OutVolumeGained = 0.f;
    OutHealGained = 0.f;

    UWorld* World = GetWorld();
    if (!World || !GetOwner()) return false;

    const float Power = FMath::Clamp(ChargePower, 0.f, 1.f);
    const float VolScale = FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
    const float SlamRadius = FMath::Lerp(BaseLungeSlamRadiusCm, MaxChargeLungeSlamRadiusCm, Power)
        * FMath::Clamp(BuildStats.LungeRadiusMultiplier, 0.5f, 1.75f)
        * (0.85f + 0.30f * VolScale);
    const float SlamDamage = (FMath::Lerp(MinLungeDamage, MaxLungeDamage, Power) + FMath::Max(0.f, BuildStats.CastFlatDamageBonus) * 0.75f)
        * (1.0f + FMath::Max(0.f, BuildStats.LungeDamageBonusPct)) * VolScale;
    const float DevourThreshold = BaseDevourHpThreshold + Power * 18.f + BuildStats.DevourThresholdBonus;

    const FVector FootPos = GetOwnerFootLocation();
    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);

    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        const int32 DropletCount = FMath::RoundToInt(FMath::Lerp(14.f, 26.f, Power));
        Vfx->SpawnImpactSplash(FootPos, FVector::ForwardVector, SlamRadius, DropletCount, true, Gel, Core);
    }
    NotifyNearbyGroundMist(FootPos, FMath::Lerp(1.3f, 2.1f, Power));

    // Optional aftershock ground blob ring.
    if (BuildStats.LungeRingBlobCount > 0)
    {
        const int32 RingCount = FMath::Clamp(BuildStats.LungeRingBlobCount, 0, 8);
        for (int32 K = 0; K < RingCount; ++K)
        {
            const float Angle = (2.f * PI * static_cast<float>(K)) / static_cast<float>(RingCount);
            const FVector Offset(FMath::Cos(Angle) * SlamRadius * 0.8f, FMath::Sin(Angle) * SlamRadius * 0.8f, 0.0);
            SpawnFieldBlob(FootPos + Offset, 22.f, LightBlobMass * BuildStats.MassCostMultiplier, nullptr, false);
        }
    }

    TArray<FOverlapResult> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeHydroLunge), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

    TSet<TWeakObjectPtr<AActor>> Processed;
    bool bDevouredAny = false;
    if (World->OverlapMultiByObjectType(Overlaps, FootPos + FVector(0.0, 0.0, 32.0), FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(SlamRadius), Params))
    {
        for (const FOverlapResult& Ov : Overlaps)
        {
            AActor* Target = Ov.GetActor();
            if (!IsValidCombatTarget(Target) || Processed.Contains(Target)) continue;
            Processed.Add(Target);

            const FVector TargetLoc = Target->GetActorLocation();
            const FVector KnockDir = (TargetLoc - FootPos).GetSafeNormal2D();

            bool bDevoured = false;
            if (Target->GetClass()->ImplementsInterface(UZMDamageable::StaticClass()) &&
                IZMDamageable::Execute_CanBeDevoured(Target, DevourThreshold, BuildStats.bDevourCanEatHeavy))
            {
                const float RawVol = IZMDamageable::Execute_ConsumeByDevour(Target, GetOwner());
                const float GainedVol = RawVol * FMath::Clamp(BuildStats.DevourVolumeMultiplier, 0.5f, 3.f);
                OutVolumeGained += GainedVol;
                OutHealGained += 8.f + BuildStats.DevourHealBonus;
                bDevoured = true;
                bDevouredAny = true;
                OnEnemyDevoured.Broadcast(Target, GainedVol);
            }

            if (!bDevoured)
            {
                ApplyCombatDamage(Target, SlamDamage, KnockDir, FMath::Lerp(480.f, 760.f, Power), TargetLoc, Power > 0.45f, false, false, 0.15f, 0.f);
                SpawnFieldBlob(TargetLoc, 21.f, (LightBlobMass * 1.15f) * BuildStats.MassCostMultiplier, Target, false);
            }
        }
    }

    if (OutVolumeGained > 0.f)
    {
        if (USlimeVolumeComponent* Vol = GetVolumeComponent())
        {
            Vol->AddPermanentVolume(OutVolumeGained);
        }
    }

    SyncMassAndVisuals();
    return bDevouredAny;
}

void USlimeCombatComponent::TriggerRipNova(const FVector& Center, AActor* IgnoredActor)
{
    UWorld* World = GetWorld();
    if (!World || BuildStats.RipExplodeRadiusCm <= 1.f) return;

    TArray<FOverlapResult> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeRipNova), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

    TSet<TWeakObjectPtr<AActor>> HitSet;
    if (World->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(BuildStats.RipExplodeRadiusCm), Params))
    {
        for (const FOverlapResult& Ov : Overlaps)
        {
            AActor* Other = Ov.GetActor();
            if (!IsValidCombatTarget(Other) || Other == IgnoredActor || HitSet.Contains(Other)) continue;
            HitSet.Add(Other);
            const FVector Dir = (Other->GetActorLocation() - Center).GetSafeNormal2D();
            ApplyCombatDamage(Other, 20.f * BuildStats.GetRecallHitMultiplier(1), Dir, 260.f, Other->GetActorLocation(), false, true, false, 0.f, BuildStats.RecallBurnDps);
        }
    }

    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        FLinearColor Gel, Core;
        GetFluidColors(Gel, Core);
        Vfx->SpawnImpactSplash(Center, FVector::ForwardVector, BuildStats.RipExplodeRadiusCm, 10, true, Gel, Core);
    }
}

void USlimeCombatComponent::FireCrystalSpineBurst()
{
    UWorld* World = GetWorld();
    if (!World || !GetOwner()) return;

    const FVector FootPos = GetOwnerFootLocation();
    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);

    constexpr int32 SpineCount = 8;
    const float SpineLen = 190.f;
    TSet<TWeakObjectPtr<AActor>> Damaged;

    for (int32 I = 0; I < SpineCount; ++I)
    {
        const float YawDeg = (360.f * static_cast<float>(I)) / static_cast<float>(SpineCount);
        const FVector Dir = FRotator(0.f, YawDeg, 0.f).Vector();
        if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
        {
            Vfx->SpawnCrystalSpike(FootPos, Dir, SpineLen, 22.f, 0.18f, Gel, Core);
        }

        TArray<FHitResult> Hits;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeSpines), false, GetOwner());
        FCollisionObjectQueryParams ObjParams;
        ObjParams.AddObjectTypesToQuery(ECC_Pawn);
        ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
        const FVector Start = FootPos + FVector(0.0, 0.0, 26.0);
        if (World->SweepMultiByObjectType(Hits, Start, Start + Dir * static_cast<double>(SpineLen), FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(24.f), Params))
        {
            for (const FHitResult& H : Hits)
            {
                AActor* Target = H.GetActor();
                if (!IsValidCombatTarget(Target) || Damaged.Contains(Target)) continue;
                Damaged.Add(Target);
                ApplyCombatDamage(Target, 16.f, Dir, 280.f, H.ImpactPoint, false, true, false, 0.f, 0.f);
            }
        }
    }
}

int32 USlimeCombatComponent::TriggerViolentRecall()
{
    if (!GetOwner()) return 0;

    TargetRecallHitsThisCast.Reset();
    CurrentRecallDamageAccum = 0.f;
    CurrentRecallCountAccum = 0;
    bRecallShredHitstopUsed = false;

    const FVector OwnerCenter = GetOwnerBodyCenter();
    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);

    int32 RecalledCount = 0;
    for (FSlimeFieldBlob& B : FieldBlobs)
    {
        if (B.bRecalling) continue;
        ++RecalledCount;

        if (AActor* Target = B.AttachedTarget.Get())
        {
            DecrementTargetCoat(Target);
            if (IsValidCombatTarget(Target))
            {
                int32& HitCount = TargetRecallHitsThisCast.FindOrAdd(Target);
                HitCount += 1;
                const bool bShred = (HitCount >= BuildStats.ShredThreshold);
                const float HitMult = BuildStats.GetRecallHitMultiplier(HitCount);
                const float BaseRip = RecallRipDamage + (B.bHasPickaxe ? PickaxeRecallBonusDamage : 0.f);
                const float Dmg = BaseRip * HitMult * (bShred ? BuildStats.ShredBonusMultiplier : 1.f);
                const FVector PullDir = (OwnerCenter - Target->GetActorLocation()).GetSafeNormal2D();

                const float Applied = ApplyCombatDamage(Target, Dmg, PullDir, 420.f, B.Pos, true, true, bShred, BuildStats.RecallStunSeconds, BuildStats.RecallBurnDps);
                CurrentRecallDamageAccum += Applied;
                B.RecallHitActors.Add(Target);

                if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                {
                    Vfx->SpawnImpactSplash(B.Pos, PullDir, 95.f, 8, false, Gel, Core);
                }
                if (BuildStats.RipExplodeRadiusCm > 1.f)
                {
                    TriggerRipNova(Target->GetActorLocation(), Target);
                }
            }
            B.AttachedTarget = nullptr;
        }

        B.bRecalling = true;
        B.RecallTensionRemaining = FMath::Max(0.f, RecallTensionSeconds);
    }

    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        Vfx->SpawnRecallDroplets(GetOwnerFootLocation(), RecalledCount > 0 ? 280.f : 180.f, RecalledCount > 0 ? 18 : 10, Gel, Core);
    }
    NotifyNearbyGroundMist(GetOwnerFootLocation(), RecalledCount > 0 ? 1.6f : 0.9f);
    SyncMassAndVisuals();
    return RecalledCount;
}

void USlimeCombatComponent::ClearAllFieldFluid()
{
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        if (AActor* Target = B.AttachedTarget.Get())
        {
            DecrementTargetCoat(Target);
        }
    }
    Projectiles.Reset();
    FieldBlobs.Reset();
    PuddleSlideHitActors.Reset();
    TargetRecallHitsThisCast.Reset();
    TargetCoatCounts.Reset();
    bPickaxeOut = false;
    SyncMassAndVisuals();
}

void USlimeCombatComponent::UpdateProjectiles(float Dt)
{
    UWorld* World = GetWorld();
    if (!World || Projectiles.IsEmpty()) return;

    const FVector OwnerCenter = GetOwnerBodyCenter();
    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);

    for (int32 I = Projectiles.Num() - 1; I >= 0; --I)
    {
        FSlimeProjectile& P = Projectiles[I];
        const FVector PrevPos = P.Pos;
        const FVector Step = P.Vel * Dt;
        const FVector NextPos = PrevPos + Step;
        P.TraveledCm += static_cast<float>(Step.Size());

        if (P.bTetherAlive && FVector::DistSquared2D(OwnerCenter, NextPos) > FMath::Square(230.0))
        {
            P.bTetherAlive = false;
        }

        // Sweep for enemies or world blockers along the projectile segment.
        FHitResult Hit;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeGlobSweep), false, GetOwner());
        for (const TWeakObjectPtr<AActor>& Ignored : P.HitActors)
        {
            if (AActor* A = Ignored.Get()) Params.AddIgnoredActor(A);
        }

        bool bLanded = false;
        if (World->SweepSingleByChannel(Hit, PrevPos, NextPos, FQuat::Identity, ECC_Pawn, FCollisionShape::MakeSphere(P.RadiusCm), Params))
        {
            AActor* HitActor = Hit.GetActor();
            const FVector HitDir = P.Vel.GetSafeNormal2D();
            if (IsValidCombatTarget(HitActor))
            {
                P.HitActors.Add(HitActor);
                ApplyCombatDamage(HitActor, P.Damage, HitDir, P.bIsHeavy ? 420.f : 200.f, Hit.ImpactPoint, P.bIsHeavy, false, false, 0.f, 0.f);
                if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                {
                    Vfx->SpawnImpactSplash(Hit.ImpactPoint, HitDir, P.bIsHeavy ? 115.f : 80.f, P.bIsHeavy ? 11 : 6, P.bIsHeavy, Gel, Core);
                }

                // Stick a blob onto the hit enemy.
                const bool bDropPickaxeHere = (P.BouncesLeft <= 0 && P.bHasPickaxe);
                SpawnFieldBlob(Hit.ImpactPoint, P.bIsHeavy ? 23.f : 18.f, P.Mass, HitActor, bDropPickaxeHere);

                // Optional ricochet jump to a nearby enemy.
                bool bBounced = false;
                if (P.BouncesLeft > 0)
                {
                    TArray<FOverlapResult> Nearby;
                    FCollisionObjectQueryParams ObjParams;
                    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
                    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
                    AActor* BestNext = nullptr;
                    double BestDistSq = FMath::Square(420.0);
                    if (World->OverlapMultiByObjectType(Nearby, Hit.ImpactPoint, FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(420.f), Params))
                    {
                        for (const FOverlapResult& Ov : Nearby)
                        {
                            AActor* Cand = Ov.GetActor();
                            if (!IsValidCombatTarget(Cand) || P.HitActors.Contains(Cand)) continue;
                            const double D2 = FVector::DistSquared2D(Hit.ImpactPoint, Cand->GetActorLocation());
                            if (D2 < BestDistSq)
                            {
                                BestDistSq = D2;
                                BestNext = Cand;
                            }
                        }
                    }
                    if (BestNext)
                    {
                        P.BouncesLeft -= 1;
                        P.Damage *= (1.0f + FMath::Max(0.f, BuildStats.BounceDamageBonusPct));
                        const double Speed = P.Vel.Size();
                        const FVector BounceDir = (BestNext->GetActorLocation() - Hit.ImpactPoint).GetSafeNormal2D();
                        P.Pos = Hit.ImpactPoint + BounceDir * 12.0;
                        P.Vel = BounceDir * Speed;
                        P.TraveledCm = 0.f;
                        P.MaxRangeCm = static_cast<float>(FMath::Sqrt(BestDistSq)) + 90.f;
                        bBounced = true;
                    }
                }

                if (!bBounced)
                {
                    bLanded = true;
                }
            }
            else if (Hit.bBlockingHit)
            {
                SpawnFieldBlob(Hit.ImpactPoint - HitDir * 14.0, P.bIsHeavy ? 26.f : 20.f, P.Mass, nullptr, P.bHasPickaxe);
                if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                {
                    Vfx->SpawnImpactSplash(Hit.ImpactPoint, -HitDir, P.bIsHeavy ? 105.f : 72.f, P.bIsHeavy ? 9 : 5, P.bIsHeavy, Gel, Core);
                }
                bLanded = true;
            }
        }

        if (!bLanded)
        {
            P.Pos = NextPos;
            if (P.TraveledCm >= P.MaxRangeCm)
            {
                SpawnFieldBlob(P.Pos, P.bIsHeavy ? 27.f : 21.f, P.Mass, nullptr, P.bHasPickaxe);
                if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                {
                    Vfx->SpawnImpactSplash(P.Pos, P.Vel.GetSafeNormal2D(), P.bIsHeavy ? 105.f : 72.f, P.bIsHeavy ? 9 : 4, P.bIsHeavy, Gel, Core);
                }
                bLanded = true;
            }
        }

        if (bLanded)
        {
            Projectiles.RemoveAtSwap(I);
        }
    }
}

void USlimeCombatComponent::UpdateFieldBlobs(float Dt)
{
    UWorld* World = GetWorld();
    if (!World || FieldBlobs.IsEmpty()) return;

    const FVector OwnerCenter = GetOwnerBodyCenter();
    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);

    bool bSpineBurstFiredThisTick = false;
    bool bHadRecallingBefore = false;

    for (int32 I = FieldBlobs.Num() - 1; I >= 0; --I)
    {
        FSlimeFieldBlob& B = FieldBlobs[I];
        B.Age += Dt;

        if (B.bRecalling)
        {
            bHadRecallingBefore = true;
            if (B.RecallTensionRemaining > 0.f)
            {
                B.RecallTensionRemaining = FMath::Max(0.f, B.RecallTensionRemaining - Dt);
                continue;
            }

            const FVector PrevPos = B.Pos;
            const FVector ToOwner = OwnerCenter - PrevPos;
            const double DistToOwner = ToOwner.Size();
            const float ReturnSpeed = BaseRecallSpeed * FMath::Clamp(BuildStats.RecallSpeedMultiplier, 0.5f, 2.2f) * (B.bHasPickaxe ? 1.12f : 1.0f);
            const FVector MoveDir = DistToOwner > 1.0 ? (ToOwner / DistToOwner) : FVector::ForwardVector;
            const double StepDist = static_cast<double>(ReturnSpeed) * static_cast<double>(Dt);
            const FVector NextPos = (StepDist >= DistToOwner) ? OwnerCenter : (PrevPos + MoveDir * StepDist);
            B.Vel = MoveDir * static_cast<double>(ReturnSpeed);
            B.Pos = NextPos;

            // Sweep segment for slicing through enemies on the way back!
            TArray<FHitResult> Hits;
            FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeRecallSlice), false, GetOwner());
            FCollisionObjectQueryParams ObjParams;
            ObjParams.AddObjectTypesToQuery(ECC_Pawn);
            ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
            const float SliceRadius = B.RadiusCm + (B.bHasPickaxe ? 36.f : 12.f);

            if (World->SweepMultiByObjectType(Hits, PrevPos, NextPos, FQuat::Identity, ObjParams, FCollisionShape::MakeSphere(SliceRadius), Params))
            {
                for (const FHitResult& H : Hits)
                {
                    AActor* Target = H.GetActor();
                    if (!IsValidCombatTarget(Target) || B.RecallHitActors.Contains(Target)) continue;
                    B.RecallHitActors.Add(Target);

                    int32& HitCount = TargetRecallHitsThisCast.FindOrAdd(Target);
                    HitCount += 1;
                    const bool bShred = (HitCount >= BuildStats.ShredThreshold);
                    const float HitMult = BuildStats.GetRecallHitMultiplier(HitCount);
                    const float BaseSlice = RecallSliceDamage + (B.bHasPickaxe ? PickaxeRecallBonusDamage : 0.f);
                    const float Dmg = BaseSlice * HitMult * (bShred ? BuildStats.ShredBonusMultiplier : 1.f);

                    const float Applied = ApplyCombatDamage(Target, Dmg, MoveDir, 380.f, H.ImpactPoint, bShred || B.bHasPickaxe, true, bShred, BuildStats.RecallStunSeconds, BuildStats.RecallBurnDps);
                    CurrentRecallDamageAccum += Applied;
                    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                    {
                        Vfx->SpawnImpactSplash(H.ImpactPoint, MoveDir, 90.f, B.bHasPickaxe ? 9 : 5, false, Gel, Core);
                    }
                    if (bShred && !bRecallShredHitstopUsed)
                    {
                        bRecallShredHitstopUsed = true;
                        if (AZMPlayerCharacter* PlayerChar = Cast<AZMPlayerCharacter>(GetOwner()))
                        {
                            if (FieldBlobs.Num() <= 18)
                            {
                                PlayerChar->TriggerHitstop(0.030f);
                            }
                            PlayerChar->AddCameraPunch(MoveDir * 16.0);
                        }
                    }
                }
            }

            // Reached slime body -> absorb!
            if (FVector::DistSquared(B.Pos, OwnerCenter) <= FMath::Square(46.0))
            {
                if (B.bHasPickaxe) bPickaxeOut = false;
                ++CurrentRecallCountAccum;
                if (BuildStats.RecallHealPerBlob > 0.f)
                {
                    if (AZMPlayerCharacter* PlayerChar = Cast<AZMPlayerCharacter>(GetOwner()))
                    {
                        PlayerChar->HealPlayer(BuildStats.RecallHealPerBlob);
                    }
                }
                if (MimicCore == ESlimeMimicCore::CrystalSpines && !bSpineBurstFiredThisTick)
                {
                    bSpineBurstFiredThisTick = true;
                    FireCrystalSpineBurst();
                }
                FieldBlobs.RemoveAtSwap(I);
            }
        }
        else
        {
            if (AActor* Target = B.AttachedTarget.Get())
            {
                if (!IsValidCombatTarget(Target))
                {
                    DecrementTargetCoat(Target);
                    B.AttachedTarget = nullptr;
                    float FloorZ = static_cast<float>(GetOwnerFootLocation().Z);
                    TraceGroundZ(B.Pos, FloorZ);
                    B.Pos.Z = static_cast<double>(FloorZ) + 4.0;
                }
                else
                {
                    B.Pos = Target->GetActorLocation() + B.AttachLocalOffset;
                }
            }
            if (B.Age >= B.Lifetime)
            {
                if (AActor* Target = B.AttachedTarget.Get())
                {
                    DecrementTargetCoat(Target);
                }
                if (B.bHasPickaxe) bPickaxeOut = false;
                FieldBlobs.RemoveAtSwap(I);
            }
        }
    }

    if (bHadRecallingBefore)
    {
        bool bAnyStillRecalling = false;
        for (const FSlimeFieldBlob& B : FieldBlobs)
        {
            if (B.bRecalling) { bAnyStillRecalling = true; break; }
        }
        if (!bAnyStillRecalling && CurrentRecallCountAccum > 0)
        {
            OnRecallCompleted.Broadcast(CurrentRecallCountAccum, CurrentRecallDamageAccum);
            CurrentRecallCountAccum = 0;
            CurrentRecallDamageAccum = 0.f;
        }
    }
}

void USlimeCombatComponent::SyncMassAndVisuals()
{
    if (USlimeVolumeComponent* Vol = GetVolumeComponent())
    {
        Vol->SetCombatOutMass(GetOutMassVolume());
    }

    USlimeCombatVfxComponent* Vfx = GetVfxComponent();
    if (!Vfx) return;

    const FVector OwnerCenter = GetOwnerBodyCenter();
    TArray<FSlimeVisualBlob> VisualBlobs;
    TArray<FSlimeVisualThread> VisualThreads;
    VisualBlobs.Reserve(Projectiles.Num() + FieldBlobs.Num());
    VisualThreads.Reserve(Projectiles.Num() + FieldBlobs.Num());

    // Flying projectiles + elastic launch tethers
    for (const FSlimeProjectile& P : Projectiles)
    {
        FSlimeVisualBlob VB;
        VB.Location = P.Pos;
        VB.Rotation = P.Vel.IsNearlyZero() ? FQuat::Identity : P.Vel.ToOrientationQuat();
        const float Base = (P.RadiusCm * 2.f) / 100.f;
        VB.Scale3D = FVector(Base * 1.55f, Base * 0.78f, Base * 0.78f);
        VisualBlobs.Add(VB);

        if (P.bTetherAlive)
        {
            FSlimeVisualThread VT;
            VT.Start = OwnerCenter;
            VT.End = P.Pos;
            VT.ThicknessCm = P.bIsHeavy ? 10.f : 6.5f;
            VisualThreads.Add(VT);
        }
    }

    // Grounded puddles, attached enemy globs, and taut violent recall threads
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        FSlimeVisualBlob VB;
        VB.Location = B.Pos;
        const float Base = (B.RadiusCm * 2.f) / 100.f;
        if (B.bRecalling)
        {
            const FVector ToOwner = (OwnerCenter - B.Pos).GetSafeNormal();
            VB.Rotation = ToOwner.IsNearlyZero() ? FQuat::Identity : ToOwner.ToOrientationQuat();
            VB.Scale3D = FVector(Base * 1.65f, Base * 0.65f, Base * 0.65f);

            FSlimeVisualThread VT;
            VT.Start = OwnerCenter;
            VT.End = B.Pos;
            VT.ThicknessCm = B.bHasPickaxe ? 12.f : (B.RecallTensionRemaining > 0.f ? 9.5f : 7.5f);
            VisualThreads.Add(VT);
        }
        else if (B.AttachedTarget.IsValid())
        {
            VB.Rotation = FQuat::Identity;
            VB.Scale3D = FVector(Base * 0.92f, Base * 0.92f, Base * 0.85f);
        }
        else
        {
            VB.Rotation = FQuat::Identity;
            VB.Scale3D = FVector(Base * 1.18f, Base * 1.18f, Base * 0.24f);
        }
        VisualBlobs.Add(VB);
    }

    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);
    Vfx->UpdateFieldVisuals(VisualBlobs, VisualThreads, Gel, Core);
}

void USlimeCombatComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(Dt, TickType, TickFunction);
    const float SafeDt = FMath::Clamp(Dt, 0.f, 0.05f);

    if (CastCooldownRemaining > 0.f) CastCooldownRemaining = FMath::Max(0.f, CastCooldownRemaining - SafeDt);
    if (ComboResetRemaining > 0.f) ComboResetRemaining = FMath::Max(0.f, ComboResetRemaining - SafeDt);

    UpdateProjectiles(SafeDt);
    UpdateFieldBlobs(SafeDt);
    SyncMassAndVisuals();
}
