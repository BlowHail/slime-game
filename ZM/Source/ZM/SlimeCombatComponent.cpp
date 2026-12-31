#include "SlimeCombatComponent.h"
#include "ZMBal02Tune.h"
#include "ZMBal01V01.h"

#include "Components/CapsuleComponent.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GroundMist.h"
#include "Kismet/GameplayStatics.h"
#include "SlimeCombatVfxComponent.h"
#include "SlimeTurfOverlayCoverage.h"
#include "SlimeVolumeComponent.h"
#include "ZMDamageable.h"
#include "ZMCombatAudioSubsystem.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueEnemy.h"
#include "ZMRogueGameMode.h"

namespace
{
    constexpr uint32 ProcFlag_ArcGel        = 1u << 0;
    constexpr uint32 ProcFlag_SporePop      = 1u << 1;
    constexpr uint32 ProcFlag_PrismShrapnel = 1u << 2;
    constexpr uint32 ProcFlag_PlagueCoat    = 1u << 3;
    constexpr uint32 ProcFlag_InkDetonator  = 1u << 4;
    constexpr uint32 ProcFlag_DashNova      = 1u << 5;
    constexpr uint32 ProcFlag_MawBarrage    = 1u << 6;
    constexpr uint32 ProcFlag_WhipWave      = 1u << 7;

    EZMGelProfile ProjectileSkin(uint32 Mask, bool bInk, bool bHeavy)
    {
        return (Mask & ProcFlag_PrismShrapnel) ? EZMGelProfile::Prism :
            bInk ? EZMGelProfile::Ink : bHeavy ? EZMGelProfile::Heavy : EZMGelProfile::Light;
    }

    bool SweepCombat(UWorld* World, TArray<FZMCombatHit>& Out, const FVector& Start, const FVector& End,
        const FCollisionObjectQueryParams& Types, const FCollisionShape& Shape, const FCollisionQueryParams& Params,
        bool bMoving = false)
    {
        TArray<FHitResult> Hits;
        World->SweepMultiByObjectType(Hits, Start, End, FQuat::Identity, Types, Shape, Params);
        for (const auto& H : Hits)
            Out.Add(FZMCombatHit{H.GetActor(), H.ImpactPoint, H.ImpactNormal, H.Time, bool(H.bStartPenetrating)});
        if (auto* GM = World->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->Crowd.Num())
        {
            const float Radius = Shape.IsCapsule() ? Shape.GetCapsuleRadius() : Shape.GetSphereRadius();
            const float Extra = Shape.IsCapsule() ? Shape.GetCapsuleHalfHeight() - Radius : 0;
            GM->Crowd.Sweep(*GM, Start, End, Radius, Extra, bMoving, Out);
            // Preserve the order of equal-time Actor hits. Recall gains damage per target.
            Out.StableSort([](const auto& A, const auto& B){ return A.Time < B.Time; });
        }
        return !Out.IsEmpty();
    }

    bool OverlapCombat(UWorld* World, TArray<FZMCombatHit>& Out, const FVector& Center,
        const FCollisionObjectQueryParams& Types, float Radius, const FCollisionQueryParams& Params)
    {
        TArray<FOverlapResult> Overlaps;
        World->OverlapMultiByObjectType(Overlaps, Center, FQuat::Identity, Types, FCollisionShape::MakeSphere(Radius), Params);
        for (const auto& O : Overlaps) Out.AddDefaulted_GetRef().Target = O.GetActor();
        if (auto* GM = World->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->Crowd.Num())
            GM->Crowd.Sweep(*GM, Center, Center, Radius, 0, false, Out);
        return !Out.IsEmpty();
    }
}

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
    const float Volume = BuildStats.GetGlobalDamageMultiplier(GetActiveVolumeSafe());
    if (BuildStats.bBal01V01Active) return Volume + GetGrowthDamageBonus();
    return Volume * (1.f + GetGrowthDamageBonus());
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

float USlimeCombatComponent::GainNutrition(float RawReward, bool bFromCore)
{
    return GainNutritionImpl(RawReward,bFromCore,false);
}

float USlimeCombatComponent::GainNutritionImpl(float RawReward, bool bFromCore, bool bChompTune)
{
    USlimeVolumeComponent* Volume = GetVolumeComponent();
    if (!Volume || !FMath::IsFinite(RawReward) || RawReward <= 0.f) return 0.f;
    // Eating an enemy or picking up a Gel Core immediately replenishes spent Ink volume.
    InkSpentMass = FMath::Max(0.f, InkSpentMass - (bFromCore ? 0.22f : 0.28f));
    float Growth = RawReward * FMath::Clamp(BuildStats.DevourVolumeMultiplier, 0.5f, 2.8f);
    Growth = ZMBal02Tune::PermanentGrowth(Growth,bChompTune,bFromCore,bRogueGrowth);
    if (bRogueGrowth)
    {
        // Use the change in the curve, preserving volume from other sources.
        // 1000 nutrition grants 1.5 extra volume; damage keeps growing at the particle cap.
        const auto BodyGain = [](float N) { return 3.f * N / (1000.f + N); };
        const float Previous = BodyGain(Nutrition);
        Nutrition += Growth * (bFromCore ? 40.f : 100.f);
        Growth = BodyGain(Nutrition) - Previous;
    }
    const float Before = Volume->GetBaseVolume();
    Volume->AddPermanentVolume(Growth);
    return Volume->GetBaseVolume() - Before;
}

void USlimeCombatComponent::ResetBuildStats()
{
    Nutrition = 0.f;
    bRogueGrowth = false;
    BuildStats = FSlimeBuildStats();
    CastCooldownRemaining = 0.f;
    ComboResetRemaining = 0.f;
    NextComboStep = 0;
    CurrentRecallDamageAccum = 0.f;
    CurrentRecallCountAccum = 0;
    ClearAllFieldFluid();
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

void USlimeCombatComponent::GetUnrecalledBlobPositions(TArray<FVector>& OutPositions) const
{
    OutPositions.Reset();
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        if (!B.bRecalling)
        {
            OutPositions.Add(B.Pos);
        }
    }
}

int32 USlimeCombatComponent::PullAndConsumeUnrecalledBlobs(const FVector& TargetPos, float PullSpeedCmPerSec, float AbsorbRadiusCm, float DeltaSeconds)
{
    int32 Consumed = 0;
    const float SafeDt = FMath::Clamp(DeltaSeconds, 0.f, 0.05f);
    for (int32 I = FieldBlobs.Num() - 1; I >= 0; --I)
    {
        FSlimeFieldBlob& B = FieldBlobs[I];
        if (B.bRecalling) continue;

        DecrementTargetCoat(B.AttachedTarget);
        B.AttachedTarget.Reset();
        // Pulling can move a glob off its previously traced floor; keep the 3D fallback.
        B.bTurfGroundConfirmed = false;

        FVector ToTarget = TargetPos - B.Pos;
        ToTarget.Z = 0.0;
        const double Dist2D = ToTarget.Size();
        if (Dist2D > 1.0)
        {
            const FVector Dir = ToTarget / Dist2D;
            const double Step = FMath::Min(Dist2D, static_cast<double>(PullSpeedCmPerSec) * static_cast<double>(SafeDt));
            B.Pos += Dir * Step;
        }

        if (FVector::Dist2D(B.Pos, TargetPos) <= static_cast<double>(AbsorbRadiusCm + B.RadiusCm))
        {
            if (B.bHasPickaxe) bPickaxeOut = false;
            FieldBlobs.RemoveAtSwap(I);
            ++Consumed;
        }
    }
    if (Consumed > 0)
    {
        SyncMassAndVisuals();
    }
    return Consumed;
}

bool USlimeCombatComponent::IsOverlappingGroundBlob(const FVector& WorldPos, float ExtraRadiusCm) const
{
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        if (!B.bRecalling && !B.AttachedTarget.IsValid())
        {
            const double MaxDist = static_cast<double>(B.RadiusCm * 1.25f + ExtraRadiusCm);
            if (FVector::DistSquared2D(WorldPos, B.Pos) <= MaxDist * MaxDist)
            {
                return true;
            }
        }
    }
    return false;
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
    float Shots = 0.f;
    float Skills = 0.f;
    for (const FSlimeProjectile& P : Projectiles) Shots += P.Mass;
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        if (B.bCastImpact) Shots += B.Mass;
        else Skills += B.Mass;
    }
    // Re-evaluate against the current base so growth and partial recalls never refund
    // more than was actually deducted. No change to projectile or hit counts.
    const USlimeVolumeComponent* Body = GetVolumeComponent();
    const float Base = Body ? Body->GetBaseVolume() : 1.f;
    if (Shots > 0.f)
    {
        Shots = FMath::Min(Shots, Base * FMath::Clamp(MaxShotMassFraction, 0.f, 1.f));
    }
    const float MaxInkSpend = FMath::Max(0.f, Base - InkReserveFloorVolume);
    const float ClampedInk = FMath::Clamp(InkSpentMass, 0.f, MaxInkSpend);
    return Skills + Shots + ClampedInk;
}

bool USlimeCombatComponent::IsValidCombatTarget(FZMCombatTarget Ref) const
{
    if (Ref.IsPool()) return Ref.IsValid();
    AActor* Actor = Ref.Actor();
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

AZMRogueGameMode* USlimeCombatComponent::Bal02GM() const
{
    return bBal02Observation && GetWorld() ? GetWorld()->GetAuthGameMode<AZMRogueGameMode>() : nullptr;
}
void USlimeCombatComponent::Bal02Cast(ZMBal02::Source S,int32 ProjectileCount)
{
    if (auto* GM=Bal02GM()) GM->Bal02Cast(S,ProjectileCount);
}
float USlimeCombatComponent::ConsumeObserved(FZMCombatTarget Target,AActor* Devourer,ZMBal02::Source S)
{
    FZMBal02SourceScope Observe(Bal02GM(),S);
    return Target.IsPool() ? Target.Arena()->Crowd.Consume(Target)
        : IZMDamageable::Execute_ConsumeByDevour(Target.Actor(),Devourer);
}
float USlimeCombatComponent::ApplyCombatDamage(FZMCombatTarget Ref, float BaseDamage, const FVector& HitDir, float KnockbackSpeed,
    const FVector& HitLoc, bool bIsCrit, bool bIsRecall, bool bTriggeredShred, float StunSec, float BurnDps,
    bool bIsSplit, float ProcCoeff, uint32 ProcMask, int32 ProcDepth, ZMBal02::Source Source)
{
    if (!Ref.IsValid() || BaseDamage <= 0.f) return 0.f;
    AActor* Target = Ref.Actor();
    const bool bWasAliveBefore = IsValidCombatTarget(Ref);
    if (!bWasAliveBefore) return 0.f;

    const float DashCritBonus = (PostDashCritBuffRemaining > 0.f && BuildStats.CritDashStacks > 0)
        ? (0.15f * static_cast<float>(BuildStats.CritDashStacks)) : 0.f;
    const float CritProb = FMath::Clamp(BuildStats.CritChance + DashCritBonus, 0.f, BuildStats.bBal01V01Active ? .70f : .90f);
    const auto RollCrit = [this]()
    {
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        if (auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->Lab.bActive)
            return GM->Lab.CritRng.FRand();
#endif
        return FMath::FRand();
    };
    const bool bRolledCrit = CritProb > 0.f && RollCrit() < CritProb;
    const float CritMult = bRolledCrit ? FMath::Clamp(BuildStats.CritDamageMultiplier, 1.25f, BuildStats.bBal01V01Active ? 2.5f : 3.4f) : 1.0f;
    const float TurfVulnMult = GetTurfDamageTakenMultiplierAt(Ref.Position());
    const float FinalDamage = BaseDamage * GetGlobalDamageMult() * CritMult * TurfVulnMult;
    const FVector SafeDir = HitDir.GetSafeNormal2D();
    // bIsCrit carries visual/heavy emphasis only; true rolled crits (bRolledCrit) exclusively drive CritMult, golden popup, and crit proc items!
    const bool bVisualHeavyOrCrit = bIsCrit || bRolledCrit;

    float Applied = 0.f;
    if (Ref.IsPool() || Target->GetClass()->ImplementsInterface(UZMDamageable::StaticClass()))
    {
        FSlimeDamageInfo Info;
        Info.Damage = FinalDamage;
        Info.Impulse = SafeDir * KnockbackSpeed;
        Info.HitLocation = HitLoc;
        Info.StunSeconds = StunSec;
        Info.BurnDamagePerSecond = BurnDps;
        Info.BurnDurationSeconds = BurnDps > 0.f ? 3.0f : 0.f;
        Info.bIsCrit = bVisualHeavyOrCrit;
        Info.bIsRecallHit = bIsRecall;
        Info.bTriggeredArmorShred = bTriggeredShred;
        Info.bIsSplitProjectile = bIsSplit;
        Info.InstigatorActor = GetOwner();
        {
            const auto ObservedSource = Source != ZMBal02::Source::Other ? Source
                : (ProcDepth>0 || ProcMask!=0) ? ZMBal02::Source::Proc
                : bIsRecall ? ZMBal02::Source::Recall : ZMBal02::Source::Other;
            FZMBal02SourceScope Observe(Bal02GM(),ObservedSource);
            Applied = Ref.IsPool() ? Ref.Arena()->Crowd.Damage(Ref, Info) : IZMDamageable::Execute_ReceiveSlimeDamage(Target, Info);
        }
        if (Applied > 0.f)
        {
            if (bTriggeredShred) UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::ArmorShred, 1.0f, 1.0f);
            else if (bVisualHeavyOrCrit) UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::HitCrit, 1.0f, 0.9f);
            else UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::HitLight, bIsRecall ? 1.12f : 1.0f, 0.85f);
        }
    }
    else
    {
        AController* InstigatorCtrl = nullptr;
        if (const APawn* OwnerPawn = Cast<APawn>(GetOwner()))
        {
            InstigatorCtrl = OwnerPawn->GetController();
        }
        Applied = UGameplayStatics::ApplyDamage(Target, FinalDamage, InstigatorCtrl, GetOwner(), nullptr);
    }

    if (Applied > 0.f)
    {
        // Snapshot whether THIS damage step caused the alive->dead transition BEFORE running nested hit procs!
        // Guarantees every enemy death dispatches HandleProcOnKill AT MOST ONCE (zero double-kill procs).
        const bool bKilledByThisHit = !IsValidCombatTarget(Ref);

        if (auto* GM = Ref.Arena()) GM->ShowDamage(Ref, HitLoc, Applied, bRolledCrit, bIsRecall, bTriggeredShred);
        else OnDamageDealt.Broadcast(Target, HitLoc, Applied, bRolledCrit, bIsRecall, bTriggeredShred);

        // V0.20.3 RoR2 Proc-Chain evaluation (strictly guarded by ProcCoeff, ProcDepth, acyclic ProcMask, and true bRolledCrit).
        if (ProcCoeff > 0.f && ProcDepth <= MaxProcChainDepth)
        {
            HandleProcOnHit(Ref, HitLoc, Applied, bRolledCrit, ProcCoeff, ProcMask, ProcDepth);
        }
        if (bKilledByThisHit && ProcDepth <= MaxProcChainDepth)
        {
            HandleProcOnKill(Ref, HitLoc, ProcMask, ProcDepth);
        }
    }
    return Applied;
}

bool USlimeCombatComponent::TraceGroundZ(const FVector& QueryPos, float& OutGroundZ, FVector* OutGroundNormal) const
{
    UWorld* World = GetWorld();
    if (!World) return false;
    FHitResult Hit;
    if (const auto* Arena = World->GetAuthGameMode<AZMRogueGameMode>())
    {
        OutGroundZ = Arena->GetArenaFloorZ();
        if (OutGroundNormal) *OutGroundNormal = FVector::UpVector;
        return true;
    }
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeBlobFloor), false, GetOwner());
    const FVector Start = QueryPos + FVector(0.0, 0.0, 90.0);
    const FVector End = QueryPos - FVector(0.0, 0.0, 220.0);
    if (World->LineTraceSingleByChannel(Hit, Start, End, ECC_WorldStatic, Params))
    {
        OutGroundZ = static_cast<float>(Hit.ImpactPoint.Z);
        if (OutGroundNormal) *OutGroundNormal = Hit.ImpactNormal;
        return true;
    }
    OutGroundZ = static_cast<float>(GetOwnerFootLocation().Z);
    return false;
}

void USlimeCombatComponent::DecrementTargetCoat(FZMCombatTarget Target)
{
    if (int32* Count = TargetCoatCounts.Find(Target))
    {
        *Count = FMath::Max(0, *Count - 1);
        const int32 Updated = *Count;
        if (Updated <= 0) TargetCoatCounts.Remove(Target);
        if (auto* Mob = Target.Resolve()) Mob->Coats = Updated;
        else if (Target.Actor() && Target.Actor()->GetClass()->ImplementsInterface(UZMDamageable::StaticClass()))
        {
            IZMDamageable::Execute_OnSlimeCoatRemoved(Target.Actor(), Updated);
        }
    }
}

void USlimeCombatComponent::EnforceBlobCap()
{
    const int32 Limit = FMath::Clamp(BuildStats.MaxActiveBlobs, 2, 36);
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

        DecrementTargetCoat(FieldBlobs[RemoveIdx].AttachedTarget);
        if (FieldBlobs[RemoveIdx].bHasPickaxe)
        {
            bPickaxeOut = false;
        }
        FieldBlobs.RemoveAt(RemoveIdx);
    }
}

void USlimeCombatComponent::SpawnFieldBlob(const FVector& WorldPos, float RadiusCm, float Mass, FZMCombatTarget AttachTarget, bool bHasPickaxe, const FVector& ImpactNormal)
{
    EnforceBlobCap();

    FSlimeFieldBlob B;
    B.RadiusCm = FMath::Clamp(RadiusCm, 12.f, 45.f);
    B.Mass = FMath::Max(0.f, Mass);
    B.Age = 0.f;
    B.bCastImpact = !ImpactNormal.IsNearlyZero();
    B.ImpactNormal = ImpactNormal.GetSafeNormal(UE_SMALL_NUMBER, FVector::UpVector);
    B.bHasPickaxe = bHasPickaxe;
    B.bRecalling = false;
    B.RecallTensionRemaining = 0.f;

    if (IsValidCombatTarget(AttachTarget))
    {
        B.AttachedTarget = AttachTarget;
        const FVector TargetLoc = AttachTarget.Position();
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
        if (auto* Mob = AttachTarget.Resolve()) Mob->Coats = Count;
        else if (AttachTarget.Actor()->GetClass()->ImplementsInterface(UZMDamageable::StaticClass()))
        {
            IZMDamageable::Execute_OnSlimeCoated(AttachTarget.Actor(), Count);
        }
    }
    else
    {
        float FloorZ = static_cast<float>(GetOwnerFootLocation().Z);
        FVector GroundNormal = FVector::ZeroVector;
        B.bTurfGroundConfirmed = TraceGroundZ(WorldPos, FloorZ, &GroundNormal) && GroundNormal.Z >= 0.98;
        B.Pos = FVector(WorldPos.X, WorldPos.Y, static_cast<double>(FloorZ) + 4.0);
        B.Lifetime = GroundBlobLifetimeSeconds;

        EnsureTurfGridInitialized();
        if (ActiveTurfCellCount == 0 && !(GetWorld() && GetWorld()->GetAuthGameMode<AZMRogueGameMode>()))
        {
            const float WorldW = static_cast<float>(TurfGridCols) * TurfCellSizeCm;
            const float WorldH = static_cast<float>(TurfGridRows) * TurfCellSizeCm;
            const FVector GridCenter(TurfGridOrigin.X + WorldW * 0.5, TurfGridOrigin.Y + WorldH * 0.5, static_cast<double>(TurfFloorZ));
            if (FMath::Abs(FloorZ - TurfFloorZ) > 10.f || FVector::Dist2D(B.Pos, GridCenter) > 720.0)
            {
                if (USlimeCombatVfxComponent* Vfx = GetVfxComponent()) Vfx->ResetTurfPulses();
                TurfFloorZ = FloorZ;
                TurfGridOrigin = FVector(B.Pos.X - WorldW * 0.5, B.Pos.Y - WorldH * 0.5, static_cast<double>(FloorZ));
            }
        }
        bTurfStampedThisFrame = true;
        if (USlimeCombatVfxComponent* Vfx = GetVfxComponent(); Vfx && CanStampVisualTurfBlob(B))
        {
            FVector FlowDir = (B.Pos - GetOwnerBodyCenter()).GetSafeNormal2D();
            if (FlowDir.IsNearlyZero()) FlowDir = FVector::ForwardVector;
            Vfx->ShowTurfImpact(B.Pos - TurfGridOrigin, FlowDir, B.RadiusCm * 2.55f);
        }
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

    // V0.20.5 Shared ranged defense pulse for BOTH BarrageShot and InkSplatter before form branching!
    if (BuildStats.AttackForm != ESlimeAttackForm::MawDevour)
    {
        TryTriggerRangedWhipDefense(Dir);
    }

    // V0.20.0 Dispatch by active Arena Attack Form (BarrageShot continues below unchanged).
    if (BuildStats.AttackForm == ESlimeAttackForm::InkSplatter)
    {
        return IsInkReserveMode() ? ExecuteInkSiphonWhip(Dir) : ExecuteInkSplatterShot(Dir, Step, bHeavy);
    }
    if (BuildStats.AttackForm == ESlimeAttackForm::MawDevour)
    {
        return ExecuteMawWhipCleave(Dir, Step, bHeavy);
    }

    const float VolScale = FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
    const float Speed = BaseProjectileSpeed * FMath::Clamp(BuildStats.ProjectileSpeedMultiplier, 0.5f, 2.8f) * (bHeavy ? 0.92f : 1.06f);
    const float Range = (bHeavy ? HeavyCastRangeCm : BaseCastRangeCm) * FMath::Clamp(BuildStats.ProjectileRangeMultiplier, 0.5f, 2.3f) * (0.85f + 0.22f * VolScale);
    const float BaseRadius = (bHeavy ? 24.f : 17.f) * (0.82f + 0.24f * VolScale);
    const float BaseMass = (bHeavy ? HeavyBlobMass : LightBlobMass) * FMath::Clamp(BuildStats.MassCostMultiplier, 0.25f, 2.8f);

    const int32 Count = BuildStats.GetShotCountForStep(bHeavy);
    const float BaseYaw = static_cast<float>(Dir.Rotation().Yaw);
    const float MaxFan = FMath::Clamp(BuildStats.SplitFanAngleDeg, 8.f, 60.f);
    const float SpreadDeg = Count > 1 ? FMath::Min(MaxFan, static_cast<float>(Count - 1) * 6.0f) : 0.f;
    const FVector Origin = GetOwnerBodyCenter() + Dir * (10.0 * static_cast<double>(VolScale));
    const uint32 CurrentVolley = ++VolleyCounter;
    // Keep the first-kill latch for older volleys still in flight.
    if (ShardsTriggeredVolleys.Num() > 64)
    {
        TSet<uint32> Live;
        for (const auto& Shot : Projectiles)
            if (ShardsTriggeredVolleys.Contains(Shot.VolleyId)) Live.Add(Shot.VolleyId);
        ShardsTriggeredVolleys = MoveTemp(Live);
    }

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

        const float RawShotBase = bHeavy ? (Count > 1 && !BuildStats.bBal01V01Active ? HeavyCastDamage * 0.85f : HeavyCastDamage) : LightCastDamage;
        FSlimeProjectile P;
        P.Pos = Origin;
        P.Vel = ShotDir * Speed;
        P.TailDirection = ShotDir;
        P.RipplePhase = K * 2.4f;
        P.RadiusCm = Count > 1 ? BaseRadius * 0.88f : BaseRadius;
        P.Mass = BaseMass / FMath::Sqrt(static_cast<float>(Count));
        P.Damage = BuildStats.GetEffectiveCastDamage(RawShotBase, bHeavy, 0) * (BuildStats.bBal01V01Active ? ZMBal01::SplitScale(Count) : 1.f);
        P.TraveledCm = 0.f;
        P.MaxRangeCm = Range;
        P.BouncesLeft = FMath::Clamp(BuildStats.ProjectileBounces, 0, 5);
        P.PierceLeft = FMath::Clamp(BuildStats.ProjectilePierceCount, 0, 6);
        P.WallBouncesLeft = FMath::Clamp(BuildStats.WallBounces, 0, 4);
        P.VolleyId = CurrentVolley;
        P.bIsHeavy = bHeavy;
        P.bIsSplit = (Count > 1);
        P.bIsSecondaryShard = false;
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
    const float Interval = BaseCd / (BuildStats.GetEffectiveFireRateMultiplier() * GetHuntFrenzyAttackSpeedMultiplier());
    CastCooldownRemaining = FMath::Max(Interval * 0.5f, CastCooldownRemaining + Interval);

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->Lab.bActive)
        GM->Lab.RecordCast(GetWorld()->GetTimeSeconds(), Count);
#endif
    Bal02Cast(ZMBal02::Source::Barrage,Count);
    OnCastFired.Broadcast(Origin, Dir, Step);
    UZMCombatAudioSubsystem::Play(GetWorld(), bHeavy ? EZMCombatSfx::CastHeavy : EZMCombatSfx::CastLight,
        bHeavy ? 0.96f : (Step == 0 ? 0.96f : 1.05f), Count > 3 ? 1.05f : 0.92f);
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

    TArray<FZMCombatHit> Hits;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimePuddleSpike), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

    TSet<FZMCombatTarget> HitSet;
    bool bHitAny = false;
    if (SweepCombat(World, Hits, Start, End, ObjParams, FCollisionShape::MakeSphere(Width * 0.65f), Params))
    {
        for (const FZMCombatHit& H : Hits)
        {
            const FZMCombatTarget Target = H.Target;
            if (!IsValidCombatTarget(Target) || HitSet.Contains(Target)) continue;
            HitSet.Add(Target);
            bHitAny = true;

            const float ScaledSpikeDmg = BuildStats.GetEffectiveCastDamage(PuddleBreakSpikeDamage, true, 0) * 1.15f;
            ApplyCombatDamage(Target, ScaledSpikeDmg, Dir, 680.f, H.ImpactPoint, true, false, false, 0.2f, 0.f, false, 1.f, 0, 0, ZMBal02::Source::PuddleCrystalSpike);
            SpawnFieldBlob(H.ImpactPoint, 20.f, SkillBlobMass * BuildStats.MassCostMultiplier, Target, false);
            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->SpawnImpactSplash(H.ImpactPoint, Dir, 110.f, 10, false, Gel, Core);
            }
        }
    }

    // Leave a forward ground puddle at the spear tip.
    SpawnFieldBlob(FootOrigin + Dir * (static_cast<double>(Length) * 0.78), 24.f, SkillBlobMass * BuildStats.MassCostMultiplier, nullptr, false);
    NotifyNearbyGroundMist(FootOrigin + Dir * 90.0, 1.25f);
    CastCooldownRemaining = (HeavyCastCooldownSeconds * 0.9f) / BuildStats.GetEffectiveFireRateMultiplier();
    SyncMassAndVisuals();
    return bHitAny;
}

void USlimeCombatComponent::TickPuddleCombat(const FVector& SlideDir, bool bResetHitList)
{
    UWorld* World = GetWorld();
    if (!World || !GetOwner()) return;

    const FVector FootPos = GetOwnerFootLocation();
    const FVector SafeDir = SlideDir.GetSafeNormal2D();
    const bool bInRogueArena = World->GetAuthGameMode<AZMRogueGameMode>() != nullptr;

    if (bResetHitList || !bHasSlideSample)
    {
        PuddleSlideHitActors.Reset();
        LastSlideSamplePos = FootPos;
        LastSlideDir = SafeDir;
        bHasSlideSample = true;

        // V0.20.5 Arena-only dash perks (never fires in Prologue / LVL_SlimeTest / Rooms).
        if (bInRogueArena)
        {
            if (BuildStats.CritDashStacks > 0)
            {
                PostDashCritBuffRemaining = 1.5f;
            }
            if (BuildStats.DashNovaStacks > 0)
            {
                TriggerDashNova(FootPos);
            }
        }
    }

    // V0.20.0 InkSplatter Shift-Dash Perk (Arena only): paints a continuous glowing Splatoon Turf ribbon along the dash lane.
    if (bInRogueArena && BuildStats.AttackForm == ESlimeAttackForm::InkSplatter && bHasSlideSample)
    {
        PaintTurfSegment(LastSlideSamplePos, FootPos, 115.f, 8.0f);
    }

    // V0.17.0 Acid Tide: record CPU-side slide segments strictly along traveled path
    // (zero particle cost, zero recallable blobs, zero forward-projection).
    if (BuildStats.SlideAcidDurationSeconds > 0.f && BuildStats.SlideAcidDamagePerTick > 0.f && bHasSlideSample)
    {
        const double MovedSq = FVector::DistSquared2D(FootPos, LastSlideSamplePos);
        const bool bSharpTurn = FVector::DotProduct(SafeDir, LastSlideDir) < 0.85 && MovedSq >= FMath::Square(20.0);
        if (MovedSq >= FMath::Square(48.0) || bSharpTurn)
        {
            if (AcidSegments.Num() >= 48) AcidSegments.RemoveAt(0);
            FSlimeAcidSegment Seg;
            Seg.Start = LastSlideSamplePos;
            Seg.End = FootPos;
            Seg.RadiusCm = FMath::Clamp(BuildStats.SlideAcidWidthCm, 40.f, 180.f);
            Seg.Age = 0.f;
            Seg.Lifetime = FMath::Clamp(BuildStats.SlideAcidDurationSeconds, 0.4f, 4.0f);
            AcidSegments.Add(Seg);
            LastSlideSamplePos = FootPos;
        }
    }
    else if (BuildStats.AttackForm == ESlimeAttackForm::InkSplatter && bHasSlideSample
        && FVector::DistSquared2D(FootPos, LastSlideSamplePos) >= FMath::Square(32.0))
    {
        LastSlideSamplePos = FootPos;
    }

    // V0.17.0 Wave Cutter: sharp turn during slide launches lateral wave blades!
    if (BuildStats.SlideWaveBladePairs > 0 && bHasSlideSample && WaveBladeCooldown <= 0.f)
    {
        if (FVector::DotProduct(SafeDir, LastSlideDir) < 0.72)
        {
            FireSlideWaveBlades(SafeDir);
            WaveBladeCooldown = 0.35f;
            LastSlideDir = SafeDir;
        }
    }
    else if (bHasSlideSample && FVector::DotProduct(SafeDir, LastSlideDir) >= 0.96)
    {
        LastSlideDir = SafeDir;
    }

    // The grounded movement sampler owns the trail. Contact damage never creates
    // a recallable blob, so sliding cannot evict shots from the field cap.
    TArray<FZMCombatHit> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimePuddleContact), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    const float ContactRadius = 56.f * FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);

    if (OverlapCombat(World, Overlaps, FootPos + FVector(0.0, 0.0, 28.0), ObjParams, ContactRadius, Params))
    {
        FLinearColor Gel, Core;
        GetFluidColors(Gel, Core);

        for (const FZMCombatHit& Ov : Overlaps)
        {
            const FZMCombatTarget Target = Ov.Target;
            if (!IsValidCombatTarget(Target) || PuddleSlideHitActors.Contains(Target)) continue;
            PuddleSlideHitActors.Add(Target);
            // Mark existing coats only. Losing the last marked coat loses the bonus.
            if (TargetCoatCounts.Contains(Target))
            {
                for (FSlimeFieldBlob& Blob : FieldBlobs)
                {
                    if (!Blob.bRecalling && Blob.AttachedTarget == Target)
                        Blob.PrimedUntilAge = Blob.Age + SlidePrimeSeconds;
                }
            }

            const FVector TargetLoc = Target.Position();
            // V0.20.5 Arena-only MawDevour Predator Dash: swallows weakened non-Boss foes directly in the dash lane!
            if (bInRogueArena && BuildStats.AttackForm == ESlimeAttackForm::MawDevour && CanDevourRef(Target, 0.35f))
            {
                const bool bIsBoss = Cast<AZMRogueEnemy>(Target.Actor()) && Cast<AZMRogueEnemy>(Target.Actor())->IsBoss();
                if (!bIsBoss)
                {
                    const float RawVol = ConsumeObserved(Target,GetOwner(),ZMBal02::Source::DashEat);
                    GainNutrition(RawVol, false);
                    HandleProcOnDevour(TargetLoc);
                    if (AZMPlayerCharacter* PlayerChar = Cast<AZMPlayerCharacter>(GetOwner()))
                    {
                        PlayerChar->HealPlayer(4.f + BuildStats.DevourHealBonus * 0.35f);
                    }
                    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::Devour, 1.08f, 0.90f);
                    continue;
                }
            }

            const float SlideDmg = (PuddleContactDamage + FMath::Max(0.f, BuildStats.CastFlatDamageBonus) * 0.7f) * FMath::Clamp(BuildStats.PuddleDamageMultiplier, 0.5f, 5.f);
            ApplyCombatDamage(Target, SlideDmg, SafeDir, 160.f, TargetLoc, BuildStats.PuddleDamageMultiplier > 1.5f, false, false, 0.f, 0.f, false, 0.65f, 0, 0, ZMBal02::Source::DashHit);

            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->SpawnImpactSplash(TargetLoc, SafeDir, 85.f, 6, false, Gel, Core);
            }
        }
    }
}

void USlimeCombatComponent::OnPuddleSlideEnded(const FVector& SlideDir)
{
    const FVector FootPos = GetOwnerFootLocation();
    const FVector SafeDir = SlideDir.GetSafeNormal2D();
    const bool bInRogueArena = GetWorld() && GetWorld()->GetAuthGameMode<AZMRogueGameMode>() != nullptr;

    if (BuildStats.SlideAcidDurationSeconds > 0.f && BuildStats.SlideAcidDamagePerTick > 0.f && bHasSlideSample)
    {
        if (FVector::DistSquared2D(FootPos, LastSlideSamplePos) >= FMath::Square(18.0))
        {
            if (AcidSegments.Num() >= 48) AcidSegments.RemoveAt(0);
            FSlimeAcidSegment Seg;
            Seg.Start = LastSlideSamplePos;
            Seg.End = FootPos;
            Seg.RadiusCm = FMath::Clamp(BuildStats.SlideAcidWidthCm, 40.f, 180.f);
            Seg.Age = 0.f;
            Seg.Lifetime = FMath::Clamp(BuildStats.SlideAcidDurationSeconds, 0.4f, 4.0f);
            AcidSegments.Add(Seg);
        }
    }

    // V0.20.5 Strictly restrict Arena form dash perks to Roguelike Arena (Prologue / LVL_SlimeTest stay classic).
    if (bInRogueArena)
    {
        if (BuildStats.AttackForm == ESlimeAttackForm::InkSplatter)
        {
            if (bHasSlideSample) PaintTurfSegment(LastSlideSamplePos, FootPos, 115.f, 8.0f);
            PaintTurfCircle(FootPos, 125.f, 8.0f);
        }
        else if (BuildStats.AttackForm == ESlimeAttackForm::BarrageShot)
        {
            // Hades Dash-Strike feel: exiting Shift-Dash snaps a 3-droplet volley toward the cursor!
            const AZMPlayerCharacter* PlayerChar = Cast<AZMPlayerCharacter>(GetOwner());
            const FVector AimDir = (PlayerChar && !PlayerChar->GetAimDirection().IsNearlyZero()) ? PlayerChar->GetAimDirection() : SafeDir;
            FireDashVolley(AimDir);
        }
        else if (BuildStats.AttackForm == ESlimeAttackForm::MawDevour)
        {
            // Predator Dash exit burst: 185 cm slam shockwave around landing point.
            FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimePredatorDashExit), false, GetOwner());
            FCollisionObjectQueryParams ObjParams;
            ObjParams.AddObjectTypesToQuery(ECC_Pawn);
            ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
            TArray<FZMCombatHit> Overlaps;
            TSet<FZMCombatTarget> HitSet;
            const float ExitR = 185.f * FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
            const float ExitDmg = (26.f + FMath::Max(0.f, BuildStats.CastFlatDamageBonus) * 0.8f)
                * (1.f + FMath::Max(0.f, BuildStats.LungeDamageBonusPct));
            if (OverlapCombat(GetWorld(), Overlaps, FootPos + FVector(0.0, 0.0, 26.0), ObjParams, ExitR, Params))
            {
                for (const FZMCombatHit& Ov : Overlaps)
                {
                    if (!IsValidCombatTarget(Ov.Target) || HitSet.Contains(Ov.Target)) continue;
                    HitSet.Add(Ov.Target);
                    const FVector Dir = (Ov.Target.Position() - FootPos).GetSafeNormal2D();
                    ApplyCombatDamage(Ov.Target, ExitDmg, Dir, 340.f, Ov.Target.Position(), true, false, false, 0.15f, 0.f, false, 0.65f, 0, 0, ZMBal02::Source::PredatorDashExit);
                }
            }
            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                FLinearColor Gel, Core;
                GetFluidColors(Gel, Core);
                Vfx->SpawnImpactSplash(FootPos, SafeDir, ExitR, 12, true, Gel, Core);
                Vfx->SpawnShockRing(FootPos, ExitR, Core, 0.26f);
            }
            UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::LungeSlam, 1.12f, 0.85f);
        }

        if (BuildStats.DashNovaStacks > 0)
        {
            TriggerDashNova(FootPos);
        }
    }

    if (BuildStats.SlideWaveBladePairs > 0 && WaveBladeCooldown <= 0.f)
    {
        FireSlideWaveBlades(SafeDir);
        WaveBladeCooldown = 0.28f;
    }
    bHasSlideSample = false;
}

bool USlimeCombatComponent::CanDevourTarget(AActor* Target, float ChargePower) const
{
    return CanDevourRef(Target, ChargePower);
}

bool USlimeCombatComponent::CanDevourRef(FZMCombatTarget Ref, float ChargePower) const
{
    const auto* Mob = Ref.Resolve();
    AActor* Target = Ref.Actor();
    if (!Mob && (!IsValid(Target) || !Target->GetClass()->ImplementsInterface(UZMDamageable::StaticClass()))) return false;
    const float MaxHP = Mob ? Mob->MaxHP : IZMDamageable::Execute_GetTargetMaxHealth(Target);
    const float Threshold = BaseDevourHpThreshold + 18.f * FMath::Clamp(ChargePower, 0.f, 1.f)
        + BuildStats.DevourThresholdBonus + MaxHP * (0.20f + FMath::Clamp(BuildStats.DevourHealthPctBonus, 0.f, 0.45f));
    if (Mob) return Mob->HP <= Threshold;
    return IZMDamageable::Execute_CanBeDevoured(Target, Threshold, BuildStats.bDevourCanEatHeavy);
}

bool USlimeCombatComponent::ExecuteHydroLungeImpact(float ChargePower, float& OutVolumeGained, float& OutHealGained)
{
    OutVolumeGained = 0.f;
    OutHealGained = 0.f;

    UWorld* World = GetWorld();
    if (!World || !GetOwner()) return false;

    Bal02Cast(ZMBal02::Source::LungeHit,0);
    const float Power = FMath::Clamp(ChargePower, 0.f, 1.f);
    const float VolScale = FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
    const float SlamRadius = FMath::Lerp(BaseLungeSlamRadiusCm, MaxChargeLungeSlamRadiusCm, Power)
        * FMath::Clamp(BuildStats.LungeRadiusMultiplier, 0.5f, 2.1f)
        * (0.85f + 0.30f * VolScale);
    const float SlamDamage = (FMath::Lerp(MinLungeDamage, MaxLungeDamage, Power) + FMath::Max(0.f, BuildStats.CastFlatDamageBonus) * 1.15f)
        * (1.0f + FMath::Max(0.f, BuildStats.LungeDamageBonusPct)) * VolScale;
    const FVector FootPos = GetOwnerFootLocation();
    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);

    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        const int32 DropletCount = FMath::RoundToInt(FMath::Lerp(14.f, 26.f, Power));
        Vfx->SpawnImpactSplash(FootPos, FVector::ForwardVector, SlamRadius, DropletCount, true, Gel, Core);
        Vfx->SpawnShockRing(FootPos, SlamRadius, Core, 0.30f);
    }
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::LungeSlam, 0.92f + Power * 0.16f, 0.85f + Power * 0.25f);
    NotifyNearbyGroundMist(FootPos, FMath::Lerp(1.3f, 2.1f, Power));

    // Optional aftershock ground blob ring.
    if (BuildStats.LungeRingBlobCount > 0)
    {
        const int32 RingCount = FMath::Clamp(BuildStats.LungeRingBlobCount, 0, 12);
        for (int32 K = 0; K < RingCount; ++K)
        {
            const float Angle = (2.f * PI * static_cast<float>(K)) / static_cast<float>(RingCount);
            const FVector Offset(FMath::Cos(Angle) * SlamRadius * 0.8f, FMath::Sin(Angle) * SlamRadius * 0.8f, 0.0);
            SpawnFieldBlob(FootPos + Offset, 22.f, SkillBlobMass * BuildStats.MassCostMultiplier, nullptr, false);
        }
    }

    TArray<FZMCombatHit> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeHydroLunge), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

    TSet<FZMCombatTarget> Processed;
    TArray<FVector> DevouredLocations;
    if (OverlapCombat(World, Overlaps, FootPos + FVector(0.0, 0.0, 32.0), ObjParams, SlamRadius, Params))
    {
        for (const FZMCombatHit& Ov : Overlaps)
        {
            const FZMCombatTarget Target = Ov.Target;
            if (!IsValidCombatTarget(Target) || Processed.Contains(Target)) continue;
            Processed.Add(Target);

            const FVector TargetLoc = Target.Position();
            const FVector KnockDir = (TargetLoc - FootPos).GetSafeNormal2D();

            const bool bDevoured = CanDevourRef(Target, Power);
            if (bDevoured)
            {
                const float RawVol = ConsumeObserved(Target,GetOwner(),ZMBal02::Source::LungeEat);
                const float GainedVol = GainNutrition(RawVol, false);
                OutVolumeGained += GainedVol;
                OutHealGained += (bRogueGrowth ? 10.f : 8.f) + BuildStats.DevourHealBonus;
                DevouredLocations.Add(TargetLoc);
                if (auto* GM = Target.Arena()) GM->VacuumDevourCores();
                else OnEnemyDevoured.Broadcast(Target.Actor(), GainedVol);
                if (BuildStats.DevourShockwaveRadiusCm > 1.f)
                {
                    TriggerDevourShockwave(TargetLoc);
                }
            }
            else
            {
                ApplyCombatDamage(Target, SlamDamage, KnockDir, FMath::Lerp(480.f, 760.f, Power), TargetLoc, Power > 0.45f, false, false, 0.15f, 0.f, false, 1.f, 0, 0, ZMBal02::Source::LungeHit);
                SpawnFieldBlob(TargetLoc, 21.f, (SkillBlobMass * 1.15f) * BuildStats.MassCostMultiplier, Target, false);

                // Devour-archetype Boss duel support: slamming a Boss triggers a single 75% Quake Maw seismic shockwave & sustain heal.
                if (const auto* BossActor = Cast<AZMRogueEnemy>(Target.Actor()); BossActor && BossActor->IsBoss())
                {
                    if (BuildStats.DevourShockwaveRadiusCm > 1.f && Power >= 0.30f)
                    {
                        TriggerDevourShockwave(TargetLoc, 0.75f);
                    }
                    if (BuildStats.bAutoDevourAura || BuildStats.DevourHealBonus > 0.f)
                    {
                        OutHealGained += 3.f + BuildStats.DevourHealBonus * 0.35f;
                    }
                }
            }
        }
    }

    if (BuildStats.WhipWaveStacks > 0)
    {
        const FVector Aim = Cast<AZMPlayerCharacter>(GetOwner()) ? Cast<AZMPlayerCharacter>(GetOwner())->GetAimDirection() : GetOwner()->GetActorForwardVector().GetSafeNormal2D();
        FireForwardWhipWaves(Aim, 1 + 2 * BuildStats.WhipWaveStacks, 20.f + 12.f * static_cast<float>(BuildStats.WhipWaveStacks));
    }

    const bool bDevouredAny = !DevouredLocations.IsEmpty();
    if (bDevouredAny)
    {
        // V0.20.5 Dispatch devour procs per devoured enemy (derived bolts remain globally budgeted; Shift dash refund strictly once per Q).
        for (const FVector& DevourLoc : DevouredLocations)
        {
            HandleProcOnDevour(DevourLoc);
        }
        if (BuildStats.AttackForm == ESlimeAttackForm::MawDevour)
        {
            if (AZMPlayerCharacter* PlayerChar = Cast<AZMPlayerCharacter>(GetOwner()))
            {
                PlayerChar->GrantDashCharge(1);
            }
        }
        UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::Devour, 1.0f, 1.0f);
    }
    SyncMassAndVisuals();
    return bDevouredAny;
}

void USlimeCombatComponent::TriggerDevourShockwave(const FVector& Center, float DamageScale)
{
    UWorld* World = GetWorld();
    if (!World || BuildStats.DevourShockwaveRadiusCm <= 1.f || DevourShockwaveCooldown > 0.f) return;
    DevourShockwaveCooldown = 0.25f;

    const float Radius = FMath::Clamp(BuildStats.DevourShockwaveRadiusCm, 60.f, 420.f) * FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
    const float Dmg = FMath::Max(12.f, (BuildStats.DevourShockwaveDamage + BuildStats.CastFlatDamageBonus) * FMath::Clamp(DamageScale, 0.25f, 2.f));

    TArray<FZMCombatHit> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeDevourWave), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

    TSet<FZMCombatTarget> HitSet;
    if (OverlapCombat(World, Overlaps, Center, ObjParams, Radius, Params))
    {
        for (const FZMCombatHit& Ov : Overlaps)
        {
            const FZMCombatTarget Other = Ov.Target;
            if (!IsValidCombatTarget(Other) || HitSet.Contains(Other)) continue;
            HitSet.Add(Other);
            const FVector Dir = (Other.Position() - Center).GetSafeNormal2D();
            ApplyCombatDamage(Other, Dmg, Dir, 340.f, Other.Position(), false, false, false, 0.25f, 0.f, false, 1.f, 0, 0, ZMBal02::Source::DevourPulse);
        }
    }
    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        FLinearColor Gel, Core;
        GetFluidColors(Gel, Core);
        Vfx->SpawnImpactSplash(Center, FVector::ForwardVector, Radius, 12, true, Gel, Core);
    }
}

int32 USlimeCombatComponent::GetDerivedProjectileCount() const
{
    int32 Count = 0;
    for (const FSlimeProjectile& P : Projectiles) if (P.bIsSecondaryShard) ++Count;
    for (const FSlimeProjectile& P : PendingShards) if (P.bIsSecondaryShard) ++Count;
    return Count;
}

TArrayView<USlimeCombatComponent::FSlimeProjectile> USlimeCombatComponent::AllocateDerivedProjectiles(
    int32 Count, EDerivedSpawn Mode, float Coeff, uint32 Mask, int32 Depth)
{
    if (Count <= 0 || Depth < 1 || Depth > MaxProcChainDepth) return {};
    const int32 Existing = GetDerivedProjectileCount();
    Count = FMath::Min(Count, MaxDerivedProjectilesActive - Existing);
    if (Mode == EDerivedSpawn::Paired) Count -= Count % 2;
    if (Count <= 0) return {};

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    // Record at allocation so even shards spawned and retired in one frame count.
    if (auto* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AZMRogueGameMode>() : nullptr; GM && GM->Lab.bActive)
    {
        GM->Lab.Stats.PeakDerived = FMath::Max(GM->Lab.Stats.PeakDerived, Existing + Count);
    }
#endif

    // Hit callbacks must not invalidate the active projectile being simulated.
    auto& Dest = Mode == EDerivedSpawn::Deferred ? PendingShards : Projectiles;
    const int32 Start = Dest.AddDefaulted(Count);
    auto Batch = MakeArrayView(Dest.GetData() + Start, Count);
    if (auto* GM=Bal02GM()) GM->Bal02Emit(ZMBal02::Source::DerivedProjectile,Count);
    for (auto& Shot : Batch)
    {
        Shot.bIsSecondaryShard = true;
        Shot.bTetherAlive = false;
        Shot.ProcMask = Mask;
        Shot.ProcCoeff = FMath::Clamp(Coeff, 0.f, 1.f);
        Shot.ProcDepth = Depth;
    }
    return Batch;
}

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
bool USlimeCombatComponent::TestDerivedBudget()
{
    auto* Probe = NewObject<USlimeCombatComponent>();
    Probe->BuildStats.SlideWaveBladePairs = 4;
    Probe->Projectiles.AddDefaulted(); // An ordinary shot doesn't consume a derived slot.
    Probe->AllocateDerivedProjectiles(40, EDerivedSpawn::Deferred, 0.25f);
    Probe->FireSlideWaveBlades(FVector::ForwardVector);
    if (Probe->GetDerivedProjectileCount() != 48 || Probe->Projectiles.Num() != 9) return false;
    for (const auto& Shot : Probe->Projectiles)
    {
        if (Shot.bIsSecondaryShard && (Shot.ProcDepth != 1 || Shot.ProcCoeff != 0.45f || Shot.bTetherAlive)) return false;
    }
    Probe->FireSlideWaveBlades(FVector::ForwardVector);
    if (Probe->GetDerivedProjectileCount() != 48) return false;
    Probe->PendingShards.Pop(EAllowShrinking::No);
    Probe->FireSlideWaveBlades(FVector::ForwardVector);
    return Probe->GetDerivedProjectileCount() == 47
        && Probe->AllocateDerivedProjectiles(3, EDerivedSpawn::Immediate, 0.65f).Num() == 1
        && Probe->AllocateDerivedProjectiles(2, EDerivedSpawn::Deferred, 0.25f).IsEmpty();
}
#endif

void USlimeCombatComponent::SpawnSecondaryShards(const FVector& Origin, int32 ShardCount, float BaseDmg, bool bHomingDirected,
    FZMCombatTarget IgnoredTarget, uint32 InheritProcMask, float InheritProcCoeff, int32 NextDepth, int32 PierceCount)
{
    if (!GetWorld()) return;
    auto Batch = AllocateDerivedProjectiles(ShardCount, EDerivedSpawn::Deferred, InheritProcCoeff, InheritProcMask, NextDepth);
    ShardCount = Batch.Num();
    if (!ShardCount) return;

    TArray<FVector> Dirs;
    if (bHomingDirected)
    {
        TArray<FZMCombatHit> Nearby;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeShardSeek), false, GetOwner());
        FCollisionObjectQueryParams ObjParams;
        ObjParams.AddObjectTypesToQuery(ECC_Pawn);
        ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
        if (OverlapCombat(GetWorld(), Nearby, Origin, ObjParams, 480.f, Params))
        {
            TSet<FZMCombatTarget> Seen;
            for (const FZMCombatHit& H : Nearby)
            {
                if (Dirs.Num() >= ShardCount) break;
                if (H.Target == IgnoredTarget || !IsValidCombatTarget(H.Target) || Seen.Contains(H.Target)) continue;
                Seen.Add(H.Target);
                const FVector D = (H.Target.Position() - Origin).GetSafeNormal2D();
                if (!D.IsNearlyZero()) Dirs.Add(D);
            }
        }
    }
    while (Dirs.Num() < ShardCount)
    {
        const float Yaw = (360.f * static_cast<float>(Dirs.Num())) / static_cast<float>(ShardCount) + 27.f;
        Dirs.Add(FRotator(0.f, Yaw, 0.f).Vector());
    }

    const float Speed = BaseProjectileSpeed * 1.15f;
    for (int32 K = 0; K < Dirs.Num(); ++K)
    {
        FSlimeProjectile& Shard = Batch[K];
        Shard.Pos = Origin + Dirs[K] * 14.0;
        Shard.Vel = Dirs[K] * Speed;
        Shard.TailDirection = Dirs[K];
        Shard.RipplePhase = K * 2.4f;
        Shard.RadiusCm = 13.f;
        Shard.Mass = 0.f;
        Shard.Damage = FMath::Max(8.f, BaseDmg);
        Shard.MaxRangeCm = 320.f;
        Shard.PierceLeft = FMath::Clamp(PierceCount, 0, 6);
        if (IgnoredTarget.IsValid()) Shard.HitActors.Add(IgnoredTarget);
    }
}

void USlimeCombatComponent::FireSlideWaveBlades(const FVector& SlideDir)
{
    const FVector SafeDir = SlideDir.IsNearlyZero() ? GetOwner()->GetActorForwardVector().GetSafeNormal2D() : SlideDir.GetSafeNormal2D();
    const FVector Right(-SafeDir.Y, SafeDir.X, 0.0);
    const FVector Origin = GetOwnerBodyCenter();
    auto Batch = AllocateDerivedProjectiles(2 * FMath::Clamp(BuildStats.SlideWaveBladePairs, 0, 4), EDerivedSpawn::Paired, 0.45f);
    const int32 Pairs = Batch.Num() / 2;
    if (!Pairs) return;
    const float BladeDmg = BuildStats.GetEffectiveCastDamage(BuildStats.SlideWaveBladeDamage, false, 0)
        * FMath::Clamp(BuildStats.PuddleDamageMultiplier, 0.5f, 5.f);

    for (int32 Side : {-1, 1})
    {
        const FVector BaseDir = Right * static_cast<double>(Side);
        const float BaseYaw = static_cast<float>(BaseDir.Rotation().Yaw);
        for (int32 K = 0; K < Pairs; ++K)
        {
            const float OffsetDeg = (Pairs > 1) ? (-18.f + (36.f * static_cast<float>(K)) / static_cast<float>(Pairs - 1)) : 0.f;
            const FVector ShotDir = FRotator(0.f, BaseYaw + OffsetDeg, 0.f).Vector();
            FSlimeProjectile& Blade = Batch[(Side < 0 ? 0 : Pairs) + K];
            Blade.Pos = Origin + ShotDir * 24.0;
            Blade.Vel = ShotDir * (BaseProjectileSpeed * 1.05f);
            Blade.TailDirection = ShotDir;
            Blade.RipplePhase = K * 2.4f + Side;
            Blade.RadiusCm = 20.f;
            Blade.Mass = 0.f;
            Blade.Damage = BladeDmg;
            Blade.MaxRangeCm = 380.f;
            Blade.PierceLeft = 2;
        }
    }
    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        FLinearColor Gel, Core;
        GetFluidColors(Gel, Core);
        Vfx->SpawnImpactSplash(GetOwnerFootLocation(), Right, 110.f, 8, true, Gel, Core);
    }
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::WaveBlade, 1.0f, 0.95f);
}

void USlimeCombatComponent::ProcessPendingExplosions()
{
    UWorld* World = GetWorld();
    if (!World || PendingExplosions.IsEmpty()) return;

    TArray<FSlimeKillExplosion> Queue = MoveTemp(PendingExplosions);
    PendingExplosions.Reset();

    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeKillBurst), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    FCollisionObjectQueryParams WallObj(ECC_WorldStatic);

    int32 VfxBudget = 4;
    for (const FSlimeKillExplosion& Ex : Queue)
    {
        TArray<FZMCombatHit> Overlaps;
        TSet<FZMCombatTarget> HitSet;
        if (OverlapCombat(World, Overlaps, Ex.Center, ObjParams, Ex.RadiusCm, Params))
        {
            for (const FZMCombatHit& Ov : Overlaps)
            {
                const FZMCombatTarget Other = Ov.Target;
                if (Other == Ex.SourceTarget || !IsValidCombatTarget(Other) || HitSet.Contains(Other)) continue;
                HitSet.Add(Other);

                const FVector OtherPos = Other.Position();
                FHitResult WallCheck;
                if (World->LineTraceSingleByObjectType(WallCheck, Ex.Center + FVector(0, 0, 26), OtherPos + FVector(0, 0, 26), WallObj, Params)
                    && WallCheck.bBlockingHit && WallCheck.ImpactNormal.Z < 0.7f)
                {
                    continue;
                }

                const FVector Dir = (OtherPos - Ex.Center).GetSafeNormal2D();
                ApplyCombatDamage(Other, Ex.Damage, Dir, 240.f, OtherPos, false, false, false, 0.f, 0.f, false, 1.f, 0, 0, ZMBal02::Source::KillExplosion);
            }
        }
        if (BuildStats.bEvoDirectedShards)
        {
            SpawnSecondaryShards(Ex.Center, 2, Ex.Damage * 0.85f, true, Ex.SourceTarget);
        }
        if (VfxBudget-- > 0)
        {
            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->SpawnImpactSplash(Ex.Center, FVector::ForwardVector, Ex.RadiusCm, 10, true, Gel, Core);
            }
        }
    }
}

void USlimeCombatComponent::UpdateAcidTrail(float Dt)
{
    UWorld* World = GetWorld();
    if (!World) return;

    for (int32 I = AcidSegments.Num() - 1; I >= 0; --I)
    {
        AcidSegments[I].Age += Dt;
        if (AcidSegments[I].Age >= AcidSegments[I].Lifetime)
        {
            AcidSegments.RemoveAt(I);
        }
    }
    if (AcidSegments.IsEmpty() || BuildStats.SlideAcidDamagePerTick <= 0.f)
    {
        AcidTickAccum = 0.f;
        return;
    }

    AcidTickAccum += Dt;
    if (AcidTickAccum < 0.25f) return;
    AcidTickAccum -= 0.25f;

    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeAcidTrail), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    const float TickDmg = (BuildStats.SlideAcidDamagePerTick + FMath::Max(0.f, BuildStats.CastFlatDamageBonus) * 0.45f)
        * FMath::Clamp(BuildStats.PuddleDamageMultiplier, 0.5f, 5.f);

    TSet<FZMCombatTarget> DamagedThisTick;
    for (const FSlimeAcidSegment& Seg : AcidSegments)
    {
        TArray<FZMCombatHit> Hits;
        if (SweepCombat(World, Hits, Seg.Start + FVector(0, 0, 26), Seg.End + FVector(0, 0, 26),
            ObjParams, FCollisionShape::MakeSphere(Seg.RadiusCm), Params, false))
        {
            for (const FZMCombatHit& H : Hits)
            {
                if (!IsValidCombatTarget(H.Target) || DamagedThisTick.Contains(H.Target)) continue;
                DamagedThisTick.Add(H.Target);
                const bool bIsBoss = Cast<AZMRogueEnemy>(H.Target.Actor()) && Cast<AZMRogueEnemy>(H.Target.Actor())->IsBoss();
                const float FinalAcidDmg = bIsBoss ? (TickDmg * 1.45f) : TickDmg;
                ApplyCombatDamage(H.Target, FinalAcidDmg, FVector::ZeroVector, 0.f, H.Target.Position(), false, false, false, 0.f, 0.f, false, 1.f, 0, 0, ZMBal02::Source::SlideAcid);
            }
        }
    }
}

void USlimeCombatComponent::UpdateArchetypePassives(float Dt)
{
    AZMPlayerCharacter* Player = Cast<AZMPlayerCharacter>(GetOwner());
    if (!Player || Player->IsDead() || !GetWorld()) return;

    if (AutoDevourCooldown > 0.f) AutoDevourCooldown = FMath::Max(0.f, AutoDevourCooldown - Dt);
    if (DevourShockwaveCooldown > 0.f) DevourShockwaveCooldown = FMath::Max(0.f, DevourShockwaveCooldown - Dt);
    if (WaveBladeCooldown > 0.f) WaveBladeCooldown = FMath::Max(0.f, WaveBladeCooldown - Dt);

    const bool bTurfGluttonActive = BuildStats.TurfGluttonStacks > 0 && IsPlayerOnTurf();
    const bool bMoveDevourEnabled = BuildStats.bAutoDevourAura || BuildStats.AttackForm == ESlimeAttackForm::MawDevour || bTurfGluttonActive;
    if (bMoveDevourEnabled && AutoDevourCooldown <= 0.f)
    {
        AutoDevourCooldown = BuildStats.bBal01V01Active ? .20f : .12f;
        const float BaseAuraR = (BuildStats.AttackForm == ESlimeAttackForm::MawDevour) ? 115.f : (bTurfGluttonActive ? 135.f : 90.f);
        const float TurfBoost = bTurfGluttonActive ? (1.0f + 0.45f + 0.20f * static_cast<float>(BuildStats.TurfGluttonStacks)) : 1.0f;
        const float AuraR = FMath::Max(BaseAuraR, BuildStats.AutoDevourRadiusCm) * TurfBoost * FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
        TArray<FZMCombatHit> Overlaps;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeAutoDevour), false, Player);
        FCollisionObjectQueryParams ObjParams;
        ObjParams.AddObjectTypesToQuery(ECC_Pawn);
        ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
        if (OverlapCombat(GetWorld(), Overlaps, GetOwnerFootLocation() + FVector(0, 0, 28), ObjParams, AuraR, Params))
        {
            int32 Eaten = 0;
            TSet<FZMCombatTarget> Seen;
            for (const FZMCombatHit& H : Overlaps)
            {
                if (Eaten >= (BuildStats.bBal01V01Active ? 2 : 3)) break;
                const FZMCombatTarget Target = H.Target;
                if (!IsValidCombatTarget(Target) || Seen.Contains(Target)) continue;
                if (const auto* BossActor = Cast<AZMRogueEnemy>(Target.Actor()); BossActor && BossActor->IsBoss()) continue;
                if (BuildStats.bBal01V01Active)
                {
                    const auto* Mob = Target.Resolve();
                    const auto* Enemy = Cast<AZMRogueEnemy>(Target.Actor());
                    if (Mob ? Mob->HP > .60f*Mob->MaxHP : (!Enemy || Enemy->GetCurrentHealth() > .60f*IZMDamageable::Execute_GetTargetMaxHealth(Target.Actor()))) continue;
                }
                if (!CanDevourRef(Target, 0.f)) continue;
                Seen.Add(Target);
                const FVector Loc = Target.Position();
                const float RawVol = ConsumeObserved(Target,Player,ZMBal02::Source::AuraEat);
                GainNutrition(RawVol, false);
                HandleProcOnDevour(Loc);
                Player->HealPlayer(2.f + BuildStats.DevourHealBonus * 0.25f);
                if (BuildStats.DevourShockwaveRadiusCm > 1.f) TriggerDevourShockwave(Loc);
                UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::Devour, 1.08f, 0.85f);
                ++Eaten;
            }
            if (auto* GM=Bal02GM()) GM->Bal02AuraBatch();
        }
    }

    if (BuildStats.AutoRecallIntervalSeconds > 0.f && !HasRecallInFlight())
    {
        if (GetReadyRecallBlobCount() >= BuildStats.AutoRecallBlobThreshold)
        {
            AutoRecallTimer += Dt;
            if (AutoRecallTimer >= BuildStats.AutoRecallIntervalSeconds)
            {
                AutoRecallTimer = 0.f;
                TriggerViolentRecall();
            }
        }
        else
        {
            AutoRecallTimer = 0.f;
        }
    }
}

void USlimeCombatComponent::TriggerRipNova(const FVector& Center, FZMCombatTarget IgnoredActor)
{
    UWorld* World = GetWorld();
    if (!World || BuildStats.RipExplodeRadiusCm <= 1.f) return;

    TArray<FZMCombatHit> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeRipNova), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

    TSet<FZMCombatTarget> HitSet;
    if (OverlapCombat(World, Overlaps, Center, ObjParams, BuildStats.RipExplodeRadiusCm, Params))
    {
        for (const FZMCombatHit& Ov : Overlaps)
        {
            const FZMCombatTarget Other = Ov.Target;
            if (!IsValidCombatTarget(Other) || Other == IgnoredActor || HitSet.Contains(Other)) continue;
            HitSet.Add(Other);
            const FVector Dir = (Other.Position() - Center).GetSafeNormal2D();
            CurrentRecallDamageAccum += ApplyCombatDamage(Other, 20.f * BuildStats.GetRecallHitMultiplier(1), Dir, 260.f, Other.Position(), false, true, false, 0.f, BuildStats.RecallBurnDps);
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
    TSet<FZMCombatTarget> Damaged;

    for (int32 I = 0; I < SpineCount; ++I)
    {
        const float YawDeg = (360.f * static_cast<float>(I)) / static_cast<float>(SpineCount);
        const FVector Dir = FRotator(0.f, YawDeg, 0.f).Vector();
        if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
        {
            Vfx->SpawnCrystalSpike(FootPos, Dir, SpineLen, 22.f, 0.18f, Gel, Core);
        }

        TArray<FZMCombatHit> Hits;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeSpines), false, GetOwner());
        FCollisionObjectQueryParams ObjParams;
        ObjParams.AddObjectTypesToQuery(ECC_Pawn);
        ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
        const FVector Start = FootPos + FVector(0.0, 0.0, 26.0);
        if (SweepCombat(World, Hits, Start, Start + Dir * static_cast<double>(SpineLen), ObjParams, FCollisionShape::MakeSphere(24.f), Params))
        {
            for (const FZMCombatHit& H : Hits)
            {
                const FZMCombatTarget Target = H.Target;
                if (!IsValidCombatTarget(Target) || Damaged.Contains(Target)) continue;
                Damaged.Add(Target);
                const float SpineDmg = (20.f + FMath::Max(0.f, BuildStats.CastFlatDamageBonus) * 0.85f) * (0.5f + 0.5f * FMath::Clamp(BuildStats.RecallDamageMultiplier, 0.5f, 6.5f));
                ApplyCombatDamage(Target, SpineDmg, Dir, 280.f, H.ImpactPoint, false, true, false, 0.f, 0.f);
            }
        }
    }
}

int32 USlimeCombatComponent::GetShredRequirement(AActor* Target) const
{
    return ShredRequirementFor(Target);
}

int32 USlimeCombatComponent::ShredRequirementFor(FZMCombatTarget Target) const
{
    const bool bPrimed = Target.IsValid() && TargetCoatCounts.Contains(Target) &&
        FieldBlobs.ContainsByPredicate([Target](const FSlimeFieldBlob& Blob)
        {
            return !Blob.bRecalling && Blob.PrimedUntilAge > Blob.Age && Blob.AttachedTarget == Target;
        });
    return FMath::Max(1, BuildStats.ShredThreshold - (bPrimed ? 1 : 0));
}

void USlimeCombatComponent::ResolveRecallHit(FSlimeFieldBlob& Blob, FZMCombatTarget Target,
    const FVector& Direction, const FVector& HitPos, bool bRip)
{
    // A droplet can rip its host and slice other enemies, but never hit the same actor twice.
    const int32 Passed = FMath::Min(3, Blob.RecallHitActors.Num());
    Blob.RecallHitActors.Add(Target);
    const int32 Hits = ++TargetRecallHitsThisCast.FindOrAdd(Target);
    const int32 Threshold = FMath::Max(1, BuildStats.ShredThreshold - (PrimedThisRecall.Contains(Target) ? 1 : 0));
    const bool bBreak = Hits == Threshold;
    const float Base = (bRip ? RecallRipDamage : RecallSliceDamage) + (Blob.bHasPickaxe ? PickaxeRecallBonusDamage : 0.f);
    const float Damage = Base * BuildStats.GetRecallHitMultiplier(Hits) * (1.f + 0.15f * Passed)
        * (Hits >= Threshold ? BuildStats.ShredBonusMultiplier : 1.f);
    const float Applied = ApplyCombatDamage(Target, Damage, Direction, bRip ? 420.f : 380.f, HitPos,
        bRip || bBreak || Blob.bHasPickaxe, true, bBreak, BuildStats.RecallStunSeconds, BuildStats.RecallBurnDps);
    CurrentRecallDamageAccum += Applied;
    if (Applied <= 0.f)
    {
        --TargetRecallHitsThisCast.FindChecked(Target);
        return;
    }
    if (bBreak && !bRecallShredHitstopUsed)
    {
        bRecallShredHitstopUsed = true;
        if (AZMPlayerCharacter* Player = Cast<AZMPlayerCharacter>(GetOwner()))
        {
            if (FieldBlobs.Num() <= 18) Player->TriggerHitstop(0.030f);
            Player->AddCameraPunch(Direction * 16.0);
        }
    }
}

bool USlimeCombatComponent::HasRecallInFlight() const
{
    return FieldBlobs.ContainsByPredicate([](const FSlimeFieldBlob& Blob) { return Blob.bRecalling; });
}

int32 USlimeCombatComponent::TriggerViolentRecall()
{
    const int32 ReadyCount = GetReadyRecallBlobCount();
    if (!GetOwner() || ReadyCount == 0 || HasRecallInFlight()) return 0;

    TargetRecallHitsThisCast.Reset();
    CurrentRecallDamageAccum = 0.f;
    CurrentRecallCountAccum = 0;
    bRecallShredHitstopUsed = false;

    const FVector OwnerCenter = GetOwnerBodyCenter();
    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);

    // Snapshot the window before detaching any blobs (order-independent).
    PrimedThisRecall.Reset();
    for (const FSlimeFieldBlob& Blob : FieldBlobs)
    {
        if (Blob.PrimedUntilAge > Blob.Age && Blob.AttachedTarget.IsValid())
            PrimedThisRecall.Add(Blob.AttachedTarget);
    }
    OnRecallStarted.Broadcast(ReadyCount);
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::RecallStart, FMath::Clamp(0.95f + ReadyCount * 0.02f, 0.95f, 1.25f), 1.0f);
    AutoRecallTimer = 0.f;

    // V8.0 Viscous Barrier: recalling >= 5 blobs grants shield.
    if (BuildStats.ShieldPerTrigger > 0.f && ReadyCount >= 5)
    {
        if (AZMPlayerCharacter* PlayerChar = Cast<AZMPlayerCharacter>(GetOwner()))
        {
            PlayerChar->AddShield(BuildStats.ShieldPerTrigger);
        }
    }

    int32 RecalledCount = 0;
    for (FSlimeFieldBlob& B : FieldBlobs)
    {
        if (B.bRecalling) continue;
        ++RecalledCount;
        B.bLiftFromTarget = B.AttachedTarget.IsValid();

        if (const FZMCombatTarget Target = B.AttachedTarget)
        {
            DecrementTargetCoat(Target);
            if (IsValidCombatTarget(Target))
            {
                const FVector HostPos = Target.Position();
                const FVector PullDir = (OwnerCenter - HostPos).GetSafeNormal2D();
                ResolveRecallHit(B, Target, PullDir, B.Pos, true);

                if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                {
                    Vfx->SpawnImpactSplash(B.Pos, PullDir, 95.f, 8, false, Gel, Core);
                }
                if (BuildStats.RipExplodeRadiusCm > 1.f)
                {
                    TriggerRipNova(HostPos, Target);
                }
            }
            B.AttachedTarget = nullptr;
        }

        if (B.AttachedTarget.IsStale())
        {
            TargetCoatCounts.Remove(B.AttachedTarget);
            B.AttachedTarget.Reset();
        }
        B.bRecalling = true;
        B.RecallTensionRemaining = FMath::Max(0.f, RecallTensionSeconds);
    }

    if (RecalledCount > 0)
    {
        bTurfStampedThisFrame = true;
        UpdateTurfGrid(0.f);
    }
    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        Vfx->SpawnRecallDroplets(GetOwnerFootLocation(), RecalledCount > 0 ? 280.f : 180.f, RecalledCount > 0 ? 18 : 10, Gel, Core);
    }
    NotifyNearbyGroundMist(GetOwnerFootLocation(), RecalledCount > 0 ? 1.6f : 0.9f);
    SyncMassAndVisuals();
    return RecalledCount;
}

void USlimeCombatComponent::RebindRoomTurf()
{
    // ClearAllFieldFluid empties the old mask but keeps its world transform.
    ClearTurfGrid();
    TurfGridOrigin = FVector::ZeroVector;
    TurfFloorZ = 0.f;
    bTurfGridInitialized = false;
    EnsureTurfGridInitialized();
    if (auto* Vfx = GetVfxComponent())
    {
        Vfx->ClearRoomEffects();
        // Submit a zero mask at the new transform, but keep it hidden until ink lands.
        bTurfTextureDirty = !Vfx->UpdateTurfInkTexture(TurfGridOrigin, TurfGridCols * TurfCellSizeCm,
            TurfGridRows * TurfCellSizeCm, TurfFloorZ, TurfTexWidth, TurfTexHeight, TurfRenderBytes, false, true);
    }
}

void USlimeCombatComponent::ClearAllFieldFluid()
{
    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent()) Vfx->ResetGelContacts();
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        if (const FZMCombatTarget Target = B.AttachedTarget)
        {
            DecrementTargetCoat(Target);
        }
    }
    Projectiles.Reset();
    PendingShards.Reset();
    FieldBlobs.Reset();
    PendingExplosions.Reset();
    AcidSegments.Reset();
    ClearTurfGrid();
    InkSpentMass = 0.f;
    InkRegenDelayRemaining = 0.f;
    DevourFrenzyStacks = 0;
    DevourFrenzyRemaining = 0.f;
    HuntFrenzyStacks = 0;
    HuntFrenzyRemaining = 0.f;
    PostDashCritBuffRemaining = 0.f;
    WhipDefenseIcd = 0.f;
    TotalProcTriggerCount = 0;
    TotalKillProcsDispatched = 0;
    TotalInkDetonations = 0;
    InkDetonateNextTime.Reset();
    TurfDotAccum = 0.f;
    TurfHealAccum = 0.f;
    ShardsTriggeredVolleys.Reset();
    PuddleSlideHitActors.Reset();
    TargetRecallHitsThisCast.Reset();
    TargetCoatCounts.Reset();
    PrimedThisRecall.Reset();
    CurrentRecallDamageAccum = 0.f;
    CurrentRecallCountAccum = 0;
    bPickaxeOut = false;
    bHasSlideSample = false;
    AcidTickAccum = WaveBladeCooldown = AutoDevourCooldown = DevourShockwaveCooldown = 0.f;
    AutoRecallTimer = 0.f;
    bRecallShredHitstopUsed = false;
    SyncMassAndVisuals();
}

void USlimeCombatComponent::UpdateProjectiles(float Dt)
{
    UWorld* World = GetWorld();
    if (!World || Projectiles.IsEmpty()) return;
    const bool bArena = World->GetAuthGameMode<AZMRogueGameMode>() != nullptr;
    USlimeCombatVfxComponent* GelVfx = GetVfxComponent();
    const bool bBarrage = GelVfx && GelVfx->UseBarrage();
    const float TailFollow = 1.f - FMath::Exp((bBarrage ? -43.f : -18.f) * Dt);

    const FVector OwnerCenter = GetOwnerBodyCenter();
    FLinearColor Gel, Core;
    GetFluidColors(Gel, Core);

    for (int32 I = Projectiles.Num() - 1; I >= 0; --I)
    {
        FSlimeProjectile& P = Projectiles[I];
        const float PreviousAge = P.FlightAge;
        P.FlightAge += Dt;
        if (PreviousAge < 0.208f && P.FlightAge >= 0.208f && P.DetachTime >= 0.f)
        {
            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->ShedGelDrops(P.Pos - P.Vel.GetSafeNormal() * (P.RadiusCm * 2.2f), P.Vel);
            }
        }
        P.TailDirection = FMath::Lerp(P.TailDirection, P.Vel.GetSafeNormal(), TailFollow);
        const FVector PrevPos = P.Pos;
        const FVector Step = P.Vel * Dt;
        const FVector NextPos = PrevPos + Step;
        P.TraveledCm += static_cast<float>(Step.Size());
        if (P.bIsInkShot && P.TraveledCm >= P.NextInkDripDist)
        {
            P.NextInkDripDist += 115.f;
            PaintTurfCircle(NextPos, 52.f, 6.0f);
        }

        if (P.bTetherAlive && FVector::DistSquared2D(OwnerCenter, NextPos) > FMath::Square(230.0))
        {
            P.bTetherAlive = false;
            P.DetachTime = P.FlightAge;
            P.BreakPoint = FMath::Lerp(OwnerCenter, PrevPos, 0.48);
            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->ShedGelDrops(P.BreakPoint, P.Vel);
            }
        }

        // A vertical capsule sweeps the same horizontal disc all the way up to
        // the widest part of an arena enemy. Walls still use the low gel height.
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeGlobSweep), false, GetOwner());
        for (const FZMCombatTarget& Ignored : P.HitActors)
        {
            if (AActor* A = Ignored.Actor()) Params.AddIgnoredActor(A);
        }

        FCollisionObjectQueryParams TargetObjParams;
        TargetObjParams.AddObjectTypesToQuery(ECC_Pawn);
        TargetObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);

        const FCollisionShape TargetShape = bArena
            ? FCollisionShape::MakeCapsule(P.RadiusCm, P.RadiusCm + 62.f)
            : FCollisionShape::MakeSphere(P.RadiusCm);
        FHitResult WallHit;
        const float WallRadius = FMath::Min(P.RadiusCm * 0.65f, 14.f);
        const bool bWall = World->SweepSingleByObjectType(WallHit, PrevPos, NextPos, FQuat::Identity,
            FCollisionObjectQueryParams(ECC_WorldStatic), FCollisionShape::MakeSphere(WallRadius), Params)
            && WallHit.bBlockingHit && WallHit.ImpactNormal.Z < 0.7f;

        TArray<FZMCombatHit> TargetHits;
        SweepCombat(World, TargetHits, PrevPos, NextPos, TargetObjParams, TargetShape, Params, true);

        bool bLanded = false;
        bool bBouncedEnemy = false;
        const FVector HitDir = P.Vel.GetSafeNormal2D();
        for (const FZMCombatHit& H : TargetHits)
        {
            if (bArena && bWall && H.Time >= WallHit.Time) break;
            const FZMCombatTarget HitActor = H.Target;
            if (P.HitActors.Contains(HitActor) || !IsValidCombatTarget(HitActor)) continue;

            FVector ImpactLoc = H.bStartPenetrating ? PrevPos : FVector(H.ImpactPoint);
            if (bArena) ImpactLoc.Z = PrevPos.Z;
            const FVector ImpactNorm = H.ImpactNormal.GetSafeNormal(UE_SMALL_NUMBER, -HitDir);

            P.HitActors.Add(HitActor);
            const float ShotProcCoeff = P.bIsSecondaryShard ? P.ProcCoeff : (P.bIsSplit ? 0.45f : 1.0f);
            const auto ObservedShot = P.bIsSecondaryShard ? ZMBal02::Source::DerivedProjectile
                : P.bIsInkShot ? ZMBal02::Source::InkShot : ZMBal02::Source::Barrage;
            const float ObservedApplied = ApplyCombatDamage(HitActor, P.Damage, HitDir, P.bIsHeavy ? 420.f : 200.f, ImpactLoc, P.bIsHeavy, false, false, 0.f, 0.f, P.bIsSplit, ShotProcCoeff, P.ProcMask, P.ProcDepth, ObservedShot);
            if (bBal02Observation && ObservedApplied>0.f && !P.bBal02Landed)
            {
                P.bBal02Landed=true;
                if (auto* GM=Bal02GM()) GM->Bal02Land(ObservedShot);
            }
            if (P.bIsInkShot)
            {
                TriggerInkSplashImpact(ImpactLoc, HitDir, P.Damage * 0.30f, HitActor);
            }

            if (!P.bIsSecondaryShard && !IsValidCombatTarget(HitActor))
            {
                if (BuildStats.KillExplodeRadiusCm > 1.f && BuildStats.KillExplodeDamage > 0.f)
                {
                    FSlimeKillExplosion Ex;
                    Ex.Center = ImpactLoc;
                    Ex.SourceTarget = HitActor;
                    Ex.RadiusCm = BuildStats.KillExplodeRadiusCm;
                    Ex.Damage = BuildStats.KillExplodeDamage * (1.f + BuildStats.CastDamageBonusPct * 0.5f);
                    Ex.VolleyId = P.VolleyId;
                    PendingExplosions.Add(Ex);
                }
                if (BuildStats.KillSplitShardCount > 0 && P.VolleyId != 0 && !ShardsTriggeredVolleys.Contains(P.VolleyId))
                {
                    ShardsTriggeredVolleys.Add(P.VolleyId);
                    SpawnSecondaryShards(ImpactLoc, BuildStats.KillSplitShardCount, P.Damage * 0.55f, BuildStats.bEvoDirectedShards, HitActor);
                }
            }

            if (bBarrage && (P.PierceLeft > 0 || P.BouncesLeft > 0))
            {
                GelVfx->SpawnImpactSplash(ImpactLoc, HitDir, 44.f, 2, false, Gel, Core);
            }
            else if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->SpawnImpactSplash(ImpactLoc, HitDir, P.bIsHeavy ? 115.f : 80.f, P.bIsHeavy ? 8 : 4, P.bIsHeavy && P.PierceLeft == 0, Gel, Core);
            }

            // Each contact spends one shared continuation. Prefer straight
            // penetration first, then spend the last hops on redirection.
            const bool bCanRedirect = P.BouncesLeft > 0 && P.BouncesLeft >= P.PierceLeft;
            const bool bCanPierce = P.PierceLeft > 0;
            if (bCanPierce)
            {
                --P.PierceLeft;
                if (!bCanRedirect) continue;
            }
            if (bCanRedirect)
            {
                TArray<FZMCombatHit> Nearby;
                FZMCombatTarget BestNext;
                double BestDistSq = FMath::Square(420.0);
                if (OverlapCombat(World, Nearby, ImpactLoc, TargetObjParams, 420.f, Params))
                {
                    for (const FZMCombatHit& Ov : Nearby)
                    {
                        const FZMCombatTarget Cand = Ov.Target;
                        if (!IsValidCombatTarget(Cand) || P.HitActors.Contains(Cand)) continue;
                        const double D2 = FVector::DistSquared2D(ImpactLoc, Cand.Position());
                        if (D2 > UE_KINDA_SMALL_NUMBER && D2 < BestDistSq)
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
                    const FVector BounceDir = (BestNext.Position() - ImpactLoc).GetSafeNormal2D();
                    P.Pos = ImpactLoc;
                    P.Vel = BounceDir * Speed;
                    P.TraveledCm = 0.f;
                    P.MaxRangeCm = static_cast<float>(FMath::Sqrt(BestDistSq)) + 90.f;
                    bBouncedEnemy = true;
                }
            }

            if (bBouncedEnemy) break;
            if (bCanPierce)
            {
                // No nearby destination, but this shot may still travel straight.
                --P.BouncesLeft;
                continue;
            }
            // The terminal hit owns all of the mass and any pickaxe, including
            // when bounce charges remain but there is no valid destination.
            if (bBarrage) GelVfx->ShowGelContact(ImpactLoc, ImpactNorm, P.RadiusCm,
                ProjectileSkin(P.ProcMask, P.bIsInkShot, P.bIsHeavy));
            if (!P.bIsSecondaryShard && !P.bIsInkShot)
                SpawnFieldBlob(ImpactLoc, P.bIsHeavy ? 23.f : 18.f, P.Mass, HitActor, P.bHasPickaxe, ImpactNorm);
            bLanded = true;
            break;
        }

        if (bBouncedEnemy) continue;

        if (!bLanded && bWall)
        {
            const FVector WallNormal = WallHit.ImpactNormal.GetSafeNormal2D();
            if (P.WallBouncesLeft > 0 && !WallNormal.IsNearlyZero())
            {
                P.WallBouncesLeft -= 1;
                const FVector Reflected = FMath::GetReflectionVector(P.Vel, WallNormal);
                P.Vel = FVector(Reflected.X, Reflected.Y, 0.0);
                P.Pos = FVector(WallHit.ImpactPoint.X, WallHit.ImpactPoint.Y, PrevPos.Z) + WallNormal * (WallRadius + 6.0);
                P.bTetherAlive = false;
                if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                {
                    Vfx->SpawnImpactSplash(WallHit.ImpactPoint, WallNormal, 65.f, 4, false, Gel, Core);
                }
                continue;
            }
            if (bBarrage) GelVfx->ShowGelContact(WallHit.ImpactPoint, WallHit.ImpactNormal, P.RadiusCm,
                ProjectileSkin(P.ProcMask, P.bIsInkShot, P.bIsHeavy));
            if (P.bIsInkShot)
            {
                TriggerInkSplashImpact(WallHit.ImpactPoint - HitDir * 14.0, HitDir, P.Damage * 0.30f, nullptr);
            }
            else if (!P.bIsSecondaryShard)
            {
                SpawnFieldBlob(WallHit.ImpactPoint - HitDir * 14.0, P.bIsHeavy ? 26.f : 20.f, P.Mass, nullptr, P.bHasPickaxe, WallHit.ImpactNormal.GetSafeNormal(UE_SMALL_NUMBER, -HitDir));
            }
            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->SpawnImpactSplash(WallHit.ImpactPoint, -HitDir, P.bIsHeavy ? 105.f : 72.f, P.bIsHeavy ? 9 : 5, P.bIsHeavy, Gel, Core);
            }
            bLanded = true;
        }

        if (!bLanded)
        {
            P.Pos = NextPos;
            if (P.TraveledCm >= P.MaxRangeCm)
            {
                if (P.bIsInkShot)
                {
                    TriggerInkSplashImpact(P.Pos, HitDir, P.Damage * 0.30f, nullptr);
                }
                else if (!P.bIsSecondaryShard)
                {
                    SpawnFieldBlob(P.Pos, P.bIsHeavy ? 27.f : 21.f, P.Mass, nullptr, P.bHasPickaxe, FVector::UpVector);
                }
                // Range expiry still deposits a recallable field blob or ink. No false hit burst.
                if (GelVfx && !bBarrage)
                {
                    GelVfx->SpawnImpactSplash(P.Pos, P.Vel.GetSafeNormal2D(), P.bIsHeavy ? 105.f : 72.f, P.bIsHeavy ? 9 : 4, P.bIsHeavy, Gel, Core);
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
            const float ReturnSpeed = BaseRecallSpeed * FMath::Clamp(BuildStats.RecallSpeedMultiplier, 0.5f, 2.8f) * (B.bHasPickaxe ? 1.12f : 1.0f);
            const FVector MoveDir = DistToOwner > 1.0 ? (ToOwner / DistToOwner) : FVector::ForwardVector;
            const double StepDist = static_cast<double>(ReturnSpeed) * static_cast<double>(Dt);
            const FVector NextPos = (StepDist >= DistToOwner) ? OwnerCenter : (PrevPos + MoveDir * StepDist);
            B.Vel = MoveDir * static_cast<double>(ReturnSpeed);
            B.Pos = NextPos;

            // Sweep segment for slicing through enemies on the way back!
            TArray<FZMCombatHit> Hits;
            FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeRecallSlice), false, GetOwner());
            FCollisionObjectQueryParams ObjParams;
            ObjParams.AddObjectTypesToQuery(ECC_Pawn);
            ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
            const float SliceRadius = B.RadiusCm + (B.bHasPickaxe ? 36.f : 12.f)
                + FMath::Max(0.f, BuildStats.RecallSliceWidthBonusCm)
                + (BuildStats.bEvoPierceGarrote ? 28.f : 0.f);

            if (SweepCombat(World, Hits, PrevPos, NextPos, ObjParams, FCollisionShape::MakeSphere(SliceRadius), Params, true))
            {
                for (const FZMCombatHit& H : Hits)
                {
                    const FZMCombatTarget Target = H.Target;
                    if (!IsValidCombatTarget(Target) || B.RecallHitActors.Contains(Target)) continue;
                    ResolveRecallHit(B, Target, MoveDir, H.ImpactPoint, false);
                    if (BuildStats.RecallPullImpulse > 1.f && Target.IsPool())
                    {
                        Target.Arena()->Crowd.ApplyImpulse(Target, MoveDir * BuildStats.RecallPullImpulse);
                    }
                    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                    {
                        Vfx->SpawnImpactSplash(H.ImpactPoint, MoveDir, 90.f, B.bHasPickaxe ? 9 : 5, false, Gel, Core);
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
            if (const FZMCombatTarget Target = B.AttachedTarget)
            {
                if (!IsValidCombatTarget(Target))
                {
                    DecrementTargetCoat(Target);
                    B.AttachedTarget = nullptr;
                    float FloorZ = static_cast<float>(GetOwnerFootLocation().Z);
                    FVector GroundNormal = FVector::ZeroVector;
                    B.bTurfGroundConfirmed = TraceGroundZ(B.Pos, FloorZ, &GroundNormal) && GroundNormal.Z >= 0.98;
                    B.Pos.Z = static_cast<double>(FloorZ) + 4.0;
                }
                else
                {
                    B.Pos = Target.Position() + B.AttachLocalOffset;
                }
            }
            else if (B.AttachedTarget.IsStale())
            {
                // Destroyed enemies no longer resolve via Get(); release their weak-key entries.
                TargetCoatCounts.Remove(B.AttachedTarget);
                B.AttachedTarget.Reset();
                float FloorZ = static_cast<float>(GetOwnerFootLocation().Z);
                FVector GroundNormal = FVector::ZeroVector;
                B.bTurfGroundConfirmed = TraceGroundZ(B.Pos, FloorZ, &GroundNormal) && GroundNormal.Z >= 0.98;
                B.Pos.Z = FloorZ + 4.0;
            }
            if (B.Age >= B.Lifetime)
            {
                if (const FZMCombatTarget Target = B.AttachedTarget)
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
            UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::RecallSnap,
                FMath::Clamp(0.92f + CurrentRecallCountAccum * 0.03f, 0.92f, 1.32f),
                FMath::Clamp(0.80f + CurrentRecallCountAccum * 0.04f, 0.80f, 1.20f));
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

    // Sync the latest mask before deciding which grounded globs can omit the 3D fallback.
    // This is visual-only, including callers outside the normal Tick/UpdateTurfGrid sequence.
    UpdateTurfRenderMask(0.f, false, false);
    if (bTurfGridInitialized && (bTurfTextureDirty ||
        ((ActiveTurfCellCount > 0 || bHasVisualBlobTurf) && !Vfx->HasTurfOverlay())))
    {
        bTurfTextureDirty = !Vfx->UpdateTurfInkTexture(
            TurfGridOrigin,
            static_cast<float>(TurfGridCols) * TurfCellSizeCm,
            static_cast<float>(TurfGridRows) * TurfCellSizeCm,
            TurfFloorZ, TurfTexWidth, TurfTexHeight, TurfRenderBytes,
            ActiveTurfCellCount > 0 || bHasVisualBlobTurf);
    }

    const FVector OwnerCenter = GetOwnerBodyCenter();
    TArray<FSlimeVisualBlob> VisualBlobs;
    TArray<FSlimeVisualThread> VisualThreads;
    const bool bGel = Vfx->UseGel();
    const bool bBarrage = Vfx->UseBarrage();
    const bool bLiquid = Vfx->UseLiquid();
    const bool bActiveGel = Vfx->UseActiveGel();
    const float FireRate = bBarrage ? BuildStats.GetEffectiveFireRateMultiplier() * GetHuntFrenzyAttackSpeedMultiplier() : 1.f;
    const int32 NumBlobs = Projectiles.Num() + FieldBlobs.Num();
    VisualBlobs.Reserve((bGel ? 2 * NumBlobs : NumBlobs) + (bLiquid ? FMath::Min(36, 3 * Projectiles.Num()) : 0));
    if (!bGel) VisualThreads.Reserve(NumBlobs);
    // Flying projectiles + elastic launch tethers
    for (const FSlimeProjectile& P : Projectiles)
    {
        FSlimeVisualBlob VB;
        VB.Location = P.Pos;
        VB.Rotation = P.Vel.IsNearlyZero() ? FQuat::Identity : P.Vel.ToOrientationQuat();
        const float Base = (P.RadiusCm * 2.f) / 100.f;
        if (bBarrage)
        {
            const EZMGelProfile Profile = ProjectileSkin(P.ProcMask, P.bIsInkShot, P.bIsHeavy);
            const float Phase = P.RipplePhase + (P.VolleyId % 31u) * 2.39996f;
            const float Left = (P.MaxRangeCm - P.TraveledCm) / FMath::Max(1.f, float(P.Vel.Size()));
            Vfx->ShapeBarrage(VB, Profile, P.RadiusCm, P.Vel, P.TailDirection, P.FlightAge, Phase, Left, FireRate);
            if (bLiquid)
            {
                VB.FrameTravel = P.Vel * FMath::Min(P.FlightAge, FMath::Clamp(GetWorld()->GetDeltaSeconds(), 0.f, 0.05f));
                if (bActiveGel)
                    Vfx->AppendActiveGel(VisualBlobs, VB, Profile, P.RadiusCm, P.FlightAge, Phase, P.TailDirection, P.bIsSplit);
                else
                    Vfx->AppendLiquidDetails(VisualBlobs, VB, Profile, P.RadiusCm, P.FlightAge, Phase, P.TailDirection, P.bIsSplit);
            }
        }
        else if (bGel)
        {
            const FVector Axis = VB.Rotation.GetAxisX();
            const float Phase = P.FlightAge * 35.f + (P.bIsSecondaryShard ? 0.f : P.RipplePhase) + static_cast<float>(Axis.Y * 4.0);
            const float Speed = FMath::Clamp(static_cast<float>(P.Vel.Size()) / 1550.f, 0.25f, 1.2f);
            VB.bGel = true;
            VB.Scale3D = FVector(Base * (1.f - 0.075f * Speed));
            const bool bDetail = Vfx->ShowGelDetail(P.Pos);
            const float Stretch = bDetail ? 0.91f + 0.23f * FMath::Sin(Phase) : 0.8f;
            VB.Pull = FMath::Clamp(Vfx->TailStretch * Speed * Stretch, 0.f, 1.3f);
            if (bDetail)
            {
                VB.Pulse = 0.065f * FMath::Cos(Phase);
                const FVector Lag = FVector::VectorPlaneProject(-P.TailDirection, Axis);
                VB.TailOffset = (Lag * 1.85 + VB.Rotation.GetAxisY() * (0.41 * FMath::Sin(Phase * 0.83f))
                    - FVector::UpVector * 0.25) * (Vfx->TailInertia * P.RadiusCm);
            }
        }
        else
        {
            VB.Scale3D = FVector(Base * 1.55f, Base * 0.78f, Base * 0.78f);
        }
        VisualBlobs.Add(VB);

        if (bGel)
        {
            if (P.bTetherAlive)
            {
                const float Stretch = FMath::SmoothStep(40.f, 230.f, static_cast<float>(FVector::Distance(OwnerCenter, P.Pos)));
                const float Radius = (P.bIsHeavy ? 16.f : 12.f) * (1.f - (bBarrage ? 0.61f : 0.44f) * Stretch);
                const float Neck = bBarrage ? 0.27f + 0.69f * Stretch : 0.42f + 0.48f * Stretch;
                Vfx->AppendFilament(VisualBlobs, OwnerCenter, P.Pos, Radius, Neck);
            }
            else if (P.DetachTime >= 0.f && Vfx->ShowGelDetail(P.Pos))
            {
                const float Left = 1.f - FMath::SmoothStep(0.f, bBarrage ? 0.058f : 0.075f, P.FlightAge - P.DetachTime);
                if (Left > 0.05f)
                {
                    // Retract each broken end towards its own moving anchor.
                    for (const FVector& Anchor : {OwnerCenter, P.Pos})
                    {
                        Vfx->AppendFilament(VisualBlobs, Anchor, FMath::Lerp(Anchor, P.BreakPoint, 0.91f * Left),
                            Left * (P.bIsHeavy ? 7.f : 5.f), 0.24f);
                    }
                }
            }
        }
        else if (P.bTetherAlive)
        {
            FSlimeVisualThread VT;
            VT.Start = OwnerCenter;
            VT.End = P.Pos;
            VT.ThicknessCm = P.bIsHeavy ? 10.f : 6.5f;
            VisualThreads.Add(VT);
        }
    }

    // Grounded puddles, attached enemy globs, and returning droplets
    const bool bUseTurfOverlayPuddles = Vfx->HasTurfOverlay();
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        FSlimeVisualBlob VB;
        VB.Location = B.Pos;
        const float Base = (B.RadiusCm * 2.f) / 100.f;
        if (B.bRecalling)
        {
            const FVector ToOwner = (OwnerCenter - B.Pos).GetSafeNormal();
            VB.Rotation = ToOwner.IsNearlyZero() ? FQuat::Identity : ToOwner.ToOrientationQuat();
            if (bGel)
            {
                const float Lift = 1.f - FMath::Clamp(B.RecallTensionRemaining / FMath::Max(0.001f, RecallTensionSeconds), 0.f, 1.f);
                Vfx->AppendReturn(VisualBlobs, B.Pos, OwnerCenter, B.RadiusCm, Lift,
                    B.bLiftFromTarget, B.Vel);
                continue;
            }
            VB.Scale3D = FVector(Base * 1.65f, Base * 0.65f, Base * 0.65f);
        }
        else if (SlimeTurfOverlayCoverage::UsesOverlay(B.bVisualTurfStamped, CanStampVisualTurfBlob(B),
            bUseTurfOverlayPuddles, bTurfTextureDirty))
        {
            // Rendered as glossy wet splatter puddles via M_SlimeTurfInkWet (no squashed 3D sphere).
            continue;
        }
        else if (bGel && B.bCastImpact)
        {
            Vfx->AppendImpact(VisualBlobs, B.Pos, B.RadiusCm, B.Age, B.AttachedTarget.IsValid(), B.ImpactNormal);
            continue;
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

    TArray<FSlimeVisualAcidSegment> VisualAcid;
    VisualAcid.Reserve(AcidSegments.Num());
    for (const FSlimeAcidSegment& Seg : AcidSegments)
    {
        FSlimeVisualAcidSegment VA;
        VA.Start = Seg.Start;
        VA.End = Seg.End;
        VA.RadiusCm = Seg.RadiusCm;
        VA.Alpha = FMath::Clamp(1.f - Seg.Age / FMath::Max(0.1f, Seg.Lifetime), 0.f, 1.f);
        VisualAcid.Add(VA);
    }
    Vfx->UpdateAcidTrailVisuals(VisualAcid);
}

void USlimeCombatComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
    Super::TickComponent(Dt, TickType, TickFunction);
    if (const auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->IsWalkingToExit())
        return; // Includes passive attacks and automatic recall.
    const float SafeDt = FMath::Clamp(Dt, 0.f, 0.05f);
    if (auto* GM=Bal02GM())
        GM->Bal02Tick(SafeDt,DevourFrenzyStacks>0 ? FMath::Min(SafeDt,FMath::Max(0.f,DevourFrenzyRemaining)) : 0.f,
            HuntFrenzyStacks>0 ? FMath::Min(SafeDt,FMath::Max(0.f,HuntFrenzyRemaining)) : 0.f);

    if (CastCooldownRemaining > 0.f) CastCooldownRemaining = FMath::Max(0.f, CastCooldownRemaining - SafeDt);
    if (ComboResetRemaining > 0.f) ComboResetRemaining = FMath::Max(0.f, ComboResetRemaining - SafeDt);
    if (InkRegenDelayRemaining > 0.f) InkRegenDelayRemaining = FMath::Max(0.f, InkRegenDelayRemaining - SafeDt);
    if (PostDashCritBuffRemaining > 0.f) PostDashCritBuffRemaining = FMath::Max(0.f, PostDashCritBuffRemaining - SafeDt);
    if (WhipDefenseIcd > 0.f) WhipDefenseIcd = FMath::Max(0.f, WhipDefenseIcd - SafeDt);
    FrameProcVfxBudget = 12;
    if (DevourFrenzyRemaining > 0.f)
    {
        DevourFrenzyRemaining = FMath::Max(0.f, DevourFrenzyRemaining - SafeDt);
        if (DevourFrenzyRemaining <= 0.f) DevourFrenzyStacks = 0;
    }
    if (HuntFrenzyRemaining > 0.f)
    {
        HuntFrenzyRemaining = FMath::Max(0.f, HuntFrenzyRemaining - SafeDt);
        if (HuntFrenzyRemaining <= 0.f) HuntFrenzyStacks = 0;
    }

    if (!Projectiles.IsEmpty() || !FieldBlobs.IsEmpty())
    {
        if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
        {
            Vfx->PrepareGelDetail(Projectiles.Num() + FieldBlobs.Num() - GetReadyRecallBlobCount(), SafeDt);
        }
    }
    UpdateProjectiles(SafeDt);
    ProcessPendingExplosions();
    // Both first-kill and explosion shards start moving next tick. Appending
    // while UpdateProjectiles holds a reference could invalidate the entire array.
    if (!PendingShards.IsEmpty())
    {
        Projectiles.Append(MoveTemp(PendingShards));
    }
    UpdateFieldBlobs(SafeDt);
    UpdateAcidTrail(SafeDt);
    UpdateTurfGrid(SafeDt);
    UpdateArchetypePassives(SafeDt);
    SyncMassAndVisuals();
}

// ============================================================================
// V0.20.0 Stage 1: Splatoon Spatial Slime Turf & 3 Core Attack Forms
// ============================================================================

void USlimeCombatComponent::SetAttackForm(ESlimeAttackForm NewForm)
{
    BuildStats.AttackForm = NewForm;
    if (NewForm != ESlimeAttackForm::InkSplatter)
    {
        InkSpentMass = 0.f;
        InkRegenDelayRemaining = 0.f;
    }
    if (NewForm != ESlimeAttackForm::MawDevour)
    {
        DevourFrenzyStacks = 0;
        DevourFrenzyRemaining = 0.f;
    }
    SyncMassAndVisuals();
}

void USlimeCombatComponent::TriggerDevourFrenzy()
{
    if (BuildStats.AttackForm != ESlimeAttackForm::MawDevour) return;
    DevourFrenzyStacks = FMath::Clamp(DevourFrenzyStacks + 1, 1, MaxDevourFrenzyStacks);
    DevourFrenzyRemaining = DevourFrenzyDurationSec;
}

float USlimeCombatComponent::GetInkReservePercent() const
{
    const USlimeVolumeComponent* Body = GetVolumeComponent();
    const float BaseVol = Body ? Body->GetBaseVolume() : 1.0f;
    const float Usable = FMath::Max(0.05f, BaseVol - InkReserveFloorVolume);
    return FMath::Clamp((Usable - InkSpentMass) / Usable, 0.f, 1.f);
}

bool USlimeCombatComponent::IsInkRegenerating() const
{
    return BuildStats.AttackForm == ESlimeAttackForm::InkSplatter
        && IsPlayerOnTurf()
        && InkRegenDelayRemaining <= 0.f
        && InkSpentMass > 0.005f;
}

bool USlimeCombatComponent::IsInkReserveMode() const
{
    if (BuildStats.AttackForm != ESlimeAttackForm::InkSplatter) return false;
    const USlimeVolumeComponent* Body = GetVolumeComponent();
    const float BaseVol = Body ? Body->GetBaseVolume() : 1.0f;
    const float TargetVol = BaseVol - InkSpentMass;
    return TargetVol <= (InkReserveFloorVolume + 0.02f) || GetActiveVolumeSafe() <= (InkReserveFloorVolume + 0.02f);
}

void USlimeCombatComponent::EnsureTurfGridInitialized()
{
    if (bTurfGridInitialized && TurfCells.Num() == TurfGridCols * TurfGridRows) return;

    FVector Center = GetOwnerFootLocation();
    float FloorZ = static_cast<float>(Center.Z);
    if (UWorld* World = GetWorld())
    {
        if (const AZMRogueGameMode* GM = World->GetAuthGameMode<AZMRogueGameMode>())
        {
            Center = GM->ArenaCenter;
            FloorZ = GM->GetArenaFloorZ();
        }
        else
        {
            TraceGroundZ(Center, FloorZ);
        }
    }

    TurfFloorZ = FloorZ;
    TurfGridOrigin = FVector(
        Center.X - (static_cast<double>(TurfGridCols) * TurfCellSizeCm * 0.5),
        Center.Y - (static_cast<double>(TurfGridRows) * TurfCellSizeCm * 0.5),
        static_cast<double>(FloorZ));
    TurfCells.SetNumZeroed(TurfGridCols * TurfGridRows);
    TurfShapeField.SetNumZeroed(TurfTexWidth * TurfTexHeight);
    TurfRenderBytes.SetNumZeroed(TurfTexWidth * TurfTexHeight);
    ActiveTurfCellCount = 0;
    bTurfTextureDirty = true;
    bTurfStampedThisFrame = true;
    TurfUploadAccum = 0.f;
    bHasVisualBlobTurf = false;
    VisualTurfStampCount = 0;
    for (FSlimeFieldBlob& B : FieldBlobs) B.bVisualTurfStamped = false;
    bTurfGridInitialized = true;
}

void USlimeCombatComponent::ClearTurfGrid()
{
    if (bTurfGridInitialized)
    {
        for (FTurfCell& C : TurfCells)
        {
            C.Remaining = 0.f;
            C.MaxDuration = 0.f;
        }
        FMemory::Memzero(TurfShapeField.GetData(), TurfShapeField.Num() * sizeof(float));
        FMemory::Memzero(TurfRenderBytes.GetData(), TurfRenderBytes.Num() * sizeof(uint8));
        bTurfTextureDirty = true;
        bTurfStampedThisFrame = true;
        TurfUploadAccum = 0.f;
    }
    ActiveTurfCellCount = 0;
    bHasVisualBlobTurf = false;
    VisualTurfStampCount = 0;
    for (FSlimeFieldBlob& B : FieldBlobs) B.bVisualTurfStamped = false;
}

void USlimeCombatComponent::PaintTurfCircle(const FVector& WorldPos, float RadiusCm, float DurationSec)
{
    EnsureTurfGridInitialized();
    const float EffRadius = FMath::Clamp(RadiusCm * FMath::Clamp(BuildStats.TurfRadiusMultiplier, 0.6f, 2.4f), 28.f, 340.f);
    const float EffDur = FMath::Clamp(DurationSec + FMath::Max(0.f, BuildStats.TurfDurationBonusSeconds), 1.5f, 18.0f);

    const int32 MinCol = FMath::Clamp(FMath::FloorToInt((WorldPos.X - EffRadius - TurfGridOrigin.X) / TurfCellSizeCm), 0, TurfGridCols - 1);
    const int32 MaxCol = FMath::Clamp(FMath::FloorToInt((WorldPos.X + EffRadius - TurfGridOrigin.X) / TurfCellSizeCm), 0, TurfGridCols - 1);
    const int32 MinRow = FMath::Clamp(FMath::FloorToInt((WorldPos.Y - EffRadius - TurfGridOrigin.Y) / TurfCellSizeCm), 0, TurfGridRows - 1);
    const int32 MaxRow = FMath::Clamp(FMath::FloorToInt((WorldPos.Y + EffRadius - TurfGridOrigin.Y) / TurfCellSizeCm), 0, TurfGridRows - 1);
    const double RadSq = FMath::Square(static_cast<double>(EffRadius));

    for (int32 Row = MinRow; Row <= MaxRow; ++Row)
    {
        const double CellY = TurfGridOrigin.Y + (static_cast<double>(Row) + 0.5) * TurfCellSizeCm;
        for (int32 Col = MinCol; Col <= MaxCol; ++Col)
        {
            const double CellX = TurfGridOrigin.X + (static_cast<double>(Col) + 0.5) * TurfCellSizeCm;
            const double DistSq = FMath::Square(CellX - WorldPos.X) + FMath::Square(CellY - WorldPos.Y);
            if (DistSq > RadSq) continue;

            FTurfCell& Cell = TurfCells[Row * TurfGridCols + Col];
            if (Cell.Remaining <= 0.f) ++ActiveTurfCellCount;
            Cell.MaxDuration = FMath::Max(Cell.MaxDuration, EffDur);
            Cell.Remaining = FMath::Max(Cell.Remaining, EffDur);
        }
    }

    // V0.20.6 Stamp static organic splatter silhouette into 192x144 TurfShapeField strictly aligned with logical TurfCells.
    // Visual decay is NEVER computed independently; TurfRenderBytes is synthesized directly from TurfShapeField * TurfCells alpha.
    const float WorldW = static_cast<float>(TurfGridCols) * TurfCellSizeCm;
    const float WorldH = static_cast<float>(TurfGridRows) * TurfCellSizeCm;
    const float TexScaleX = static_cast<float>(TurfTexWidth) / WorldW;
    const float TexScaleY = static_cast<float>(TurfTexHeight) / WorldH;

    auto StampBlob = [&](const FVector& Pos, float RadCm, float PeakVal)
    {
        const float Cx = static_cast<float>(Pos.X - TurfGridOrigin.X) * TexScaleX;
        const float Cy = static_cast<float>(Pos.Y - TurfGridOrigin.Y) * TexScaleY;
        const float Rx = RadCm * TexScaleX;
        const float Ry = RadCm * TexScaleY;
        const int32 X0 = FMath::Clamp(FMath::FloorToInt(Cx - Rx - 1.f), 0, TurfTexWidth - 1);
        const int32 X1 = FMath::Clamp(FMath::CeilToInt(Cx + Rx + 1.f), 0, TurfTexWidth - 1);
        const int32 Y0 = FMath::Clamp(FMath::FloorToInt(Cy - Ry - 1.f), 0, TurfTexHeight - 1);
        const int32 Y1 = FMath::Clamp(FMath::CeilToInt(Cy + Ry + 1.f), 0, TurfTexHeight - 1);
        const float InvRx = 1.f / FMath::Max(0.5f, Rx);
        const float InvRy = 1.f / FMath::Max(0.5f, Ry);
        for (int32 Y = Y0; Y <= Y1; ++Y)
        {
            const float Dy = (static_cast<float>(Y) + 0.5f - Cy) * InvRy;
            const float Dy2 = Dy * Dy;
            float* ShapeRow = TurfShapeField.GetData() + Y * TurfTexWidth;
            for (int32 X = X0; X <= X1; ++X)
            {
                const float Dx = (static_cast<float>(X) + 0.5f - Cx) * InvRx;
                const float D2 = Dx * Dx + Dy2;
                if (D2 >= 1.f) continue;
                const float Falloff = FMath::Pow(1.f - D2, 1.30f) * PeakVal;
                if (Falloff > ShapeRow[X])
                {
                    ShapeRow[X] = Falloff;
                }
            }
        }
    };

    StampBlob(WorldPos, EffRadius * 0.98f, 1.0f);
    // Deterministic organic satellite splatter droplets kept inside the logical cell footprint
    const uint32 Hash = HashCombine(GetTypeHash(FMath::RoundToInt(WorldPos.X * 0.25)), GetTypeHash(FMath::RoundToInt(WorldPos.Y * 0.25)));
    for (int32 K = 0; K < 4; ++K)
    {
        const float Ang = (static_cast<float>((Hash + K * 97u) % 360u)) * (PI / 180.f);
        const float Dist = EffRadius * (0.58f + 0.14f * static_cast<float>((Hash + K * 43u) % 10u) / 10.f);
        const float DropR = EffRadius * (0.22f + 0.08f * static_cast<float>((Hash + K * 29u) % 10u) / 10.f);
        StampBlob(WorldPos + FVector(FMath::Cos(Ang) * Dist, FMath::Sin(Ang) * Dist, 0.0), DropR, 0.85f);
    }
    bTurfStampedThisFrame = true;
}

void USlimeCombatComponent::PaintTurfSegment(const FVector& Start, const FVector& End, float RadiusCm, float DurationSec)
{
    const double Dist = FVector::Dist2D(Start, End);
    const double Step = FMath::Max(24.0, static_cast<double>(RadiusCm) * 0.55);
    const int32 Steps = FMath::Clamp(FMath::CeilToInt(Dist / Step), 1, 16);
    for (int32 K = 0; K <= Steps; ++K)
    {
        const double T = static_cast<double>(K) / static_cast<double>(Steps);
        PaintTurfCircle(FMath::Lerp(Start, End, T), RadiusCm, DurationSec);
    }
}

float USlimeCombatComponent::QueryTurfAlphaAt(const FVector& WorldPos) const
{
    if (!bTurfGridInitialized || ActiveTurfCellCount <= 0) return 0.f;
    const int32 Col = FMath::FloorToInt((WorldPos.X - TurfGridOrigin.X) / TurfCellSizeCm);
    const int32 Row = FMath::FloorToInt((WorldPos.Y - TurfGridOrigin.Y) / TurfCellSizeCm);
    if (Col < 0 || Col >= TurfGridCols || Row < 0 || Row >= TurfGridRows) return 0.f;
    const FTurfCell& Cell = TurfCells[Row * TurfGridCols + Col];
    if (Cell.Remaining <= 0.f) return 0.f;
    return FMath::Clamp(Cell.Remaining / FMath::Max(0.1f, Cell.MaxDuration), 0.f, 1.f);
}

float USlimeCombatComponent::GetTurfSlowMultiplierAt(const FVector& WorldPos, bool bIsBoss) const
{
    return QueryTurfAlphaAt(WorldPos) > 0.05f ? (bIsBoss ? 0.82f : 0.65f) : 1.0f;
}

float USlimeCombatComponent::GetTurfDamageTakenMultiplierAt(const FVector& WorldPos) const
{
    return QueryTurfAlphaAt(WorldPos) > 0.05f ? 1.15f : 1.0f;
}

bool USlimeCombatComponent::IsPlayerOnTurf() const
{
    return QueryTurfAlphaAt(GetOwnerFootLocation()) > 0.05f;
}

bool USlimeCombatComponent::CanStampVisualTurfBlob(const FSlimeFieldBlob& B) const
{
    if (!bTurfGridInitialized || B.bRecalling || B.AttachedTarget.IsValid() || B.AttachedTarget.IsStale() ||
        !B.bTurfGroundConfirmed ||
        FMath::Clamp(FMath::Max(0.f, B.Lifetime - B.Age) / 1.2f, 0.f, 1.f) <= 0.01f)
    {
        return false;
    }
    return SlimeTurfOverlayCoverage::ContainsBlob(B.Pos.X, B.Pos.Y, B.Pos.Z - 4.0, B.RadiusCm,
        TurfGridOrigin.X, TurfGridOrigin.Y, static_cast<double>(TurfGridCols) * TurfCellSizeCm,
        static_cast<double>(TurfGridRows) * TurfCellSizeCm, TurfFloorZ, TurfTexWidth, TurfTexHeight);
}

void USlimeCombatComponent::UpdateTurfRenderMask(float Dt, bool bLostCoverage, bool bAnyCellExpired)
{
    // Refresh immediately on changes in mask membership or position; otherwise retain 30 Hz animation.
    if (!bTurfGridInitialized) return;
    int32 EligibleCount = 0;
    bool bBlobVisualStateChanged = false;
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        const bool bEligible = CanStampVisualTurfBlob(B);
        if (bEligible) ++EligibleCount;
        bBlobVisualStateChanged |= bEligible != B.bVisualTurfStamped ||
            (bEligible && B.VisualTurfStampPosition != B.Pos);
    }
    bBlobVisualStateChanged |= EligibleCount != VisualTurfStampCount;
    const bool bHasGroundedBlobs = EligibleCount > 0;
    TurfUploadAccum += Dt;
    const bool bShouldSyncTex = bTurfStampedThisFrame || bBlobVisualStateChanged || bLostCoverage || bAnyCellExpired ||
        ((ActiveTurfCellCount > 0 || bHasGroundedBlobs) && TurfUploadAccum >= (1.f / 30.f));
    if (bShouldSyncTex)
    {
        TurfUploadAccum = 0.f;
        bTurfStampedThisFrame = false;
        bHasVisualBlobTurf = false;
        VisualTurfStampCount = 0;
        for (FSlimeFieldBlob& B : FieldBlobs) B.bVisualTurfStamped = false;
        if (ActiveTurfCellCount == 0 && !bHasGroundedBlobs)
        {
            FMemory::Memzero(TurfShapeField.GetData(), TurfShapeField.Num() * sizeof(float));
            FMemory::Memzero(TurfRenderBytes.GetData(), TurfRenderBytes.Num() * sizeof(uint8));
            bTurfTextureDirty = true;
        }
        else
        {
            bool bAnyByteChanged = bAnyCellExpired || bBlobVisualStateChanged;
            if (ActiveTurfCellCount == 0)
            {
                FMemory::Memzero(TurfRenderBytes.GetData(), TurfRenderBytes.Num() * sizeof(uint8));
                bAnyByteChanged = true;
            }
            else
            {
                for (int32 Row = 0; Row < TurfGridRows; ++Row)
                {
                    for (int32 Col = 0; Col < TurfGridCols; ++Col)
                    {
                        const FTurfCell& Cell = TurfCells[Row * TurfGridCols + Col];
                        const float RawAlpha = (Cell.Remaining > 0.f)
                            ? FMath::Clamp(Cell.Remaining / FMath::Max(0.1f, Cell.MaxDuration), 0.f, 1.f)
                            : 0.f;
                        // Do not leave a refill-looking patch after the HUD buff has ended.
                        const float VisAlpha = (RawAlpha > 0.05f)
                            ? FMath::Lerp(0.35f, 1.0f, (RawAlpha - 0.05f) / 0.95f)
                            : 0.f;
                        const int32 BaseX = Col * 4;
                        const int32 BaseY = Row * 4;
                        if (VisAlpha <= 0.f)
                        {
                            for (int32 Dy = 0; Dy < 4; ++Dy)
                            {
                                uint8* ByteRow = TurfRenderBytes.GetData() + (BaseY + Dy) * TurfTexWidth + BaseX;
                                for (int32 Dx = 0; Dx < 4; ++Dx)
                                {
                                    if (ByteRow[Dx] != 0)
                                    {
                                        ByteRow[Dx] = 0;
                                        bAnyByteChanged = true;
                                    }
                                }
                            }
                        }
                        else
                        {
                            for (int32 Dy = 0; Dy < 4; ++Dy)
                            {
                                const float* ShapeRow = TurfShapeField.GetData() + (BaseY + Dy) * TurfTexWidth + BaseX;
                                uint8* ByteRow = TurfRenderBytes.GetData() + (BaseY + Dy) * TurfTexWidth + BaseX;
                                for (int32 Dx = 0; Dx < 4; ++Dx)
                                {
                                    const uint8 NB = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(ShapeRow[Dx] * VisAlpha * 255.f), 0, 255));
                                    if (NB != ByteRow[Dx])
                                    {
                                        ByteRow[Dx] = NB;
                                        bAnyByteChanged = true;
                                    }
                                }
                            }
                        }
                    }
                }
            }

            // Visual-only overlay for grounded combat blobs (never modifies logical TurfCells buffs).
            if (bHasGroundedBlobs)
            {
                const float WorldW = static_cast<float>(TurfGridCols) * TurfCellSizeCm;
                const float WorldH = static_cast<float>(TurfGridRows) * TurfCellSizeCm;
                const float TexScaleX = static_cast<float>(TurfTexWidth) / WorldW;
                const float TexScaleY = static_cast<float>(TurfTexHeight) / WorldH;

                auto StampVisualByte = [&](const FVector& Pos, float RadCm, float PeakAlpha)
                {
                    const float Cx = static_cast<float>(Pos.X - TurfGridOrigin.X) * TexScaleX;
                    const float Cy = static_cast<float>(Pos.Y - TurfGridOrigin.Y) * TexScaleY;
                    const float Rx = RadCm * TexScaleX;
                    const float Ry = RadCm * TexScaleY;
                    const int32 X0 = FMath::Clamp(FMath::FloorToInt(Cx - Rx - 1.f), 0, TurfTexWidth - 1);
                    const int32 X1 = FMath::Clamp(FMath::CeilToInt(Cx + Rx + 1.f), 0, TurfTexWidth - 1);
                    const int32 Y0 = FMath::Clamp(FMath::FloorToInt(Cy - Ry - 1.f), 0, TurfTexHeight - 1);
                    const int32 Y1 = FMath::Clamp(FMath::CeilToInt(Cy + Ry + 1.f), 0, TurfTexHeight - 1);
                    const float InvRx = 1.f / FMath::Max(0.5f, Rx);
                    const float InvRy = 1.f / FMath::Max(0.5f, Ry);
                    for (int32 Y = Y0; Y <= Y1; ++Y)
                    {
                        const float Dy = (static_cast<float>(Y) + 0.5f - Cy) * InvRy;
                        const float Dy2 = Dy * Dy;
                        uint8* ByteRow = TurfRenderBytes.GetData() + Y * TurfTexWidth;
                        for (int32 X = X0; X <= X1; ++X)
                        {
                            const float Dx = (static_cast<float>(X) + 0.5f - Cx) * InvRx;
                            const float D2 = Dx * Dx + Dy2;
                            if (D2 >= 1.f) continue;
                            const float Falloff = FMath::Pow(1.f - D2, 1.28f) * PeakAlpha;
                            const uint8 NB = static_cast<uint8>(FMath::Clamp(FMath::RoundToInt(Falloff * 255.f), 0, 255));
                            if (NB > ByteRow[X])
                            {
                                ByteRow[X] = NB;
                            }
                        }
                    }
                };

                for (FSlimeFieldBlob& B : FieldBlobs)
                {
                    if (!CanStampVisualTurfBlob(B)) continue;
                    const float Spread = FMath::Lerp(0.65f, 1.0f, FMath::SmoothStep(0.f, 0.09f, B.Age));
                    const float Remaining = FMath::Max(0.f, B.Lifetime - B.Age);
                    const float Fade = FMath::Clamp(Remaining / 1.2f, 0.f, 1.f);
                    if (Fade <= 0.01f) continue;
                    const float VisAlpha = FMath::Lerp(0.35f, 1.0f, Fade);
                    const float EffRadius = B.RadiusCm * 2.55f * Spread;

                    StampVisualByte(B.Pos, EffRadius * 0.96f, VisAlpha);
                    B.bVisualTurfStamped = true;
                    B.VisualTurfStampPosition = B.Pos;
                    ++VisualTurfStampCount;
                    const uint32 Hash = HashCombine(GetTypeHash(FMath::RoundToInt(B.Pos.X * 0.25)), GetTypeHash(FMath::RoundToInt(B.Pos.Y * 0.25)));
                    for (int32 K = 0; K < 4; ++K)
                    {
                        const float Ang = (static_cast<float>((Hash + K * 97u) % 360u)) * (PI / 180.f);
                        const float Dist = EffRadius * (0.58f + 0.14f * static_cast<float>((Hash + K * 43u) % 10u) / 10.f);
                        const float DropR = EffRadius * (0.24f + 0.08f * static_cast<float>((Hash + K * 29u) % 10u) / 10.f);
                        StampVisualByte(B.Pos + FVector(FMath::Cos(Ang) * Dist, FMath::Sin(Ang) * Dist, 0.0), DropR, VisAlpha * 0.88f);
                    }
                }
                bHasVisualBlobTurf = VisualTurfStampCount > 0;
                bAnyByteChanged = true;
            }

            if (bAnyByteChanged)
            {
                bTurfTextureDirty = true;
            }
        }
    }
}

void USlimeCombatComponent::UpdateTurfGrid(float Dt)
{
    bool bHasGroundedBlobs = false;
    for (const FSlimeFieldBlob& B : FieldBlobs)
    {
        if (!B.bRecalling && !B.AttachedTarget.IsValid())
        {
            bHasGroundedBlobs = true;
            break;
        }
    }

    if (!bTurfGridInitialized && !bHasGroundedBlobs)
    {
        TurfDotAccum = 0.f;
        TurfHealAccum = 0.f;
        return;
    }

    if (ActiveTurfCellCount <= 0 && !bHasGroundedBlobs && !bHasVisualBlobTurf)
    {
        TurfDotAccum = 0.f;
        TurfHealAccum = 0.f;
        return;
    }

    EnsureTurfGridInitialized();

    int32 AliveCells = 0;
    bool bAnyCellExpired = false;
    bool bLostCoverage = false;
    if (ActiveTurfCellCount > 0)
    {
        for (int32 Row = 0; Row < TurfGridRows; ++Row)
        {
            for (int32 Col = 0; Col < TurfGridCols; ++Col)
            {
                FTurfCell& Cell = TurfCells[Row * TurfGridCols + Col];
                if (Cell.Remaining > 0.f)
                {
                    const float Cutoff = Cell.MaxDuration * 0.05f;
                    const bool bWasEffective = Cell.Remaining > Cutoff;
                    Cell.Remaining = FMath::Max(0.f, Cell.Remaining - Dt);
                    bLostCoverage |= bWasEffective && Cell.Remaining <= Cutoff;
                    if (Cell.Remaining > 0.f)
                    {
                        ++AliveCells;
                    }
                    else
                    {
                        Cell.MaxDuration = 0.f;
                        bAnyCellExpired = true;
                        // Clear expired cell's 4x4 static shape block immediately so dead zones never leave ghost shapes.
                        const int32 BaseX = Col * 4;
                        const int32 BaseY = Row * 4;
                        for (int32 Dy = 0; Dy < 4; ++Dy)
                        {
                            float* ShapeRow = TurfShapeField.GetData() + (BaseY + Dy) * TurfTexWidth + BaseX;
                            uint8* ByteRow = TurfRenderBytes.GetData() + (BaseY + Dy) * TurfTexWidth + BaseX;
                            for (int32 Dx = 0; Dx < 4; ++Dx)
                            {
                                ShapeRow[Dx] = 0.f;
                                ByteRow[Dx] = 0;
                            }
                        }
                    }
                }
            }
        }
    }
    ActiveTurfCellCount = AliveCells;

    UpdateTurfRenderMask(Dt, bLostCoverage, bAnyCellExpired);

    if (ActiveTurfCellCount <= 0)
    {
        TurfDotAccum = 0.f;
        TurfHealAccum = 0.f;
        return;
    }

    AZMPlayerCharacter* Player = Cast<AZMPlayerCharacter>(GetOwner());
    if (Player && !Player->IsDead() && IsPlayerOnTurf())
    {
        // Splatoon swim-to-refill rule: ink only regenerates on turf after pausing fire for 0.75s!
        if (InkRegenDelayRemaining <= 0.f)
        {
            InkSpentMass = FMath::Max(0.f, InkSpentMass - (BuildStats.bBal01V01Active ? .45f : .38f) * Dt);
        }
        TurfHealAccum += 2.5f * Dt;
        if (TurfHealAccum >= 1.0f)
        {
            const float HealNow = FMath::FloorToFloat(TurfHealAccum);
            TurfHealAccum -= HealNow;
            Player->HealPlayer(HealNow);
        }
    }

    if (ActiveTurfCellCount <= 0) return;

    TurfDotAccum += Dt;
    if (TurfDotAccum < 0.40f) return;
    TurfDotAccum -= 0.40f;

    UWorld* World = GetWorld();
    AZMRogueGameMode* GM = World ? World->GetAuthGameMode<AZMRogueGameMode>() : nullptr;
    if (!GM) return;

    // Balanced ~16 DPS base floor acid DoT at Room 1 (scales cleanly via Turf/Acid upgrades).
    const float BaseTurfTick = (6.5f + FMath::Max(0.f, BuildStats.SlideAcidDamagePerTick) * 0.45f + FMath::Max(0.f, BuildStats.CastFlatDamageBonus) * 0.35f)
        * FMath::Clamp(BuildStats.TurfDamageMultiplier, 0.5f, 4.0f);

    // O(1) per-enemy turf check across Crowd + Actor enemies (zero sweeps!).
    TArray<FZMCombatTarget> TurfTargets;
    for (int32 Idx : GM->Crowd.Indices())
    {
        const FZMCrawler& Mob = GM->Crowd.At(Idx);
        if (Mob.HP > 0.f && QueryTurfAlphaAt(Mob.Pos) > 0.05f)
        {
            TurfTargets.Add(GM->Crowd.Target(*GM, Idx));
        }
    }
    for (const TWeakObjectPtr<AZMRogueEnemy>& WeakE : GM->GetActiveEnemies())
    {
        if (AZMRogueEnemy* E = WeakE.Get(); IsValid(E) && E->GetCurrentHealth() > 0.f && QueryTurfAlphaAt(E->GetActorLocation()) > 0.05f)
        {
            TurfTargets.Add(FZMCombatTarget(E));
        }
    }

    for (const FZMCombatTarget& Target : TurfTargets)
    {
        if (!IsValidCombatTarget(Target)) continue;
        const bool bIsBoss = Cast<AZMRogueEnemy>(Target.Actor()) && Cast<AZMRogueEnemy>(Target.Actor())->IsBoss();
        const float Dmg = bIsBoss ? (BaseTurfTick * 1.25f) : BaseTurfTick;
        ApplyCombatDamage(Target, Dmg, FVector::ZeroVector, 0.f, Target.Position(), false, false, false, 0.f, 0.f, false, 0.25f, 0, 0, ZMBal02::Source::Turf);
    }
}

void USlimeCombatComponent::FireDashVolley(const FVector& AimDir)
{
    if (!GetOwner()) return;
    FVector Dir = AimDir.GetSafeNormal2D();
    if (Dir.IsNearlyZero()) Dir = GetOwner()->GetActorForwardVector().GetSafeNormal2D();

    const FVector Origin = GetOwnerBodyCenter() + Dir * 18.0;
    const float BaseYaw = static_cast<float>(Dir.Rotation().Yaw);
    const float Speed = BaseProjectileSpeed * FMath::Clamp(BuildStats.ProjectileSpeedMultiplier, 0.5f, 2.8f) * 1.15f;
    const float Range = BaseCastRangeCm * FMath::Clamp(BuildStats.ProjectileRangeMultiplier, 0.5f, 2.3f);
    const float ShotDmg = BuildStats.GetEffectiveCastDamage(LightCastDamage * 1.20f, false, 0);

    auto Batch = AllocateDerivedProjectiles(3, EDerivedSpawn::Immediate, 0.65f);
    if (Batch.IsEmpty()) return;
    for (int32 K = 0; K < Batch.Num(); ++K)
    {
        const float Offset = (K - (Batch.Num() - 1) * 0.5f) * 11.f;
        const FVector ShotDir = FRotator(0.f, BaseYaw + Offset, 0.f).Vector();
        FSlimeProjectile& P = Batch[K];
        P.Pos = Origin;
        P.Vel = ShotDir * Speed;
        P.TailDirection = ShotDir;
        P.RipplePhase = K * 2.4f;
        P.RadiusCm = 15.f;
        P.Mass = 0.f;
        P.Damage = ShotDmg;
        P.MaxRangeCm = Range;
        P.PierceLeft = FMath::Clamp(BuildStats.ProjectilePierceCount, 0, 6);
        P.BouncesLeft = FMath::Clamp(BuildStats.ProjectileBounces, 0, 5);
        P.bIsSplit = true;
    }
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::CastLight, 1.16f, 0.92f);
}

void USlimeCombatComponent::TriggerInkSplashImpact(const FVector& ImpactLoc, const FVector& ShotDir, float SplashDamage, FZMCombatTarget DirectTarget)
{
    PaintTurfCircle(ImpactLoc, 115.f, 8.0f);
    const float SplashR = 115.f * FMath::Clamp(BuildStats.TurfRadiusMultiplier, 0.6f, 2.4f);
    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        Vfx->ShowTurfImpact(ImpactLoc - TurfGridOrigin, ShotDir, SplashR);
    }
    UWorld* World = GetWorld();
    if (!World || SplashDamage <= 0.f) return;

    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeInkSplash), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    TArray<FZMCombatHit> Overlaps;
    TSet<FZMCombatTarget> Seen;
    if (OverlapCombat(World, Overlaps, ImpactLoc + FVector(0.0, 0.0, 22.0), ObjParams, SplashR, Params))
    {
        for (const FZMCombatHit& Ov : Overlaps)
        {
            if (Ov.Target == DirectTarget || !IsValidCombatTarget(Ov.Target) || Seen.Contains(Ov.Target)) continue;
            Seen.Add(Ov.Target);
            const FVector OutDir = (Ov.Target.Position() - ImpactLoc).GetSafeNormal2D();
            ApplyCombatDamage(Ov.Target, SplashDamage, OutDir, 140.f, Ov.Target.Position(), false, false, false, 0.f, 0.f, false, 0.55f, 0, 0, ZMBal02::Source::InkSplash);
        }
    }
}

bool USlimeCombatComponent::ExecuteInkSplatterShot(const FVector& Dir, int32 Step, bool bHeavy)
{
    const float VolScale = FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
    const float Speed = BaseProjectileSpeed * FMath::Clamp(BuildStats.ProjectileSpeedMultiplier, 0.5f, 2.8f) * (bHeavy ? 0.88f : 0.96f);
    const float Range = (bHeavy ? HeavyCastRangeCm : BaseCastRangeCm) * FMath::Clamp(BuildStats.ProjectileRangeMultiplier, 0.5f, 2.3f) * 1.05f;
    const float BaseRadius = (bHeavy ? 27.f : 21.f) * (0.85f + 0.22f * VolScale);
    const int32 Count = BuildStats.GetShotCountForStep(bHeavy);
    const float BaseYaw = static_cast<float>(Dir.Rotation().Yaw);
    const float SpreadDeg = Count > 1 ? FMath::Min(FMath::Clamp(BuildStats.SplitFanAngleDeg, 8.f, 60.f), static_cast<float>(Count - 1) * 7.5f) : 0.f;
    const FVector Origin = GetOwnerBodyCenter() + Dir * (12.0 * static_cast<double>(VolScale));
    const uint32 CurrentVolley = ++VolleyCounter;

    // Permanently spend non-recallable active mass into InkSpentMass (visibly shrinks body over 6-7 shots;
    // pauses turf regeneration for 0.75s just like Splatoon shooting vs ink-swim!).
    const float SpendAmt = (BuildStats.bBal01V01Active ? (bHeavy ? .09f : .065f) : (bHeavy ? .115f : .085f)) * FMath::Clamp(BuildStats.MassCostMultiplier, 0.25f, 2.8f);
    const USlimeVolumeComponent* Body = GetVolumeComponent();
    const float BaseVol = Body ? Body->GetBaseVolume() : 1.f;
    InkSpentMass = FMath::Clamp(InkSpentMass + SpendAmt, 0.f, FMath::Max(0.f, BaseVol - InkReserveFloorVolume));
    InkRegenDelayRemaining = 0.75f;

    for (int32 K = 0; K < Count; ++K)
    {
        float Yaw = BaseYaw;
        if (Count > 1) Yaw = BaseYaw - SpreadDeg * 0.5f + (SpreadDeg * static_cast<float>(K)) / static_cast<float>(Count - 1);
        const FVector ShotDir = FRotator(0.f, Yaw, 0.f).Vector();
        const float RawShotBase = (bHeavy ? HeavyCastDamage : LightCastDamage) * (BuildStats.bBal01V01Active ? 1.32f : 1.15f * (Count > 1 ? .80f : 1.f));

        FSlimeProjectile P;
        P.Pos = Origin;
        P.Vel = ShotDir * Speed;
        P.TailDirection = ShotDir;
        P.RipplePhase = K * 2.1f;
        P.RadiusCm = Count > 1 ? BaseRadius * 0.88f : BaseRadius;
        P.Mass = 0.f; // Non-recallable!
        P.Damage = BuildStats.GetEffectiveCastDamage(RawShotBase, bHeavy, 0) * (BuildStats.bBal01V01Active ? ZMBal01::SplitScale(Count) : 1.f);
        P.MaxRangeCm = Range;
        P.BouncesLeft = FMath::Clamp(BuildStats.ProjectileBounces, 0, 5);
        P.PierceLeft = FMath::Clamp(BuildStats.ProjectilePierceCount, 0, 6);
        P.WallBouncesLeft = FMath::Clamp(BuildStats.WallBounces, 0, 4);
        P.VolleyId = CurrentVolley;
        P.bIsHeavy = bHeavy;
        P.bIsSplit = (Count > 1);
        P.bIsInkShot = true;
        P.bTetherAlive = false;
        Projectiles.Add(MoveTemp(P));
    }

    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        Vfx->SpawnImpactSplash(GetOwnerFootLocation() + Dir * 26.0, Dir, bHeavy ? 110.f : 80.f, bHeavy ? 9 : 5, false,
            FLinearColor(0.06f, 0.92f, 0.72f, 1.f), FLinearColor(0.52f, 1.00f, 0.78f, 1.f));
    }

    NextComboStep = (Step + 1) % 3;
    ComboResetRemaining = ComboResetSeconds;
    const float BaseCd = (bHeavy ? HeavyCastCooldownSeconds : LightCastCooldownSeconds) * (BuildStats.bBal01V01Active ? 1.15f : 1.28f);
    const float Interval = BaseCd / (BuildStats.GetEffectiveFireRateMultiplier() * GetHuntFrenzyAttackSpeedMultiplier());
    CastCooldownRemaining = FMath::Max(Interval * 0.5f, CastCooldownRemaining + Interval);

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->Lab.bActive)
        GM->Lab.RecordCast(GetWorld()->GetTimeSeconds(), Count);
#endif
    Bal02Cast(ZMBal02::Source::InkShot,Count);
    OnCastFired.Broadcast(Origin, Dir, Step);
    UZMCombatAudioSubsystem::Play(GetWorld(), bHeavy ? EZMCombatSfx::CastHeavy : EZMCombatSfx::CastLight, bHeavy ? 0.86f : 0.92f, 1.02f);
    SyncMassAndVisuals();
    return true;
}

bool USlimeCombatComponent::ExecuteInkSiphonWhip(const FVector& Dir)
{
    UWorld* World = GetWorld();
    if (!World || !GetOwner()) return false;

    const FVector FootPos = GetOwnerFootLocation();
    constexpr float LowInkRadiusCm = 240.f;
    constexpr float LowInkHalfAngleDeg = 55.f;
    const float Radius = LowInkRadiusCm;
    const float HalfAngleCos = FMath::Cos(FMath::DegreesToRadians(LowInkHalfAngleDeg));
    const float Dmg = BuildStats.GetEffectiveCastDamage(LightCastDamage * 0.95f, false, 0);

    // Zero-cost emergency paint + siphon so InkSplatter can NEVER soft-lock when enemies step off turf.
    PaintTurfCircle(FootPos + Dir * 65.0, 95.f, 7.0f);
    InkSpentMass = FMath::Max(0.f, InkSpentMass - 0.04f);

    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeInkSiphon), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    TArray<FZMCombatHit> Overlaps;
    TSet<FZMCombatTarget> Seen;
    TArray<FVector, TInlineAllocator<8>> HitPositions;
    if (OverlapCombat(World, Overlaps, FootPos + FVector(0.0, 0.0, 26.0), ObjParams, Radius, Params))
    {
        for (const FZMCombatHit& Ov : Overlaps)
        {
            if (!IsValidCombatTarget(Ov.Target) || Seen.Contains(Ov.Target)) continue;
            const FVector TargetPos = Ov.Target.Position();
            const FVector ToTarget = (TargetPos - FootPos).GetSafeNormal2D();
            if (FVector::DotProduct(ToTarget, Dir) < HalfAngleCos && FVector::DistSquared2D(TargetPos, FootPos) > FMath::Square(75.0)) continue;
            Seen.Add(Ov.Target);
            if (HitPositions.Num() < 8) HitPositions.Add(TargetPos);
            ApplyCombatDamage(Ov.Target, Dmg, ToTarget, 220.f, TargetPos, false, false, false, 0.f, 0.f, false, 1.f, 0, 0, ZMBal02::Source::InkWhip);
            InkSpentMass = FMath::Max(0.f, InkSpentMass - 0.08f);
        }
    }

    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        if (Vfx->UseWhip3c())
        {
            Vfx->SpawnWhipCleaveVisual(FootPos, Dir, LowInkRadiusCm, LowInkHalfAngleDeg,
                FLinearColor(0.15f, 0.84f, 0.72f, 1.f), FLinearColor(0.82f, 1.00f, 0.94f, 1.f), 1.f, !HitPositions.IsEmpty());
            if (!HitPositions.IsEmpty()) Vfx->SpawnWhipHitSplashes(HitPositions, FootPos);
        }
        else
        {
            Vfx->SpawnWhipCleaveVisual(FootPos, Dir, Radius * 0.85f, 52.f,
                FLinearColor(0.06f, 0.92f, 0.72f, 1.f), FLinearColor(0.52f, 1.00f, 0.78f, 1.f), 1.f, true);
        }
    }

    CastCooldownRemaining = (LightCastCooldownSeconds * 1.15f) / BuildStats.GetEffectiveFireRateMultiplier();
    Bal02Cast(ZMBal02::Source::InkWhip,0);
    OnCastFired.Broadcast(GetOwnerBodyCenter(), Dir, 0);
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::RecallStart, 1.15f, 0.92f);
    SyncMassAndVisuals();
    return true;
}

bool USlimeCombatComponent::MeetsBal02PreChompLimit(FZMCombatTarget Target) const
{
    if (const auto* Mob=Target.Resolve())
        return ZMBal02Tune::WithinPreChompCap(Mob->HP,Mob->MaxHP,BuildStats.DevourHealthPctBonus);
    const auto* Enemy=Cast<AZMRogueEnemy>(Target.Actor());
    return IsValid(Enemy) && !Enemy->IsBoss()
        && ZMBal02Tune::WithinPreChompCap(Enemy->GetCurrentHealth(),Enemy->GetMaxHealth(),BuildStats.DevourHealthPctBonus);
}

bool USlimeCombatComponent::ExecuteMawWhipCleave(const FVector& Dir, int32 Step, bool bHeavy)
{
    UWorld* World = GetWorld();
    AZMPlayerCharacter* Player = Cast<AZMPlayerCharacter>(GetOwner());
    if (!World || !Player) return false;

    const FVector FootPos = GetOwnerFootLocation();
    const float VolScale = FMath::Pow(GetActiveVolumeSafe(), 1.f / 3.f);
    const float FrenzyRange = GetFrenzyRangeMultiplier();
    const float BaseRadius = bHeavy ? 275.f : (Step == 1 ? 245.f : 230.f);
    const float CleaveRadius = BaseRadius * (0.85f + 0.24f * VolScale) * FrenzyRange;
    // Step 0: 135 deg step-in left whip; Step 1: 145 deg gather backhand; Step 2: 360 deg Giant Maw Chomp Finisher!
    const bool bChompFinisher = bHeavy;
    const auto* TuneGM = bChompFinisher ? Bal02GM() : nullptr;
    const bool bTuneChomp = TuneGM && BuildStats.AttackForm==ESlimeAttackForm::MawDevour
        && TuneGM->IsBal02TuneActiveForRoom(TuneGM->GetCurrentRoom());
    const float HalfAngleDeg = bChompFinisher ? 180.f : (Step == 1 ? 72.5f : 67.5f);
    const float HalfAngleCos = bChompFinisher ? -1.1f : FMath::Cos(FMath::DegreesToRadians(HalfAngleDeg));
    const float StepDmgScale = BuildStats.bBal01V01Active ? (bChompFinisher ? 1.80f : (Step==1 ? 1.22f : 1.10f)) : (bChompFinisher ? 2.10f : (Step == 1 ? 1.35f : 1.20f));
    const float RawBase = (bChompFinisher ? HeavyCastDamage : LightCastDamage) * StepDmgScale;
    const float Dmg = BuildStats.GetEffectiveCastDamage(RawBase, bChompFinisher, 0) * (1.f + FMath::Max(0.f, BuildStats.LungeDamageBonusPct) * (BuildStats.bBal01V01Active ? .35f : .65f));

    // Tactile step-in lunge momentum on melee strikes (strongest on Step 0 & Step 2 Chomp).
    if (UCharacterMovementComponent* Move = Player->GetCharacterMovement(); Move && Move->IsMovingOnGround())
    {
        const float StepImpulse = bChompFinisher ? 340.f : (Step == 0 ? 260.f : 190.f);
        Move->Velocity.X += Dir.X * StepImpulse;
        Move->Velocity.Y += Dir.Y * StepImpulse;
    }

    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeMawCleave), false, Player);
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    TArray<FZMCombatHit> Overlaps;
    TSet<FZMCombatTarget> Seen;
    TArray<FVector, TInlineAllocator<8>> HitPositions;
    bool bDevouredAnyInChomp = false;
    bool bHitAny = false;
    if (OverlapCombat(World, Overlaps, FootPos + FVector(0.0, 0.0, 28.0), ObjParams, CleaveRadius, Params))
    {
        for (const FZMCombatHit& Ov : Overlaps)
        {
            const FZMCombatTarget Target = Ov.Target;
            if (!IsValidCombatTarget(Target) || Seen.Contains(Target)) continue;
            const FVector TargetPos = Target.Position();
            const FVector ToTarget = (TargetPos - FootPos).GetSafeNormal2D();
            if (!bChompFinisher && FVector::DotProduct(ToTarget, Dir) < HalfAngleCos && FVector::DistSquared2D(TargetPos, FootPos) > FMath::Square(80.0)) continue;
            Seen.Add(Target);
            bHitAny = true;

            const bool bIsBoss = Cast<AZMRogueEnemy>(Target.Actor()) && Cast<AZMRogueEnemy>(Target.Actor())->IsBoss();
            // Step 2 Giant Maw Chomp: immediately devours below-threshold non-Boss enemies on impact!
            if (bChompFinisher && !bIsBoss && CanDevourRef(Target, 0.35f)
                && (!bTuneChomp || MeetsBal02PreChompLimit(Target)))
            {
                const FVector Loc = TargetPos;
                const float RawVol = ConsumeObserved(Target,Player,ZMBal02::Source::ChompPreEat);
                GainNutritionImpl(RawVol,false,bTuneChomp);
                HandleProcOnDevour(Loc);
                Player->HealPlayer(5.f + BuildStats.DevourHealBonus * 0.4f);
                if (BuildStats.DevourShockwaveRadiusCm > 1.f) TriggerDevourShockwave(Loc, 0.85f);
                bDevouredAnyInChomp = true;
                continue;
            }

            // Step 0 & Step 1 gather enemies inward so Step 2 Chomp swallows the pack!
            const bool bGather = (Step == 1) || CanDevourRef(Target, 0.25f);
            const FVector ImpulseDir = bGather ? -ToTarget : ToTarget;
            const float ImpulseSpeed = bGather ? 320.f : (bChompFinisher ? 440.f : 190.f);
            ApplyCombatDamage(Target, Dmg, ImpulseDir, ImpulseSpeed, TargetPos, bChompFinisher, false, false, bChompFinisher ? 0.18f : 0.f, 0.f, false, bChompFinisher ? 1.0f : 0.85f, 0, 0, bChompFinisher ? ZMBal02::Source::ChompStrike : ZMBal02::Source::MawStrike);

            // If Step 2 Chomp damage just dropped a non-Boss enemy below devour threshold, snap-devour them!
            if (bChompFinisher && !bIsBoss && IsValidCombatTarget(Target) && CanDevourRef(Target, 0.35f))
            {
                const FVector Loc = Target.Position();
                const float RawVol = ConsumeObserved(Target,Player,ZMBal02::Source::ChompPostEat);
                GainNutritionImpl(RawVol,false,bTuneChomp);
                HandleProcOnDevour(Loc);
                Player->HealPlayer(5.f + BuildStats.DevourHealBonus * 0.4f);
                if (BuildStats.DevourShockwaveRadiusCm > 1.f) TriggerDevourShockwave(Loc, 0.85f);
                bDevouredAnyInChomp = true;
            }
            else if (HitPositions.Num() < 8)
            {
                HitPositions.Add(TargetPos);
            }
        }
    }

    if (BuildStats.WhipWaveStacks > 0)
    {
        FireForwardWhipWaves(Dir, 1 + 2 * BuildStats.WhipWaveStacks, 20.f + 12.f * static_cast<float>(BuildStats.WhipWaveStacks));
    }

    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        const bool bUse3c = Vfx->UseWhip3c();
        const FLinearColor Gel = bUse3c ? FLinearColor(0.18f, 0.85f, 0.68f, 1.f) : FLinearColor(0.96f, 0.24f, 0.14f, 1.f);
        const FLinearColor Core = bUse3c ? FLinearColor(0.98f, 0.78f, 0.30f, 1.f) : FLinearColor(1.00f, 0.64f, 0.20f, 1.f);
        const float SweepSign = bChompFinisher ? 0.f : (Step == 1 ? -1.f : 1.f);
        Vfx->SpawnWhipCleaveVisual(FootPos, Dir, CleaveRadius, bChompFinisher ? 180.f : HalfAngleDeg, Gel, Core, SweepSign,
            bUse3c ? (bHitAny || bDevouredAnyInChomp) : true);
        if (bUse3c && !HitPositions.IsEmpty())
        {
            Vfx->SpawnWhipHitSplashes(HitPositions, FootPos);
        }
    }
    if (bChompFinisher && (bHitAny || bDevouredAnyInChomp))
    {
        Player->TriggerHitstop(bDevouredAnyInChomp ? 0.036f : 0.024f);
        Player->AddCameraPunch(Dir * 16.0 + FVector(0.0, 0.0, -8.0));
    }

    NextComboStep = (Step + 1) % 3;
    ComboResetRemaining = ComboResetSeconds;
    const float StepCdMult = bChompFinisher ? 1.15f : (Step == 1 ? 0.88f : 1.00f);
    const float BaseCd = (bChompFinisher ? HeavyCastCooldownSeconds : LightCastCooldownSeconds) * StepCdMult;
    const float Interval = BaseCd / (BuildStats.GetEffectiveFireRateMultiplier() * GetFrenzyAttackSpeedMultiplier() * GetHuntFrenzyAttackSpeedMultiplier());
    CastCooldownRemaining = FMath::Max(Interval * 0.45f, CastCooldownRemaining + Interval);

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (auto* GM = World->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->Lab.bActive)
        GM->Lab.RecordCast(World->GetTimeSeconds(), 1);
#endif
    Bal02Cast(bChompFinisher ? ZMBal02::Source::ChompStrike : ZMBal02::Source::MawStrike,0);
    OnCastFired.Broadcast(GetOwnerBodyCenter(), Dir, Step);
    if (bDevouredAnyInChomp)
    {
        UZMCombatAudioSubsystem::Play(World, EZMCombatSfx::Devour, 1.04f, 1.0f);
    }
    UZMCombatAudioSubsystem::Play(World, bChompFinisher ? EZMCombatSfx::LungeSlam : EZMCombatSfx::CastHeavy, bChompFinisher ? 0.90f : (Step == 1 ? 1.16f : 1.04f), 0.96f);
    SyncMassAndVisuals();
    return true;
}

// ============================================================================
// V0.20.1 Stage 2 + V0.20.3~V0.20.5 Hardened Proc-Chain & Cross-Synergy Items
// ============================================================================

void USlimeCombatComponent::TryTriggerRangedWhipDefense(const FVector& AimDir)
{
    UWorld* World = GetWorld();
    if (!World || !GetOwner() || BuildStats.WhipWaveStacks <= 0 || WhipDefenseIcd > 0.f) return;

    const FVector FootPos = GetOwnerFootLocation();
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeWhipDef), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    TArray<FZMCombatHit> Overlaps;
    if (!OverlapCombat(World, Overlaps, FootPos + FVector(0.0, 0.0, 26.0), ObjParams, 175.f, Params)) return;

    TSet<FZMCombatTarget> Seen;
    for (const FZMCombatHit& Ov : Overlaps)
    {
        if (IsValidCombatTarget(Ov.Target)) Seen.Add(Ov.Target);
    }
    if (Seen.IsEmpty()) return;

    WhipDefenseIcd = 1.6f;
    const float PulseDmg = 14.f + 8.f * static_cast<float>(BuildStats.WhipWaveStacks);
    for (const FZMCombatTarget& T : Seen)
    {
        const FVector OutDir = (T.Position() - FootPos).GetSafeNormal2D();
        ApplyCombatDamage(T, PulseDmg, OutDir.IsNearlyZero() ? AimDir : OutDir, 420.f, T.Position(),
            false, false, false, 0.14f, 0.f, true, 0.45f, ProcFlag_WhipWave, 1);
    }
    ++TotalProcTriggerCount;
    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        Vfx->SpawnShockRing(FootPos, 185.f, FLinearColor(0.98f, 0.44f, 0.22f, 1.f), 0.24f);
    }
    UZMCombatAudioSubsystem::Play(World, EZMCombatSfx::WaveBlade, 1.15f, 0.85f);
}

void USlimeCombatComponent::HandleProcOnHit(FZMCombatTarget Target, const FVector& HitLoc, float AppliedDamage,
    bool bWasRolledCrit, float ProcCoeff, uint32 ProcMask, int32 ProcDepth)
{
    UWorld* World = GetWorld();
    if (!World || !GetOwner() || ProcCoeff <= 0.f || ProcDepth > MaxProcChainDepth) return;

    const auto RollProc = [this]()
    {
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        if (auto* GM = GetWorld()->GetAuthGameMode<AZMRogueGameMode>(); GM && GM->Lab.bActive)
            return GM->Lab.CritRng.FRand();
#endif
        return FMath::FRand();
    };

    // #10 CritDash: Only TRUE rolled crits refund Shift Dash recharge time.
    if (bWasRolledCrit && BuildStats.CritDashStacks > 0)
    {
        if (AZMPlayerCharacter* PlayerChar = Cast<AZMPlayerCharacter>(GetOwner()))
        {
            PlayerChar->AdvanceDashRecharge(0.18f * static_cast<float>(BuildStats.CritDashStacks));
            ++TotalProcTriggerCount;
        }
    }

    // #1 ArcGel (Ukulele): Chain corrosive lightning to nearby enemies (bounded by ProcMask + MaxProcChainDepth).
    if (BuildStats.ArcGelStacks > 0 && !(ProcMask & ProcFlag_ArcGel) && ProcDepth < MaxProcChainDepth)
    {
        const float Chance = FMath::Clamp(0.28f * ProcCoeff, 0.04f, 0.90f);
        if (RollProc() < Chance)
        {
            const int32 MaxJumps = 1 + 2 * BuildStats.ArcGelStacks;
            const float ArcDmg = FMath::Max(6.f, AppliedDamage * (0.48f + 0.14f * static_cast<float>(BuildStats.ArcGelStacks)));
            TArray<FZMCombatHit> Overlaps;
            FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeArcGel), false, GetOwner());
            FCollisionObjectQueryParams ObjParams;
            ObjParams.AddObjectTypesToQuery(ECC_Pawn);
            ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
            if (OverlapCombat(World, Overlaps, HitLoc, ObjParams, 360.f, Params))
            {
                TArray<FZMCombatTarget> Candidates;
                TSet<FZMCombatTarget> Seen;
                Seen.Add(Target);
                for (const FZMCombatHit& Ov : Overlaps)
                {
                    if (!IsValidCombatTarget(Ov.Target) || Seen.Contains(Ov.Target)) continue;
                    Seen.Add(Ov.Target);
                    Candidates.Add(Ov.Target);
                }
                Candidates.Sort([&HitLoc](const FZMCombatTarget& A, const FZMCombatTarget& B)
                {
                    return FVector::DistSquared2D(HitLoc, A.Position()) < FVector::DistSquared2D(HitLoc, B.Position());
                });

                FVector PrevPos = HitLoc;
                int32 Jumped = 0;
                for (const FZMCombatTarget& Next : Candidates)
                {
                    if (Jumped >= MaxJumps) break;
                    if (!IsValidCombatTarget(Next)) continue;
                    const FVector NextPos = Next.Position();
                    if (FrameProcVfxBudget > 0)
                    {
                        --FrameProcVfxBudget;
                        if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                        {
                            Vfx->SpawnArcBolt(PrevPos, NextPos, 0.16f);
                        }
                    }
                    const FVector Dir = (NextPos - PrevPos).GetSafeNormal2D();
                    ApplyCombatDamage(Next, ArcDmg, Dir, 90.f, NextPos, false, false, false, 0.f, 0.f, true,
                        ProcCoeff * 0.30f, ProcMask | ProcFlag_ArcGel, ProcDepth + 1);
                    PrevPos = NextPos;
                    ++Jumped;
                }
                if (Jumped > 0)
                {
                    ++TotalProcTriggerCount;
                    UZMCombatAudioSubsystem::Play(World, EZMCombatSfx::WaveBlade, 1.38f, 0.72f);
                }
            }
        }
    }

    // #3 PrismShrapnel: True rolled crit launches piercing crystal needles radially (strictly writes ProcFlag_PrismShrapnel + depth + global budget).
    if (bWasRolledCrit && BuildStats.PrismShrapnelStacks > 0 && !(ProcMask & ProcFlag_PrismShrapnel) && ProcDepth < MaxProcChainDepth)
    {
        const int32 NeedleCount = FMath::Min(9, 1 + 2 * BuildStats.PrismShrapnelStacks);
        const float NeedleDmg = 14.f + 7.f * static_cast<float>(BuildStats.PrismShrapnelStacks);
        SpawnSecondaryShards(HitLoc, NeedleCount, NeedleDmg, true, Target,
            ProcMask | ProcFlag_PrismShrapnel, 0.25f, ProcDepth + 1, 2);
        ++TotalProcTriggerCount;
    }

    // #6 InkDetonator: Hitting an enemy standing on Slime Turf detonates ink AoE (O(1) per-target 0.55s ICD on Crowd/Enemy, never resets at 96!).
    if (BuildStats.InkDetonatorStacks > 0 && !(ProcMask & ProcFlag_InkDetonator) && ProcDepth < MaxProcChainDepth && QueryTurfAlphaAt(HitLoc) > 0.05f)
    {
        const float Now = World->GetTimeSeconds();
        float* ReadyTimePtr = nullptr;
        if (FZMCrawler* Mob = Target.Resolve())
        {
            ReadyTimePtr = &Mob->InkDetonateReadyTime;
        }
        else if (AZMRogueEnemy* Enemy = Cast<AZMRogueEnemy>(Target.Actor()))
        {
            ReadyTimePtr = &Enemy->InkDetonateReadyTime;
        }
        else
        {
            if (InkDetonateNextTime.Num() > 64)
            {
                for (auto It = InkDetonateNextTime.CreateIterator(); It; ++It)
                {
                    if (!It.Key().IsValid() || It.Value() <= Now)
                    {
                        It.RemoveCurrent();
                    }
                }
            }
            ReadyTimePtr = &InkDetonateNextTime.FindOrAdd(Target);
        }

        if (ReadyTimePtr && Now >= *ReadyTimePtr)
        {
            *ReadyTimePtr = Now + 0.55f;
            ++TotalInkDetonations;
            PaintTurfCircle(HitLoc, 115.f, 7.0f);
            const float DetDmg = 22.f + 16.f * static_cast<float>(BuildStats.InkDetonatorStacks);
            TArray<FZMCombatHit> Overlaps;
            FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeInkDet), false, GetOwner());
            FCollisionObjectQueryParams ObjParams;
            ObjParams.AddObjectTypesToQuery(ECC_Pawn);
            ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
            TSet<FZMCombatTarget> HitSet;
            if (OverlapCombat(World, Overlaps, HitLoc + FVector(0, 0, 24), ObjParams, 155.f, Params))
            {
                for (const FZMCombatHit& Ov : Overlaps)
                {
                    if (!IsValidCombatTarget(Ov.Target) || HitSet.Contains(Ov.Target)) continue;
                    HitSet.Add(Ov.Target);
                    const FVector OutDir = (Ov.Target.Position() - HitLoc).GetSafeNormal2D();
                    ApplyCombatDamage(Ov.Target, DetDmg, OutDir, 220.f, Ov.Target.Position(), true, false, false, 0.f, 0.f, true,
                        0.40f, ProcMask | ProcFlag_InkDetonator, ProcDepth + 1);
                }
            }
            ++TotalProcTriggerCount;
            if (FrameProcVfxBudget > 0)
            {
                --FrameProcVfxBudget;
                if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
                {
                    Vfx->SpawnShockRing(HitLoc, 165.f, FLinearColor(0.08f, 0.98f, 0.82f, 1.f), 0.26f);
                    Vfx->SpawnImpactSplash(HitLoc, FVector::ForwardVector, 155.f, 8, true,
                        FLinearColor(0.06f, 0.94f, 0.78f, 1.f), FLinearColor(0.65f, 1.0f, 0.88f, 1.f));
                }
            }
            UZMCombatAudioSubsystem::Play(World, EZMCombatSfx::LungeSlam, 1.24f, 0.75f);
        }
    }
}

void USlimeCombatComponent::HandleProcOnKill(FZMCombatTarget KilledTarget, const FVector& KillLoc, uint32 ProcMask, int32 ProcDepth)
{
    UWorld* World = GetWorld();
    if (!World || !GetOwner()) return;
    ++TotalKillProcsDispatched;

    // #11 FrenzyKill: Stack temporary Hunting Frenzy move + fire speed!
    if (BuildStats.FrenzyKillStacks > 0)
    {
        HuntFrenzyStacks = FMath::Clamp(HuntFrenzyStacks + 1, 1, 5);
        HuntFrenzyRemaining = 3.2f;
        ++TotalProcTriggerCount;
    }

    // #2 SporePop (Will-o'-the-Wisp): Kill triggers toxic spore explosion + small turf patch.
    if (BuildStats.SporePopStacks > 0 && !(ProcMask & ProcFlag_SporePop) && ProcDepth < MaxProcChainDepth)
    {
        const float NovaR = 185.f + 40.f * static_cast<float>(BuildStats.SporePopStacks);
        const float NovaDmg = 28.f + 18.f * static_cast<float>(BuildStats.SporePopStacks);
        PaintTurfCircle(KillLoc, 85.f, 6.0f);

        TArray<FZMCombatHit> Overlaps;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeSporePop), false, GetOwner());
        FCollisionObjectQueryParams ObjParams;
        ObjParams.AddObjectTypesToQuery(ECC_Pawn);
        ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
        TSet<FZMCombatTarget> Seen;
        if (OverlapCombat(World, Overlaps, KillLoc + FVector(0, 0, 24), ObjParams, NovaR, Params))
        {
            for (const FZMCombatHit& Ov : Overlaps)
            {
                if (Ov.Target == KilledTarget || !IsValidCombatTarget(Ov.Target) || Seen.Contains(Ov.Target)) continue;
                Seen.Add(Ov.Target);
                const FVector OutDir = (Ov.Target.Position() - KillLoc).GetSafeNormal2D();
                ApplyCombatDamage(Ov.Target, NovaDmg, OutDir, 240.f, Ov.Target.Position(), false, false, false, 0.f, 0.f, true,
                    0.50f, ProcMask | ProcFlag_SporePop, ProcDepth + 1);
            }
        }
        ++TotalProcTriggerCount;
        if (FrameProcVfxBudget > 0)
        {
            --FrameProcVfxBudget;
            if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
            {
                Vfx->SpawnShockRing(KillLoc, NovaR, FLinearColor(0.36f, 1.0f, 0.28f, 1.f), 0.30f);
                Vfx->SpawnImpactSplash(KillLoc, FVector::ForwardVector, NovaR, 10, true,
                    FLinearColor(0.32f, 0.96f, 0.24f, 1.f), FLinearColor(0.84f, 1.0f, 0.36f, 1.f));
            }
        }
        UZMCombatAudioSubsystem::Play(World, EZMCombatSfx::LungeSlam, 1.18f, 0.72f);
    }

    // #4 PlagueCoat: Kill spreads corrosive burn to nearby enemies.
    if (BuildStats.PlagueCoatStacks > 0 && !(ProcMask & ProcFlag_PlagueCoat) && ProcDepth < MaxProcChainDepth)
    {
        const int32 MaxSpread = 1 + BuildStats.PlagueCoatStacks;
        const float BurnDps = 16.f + 8.f * static_cast<float>(BuildStats.PlagueCoatStacks);
        TArray<FZMCombatHit> Overlaps;
        FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimePlague), false, GetOwner());
        FCollisionObjectQueryParams ObjParams;
        ObjParams.AddObjectTypesToQuery(ECC_Pawn);
        ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
        if (OverlapCombat(World, Overlaps, KillLoc, ObjParams, 260.f, Params))
        {
            TSet<FZMCombatTarget> Seen;
            int32 Spread = 0;
            for (const FZMCombatHit& Ov : Overlaps)
            {
                if (Spread >= MaxSpread) break;
                if (Ov.Target == KilledTarget || !IsValidCombatTarget(Ov.Target) || Seen.Contains(Ov.Target)) continue;
                Seen.Add(Ov.Target);
                ApplyCombatDamage(Ov.Target, 8.f + 4.f * static_cast<float>(BuildStats.PlagueCoatStacks),
                    FVector::ZeroVector, 0.f, Ov.Target.Position(), false, false, false, 0.f, BurnDps, true,
                    0.f, ProcMask | ProcFlag_PlagueCoat, ProcDepth + 1);
                ++Spread;
            }
            if (Spread > 0) ++TotalProcTriggerCount;
        }
    }
}

void USlimeCombatComponent::HandleProcOnDevour(const FVector& DevourLoc)
{
    TriggerDevourFrenzy();
    HandleProcOnKill(FZMCombatTarget(), DevourLoc, 0, 0);
    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent(); Vfx && Vfx->UseWhip3c())
    {
        Vfx->SpawnDevourAbsorption(DevourLoc);
    }

    // #8 TurfGlutton: Devouring paints a big fresh Ink Turf patch & restores Ink mass.
    if (BuildStats.TurfGluttonStacks > 0)
    {
        PaintTurfCircle(DevourLoc, 150.f + 25.f * static_cast<float>(BuildStats.TurfGluttonStacks), 8.0f);
        InkSpentMass = FMath::Max(0.f, InkSpentMass - 0.25f);
        ++TotalProcTriggerCount;
    }

    // #5 MawBarrage: Devouring launches homing/spread acid bolts at nearby enemies (bounded by global derived budget)!
    if (BuildStats.MawBarrageStacks > 0)
    {
        const int32 BoltCount = FMath::Min(12, 4 + 2 * BuildStats.MawBarrageStacks);
        const float BoltDmg = BuildStats.GetEffectiveCastDamage(LightCastDamage * (1.10f + 0.20f * static_cast<float>(BuildStats.MawBarrageStacks)), false, 0);
        SpawnSecondaryShards(DevourLoc + FVector(0.0, 0.0, 24.0), BoltCount, BoltDmg, true, FZMCombatTarget(),
            ProcFlag_MawBarrage, 0.35f, 1, FMath::Clamp(BuildStats.ProjectilePierceCount, 0, 4));
        ++TotalProcTriggerCount;
    }
}

void USlimeCombatComponent::TriggerDashNova(const FVector& Center)
{
    UWorld* World = GetWorld();
    if (!World || !GetOwner() || BuildStats.DashNovaStacks <= 0) return;

    const float NovaR = 190.f + 25.f * static_cast<float>(BuildStats.DashNovaStacks - 1);
    const float NovaDmg = 26.f + 16.f * static_cast<float>(BuildStats.DashNovaStacks);
    PaintTurfCircle(Center, 105.f, 7.0f);

    TArray<FZMCombatHit> Overlaps;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SlimeDashNova), false, GetOwner());
    FCollisionObjectQueryParams ObjParams;
    ObjParams.AddObjectTypesToQuery(ECC_Pawn);
    ObjParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    TSet<FZMCombatTarget> Seen;
    if (OverlapCombat(World, Overlaps, Center + FVector(0, 0, 24), ObjParams, NovaR, Params))
    {
        for (const FZMCombatHit& Ov : Overlaps)
        {
            if (!IsValidCombatTarget(Ov.Target) || Seen.Contains(Ov.Target)) continue;
            Seen.Add(Ov.Target);
            const FVector OutDir = (Ov.Target.Position() - Center).GetSafeNormal2D();
            ApplyCombatDamage(Ov.Target, NovaDmg, OutDir, 280.f, Ov.Target.Position(), false, false, false, 0.12f, 0.f, true,
                0.65f, ProcFlag_DashNova, 1);
        }
    }
    ++TotalProcTriggerCount;
    if (USlimeCombatVfxComponent* Vfx = GetVfxComponent())
    {
        Vfx->SpawnShockRing(Center, NovaR, FLinearColor(0.98f, 0.76f, 0.18f, 1.f), 0.28f);
        Vfx->SpawnImpactSplash(Center, FVector::ForwardVector, NovaR, 10, true,
            FLinearColor(0.95f, 0.72f, 0.14f, 1.f), FLinearColor(0.45f, 1.0f, 0.52f, 1.f));
    }
    UZMCombatAudioSubsystem::Play(World, EZMCombatSfx::LungeSlam, 1.15f, 0.80f);
}

void USlimeCombatComponent::FireForwardWhipWaves(const FVector& Dir, int32 WaveCount, float WaveDamage)
{
    if (!GetOwner() || WaveCount <= 0) return;
    auto Batch = AllocateDerivedProjectiles(WaveCount, EDerivedSpawn::Immediate, 0.45f, ProcFlag_WhipWave);
    const int32 SpawnCount = Batch.Num();
    if (SpawnCount <= 0) return;

    const FVector SafeDir = Dir.IsNearlyZero() ? GetOwner()->GetActorForwardVector().GetSafeNormal2D() : Dir.GetSafeNormal2D();
    const FVector Origin = GetOwnerBodyCenter() + SafeDir * 24.0;
    const float BaseYaw = static_cast<float>(SafeDir.Rotation().Yaw);
    const float Spread = SpawnCount > 1 ? FMath::Min(54.f, static_cast<float>(SpawnCount - 1) * 14.f) : 0.f;
    const float Speed = BaseProjectileSpeed * 1.08f;

    for (int32 K = 0; K < SpawnCount; ++K)
    {
        const float Yaw = SpawnCount > 1 ? (BaseYaw - Spread * 0.5f + (Spread * static_cast<float>(K)) / static_cast<float>(SpawnCount - 1)) : BaseYaw;
        const FVector ShotDir = FRotator(0.f, Yaw, 0.f).Vector();
        FSlimeProjectile& Blade = Batch[K];
        Blade.Pos = Origin;
        Blade.Vel = ShotDir * Speed;
        Blade.TailDirection = ShotDir;
        Blade.RipplePhase = K * 2.4f;
        Blade.RadiusCm = 20.f;
        Blade.Mass = 0.f;
        Blade.Damage = BuildStats.GetEffectiveCastDamage(WaveDamage, false, 0);
        Blade.MaxRangeCm = 420.f;
        Blade.PierceLeft = 2 + FMath::Clamp(BuildStats.ProjectilePierceCount, 0, 4);
        Blade.bIsSplit = true;
    }
    ++TotalProcTriggerCount;
}
