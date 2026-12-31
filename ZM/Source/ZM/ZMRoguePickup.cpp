#include "ZMRoguePickup.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "SlimeCombatComponent.h"
#include "SlimeVolumeComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "ZMCombatAudioSubsystem.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueGameMode.h"

AZMRoguePickup::AZMRoguePickup()
{
    PrimaryActorTick.bCanEverTick = true;

    VisualMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("VisualMesh"));
    RootComponent = VisualMesh;
    VisualMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    VisualMesh->SetCastShadow(false);

    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereObj(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    if (SphereObj.Succeeded())
    {
        VisualMesh->SetStaticMesh(SphereObj.Object);
    }

    static ConstructorHelpers::FObjectFinder<UMaterialInterface> BaseMatObj(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    if (BaseMatObj.Succeeded())
    {
        VisualMesh->SetMaterial(0, BaseMatObj.Object);
    }
}

void AZMRoguePickup::InitPickup(EZMRoguePickupKind InKind, float InValue, const FVector& InitialVelocity, float InRadiusCm)
{
    Kind = InKind;
    Value = InValue;
    RadiusCm = FMath::Max(10.f, InRadiusCm);
    HorizontalVelocity = FVector(InitialVelocity.X, InitialVelocity.Y, 0.0);
    SpinSeed = FMath::FRandRange(0.f, 6.283f);
    BaseZ = static_cast<float>(GetActorLocation().Z);
    bCollected = false;

    if (VisualMesh)
    {
        if (Kind == EZMRoguePickupKind::Coin)
        {
            const float S = (RadiusCm * 2.f) / 100.f;
            VisualMesh->SetWorldScale3D(FVector(S, S * 0.28f, S));
        }
        else
        {
            const float S = (RadiusCm * 2.f) / 100.f;
            VisualMesh->SetWorldScale3D(FVector(S * 0.85f, S * 0.85f, S * 1.35f));
        }

        if (!VisualMID && VisualMesh->GetMaterial(0))
        {
            VisualMID = VisualMesh->CreateAndSetMaterialInstanceDynamic(0);
        }
        if (VisualMID)
        {
            const FLinearColor Col = (Kind == EZMRoguePickupKind::Coin)
                ? FLinearColor(1.0f, 0.84f, 0.12f, 1.0f)
                : FLinearColor(0.28f, 0.96f, 0.52f, 1.0f);
            VisualMID->SetVectorParameterValue(TEXT("Color"), Col);
        }
    }
}

void AZMRoguePickup::MoveUncollectedCore(const FVector& Location)
{
    if (bCollected || Kind == EZMRoguePickupKind::Coin) return;
    BaseZ = Location.Z;
    HorizontalVelocity = FVector::ZeroVector;
    SetActorLocation(Location, false, nullptr, ETeleportType::TeleportPhysics);
}

void AZMRoguePickup::MergeValue(float ExtraValue)
{
    if (bCollected || ExtraValue <= 0.f) return;
    Value += ExtraValue;
    RadiusCm = FMath::Min(28.f, RadiusCm + 1.2f);
    if (VisualMesh && Kind == EZMRoguePickupKind::Coin)
    {
        const float S = (RadiusCm * 2.f) / 100.f;
        VisualMesh->SetWorldScale3D(FVector(S, S * 0.28f, S));
    }
}

void AZMRoguePickup::CollectImmediate(AZMPlayerCharacter* Player, AZMRogueGameMode* GameMode, bool bSilent)
{
    if (bCollected || !IsValid(Player)) return;
    bCollected = true;

    if (Kind == EZMRoguePickupKind::Coin)
    {
        const int32 GoldGain = FMath::Max(1, FMath::RoundToInt(Value));
        if (!bSilent) UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::PickupCoin, 1.0f, 0.85f);
        if (GameMode)
        {
            GameMode->AddGold(GoldGain, GetActorLocation() + FVector(0.0, 0.0, 32.0), !bSilent);
        }
    }
    else
    {
        if (!bSilent) UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::PickupCore, 1.0f, 0.90f);
        if (USlimeCombatComponent* Combat = Player->GetCombatSystem())
        {
            const float Before = Combat->GetNutrition();
            Combat->GainNutrition(Value, true);
            Player->HealPlayer(2.f + 0.25f * FMath::Max(0.f, Combat->BuildStats.DevourHealBonus));
            if (GameMode && !bSilent)
            {
                GameMode->PushFloatingText(
                    GetActorLocation() + FVector(0.0, 0.0, 34.0),
                    FString::Printf(TEXT("养分 +%.1f"), Combat->GetNutrition() - Before),
                    FLinearColor(0.29f, 0.87f, 0.50f), 1.f);
            }
        }
    }

    Destroy();
}

void AZMRoguePickup::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bCollected) return;

    const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.05f);
    Age += Dt;

    UWorld* World = GetWorld();
    AZMRogueGameMode* GM = World ? Cast<AZMRogueGameMode>(World->GetAuthGameMode()) : nullptr;
    AZMPlayerCharacter* Player = GM ? GM->GetSlimePlayer() : nullptr;

    HorizontalVelocity *= FMath::Exp(-Dt * 6.5f);
    FVector Pos = GetActorLocation();
    Pos.X += HorizontalVelocity.X * Dt;
    Pos.Y += HorizontalVelocity.Y * Dt;

    if (GM)
    {
        Pos = GM->ClampToArena(Pos, 35.f);
    }

    if (IsValid(Player) && !Player->IsDead())
    {
        const FVector PlayerPos = Player->GetActorLocation();
        const double Dist2D = FVector::Dist2D(Pos, PlayerPos);
        const double MagnetRadius = (Kind == EZMRoguePickupKind::Coin) ? 300.0 : 190.0;
        if (Dist2D < MagnetRadius && Dist2D > 1.0)
        {
            FVector Dir = PlayerPos - Pos;
            Dir.Z = 0.0;
            Dir.Normalize();
            const float PullSpeed = (Kind == EZMRoguePickupKind::Coin)
                ? FMath::Lerp(820.f, 380.f, static_cast<float>(FMath::Clamp(Dist2D / MagnetRadius, 0.0, 1.0)))
                : 520.f;
            Pos += Dir * (PullSpeed * Dt);
        }

        const double PickupDist = 64.0 + static_cast<double>(RadiusCm);
        if (FVector::Dist2D(Pos, PlayerPos) <= PickupDist)
        {
            CollectImmediate(Player, GM, false);
            return;
        }
    }

    const float Bob = FMath::Sin(Age * 6.f + SpinSeed) * 6.f;
    Pos.Z = BaseZ + 22.f + Bob;
    SetActorLocation(Pos);

    if (Kind == EZMRoguePickupKind::Coin)
    {
        SetActorRotation(FRotator(0.f, (Age * 260.f) + SpinSeed * 57.3f, 0.f));
    }
    else
    {
        const float Pulse = 1.f + FMath::Sin(Age * 8.f + SpinSeed) * 0.14f;
        const float S = (RadiusCm * 2.f) / 100.f;
        VisualMesh->SetWorldScale3D(FVector(S * 0.85f * Pulse, S * 0.85f * Pulse, S * 1.35f * Pulse));
        SetActorRotation(FRotator(0.f, Age * 95.f, 0.f));
    }
}
