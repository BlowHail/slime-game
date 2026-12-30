#include "SlimeCombatVfxComponent.h"

namespace
{
    // Emit a separate pinching jet and its rounded tip. No instance indices or
    // particles survive the frame. The shot's phase alone drives separation.
    void AppendJet(TArray<FSlimeVisualBlob>& Out, const FVector& Root, const FVector& Tip,
        const FVector& Arc, const FVector& Travel, float Width, float Gap, float TipRadius,
        EZMGelProfile Strand, EZMGelProfile Bead)
    {
        const FVector Delta = Tip - Root;
        const FVector Span = Delta * (1.f - Gap);
        if (Width > 0.55f && Span.SizeSquared() > 4.)
        {
            FSlimeVisualBlob& Jet = Out.AddDefaulted_GetRef();
            Jet.bGel = true;
            Jet.Location = Root + Span * 0.5;
            Jet.Rotation = Span.ToOrientationQuat();
            Jet.Scale3D = FVector(Span.Length() * 0.01, Width * 0.02, Width * 0.02);
            Jet.TailOffset = Arc * (1.f - Gap);
            Jet.Pull = -0.24f - Gap * 0.7f;
            Jet.Pulse = float(Strand);
            Jet.FrameTravel = Travel;
        }
        if (TipRadius > 0.8f)
        {
            FSlimeVisualBlob& Ball = Out.AddDefaulted_GetRef();
            Ball.bGel = true;
            Ball.Location = Tip;
            Ball.Rotation = Delta.ToOrientationQuat();
            Ball.Scale3D = FVector(TipRadius * 0.02f);
            Ball.FrameTravel = Travel;
            Ball.Pulse = float(Bead);
        }
    }
}

void USlimeCombatVfxComponent::AppendActiveGel(TArray<FSlimeVisualBlob>& Out, FSlimeVisualBlob& Head,
    EZMGelProfile Profile, float Radius, float Age, float Phase, const FVector& TailDirection, bool bSplit) const
{
    const bool bHeavy = Profile == EZMGelProfile::Heavy;
    const bool bInk = Profile == EZMGelProfile::Ink;
    const bool bPrism = Profile == EZMGelProfile::Prism;
    const FVector Forward = Head.Rotation.GetAxisX();
    const FVector Side = Head.Rotation.GetAxisY();
    const float Wave = Phase + Age * (bHeavy ? 14.f : 21.f);
    const float Roll = FMath::Sin(Wave);
    const float Aligned = FMath::Clamp(float(Forward.Dot(TailDirection)), 0.f, 1.f);
    const float Swing = FMath::Lerp(-1.f, Roll, Aligned);
    const EZMGelProfile Body = bPrism ? EZMGelProfile::Needle : bInk ? EZMGelProfile::Iris :
        bHeavy ? EZMGelProfile::Amber : bSplit ? EZMGelProfile::Bud : EZMGelProfile::Aqua;
    Head.Pulse = float(Body) + 0.36f * Swing;
    const float R = Radius * (bSplit ? 0.89f + 0.07f * FMath::Cos(Phase) : 1.f);
    Head.Scale3D = FVector(R / 50.f);
    const float Launch = FMath::SmoothStep(0.005f, 0.063f, Age);
    const float Stretch = FMath::Clamp(Head.Pull, 0.f, 1.f);
    const float Length = Launch * (0.38f + 0.62f * Stretch);
    const FVector Bend = Head.TailOffset;
    Head.Pull = Stretch;
    if (bPrism || Length < 0.05f) return;

    const bool bClose = ShowGelDetail(Head.Location);
    const float Density = bClose ? 1.f : SatelliteDetail;
    const int32 Count = (bClose && (bHeavy || bInk)) ? 2 : 1;
    const float Flip = FMath::Cos(Phase) < 0.f ? -1.f : 1.f;
    const EZMGelProfile Tail = bInk ? EZMGelProfile::Streak : bHeavy ? EZMGelProfile::Caramel : EZMGelProfile::Ribbon;
    const EZMGelProfile Tip = bInk ? EZMGelProfile::Dye : bHeavy ? EZMGelProfile::Honey : EZMGelProfile::Pearl;
    for (int32 I = 0; I < Count; ++I)
    {
        const float Order = I == 0 ? 0.f : 1.f;
        const float Cycle = Wave + I * 2.15f;
        const float Drift = FMath::Sin(Cycle * 1.35f);
        const float Reach = (I == 0 ? (bHeavy ? 3.25f : 2.65f) : 1.85f) + 0.28f * Drift;
        const float Trail = Length * (bInk ? 1.12f : bHeavy ? 1.28f : 1.f) * (bSplit ? 0.90f : 1.f);
        const float Fan = (I == 0 ? 0.f : Order * (bInk ? 0.85f : 0.62f)) * Flip;
        const float Sway = 0.18f * FMath::Cos(Cycle);
        const float Gap = bClose ? (I == 0 ? 0.24f : 0.48f) * FMath::SmoothStep(-0.45f, 0.92f, Drift) : 0.f;
        const FVector Root = Head.Location + (Side * (Fan * 0.32f) - Forward * 0.55 - FVector::UpVector * 0.10) * R;
        const FVector End = Root - Forward * (Reach * R * Trail)
            + (Side * (Fan * 0.48f + Sway) + FVector::UpVector * (bInk ? -0.45f : 0.12f * Drift)) * (Length * R)
            + Bend * (I == 0 ? 0.85 : 0.42);
        const float Width = R * (I == 0 ? (bHeavy ? 0.40f : 0.32f) : 0.22f) * Launch * (1.f - Gap);
        const FVector Arc = Side * ((0.20f * Flip + Sway) * R * Trail);
        const float BallSize = R * (I == 0 ? (bHeavy ? 0.22f : 0.17f) : 0.20f) * (0.86f + 0.14f * Drift) * Launch;
        AppendJet(Out, Root, End, Arc, Head.FrameTravel, Width, Gap, BallSize * Density, Tail, Tip);
    }
}

void USlimeCombatVfxComponent::AppendBloom(const FGelContact& Hit, float Time)
{
    const float Expand = 1.f - FMath::Square(1.f - Time);
    const float Fade = 1.f - FMath::SmoothStep(0.28f, 1.f, Time);
    if (Fade < 0.04f) return;
    const FVector Normal = Hit.Rotation.GetAxisX();
    const float R = Hit.Radius;
    FSlimeVisualBlob Crown;
    Crown.Rotation = Hit.Rotation;
    Crown.Scale3D = FVector(0.46f - 0.4f * Expand, 0.95f + 0.54f * Expand, 0.95f + 0.54f * Expand) * (R * Fade / 50.f);
    Crown.Location = Hit.Point + Normal * (Crown.Scale3D.X * 50.f);
    const EZMGelProfile Paint = Hit.Profile == EZMGelProfile::Heavy ? EZMGelProfile::Honey :
        Hit.Profile == EZMGelProfile::Ink ? EZMGelProfile::Dye : EZMGelProfile::Bloom;
    Crown.Pulse = float(Paint) + 0.34f * Time;
    PushGel(Crown, true);
    if (!Hit.bPetals) return;
    for (int32 I = 0; I < 6; ++I)
    {
        const float Angle = I * UE_PI / 3.f + Time * 0.23f;
        const FVector Radial = Hit.Rotation.RotateVector(FVector(0, FMath::Cos(Angle), FMath::Sin(Angle)));
        const float Lobe = I % 2 == 0 ? 1.f : 0.74f;
        FSlimeVisualBlob Petal;
        Petal.Location = Hit.Point + (Radial * (0.56f + 2.26f * Expand * Lobe) + Normal * (0.28f + 0.79f * Expand)) * R;
        Petal.Rotation = (Radial + Normal * Expand).ToOrientationQuat();
        Petal.Scale3D = FVector(0.81f,0.34f,0.32f) * (R * Fade * Lobe / 50.f);
        Petal.Pulse = float(Paint == EZMGelProfile::Bloom || I % 2 == 0 ? EZMGelProfile::Petal : Paint);
        PushGel(Petal, true);
    }
}
