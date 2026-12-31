#pragma once
// Pure policy for the explicitly opt-in first-five-room Maw experiment.
// Does not alter the existing ability/target eligibility (including heavy permission).
#include <cmath>
namespace ZMBal02Tune
{
constexpr float OpeningPreChompCap = .75f;
constexpr float MaxPreChompCap = .85f;
constexpr float MawOpeningHealthBonus = .10f;
constexpr float ChompNutritionScale = .75f;
constexpr bool Active(bool Sandbox,bool V01,bool Observe,bool Requested,bool Refused,int Room)
{
    return Sandbox && V01 && Observe && Requested && !Refused && Room>=1 && Room<=5;
}
inline float PreChompCap(float HealthPctBonus)
{
    // Opening Maw itself grants +10pp. Only earned extra percentage points
    // raise the new pre-damage ratio ceiling; the old fixed threshold still applies.
    const float Extra = HealthPctBonus-MawOpeningHealthBonus;
    const float Earned = std::isfinite(Extra) && Extra>0.f ? Extra : 0.f;
    const float Cap=OpeningPreChompCap+Earned;
    return Cap>MaxPreChompCap ? MaxPreChompCap : Cap;
}
inline bool WithinPreChompCap(float HP,float MaxHP,float HealthPctBonus)
{
    return std::isfinite(HP) && std::isfinite(MaxHP) && HP>0.f && MaxHP>0.f
        && HP<=MaxHP*PreChompCap(HealthPctBonus);
}
inline float PermanentGrowth(float OriginalGrowth,bool ChompTune,bool FromCore,bool RogueGrowth)
{
    // Only the two Chomp consumption rewards use the new scale.
    return ChompTune && !FromCore && RogueGrowth ? OriginalGrowth*ChompNutritionScale : OriginalGrowth;
}
}
