#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "ZMCombatAudioSubsystem.generated.h"

class UAudioComponent;
class USoundBase;
class USoundWaveProcedural;

UENUM(BlueprintType)
enum class EZMCombatSfx : uint8
{
    CastLight,
    CastHeavy,
    HitLight,
    HitCrit,
    ArmorShred,
    KillBurst,
    RecallStart,
    RecallSnap,
    Devour,
    PuddleSlide,
    WaveBlade,
    LungeSlam,
    PickupCoin,
    PickupCore,
    PlayerHit,
    BossTelegraph,
    BossPhase2,
    BossKill,
    DraftOpen,
    DraftSelect,
    Count UMETA(Hidden)
};

/**
 * Lightweight zero-asset procedural combat SFX subsystem (with optional /Game/ZM/Audio overrides).
 * Pre-synthesizes 16-bit PCM cues once at world init and dispatches through a fixed 16-voice
 * polyphony pool with per-cue rate-limiting so 500-mob combat never clips or allocates per hit.
 */
UCLASS()
class ZM_API UZMCombatAudioSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()

public:
    virtual void Initialize(FSubsystemCollectionBase& Collection) override;
    virtual void Deinitialize() override;
    virtual bool ShouldCreateSubsystem(UObject* Outer) const override;

    UFUNCTION(BlueprintCallable, Category="ZM|Audio")
    bool PlayCue(EZMCombatSfx Cue, float PitchMultiplier = 1.0f, float VolumeMultiplier = 1.0f);

    UFUNCTION(BlueprintPure, Category="ZM|Audio")
    int32 GetTotalPlayedCues() const { return TotalTriggeredCues; }

    UFUNCTION(BlueprintPure, Category="ZM|Audio")
    int32 GetTotalAudibleCues() const { return TotalAudibleCues; }

    UFUNCTION(BlueprintPure, Category="ZM|Audio")
    int32 GetCuePlayCount(EZMCombatSfx Cue) const;

    UFUNCTION(BlueprintPure, Category="ZM|Audio")
    int32 GetCueAudibleCount(EZMCombatSfx Cue) const;

    UFUNCTION(BlueprintPure, Category="ZM|Audio")
    int32 GetActiveVoiceCount() const;

    UFUNCTION(BlueprintCallable, Category="ZM|Audio")
    void ResetMetrics();

    UFUNCTION(BlueprintPure, Category="ZM|Audio", meta=(WorldContext="WorldContextObject"))
    static UZMCombatAudioSubsystem* Get(const UObject* WorldContextObject);

    static void Play(const UWorld* World, EZMCombatSfx Cue, float PitchMultiplier = 1.0f, float VolumeMultiplier = 1.0f);

private:
    static constexpr int32 SampleRate = 44100;
    static constexpr int32 MaxVoices = 16;

    struct FCueData
    {
        TArray<uint8> PcmBytes;
        float DurationSeconds = 0.1f;
        float MinIntervalSeconds = 0.04f;
        float BaseVolume = 0.55f;
        float PitchJitter = 0.05f;
        double LastPlayedTime = -10.0;
        int32 TriggerCount = 0;
        int32 AudibleCount = 0;
    };

    TArray<FCueData> Cues;
    TArray<TObjectPtr<USoundBase>> AssetOverrides;

    UPROPERTY(Transient)
    TArray<TObjectPtr<USoundWaveProcedural>> VoiceWaves;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UAudioComponent>> VoiceComponents;

    TArray<double> VoiceStopTimes;
    FTimerHandle ReclaimTimerHandle;

    int32 NextVoiceIndex = 0;
    int32 TotalTriggeredCues = 0;
    int32 TotalAudibleCues = 0;
    FRandomStream Rng;

    void BuildProceduralCues();
    void EnsureVoicePool();
    void ReclaimFinishedVoices();
};
