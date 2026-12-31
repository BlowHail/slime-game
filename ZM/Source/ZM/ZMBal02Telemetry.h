#pragma once
// Observation-only numeric accumulator; no Engine dependency, allocation or RNG.
// Channel IDs are stable and documented in BAL02_QA.md.
#include <cstdint>
namespace ZMBal02
{
enum class Source : std::uint8_t
{
    Other=0, Barrage=1, InkShot=2, DerivedProjectile=3, MawStrike=4,
    ChompStrike=5, InkWhip=6, DashHit=7, LungeHit=8, Recall=9,
    Proc=10, Burn=11, AuraEat=12, ChompPreEat=13, ChompPostEat=14,
    DashEat=15, LungeEat=16, Turf=17, SlideAcid=18, KillExplosion=19, InkSplash=20, DevourPulse=21, PuddleCrystalSpike=22, PredatorDashExit=23, Count=24
};
struct Channel
{
    int CastEvents=0, Projectiles=0, LandedProjectiles=0, TargetAttempts=0, PositiveHits=0;
    int DamageKills=0, Eats=0;
    double DamageHP=0, EatenHP=0, MaxEatFraction=0;
};
struct Room
{
    Channel Ch[static_cast<unsigned>(Source::Count)]{};
    int PoolSpawned=0, ActorSpawned=0, BossSpawned=0, PlayerHits=0;
    int AuraBatches=0, AuraMaxBatch=0, AuraLastEats=0;
    double SpawnHP=0, BossHP=0, PlayerHPLost=0, ShieldLost=0, HealHP=0, ShieldGained=0;
    double TickSeconds=0, DevourFrenzySeconds=0, HuntFrenzySeconds=0;
    double LastAuraTime=-1, MinAuraGap=-1;
    bool BossFirstHit=false;
    Channel& At(Source S) { return Ch[static_cast<unsigned>(S)]; }
    const Channel& At(Source S) const { return Ch[static_cast<unsigned>(S)]; }
    void Cast(Source S,int N) { auto& C=At(S); ++C.CastEvents; C.Projectiles+=N; }
    void Emit(Source S,int N) { At(S).Projectiles+=N; }
    void Land(Source S) { ++At(S).LandedProjectiles; }
    void Hit(Source S,double HP,bool Kill) {
        auto& C=At(S); ++C.TargetAttempts;
        if(HP>0) { ++C.PositiveHits; C.DamageHP+=HP; if(Kill) ++C.DamageKills; }
    }
    void Eat(Source S,double HP,double MaxHP) {
        auto& C=At(S); ++C.Eats; C.EatenHP+=HP;
        double Fraction=MaxHP>0?HP/MaxHP:0;
        if(Fraction>C.MaxEatFraction) C.MaxEatFraction=Fraction;
    }
    void Spawn(bool Pool,bool Boss,double HP) {
        if(Pool) ++PoolSpawned; else ++ActorSpawned;
        if(Boss) { ++BossSpawned; BossHP+=HP; }
        SpawnHP+=HP;
    }
    void Taken(double HP,double Shield) { ++PlayerHits; PlayerHPLost+=HP; ShieldLost+=Shield; }
    void Heal(double HP) { HealHP+=HP; }
    void Shield(double HP) { ShieldGained+=HP; }
    void Tick(double Dt,double Devour,double Hunt) {
        TickSeconds+=Dt; DevourFrenzySeconds+=Devour; HuntFrenzySeconds+=Hunt;
    }
    void AuraBatch(double Time) {
        const int Total=At(Source::AuraEat).Eats;
        const int Eaten=Total-AuraLastEats;
        AuraLastEats=Total;
        if(Eaten<=0) return;
        ++AuraBatches;
        if(Eaten>AuraMaxBatch) AuraMaxBatch=Eaten;
        if(LastAuraTime>=0) {
            const double Gap=Time-LastAuraTime;
            if(MinAuraGap<0 || Gap<MinAuraGap) MinAuraGap=Gap;
        }
        LastAuraTime=Time;
    }
};
}
