#pragma once
// Pure numeric experiment; deliberately independent of UE so the exact shipped
// calculations can also be verified in a small offline C++ harness.
#include <cmath>
namespace ZMBal01
{
enum class Kind { Standard, Elite, Bounty, Boss };
enum class Source { Pool, Crawler, Spitter, Golem, Boss };
constexpr bool Active(bool Enabled, int Room) { return Enabled && Room >= 1 && Room <= 5; }
inline float ActorHP(int Room) { constexpr float H[]={1.f,1.28f,1.55f,1.85f,2.15f}; return H[Room-1]; }
inline float PoolHP(int Room) { return 1.f + .18f*(Room-1); }
inline float EnemyDamage(int Room, Kind K) { return (1.f+.042f*(Room-1))*(K==Kind::Elite?1.15f:1.f); }
inline float SplitScale(int Count) { return 1.f/(1.f+.26f*(Count>1?Count-1:0)); }
inline float StackWeight(int Owned) { constexpr float W[]={1.f,.75f,.55f,.4f,.3f,.25f,.2f}; return W[Owned<0?0:Owned>6?6:Owned]; }
inline float RepeatWeight(int Owned) { return std::pow(.8f,static_cast<float>(Owned<0?0:Owned>3?3:Owned)); }
inline float NutritionDamage(float N) { return .5f*N/(1000.f+N); }
struct Wave { int Pool=0, Spitter=0, Golem=0; };
struct Plan { Wave Waves[2]; float ActorScale, PoolScale; };
inline Plan GetPlan(int R, Kind K)
{
    const float A=ActorHP(R), P=PoolHP(R);
    if(K==Kind::Elite) return {{{6+R,2,2},{8+R,2,1+R/4}},A*1.4f,P*1.2f};
    if(K==Kind::Bounty) return {{{18+R*2,1,0},{20+R*2,1,0}},A*.85f,P*.82f};
    return {{{10+R*2,1+(R>=2?R/3:0),R>=3?1:0},
        {12+R*2,1+R/2,1}},A,P};
}
inline double GoldBudget(int R, Kind K)
{
    constexpr double G[]={22,24,26,32,55};
    return G[R-1]*(K==Kind::Elite?1.45:K==Kind::Bounty?1.20:1.);
}
// Expected original continuous drop weights; no per-mob minimum of one.
inline double Weight(int R, Source S, float RewardScale=1.f)
{
    int B=(R-1)/3;
    if(S==Source::Boss) return 14.*(8+2*B);
    const int Base=(S==Source::Crawler||S==Source::Pool)?2:3;
    return (S==Source::Golem?4.:2.)*(Base+B)*RewardScale;
}
inline double TotalWeight(int R, Kind K)
{
    if(K==Kind::Boss) return Weight(R,Source::Boss)+2*Weight(R,Source::Crawler);
    const Plan P=GetPlan(R,K); double Total=0.;
    for(const auto& W:P.Waves) Total+=W.Pool*Weight(R,Source::Pool,.25f)+W.Spitter*Weight(R,Source::Spitter)+W.Golem*Weight(R,Source::Golem);
    return Total;
}
inline int AccumulateGold(double& Expected, double Increment, double Offset)
{
    const int Prior=static_cast<int>(std::floor(Expected+Offset+1e-9));
    Expected+=Increment;
    return static_cast<int>(std::floor(Expected+Offset+1e-9))-Prior;
}
inline int Price(float Base,int R,float Discount)
{
    const float X=float(R-1);
    const int P=static_cast<int>(std::floor(Base*(1.f+.08f*X+.004f*X*X)*Discount+.5f));
    return P<8?8:P;
}
inline int Fee(int R,float Discount)
{
    const float X=float(R-1);
    return static_cast<int>(std::floor(8.f*(1.f+.08f*X+.004f*X*X)*Discount+.5f));
}
inline bool OfferShop(int Next,int Gold,float Discount)
{
    return Next==4 && Gold>=25 && Gold>=Fee(Next-1,Discount)+Price(22.f,Next-1,Discount);
}
}
