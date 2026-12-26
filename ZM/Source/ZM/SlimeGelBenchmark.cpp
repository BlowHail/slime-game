// Opt-in only: drive real combat actions from -csvExecCmds in a disposable editor -game session.
#include "SlimeCombatComponent.h"

#if WITH_EDITOR
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/CommandLine.h"

namespace
{
    void RunGelProbe(const TArray<FString>& Args, UWorld* World)
    {
        if (!World || World->WorldType != EWorldType::Game || Args.Num() != 1 ||
            !FParse::Param(FCommandLine::Get(), TEXT("ZMGelBench"))) return;

        APawn* Pawn = UGameplayStatics::GetPlayerPawn(World, 0);
        USlimeCombatComponent* Combat = Pawn ? Pawn->FindComponentByClass<USlimeCombatComponent>() : nullptr;
        if (!Combat) return;
        const FString& Step = Args[0];
        if (Step == TEXT("setup"))
        {
            Pawn->SetActorLocation(FVector(4460,-2900,62));
            Combat->BuildStats.HeavySplitCount = 11;
            Combat->BuildStats.MaxActiveBlobs = 36;
            Combat->BuildStats.MassCostMultiplier = 0.25f;
        }
        else if (Step == TEXT("hold") || Step == TEXT("play"))
        {
            UGameplayStatics::SetGlobalTimeDilation(World, Step == TEXT("hold") ? 0.0001f : 1.f);
        }
        else if (Step == TEXT("warm"))
        {
            int32 Combo = -1;
            bool bHeavy = false;
            Combat->TryFireViscousCast(FVector::ForwardVector, Combo, bHeavy);
        }
        else if (Step == TEXT("clear"))
        {
            Combat->ClearAllFieldFluid();
        }
        else if (Step == TEXT("recall"))
        {
            const int32 RecallCount = Combat->TriggerViolentRecall();
            UE_LOG(LogTemp, Display, TEXT("GelProbe recall=%d"), RecallCount);
        }
        else if (Step.IsNumeric())
        {
            int32 Combo = -1;
            bool bHeavy = false;
            const bool bFired = Combat->TryFireViscousCast(FRotator(0, FCString::Atof(*Step), 0).Vector(), Combo, bHeavy);
            UE_LOG(LogTemp, Display, TEXT("GelProbe fired=%d combo=%d"), bFired, Combo);
        }
        UE_LOG(LogTemp, Display, TEXT("GelProbe %s blobs=%d ready=%d mass=%.5f"), *Step,
            Combat->GetActiveBlobCount(), Combat->GetReadyRecallBlobCount(), Combat->GetOutMassVolume());
    }

    FAutoConsoleCommandWithWorldAndArgs GelProbe(TEXT("zm.Test.Gel"), TEXT("Requires -ZMGelBench"),
        FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&RunGelProbe));
}
#endif
