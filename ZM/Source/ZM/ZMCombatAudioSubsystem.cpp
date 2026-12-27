#include "ZMCombatAudioSubsystem.h"

#include "AudioDevice.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/PackageName.h"
#include "Sound/SoundBase.h"
#include "Sound/SoundWaveProcedural.h"
#include "TimerManager.h"

namespace
{
    TAutoConsoleVariable<int32> CVarAudioMute(
        TEXT("zm.AudioMute"),
        0,
        TEXT("Mute ZM combat SFX (0=active, 1=muted)."));

    TAutoConsoleVariable<float> CVarAudioVolume(
        TEXT("zm.AudioVolume"),
        0.62f,
        TEXT("Master volume multiplier for ZM combat SFX (0..2)."));

    // Clean 2-pole Chamberlin State-Variable Filter (LP / BP / HP) for warm, alias-free shaping.
    struct FSvfFilter
    {
        float Low = 0.f;
        float Band = 0.f;

        void Reset() { Low = Band = 0.f; }

        void Step(float In, float CutoffHz, float Q, float Rate, float& OutLP, float& OutBP, float& OutHP)
        {
            const float Fc = FMath::Clamp(CutoffHz, 20.f, Rate * 0.24f);
            const float F = 2.f * FMath::Sin(PI * Fc / Rate);
            const float Damp = 1.f / FMath::Max(0.5f, Q);
            Low += F * Band;
            const float High = In - Low - Damp * Band;
            Band += F * High;
            OutLP = Low;
            OutBP = Band;
            OutHP = High;
        }

        float LowPass(float In, float CutoffHz, float Q, float Rate)
        {
            float LP, BP, HP;
            Step(In, CutoffHz, Q, Rate, LP, BP, HP);
            return LP;
        }

        float BandPass(float In, float CutoffHz, float Q, float Rate)
        {
            float LP, BP, HP;
            Step(In, CutoffHz, Q, Rate, LP, BP, HP);
            return BP;
        }
    };

    // Simple 3-tap pink noise filter (much warmer & more natural than raw white noise).
    struct FPinkNoise
    {
        uint32 Seed = 0x1234567u;
        float B0 = 0.f, B1 = 0.f, B2 = 0.f;

        float Next()
        {
            Seed = Seed * 1664525u + 1013904223u;
            const float White = (static_cast<float>((Seed >> 8) & 0xFFFFu) / 32768.f) - 1.f;
            B0 = 0.99765f * B0 + White * 0.0990460f;
            B1 = 0.96300f * B1 + White * 0.2965164f;
            B2 = 0.57000f * B2 + White * 1.0526913f;
            return (B0 + B1 + B2 + White * 0.1848f) * 0.28f;
        }
    };

    // True phase-integrated oscillator so pitch glides never distort or wrap negatively.
    struct FOsc
    {
        float Phase = 0.f;

        float Sin(float FreqHz, float Rate)
        {
            Phase += (2.f * PI * FreqHz) / Rate;
            if (Phase > 2.f * PI) Phase -= 2.f * PI;
            return FMath::Sin(Phase);
        }

        // Warm soft-triangle wave (richer than bare sine, much softer than saw/square).
        float WarmTri(float FreqHz, float Rate)
        {
            Phase += (2.f * PI * FreqHz) / Rate;
            if (Phase > 2.f * PI) Phase -= 2.f * PI;
            return FMath::Sin(Phase) * 0.82f + FMath::Sin(Phase * 2.f) * 0.14f + FMath::Sin(Phase * 3.f) * 0.04f;
        }
    };

    // Organic water-droplet bubble chirp (upward exponential pitch sweep with smooth bell envelope).
    static float BubbleDrop(float T, float StartSec, float DurSec, float F0, float F1)
    {
        const float Local = T - StartSec;
        if (Local < 0.f || Local > DurSec) return 0.f;
        const float U = Local / DurSec;
        const float Env = FMath::Sin(U * PI) * FMath::Exp(-U * 2.4f);
        // Exact integral of F0 * (F1/F0)^u dt for smooth liquid chirp
        const float Ratio = FMath::Max(1.01f, F1 / FMath::Max(20.f, F0));
        const float LnR = FMath::Loge(Ratio);
        const float Phase = 2.f * PI * F0 * DurSec * (FMath::Pow(Ratio, U) - 1.f) / LnR;
        return FMath::Sin(Phase) * Env;
    }

    // Soft wooden/glass marimba note (decaying fundamental + rapid-decay overtone).
    static float MarimbaNote(float T, float StartSec, float DecaySec, float FreqHz)
    {
        const float Local = T - StartSec;
        if (Local < 0.f) return 0.f;
        const float Attack = FMath::Min(1.f, Local / 0.004f);
        const float Env1 = FMath::Exp(-Local / FMath::Max(0.01f, DecaySec));
        const float Env2 = FMath::Exp(-Local / FMath::Max(0.006f, DecaySec * 0.22f));
        return Attack * (FMath::Sin(2.f * PI * FreqHz * Local) * Env1 * 0.78f
            + FMath::Sin(2.f * PI * FreqHz * 2.0f * Local) * Env2 * 0.22f);
    }

    static void SynthDsp(TArray<uint8>& OutBytes, float DurationSec, int32 Rate,
        TFunctionRef<float(float T, float NormT, float RateF)> Gen)
    {
        const int32 NumSamples = FMath::Max(128, FMath::RoundToInt(DurationSec * static_cast<float>(Rate)));
        TArray<float> Raw;
        Raw.SetNumUninitialized(NumSamples);

        const float RateF = static_cast<float>(Rate);
        FSvfFilter MasterLP;
        float Peak = 0.001f;

        for (int32 I = 0; I < NumSamples; ++I)
        {
            const float T = static_cast<float>(I) / RateF;
            const float Norm = static_cast<float>(I) / static_cast<float>(NumSamples);
            const float FadeIn = FMath::Min(1.f, T / 0.0035f);
            const float FadeOut = FMath::Clamp((1.f - Norm) * 9.f, 0.f, 1.f);
            float S = Gen(T, Norm, RateF) * FadeIn * FadeOut;
            // Gentle master warmth lowpass (removes digital harshness above 6.5 kHz) + soft tanh saturation
            S = MasterLP.LowPass(S, 6500.f, 0.707f, RateF);
            S = FMath::Tanh(S * 1.15f);
            Raw[I] = S;
            Peak = FMath::Max(Peak, FMath::Abs(S));
        }

        // Normalize gently to 0.88 headroom so relative volumes are clean and predictable
        const float Gain = (Peak > 0.05f) ? (0.88f / Peak) : 1.f;
        OutBytes.SetNumUninitialized(NumSamples * sizeof(int16));
        int16* Dest = reinterpret_cast<int16*>(OutBytes.GetData());
        for (int32 I = 0; I < NumSamples; ++I)
        {
            Dest[I] = static_cast<int16>(FMath::Clamp(Raw[I] * Gain, -1.f, 1.f) * 32000.f);
        }
    }

    static const TCHAR* CueAssetName(EZMCombatSfx Cue)
    {
        switch (Cue)
        {
        case EZMCombatSfx::CastLight:     return TEXT("SFX_CastLight");
        case EZMCombatSfx::CastHeavy:     return TEXT("SFX_CastHeavy");
        case EZMCombatSfx::HitLight:      return TEXT("SFX_HitLight");
        case EZMCombatSfx::HitCrit:       return TEXT("SFX_HitCrit");
        case EZMCombatSfx::ArmorShred:    return TEXT("SFX_ArmorShred");
        case EZMCombatSfx::KillBurst:     return TEXT("SFX_KillBurst");
        case EZMCombatSfx::RecallStart:   return TEXT("SFX_RecallStart");
        case EZMCombatSfx::RecallSnap:    return TEXT("SFX_RecallSnap");
        case EZMCombatSfx::Devour:        return TEXT("SFX_Devour");
        case EZMCombatSfx::PuddleSlide:   return TEXT("SFX_PuddleSlide");
        case EZMCombatSfx::WaveBlade:     return TEXT("SFX_WaveBlade");
        case EZMCombatSfx::LungeSlam:     return TEXT("SFX_LungeSlam");
        case EZMCombatSfx::PickupCoin:    return TEXT("SFX_PickupCoin");
        case EZMCombatSfx::PickupCore:    return TEXT("SFX_PickupCore");
        case EZMCombatSfx::PlayerHit:     return TEXT("SFX_PlayerHit");
        case EZMCombatSfx::BossTelegraph: return TEXT("SFX_BossTelegraph");
        case EZMCombatSfx::BossPhase2:    return TEXT("SFX_BossPhase2");
        case EZMCombatSfx::BossKill:      return TEXT("SFX_BossKill");
        case EZMCombatSfx::DraftOpen:     return TEXT("SFX_DraftOpen");
        case EZMCombatSfx::DraftSelect:   return TEXT("SFX_DraftSelect");
        default:                          return TEXT("");
        }
    }
}

bool UZMCombatAudioSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
    if (const UWorld* World = Cast<UWorld>(Outer))
    {
        return World->IsGameWorld() && World->GetNetMode() != NM_DedicatedServer;
    }
    return false;
}

void UZMCombatAudioSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
    Super::Initialize(Collection);
    Rng.Initialize(20261227);
    TotalTriggeredCues = 0;
    TotalAudibleCues = 0;
    NextVoiceIndex = 0;
    BuildProceduralCues();
}

void UZMCombatAudioSubsystem::Deinitialize()
{
    if (UWorld* World = GetWorld())
    {
        World->GetTimerManager().ClearTimer(ReclaimTimerHandle);
    }
    for (TObjectPtr<UAudioComponent>& Comp : VoiceComponents)
    {
        if (IsValid(Comp))
        {
            Comp->Stop();
            Comp->DestroyComponent();
        }
    }
    VoiceComponents.Reset();
    VoiceWaves.Reset();
    VoiceStopTimes.Reset();
    Cues.Reset();
    AssetOverrides.Reset();
    Super::Deinitialize();
}

void UZMCombatAudioSubsystem::ResetMetrics()
{
    TotalTriggeredCues = 0;
    TotalAudibleCues = 0;
    for (FCueData& C : Cues)
    {
        C.TriggerCount = 0;
        C.AudibleCount = 0;
        C.LastPlayedTime = -10.0;
    }
}

int32 UZMCombatAudioSubsystem::GetCuePlayCount(EZMCombatSfx Cue) const
{
    const int32 Idx = static_cast<int32>(Cue);
    return Cues.IsValidIndex(Idx) ? Cues[Idx].TriggerCount : 0;
}

int32 UZMCombatAudioSubsystem::GetCueAudibleCount(EZMCombatSfx Cue) const
{
    const int32 Idx = static_cast<int32>(Cue);
    return Cues.IsValidIndex(Idx) ? Cues[Idx].AudibleCount : 0;
}

int32 UZMCombatAudioSubsystem::GetActiveVoiceCount() const
{
    int32 Active = 0;
    for (const TObjectPtr<UAudioComponent>& Comp : VoiceComponents)
    {
        if (IsValid(Comp) && Comp->IsPlaying()) ++Active;
    }
    return Active;
}

void UZMCombatAudioSubsystem::BuildProceduralCues()
{
    const int32 Num = static_cast<int32>(EZMCombatSfx::Count);
    Cues.SetNum(Num);
    AssetOverrides.SetNum(Num);

    // Optional external override: drop any SoundWave/SoundCue/MetaSound at /Game/ZM/Audio/SFX_<Name>
    for (int32 I = 0; I < Num; ++I)
    {
        const TCHAR* Name = CueAssetName(static_cast<EZMCombatSfx>(I));
        if (Name && Name[0])
        {
            const FString PkgPath = FString::Printf(TEXT("/Game/ZM/Audio/%s"), Name);
            if (FPackageName::DoesPackageExist(PkgPath))
            {
                AssetOverrides[I] = LoadObject<USoundBase>(nullptr, *FString::Printf(TEXT("%s.%s"), *PkgPath, Name));
            }
        }
    }

    auto Setup = [&](EZMCombatSfx Cue, float Dur, float MinInterval, float Vol, float Jitter,
        TFunctionRef<float(float, float, float)> Gen)
    {
        FCueData& D = Cues[static_cast<int32>(Cue)];
        D.DurationSeconds = Dur;
        D.MinIntervalSeconds = MinInterval;
        D.BaseVolume = Vol;
        D.PitchJitter = Jitter;
        SynthDsp(D.PcmBytes, Dur, SampleRate, Gen);
    };

    // 1. CastLight: soft organic liquid bloop + gentle filtered wet flick (low fatigue on rapid-fire)
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub;
        Setup(EZMCombatSfx::CastLight, 0.085f, 0.068f, 0.34f, 0.06f, [&](float T, float N, float R)
        {
            const float Bloop = BubbleDrop(T, 0.0f, 0.065f, 155.f, 390.f) * 0.72f;
            const float SoftThump = Sub.Sin(FMath::Lerp(135.f, 75.f, N), R) * FMath::Exp(-N * 6.5f) * 0.32f;
            const float Splash = Flt.BandPass(Nz.Next(), 950.f, 2.4f, R) * FMath::Exp(-N * 10.f) * 0.38f;
            return Bloop + SoftThump + Splash;
        });
    }

    // 2. CastHeavy: deep elastic gel-thump + staggered double bubble splash
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub;
        Setup(EZMCombatSfx::CastHeavy, 0.16f, 0.09f, 0.48f, 0.04f, [&](float T, float N, float R)
        {
            const float Body = Sub.WarmTri(FMath::Lerp(135.f, 52.f, FMath::Pow(N, 0.65f)), R) * FMath::Exp(-N * 4.5f) * 0.68f;
            const float Pop1 = BubbleDrop(T, 0.004f, 0.075f, 140.f, 340.f) * 0.55f;
            const float Pop2 = BubbleDrop(T, 0.032f, 0.075f, 210.f, 470.f) * 0.34f;
            const float Wet = Flt.BandPass(Nz.Next(), FMath::Lerp(850.f, 420.f, N), 1.8f, R) * FMath::Exp(-N * 6.f) * 0.42f;
            return Body + Pop1 + Pop2 + Wet;
        });
    }

    // 3. HitLight: warm damped low-mid thwack (clean & unobtrusive)
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub;
        Setup(EZMCombatSfx::HitLight, 0.068f, 0.048f, 0.30f, 0.07f, [&](float T, float N, float R)
        {
            const float Thud = Sub.Sin(FMath::Lerp(165.f, 68.f, N), R) * FMath::Exp(-N * 7.5f) * 0.72f;
            const float Slap = Flt.BandPass(Nz.Next(), 1050.f, 1.9f, R) * FMath::Exp(-N * 14.f) * 0.48f;
            return Thud + Slap;
        });
    }

    // 4. HitCrit: warm punch + gentle crystal marimba ping (pleasant, never piercing)
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub;
        Setup(EZMCombatSfx::HitCrit, 0.14f, 0.055f, 0.42f, 0.04f, [&](float T, float N, float R)
        {
            const float Punch = Sub.Sin(FMath::Lerp(185.f, 72.f, N), R) * FMath::Exp(-N * 6.5f) * 0.58f;
            const float Slap = Flt.BandPass(Nz.Next(), 1300.f, 2.0f, R) * FMath::Exp(-N * 13.f) * 0.35f;
            const float Ping = MarimbaNote(T, 0.0f, 0.055f, 659.25f) * 0.42f + MarimbaNote(T, 0.008f, 0.045f, 987.77f) * 0.24f;
            return Punch + Slap + Ping;
        });
    }

    // 5. ArmorShred: crisp shattering snap + warm descending crystal chord + deep sub impact
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub;
        Setup(EZMCombatSfx::ArmorShred, 0.28f, 0.10f, 0.60f, 0.03f, [&](float T, float N, float R)
        {
            const float Boom = Sub.Sin(FMath::Lerp(145.f, 44.f, FMath::Pow(N, 0.55f)), R) * FMath::Exp(-N * 4.5f) * 0.65f;
            const float Crack = Flt.BandPass(Nz.Next(), FMath::Lerp(1900.f, 750.f, N), 1.6f, R) * FMath::Exp(-N * 9.5f) * 0.55f;
            const float Shards = MarimbaNote(T, 0.00f, 0.09f, 587.33f) * 0.34f
                + MarimbaNote(T, 0.025f, 0.085f, 880.00f) * 0.30f
                + MarimbaNote(T, 0.052f, 0.080f, 1174.66f) * 0.24f;
            return Boom + Crack + Shards;
        });
    }

    // 6. KillBurst: juicy liquid pop-burst + soft resonant sub thump
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub;
        Setup(EZMCombatSfx::KillBurst, 0.145f, 0.058f, 0.44f, 0.07f, [&](float T, float N, float R)
        {
            const float SubPop = Sub.Sin(FMath::Lerp(115.f, 48.f, N), R) * FMath::Exp(-N * 5.2f) * 0.62f;
            const float Bubble1 = BubbleDrop(T, 0.00f, 0.065f, 130.f, 340.f) * 0.58f;
            const float Bubble2 = BubbleDrop(T, 0.025f, 0.070f, 240.f, 520.f) * 0.36f;
            const float Burst = Flt.LowPass(Nz.Next(), FMath::Lerp(1200.f, 380.f, N), 1.4f, R) * FMath::Exp(-N * 7.5f) * 0.45f;
            return SubPop + Bubble1 + Bubble2 + Burst;
        });
    }

    // 7. RecallStart: silky inward liquid suction sweep
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Tone;
        Setup(EZMCombatSfx::RecallStart, 0.20f, 0.12f, 0.48f, 0.03f, [&](float T, float N, float R)
        {
            const float Env = FMath::Sin(N * PI);
            const float Whoosh = Flt.BandPass(Nz.Next(), FMath::Lerp(280.f, 1050.f, N * N), 2.6f, R) * 0.72f;
            const float Pull = Tone.WarmTri(FMath::Lerp(130.f, 260.f, N * N), R) * 0.42f;
            return (Whoosh + Pull) * Env;
        });
    }

    // 8. RecallSnap: deep elastic whip-crack + warm harmonic fifth burst
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub;
        Setup(EZMCombatSfx::RecallSnap, 0.24f, 0.09f, 0.60f, 0.03f, [&](float T, float N, float R)
        {
            const float Punch = Sub.Sin(FMath::Lerp(130.f, 46.f, FMath::Pow(N, 0.6f)), R) * FMath::Exp(-N * 4.5f) * 0.70f;
            const float Whip = Flt.BandPass(Nz.Next(), FMath::Lerp(1750.f, 520.f, N), 1.8f, R) * FMath::Exp(-N * 10.f) * 0.62f;
            const float Chord = MarimbaNote(T, 0.00f, 0.11f, 293.66f) * 0.36f
                + MarimbaNote(T, 0.012f, 0.10f, 440.00f) * 0.30f
                + MarimbaNote(T, 0.024f, 0.09f, 587.33f) * 0.22f;
            return Punch + Whip + Chord;
        });
    }

    // 9. Devour: organic double-gulp swallow + warm nutrient reward pluck
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        Setup(EZMCombatSfx::Devour, 0.28f, 0.10f, 0.56f, 0.04f, [&](float T, float N, float R)
        {
            const float Gulp1 = BubbleDrop(T, 0.00f, 0.105f, 88.f, 215.f) * 0.75f;
            const float Gulp2 = BubbleDrop(T, 0.082f, 0.115f, 120.f, 295.f) * 0.62f;
            const float Wet = Flt.BandPass(Nz.Next(), 580.f, 2.2f, R) * FMath::Sin(N * PI) * 0.28f;
            const float Reward = MarimbaNote(T, 0.11f, 0.10f, 587.33f) * 0.34f;
            return Gulp1 + Gulp2 + Wet + Reward;
        });
    }

    // 10. PuddleSlide: smooth hydro water-glide with subtle droplets
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        Setup(EZMCombatSfx::PuddleSlide, 0.25f, 0.16f, 0.42f, 0.04f, [&](float T, float N, float R)
        {
            const float Env = FMath::Sin(FMath::Min(1.f, N * 3.f) * PI * 0.5f) * FMath::Exp(-N * 2.6f);
            const float Cutoff = 300.f + 420.f * FMath::Sin(N * PI);
            const float Glide = Flt.BandPass(Nz.Next(), Cutoff, 1.8f, R) * 0.78f;
            const float Drop = BubbleDrop(T, 0.03f, 0.06f, 220.f, 440.f) * 0.25f
                + BubbleDrop(T, 0.10f, 0.065f, 180.f, 360.f) * 0.20f;
            return Glide * Env + Drop;
        });
    }

    // 11. WaveBlade: crisp aerodynamic water-slash
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Tone;
        Setup(EZMCombatSfx::WaveBlade, 0.16f, 0.08f, 0.46f, 0.05f, [&](float T, float N, float R)
        {
            const float Env = FMath::Sin(FMath::Min(1.f, N * 4.f) * PI * 0.5f) * FMath::Exp(-N * 4.5f);
            const float Swish = Flt.BandPass(Nz.Next(), FMath::Lerp(1550.f, 380.f, N), 2.2f, R) * 0.80f;
            const float Edge = Tone.Sin(FMath::Lerp(520.f, 210.f, N), R) * FMath::Exp(-N * 6.5f) * 0.32f;
            return Swish * Env + Edge;
        });
    }

    // 12. LungeSlam: deep water-bomb sub impact + cascading splashes
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub;
        Setup(EZMCombatSfx::LungeSlam, 0.30f, 0.12f, 0.64f, 0.03f, [&](float T, float N, float R)
        {
            const float Boom = Sub.Sin(FMath::Lerp(112.f, 38.f, FMath::Pow(N, 0.55f)), R) * FMath::Exp(-N * 4.2f) * 0.78f;
            const float Splash = Flt.LowPass(Nz.Next(), FMath::Lerp(950.f, 260.f, N), 1.3f, R) * FMath::Exp(-N * 5.2f) * 0.52f;
            const float Drops = BubbleDrop(T, 0.04f, 0.06f, 180.f, 410.f) * 0.26f
                + BubbleDrop(T, 0.09f, 0.065f, 240.f, 490.f) * 0.22f
                + BubbleDrop(T, 0.14f, 0.06f, 150.f, 340.f) * 0.18f;
            return Boom + Splash + Drops;
        });
    }

    // 13. PickupCoin: gentle warm celesta/kalimba tink
    Setup(EZMCombatSfx::PickupCoin, 0.14f, 0.045f, 0.30f, 0.05f, [](float T, float, float)
    {
        return MarimbaNote(T, 0.0f, 0.048f, 880.0f) * 0.62f
            + MarimbaNote(T, 0.012f, 0.045f, 1318.5f) * 0.36f;
    });

    // 14. PickupCore: warm ascending water-harp fifth
    Setup(EZMCombatSfx::PickupCore, 0.22f, 0.06f, 0.38f, 0.03f, [](float T, float, float)
    {
        return MarimbaNote(T, 0.00f, 0.075f, 440.00f) * 0.52f
            + MarimbaNote(T, 0.038f, 0.085f, 659.25f) * 0.48f
            + BubbleDrop(T, 0.01f, 0.065f, 240.f, 480.f) * 0.22f;
    });

    // 15. PlayerHit: muffled deep gelatinous warning thud
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub;
        Setup(EZMCombatSfx::PlayerHit, 0.20f, 0.14f, 0.60f, 0.03f, [&](float T, float N, float R)
        {
            const float Thud = Sub.WarmTri(FMath::Lerp(96.f, 42.f, N), R) * FMath::Exp(-N * 4.5f) * 0.78f;
            const float Muffle = Flt.LowPass(Nz.Next(), 320.f, 1.2f, R) * FMath::Exp(-N * 6.5f) * 0.45f;
            return Thud + Muffle;
        });
    }

    // 16. BossTelegraph: deep resonant cinematic horn swell
    {
        FSvfFilter Flt;
        FOsc O1, O2, O3;
        Setup(EZMCombatSfx::BossTelegraph, 0.36f, 0.30f, 0.54f, 0.02f, [&](float, float N, float R)
        {
            const float Env = FMath::Sin(N * PI);
            const float Raw = O1.WarmTri(73.42f, R) * 0.55f + O2.WarmTri(110.0f, R) * 0.35f + O3.WarmTri(146.83f, R) * 0.22f;
            return Flt.LowPass(Raw, FMath::Lerp(220.f, 780.f, Env), 1.4f, R) * Env;
        });
    }

    // 17. BossPhase2: seismic sub drop + filtered low roar
    {
        FPinkNoise Nz;
        FSvfFilter Flt;
        FOsc Sub, Horn;
        Setup(EZMCombatSfx::BossPhase2, 0.48f, 0.50f, 0.68f, 0.02f, [&](float, float N, float R)
        {
            const float Drop = Sub.Sin(FMath::Lerp(120.f, 36.f, FMath::Pow(N, 0.6f)), R) * FMath::Exp(-N * 2.5f) * 0.72f;
            const float Roar = Flt.BandPass(Nz.Next(), FMath::Lerp(480.f, 180.f, N), 1.6f, R) * FMath::Sin(N * PI) * 0.55f;
            const float LowHorn = Horn.WarmTri(65.41f, R) * FMath::Sin(N * PI) * 0.35f;
            return Drop + Roar + LowHorn;
        });
    }

    // 18. BossKill: warm resonant victory swell + gentle harp arpeggio
    {
        FOsc Sub;
        Setup(EZMCombatSfx::BossKill, 0.62f, 0.50f, 0.68f, 0.01f, [&](float T, float N, float R)
        {
            const float Boom = Sub.Sin(FMath::Lerp(95.f, 42.f, N), R) * FMath::Exp(-N * 4.5f) * 0.52f;
            const float Harp = MarimbaNote(T, 0.00f, 0.22f, 293.66f) * 0.36f
                + MarimbaNote(T, 0.055f, 0.22f, 440.00f) * 0.34f
                + MarimbaNote(T, 0.110f, 0.24f, 554.37f) * 0.32f
                + MarimbaNote(T, 0.165f, 0.26f, 659.25f) * 0.30f;
            return Boom + Harp;
        });
    }

    // 19. DraftOpen: soft glass-harp two-note bloom
    Setup(EZMCombatSfx::DraftOpen, 0.28f, 0.18f, 0.38f, 0.01f, [](float T, float, float)
    {
        return MarimbaNote(T, 0.00f, 0.11f, 392.00f) * 0.48f
            + MarimbaNote(T, 0.055f, 0.13f, 587.33f) * 0.48f;
    });

    // 20. DraftSelect: gentle confirming warm triad pluck
    Setup(EZMCombatSfx::DraftSelect, 0.26f, 0.12f, 0.44f, 0.01f, [](float T, float, float)
    {
        return MarimbaNote(T, 0.00f, 0.09f, 440.00f) * 0.42f
            + MarimbaNote(T, 0.035f, 0.10f, 554.37f) * 0.40f
            + MarimbaNote(T, 0.070f, 0.12f, 659.25f) * 0.40f;
    });
}

void UZMCombatAudioSubsystem::EnsureVoicePool()
{
    if (!VoiceWaves.IsEmpty()) return;
    UWorld* World = GetWorld();
    if (!World || !World->GetAudioDeviceRaw()) return;

    VoiceWaves.Reserve(MaxVoices);
    VoiceComponents.Reserve(MaxVoices);
    VoiceStopTimes.Init(0.0, MaxVoices);
    for (int32 I = 0; I < MaxVoices; ++I)
    {
        USoundWaveProcedural* Wave = NewObject<USoundWaveProcedural>(this);
        Wave->SetSampleRate(SampleRate);
        Wave->NumChannels = 1;
        Wave->Duration = INDEFINITELY_LOOPING_DURATION;
        Wave->SoundGroup = SOUNDGROUP_Effects;
        Wave->bLooping = false;
        VoiceWaves.Add(Wave);

        UAudioComponent* Comp = UGameplayStatics::CreateSound2D(World, Wave, 1.0f, 1.0f, 0.f, nullptr, false, false);
        if (Comp)
        {
            Comp->bAutoDestroy = false;
            Comp->bIsUISound = true;
            Comp->Stop();
        }
        VoiceComponents.Add(Comp);
    }

    World->GetTimerManager().SetTimer(
        ReclaimTimerHandle,
        FTimerDelegate::CreateUObject(this, &UZMCombatAudioSubsystem::ReclaimFinishedVoices),
        0.20f,
        true);
}

void UZMCombatAudioSubsystem::ReclaimFinishedVoices()
{
    const double Now = FPlatformTime::Seconds();
    for (int32 I = 0; I < VoiceComponents.Num(); ++I)
    {
        UAudioComponent* Comp = VoiceComponents[I];
        if (IsValid(Comp) && Comp->IsPlaying() && VoiceStopTimes.IsValidIndex(I) && Now >= VoiceStopTimes[I])
        {
            Comp->Stop();
            if (VoiceWaves.IsValidIndex(I) && IsValid(VoiceWaves[I]))
            {
                VoiceWaves[I]->ResetAudio();
            }
            VoiceStopTimes[I] = 0.0;
        }
    }
}

bool UZMCombatAudioSubsystem::PlayCue(EZMCombatSfx Cue, float PitchMultiplier, float VolumeMultiplier)
{
    const int32 Idx = static_cast<int32>(Cue);
    if (!Cues.IsValidIndex(Idx)) return false;

    UWorld* World = GetWorld();
    if (!World) return false;

    FCueData& D = Cues[Idx];
    const double Now = FPlatformTime::Seconds();
    if (Now - D.LastPlayedTime < static_cast<double>(D.MinIntervalSeconds))
    {
        return false;
    }
    D.LastPlayedTime = Now;
    D.TriggerCount += 1;
    TotalTriggeredCues += 1;

    if (CVarAudioMute.GetValueOnGameThread() != 0) return false;
    const float MasterVol = FMath::Clamp(CVarAudioVolume.GetValueOnGameThread(), 0.f, 2.f);
    const float FinalVol = FMath::Clamp(D.BaseVolume * VolumeMultiplier * MasterVol, 0.f, 1.5f);
    if (FinalVol <= 0.005f) return false;

    const float Jitter = D.PitchJitter > 0.f ? Rng.FRandRange(-D.PitchJitter, D.PitchJitter) : 0.f;
    const float FinalPitch = FMath::Clamp(PitchMultiplier * (1.f + Jitter), 0.5f, 2.2f);

    if (!World->GetAudioDeviceRaw())
    {
        return false;
    }

    if (AssetOverrides.IsValidIndex(Idx) && IsValid(AssetOverrides[Idx]))
    {
        UGameplayStatics::PlaySound2D(World, AssetOverrides[Idx], FinalVol, FinalPitch);
        D.AudibleCount += 1;
        TotalAudibleCues += 1;
        return true;
    }

    EnsureVoicePool();
    if (VoiceWaves.IsEmpty() || VoiceComponents.IsEmpty()) return false;

    const int32 VoiceIdx = NextVoiceIndex;
    NextVoiceIndex = (NextVoiceIndex + 1) % MaxVoices;

    USoundWaveProcedural* Wave = VoiceWaves[VoiceIdx];
    UAudioComponent* Comp = VoiceComponents[VoiceIdx];
    if (!IsValid(Wave) || !IsValid(Comp)) return false;

    Comp->Stop();
    Wave->ResetAudio();
    Wave->QueueAudio(D.PcmBytes.GetData(), D.PcmBytes.Num());
    Comp->SetVolumeMultiplier(FinalVol);
    Comp->SetPitchMultiplier(FinalPitch);
    Comp->Play(0.f);

    // Schedule deterministic voice reclamation right after PCM finishes at FinalPitch (+40ms guard).
    VoiceStopTimes[VoiceIdx] = Now + static_cast<double>(D.DurationSeconds / FMath::Max(0.25f, FinalPitch)) + 0.04;
    D.AudibleCount += 1;
    TotalAudibleCues += 1;
    return true;
}

UZMCombatAudioSubsystem* UZMCombatAudioSubsystem::Get(const UObject* WorldContextObject)
{
    UWorld* World = WorldContextObject ? WorldContextObject->GetWorld() : nullptr;
    return World ? World->GetSubsystem<UZMCombatAudioSubsystem>() : nullptr;
}

void UZMCombatAudioSubsystem::Play(const UWorld* World, EZMCombatSfx Cue, float PitchMultiplier, float VolumeMultiplier)
{
    if (!World) return;
    if (UZMCombatAudioSubsystem* Sub = World->GetSubsystem<UZMCombatAudioSubsystem>())
    {
        Sub->PlayCue(Cue, PitchMultiplier, VolumeMultiplier);
    }
}
