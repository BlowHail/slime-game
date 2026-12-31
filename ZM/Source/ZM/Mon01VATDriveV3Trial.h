#pragma once
// MON01 VAT-DRIVE isolated reference core. Standard C++17; no Unreal dependency.
// NOT production code. Uses V3 expanded atlas, preserves original V2 row layout, no gameplay effects.
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>

namespace MON01VATV3Trial {
constexpr double Pi = 3.14159265358979323846;
constexpr double MovePeriod = 0.28, BaseHz=1.0/MovePeriod, IdlePeriod=0.8;
constexpr double MeasuredSupportCmS = 47.607421875;
constexpr double MaxHz = 5.0, FrequencyTau=0.060, AmplitudeTau=0.075;
constexpr double FadeOutSeconds=0.035, FadeInSeconds=0.045;
constexpr double MoveEnterCmS=8.0, MoveExitCmS=3.0;
constexpr double MaxStep=0.5, MaxReasonablePlanarSpeed=1100.0;
constexpr double TeleportMinCm=120.0;
constexpr int OldStride=7, ExtendedStride=11;
enum class Clip : uint8_t { Rest, Idle, Move, Attack, Death, FastForward, StrafeLeft, StrafeRight, Backward };
enum class Mode : uint8_t { IdleMove, Windup, Charge, Death };
struct Pose { float row=0.0f, weight=0.0f; };
struct Packet { float row=0, weight=0, previousRow=0, previousWeight=0; };
static_assert(sizeof(Packet)==4*sizeof(float), "4 extra float protocol");
// Component-level debug WPO history cut persists through every read-only
// Submit of the same physical simulation epoch, even pause/no-step repeats.
// No animation/phase advancement occurs here.
struct HistoryCutLatch {
    uint64_t epoch=0; bool valid=false;
    void clear(){valid=false;}
    void mark(uint64_t e){epoch=e;valid=true;}
    bool cut(uint64_t e)const{return valid&&epoch==e;}
};
struct Tag {
    Clip clip=Clip::Rest; uint64_t event=0;
    bool operator==(const Tag& b)const{return clip==b.clip && event==b.event;}
    bool operator!=(const Tag& b)const{return !(*this==b);}
};
struct Target { Tag tag{}; double row=0, weight=0; };
struct Input {
    double dt=0;
    double dx=0, dy=0; // actual after collision/avoidance, cm; not desired velocity
    double forwardX=1, forwardY=0; // actual current heading or ChargeDir used by renderer
    double scale=1, windupRemaining=0, chargeRemaining=0;
    bool wpoEnabled=true, frozen=false;
};
inline double clamp(double x,double lo,double hi){return std::max(lo,std::min(hi,x));}
inline double sat(double x){return clamp(x,0.0,1.0);}
inline bool finite(double x){return std::isfinite(x);}
inline double safe(double x,double fallback=0){return finite(x)?x:fallback;}
inline double frac(double x){x=safe(x);return x-std::floor(x);}
inline double signeddelta(double from,double to){return std::remainder(to-from,2*Pi);}
inline double approach(double x,double y,double amount){return x<y?std::min(y,x+amount):std::max(y,x-amount);}
inline Mode GetMode(double w,double c){return c>0?Mode::Charge:(w>0?Mode::Windup:Mode::IdleMove);}
inline double AttackAge(double w,double c){
    if(c>0)return clamp(0.38+(0.24-c),0.38,0.62);
    if(w>0)return clamp(0.38-w,0.0,0.38);
    return -1.0;
}
inline double ClipRow(Clip clip,double tOrPhase){
    switch(clip){
        case Clip::Rest:return 0.0;
        case Clip::Idle:return 1.0+frac(tOrPhase)*40.0;
        case Clip::Move:return 42.0+frac(tOrPhase)*28.0;
        case Clip::FastForward:return 128.0+frac(tOrPhase)*28.0;
        case Clip::StrafeLeft:return 157.0+frac(tOrPhase)*28.0;
        case Clip::StrafeRight:return 186.0+frac(tOrPhase)*28.0;
        case Clip::Backward:return 215.0+frac(tOrPhase)*28.0;
        case Clip::Attack:{
            double t=clamp(safe(tOrPhase),0.0,0.62);
            return t<=0.38?71+t*50:t<=0.44?90+(t-0.38)*100:96+(t-0.44)*50;
        }
        case Clip::Death:{
            double t=clamp(safe(tOrPhase),0.0,0.26);
            return t<=0.12?106+t*50:112+(t-0.12)*100;
        }
    }
    return 0.;
}
// If row reaches a clip end, the upper sample stays at that clip's last row.
// Vertex shader must use these exact endpoints; never interpolate into next clip.
inline int ClipLast(double row){
    if(row<1)return 0;
    if(row<42)return 41;
    if(row<71)return 70;
    if(row<106)return 105;
    if(row<127)return 126;
    if(row<128)return 127; // Guard, never emitted.
    if(row<157)return 156;
    if(row<186)return 185;
    if(row<215)return 214;
    return 243;
}
struct Rows {int a=0,b=0; float alpha=0;};
inline Rows SelectRows(float x){
    double r=clamp(safe(x),0,243);int a=int(std::floor(r));
    return {a,std::min(a+1,ClipLast(r)),float(r-a)};
}
// Fully continuous position displacement across arbitrary interrupted transitions:
// fade old frozen row to *zero displacement*, then switch row at exactly zero,
// then fade to new target. A queued state can change during fade, but we still
// reach zero before switching; cannot jump by resuming a moving timeline midfade.
// Existing gameplay state/time is never delayed. Known transition visual latency.
struct Blend {
    Tag active{};
    Pose current{}, previous{};
    bool fadingOut=false;
    uint64_t switches=0;
    void reset(){*this=Blend{};}
    void freeze(){previous=current;}
    void drive(double dt,const Target& target,double fadeOutSeconds=FadeOutSeconds) {
        previous=current;
        if(!(dt>0) || !finite(dt))return;
        if(target.tag!=active)fadingOut=true;
        if(fadingOut){
            double timeToZero=double(current.weight)*fadeOutSeconds;
            if(dt<timeToZero){
                current.weight=float(sat(double(current.weight)-dt/fadeOutSeconds));
                return; // row frozen, remains in old source clip
            }
            dt-=timeToZero;
            current.weight=0;
            active=target.tag;
            current.row=float(target.row);
            fadingOut=false;++switches;
            // Note: switching at zero displacement is exact, even if target
            // changed again since fade started. Remaining dt used to fade in.
        } else current.row=float(target.row);
        current.weight=float(sat(approach(current.weight,sat(target.weight),dt/FadeInSeconds)));
    }
    Packet packet(bool enabled=true)const{
        if(!enabled)return {};
        return {current.row,current.weight,previous.row,previous.weight};
    }
};
struct Drive {
    uint64_t serial=0, attackEvent=0;
    bool initialized=false, attackOpen=false, exactAttackStart=false;
    Clip gait=Clip::Move; // preserved low-speed forward V2; other gaits only select baked row
    bool locomotionMove=false, enabledLast=true, suppressMotionVector=false;
    double phase=0, idlePhase=0, frequency=0, amplitude=0; // phase in cycles [0,1)
    double actualWorldSpeed=0, actualForwardLocalSpeed=0, desiredHz=0, desiredAmp=0;
    double yaw=0, previousYaw=0;
    double attackStartedAt=-1, chargeStartedAt=-1, cancelledAt=-1, sampledAttackAge=-1;
    double simClock=0;
    uint64_t steps=0;
    Blend blend{};
    void spawn(uint64_t id,double legacyPhaseRadians,double fx,double fy,bool enabled,double spawnSimTime=0) {
        *this=Drive{};
        serial=id; initialized=true; enabledLast=enabled;
        phase=frac(legacyPhaseRadians/(2*Pi));idlePhase=phase;
        yaw=(finite(fx)&&finite(fy)&&std::hypot(fx,fy)>1e-8)?std::atan2(fy,fx):0.;
        previousYaw=yaw;simClock=safe(spawnSimTime);
        // Spawn rest; first real simulation step can start fading Idle or Move.
    }
    void onWindupStart(double stamp){
        ++attackEvent;attackOpen=true;exactAttackStart=true;
        attackStartedAt=safe(stamp);chargeStartedAt=-1;cancelledAt=-1;
    }
    void onChargeStart(double stamp){
        if(!attackOpen){
            ++attackEvent;attackOpen=true;exactAttackStart=false;
            attackStartedAt=safe(stamp)-0.38;
        }
        chargeStartedAt=safe(stamp);
    }
    void onWindupCancel(double stamp){
        if(attackOpen){cancelledAt=safe(stamp);attackOpen=false;}
    }
    void freeze(){
        // Actual Lab freeze stops live animation, but ghosts tick by their own Age.
        blend.freeze();previousYaw=yaw;suppressMotionVector=false;
    }
    Target makeTarget(double w,double c){
        sampledAttackAge=AttackAge(w,c);
        if(sampledAttackAge>=0){
            if(!attackOpen){
                // Defensive only for injected/test-spawned active timers. Actual
                // source hook records WindupStart precisely; don't mislabel fallback.
                ++attackEvent;attackOpen=true;exactAttackStart=false;
                attackStartedAt=simClock-sampledAttackAge;
                if(c>0)chargeStartedAt=simClock-(0.24-c);
            }
            return {{Clip::Attack,attackEvent},ClipRow(Clip::Attack,sampledAttackAge),1.};
        }
        attackOpen=false;
        if(locomotionMove)return {{gait,0},ClipRow(gait,phase),amplitude};
        return {{Clip::Idle,0},ClipRow(Clip::Idle,idlePhase),1.};
    }
    void step(const Input& in,double stamp){
        suppressMotionVector=false;
        if(!initialized)return;
        if(in.frozen || !finite(in.dt) || in.dt<=1.e-6){freeze();return;}
        ++steps;
        simClock=safe(stamp,simClock+in.dt);
        previousYaw=yaw;
        const double fl=std::hypot(in.forwardX,in.forwardY);
        if(finite(fl)&&fl>1e-8)yaw=std::atan2(in.forwardY,in.forwardX); // preserve last heading if zero/invalid
        // No artificial yaw easing: maintain attack/telegraph heading. Quaternion
        // makes -pi/+pi crossing continuous; preserve yaw independently of phase.
        const double dt=in.dt;
        const double dist=(finite(in.dx)&&finite(in.dy))?std::hypot(in.dx,in.dy):-1.;
        bool cut=dist<0 || dt>MaxStep || dist>std::max(TeleportMinCm,MaxReasonablePlanarSpeed*dt);
        if(cut){
            // Large hitch/teleport/invalid observation: don't invent travel.
            // Explicit visual cut: neutral rest with both current/prev matching;
            // caller suppresses the previous transform as well for this sample.
            actualWorldSpeed=actualForwardLocalSpeed=desiredHz=desiredAmp=0;
            frequency=amplitude=0;locomotionMove=false;blend.reset();
            sampledAttackAge=AttackAge(in.windupRemaining,in.chargeRemaining);
            previousYaw=yaw;suppressMotionVector=true;enabledLast=in.wpoEnabled;
            return;
        }
        actualWorldSpeed=std::min(MaxReasonablePlanarSpeed,dist/dt);
        // Actual movement vector in the instance local basis; visual facing unchanged.
        // UE local Y is opposite the Blender source Y. Choose one of four
        // cardinal gaits, no new per-instance data. Direction switch has hysteresis.
        const double scale=clamp(safe(in.scale,1.),0.1,4.);
        const double dx=in.dx/dt,dy=in.dy/dt;
        const double x=(dx*std::cos(yaw)+dy*std::sin(yaw))/scale;
        const double y=(dx*std::sin(yaw)-dy*std::cos(yaw))/scale;
        const double speed=std::hypot(x,y);
        auto proj=[&](Clip c){if(c==Clip::StrafeLeft)return y;if(c==Clip::StrafeRight)return -y;if(c==Clip::Backward)return -x;return x;};
        Clip cardinal=std::abs(x)>=std::abs(y)?(x>=0?Clip::Move:Clip::Backward):(y>=0?Clip::StrafeLeft:Clip::StrafeRight);
        if(speed>MoveEnterCmS){
            // Keep prior sector if its projection remains within 0.12 of max.
            // This avoids boundary chatter but does not promise 360-degree foot lock.
            if(locomotionMove && proj(gait)>=proj(cardinal)-.12*speed)cardinal=gait;
            if(cardinal==Clip::Move||cardinal==Clip::FastForward){
                cardinal=(x>(gait==Clip::FastForward?60.:72.))?Clip::FastForward:Clip::Move;
            }
            gait=cardinal;
        }
        actualForwardLocalSpeed=std::min(MaxReasonablePlanarSpeed/scale,std::max(0.,proj(gait)));
        if(locomotionMove){if(speed<MoveExitCmS)locomotionMove=false;}
        else if(speed>MoveEnterCmS)locomotionMove=true;
        const double support=(gait==Clip::FastForward)?114.746093750000:(gait==Clip::StrafeLeft)?100.781250000000:(gait==Clip::StrafeRight)?100.781250000000:(gait==Clip::Backward)?101.318359375000:MeasuredSupportCmS;
        const double ratio=actualForwardLocalSpeed/support;
        desiredAmp=std::min(1.0,std::sqrt(std::max(0.0,ratio)));
        desiredHz=ratio>0?std::min(MaxHz,BaseHz*ratio/std::max(desiredAmp,1e-8)):0;
        // Exact first-order response and time integral for constant target
        // during this physical step. Phase uses bounded double, no absolute clock.
        const double ef=std::exp(-dt/FrequencyTau);
        const double increment=desiredHz*dt+(frequency-desiredHz)*FrequencyTau*(1-ef);
        phase=frac(phase+std::max(0.,increment));
        frequency=clamp(desiredHz+(frequency-desiredHz)*ef,0.,MaxHz);
        amplitude=sat(desiredAmp+(amplitude-desiredAmp)*std::exp(-dt/AmplitudeTau));
        idlePhase=frac(idlePhase+dt/IdlePeriod);
        // Timer-remnant is authoritative even when source Stun stops it.
        Target target=makeTarget(in.windupRemaining,in.chargeRemaining);
        if(!in.wpoEnabled){
            blend.reset();enabledLast=false;
            return;
        }
        if(!enabledLast){blend.reset();previousYaw=yaw;suppressMotionVector=true;}
        enabledLast=true;
        // Actual source sets Windup=.38 this step, at stamp; its
        // authoritative timer age is still zero. Do not retroactively use
        // the preceding dt for animation fading before the event existed.
        // Latch at this sample and start fade on the next elapsed step.
        const bool freshWindup = target.tag.clip==Clip::Attack && exactAttackStart &&
            std::abs(simClock-attackStartedAt)<=1.e-8 && target.tag!=blend.active;
        if(freshWindup){blend.previous=blend.current;blend.fadingOut=true;}
        else {
            auto newMove=[](Clip c){return c==Clip::FastForward||c==Clip::StrafeLeft||c==Clip::StrafeRight||c==Clip::Backward;};
            auto event=[](Clip c){return c==Clip::Attack||c==Clip::Death;};
            const bool newLocomotionTransition=blend.active!=target.tag && !event(blend.active.clip) && !event(target.tag.clip) && (newMove(blend.active.clip)||newMove(target.tag.clip));
            blend.drive(dt,target,newLocomotionTransition?.060:FadeOutSeconds);
        }
    }
    Packet packet(bool enabled=true)const{return blend.packet(enabled);}
};
struct GhostDrive {
    Blend blend{}; double age=0; bool init=false,enabledLast=true,firstPhysicalStep=true;
    double yaw=0,previousYaw=0; bool suppressMotionVector=false;
    uint64_t serial=0;
    void start(const Drive& alive,bool enabled) {
        *this=GhostDrive{};
        init=true;serial=alive.serial;enabledLast=enabled;
        // Preserve the last submitted visible pose, not the old live timer.
        blend=alive.blend; yaw=alive.yaw;previousYaw=yaw;
        if(!enabled)blend.reset();
        // Retire may run before this Tick's physical step (e.g. Burn) or after
        // the previous rendered snapshot. Age0 may never be submitted at all.
        // Conservatively suppress the handoff velocity at Age0 and first
        // positive-Age step; don't carry an ambiguous older live prev pose/yaw.
        blend.previous=blend.current;suppressMotionVector=true;
    }
    void step(double gameGhostAge,bool enabled){
        if(!init)return;
        gameGhostAge=clamp(safe(gameGhostAge,age),0.0,.26);
        const double dt=gameGhostAge-age;if(!(dt>0))return; // duplicate Age0 must keep suppression
        suppressMotionVector=firstPhysicalStep;firstPhysicalStep=false;
        age=gameGhostAge;previousYaw=yaw;
        if(!enabled){blend.reset();enabledLast=false;return;}
        if(!enabledLast){blend.reset();suppressMotionVector=true;}
        enabledLast=true;
        blend.drive(dt,{{Clip::Death,serial},ClipRow(Clip::Death,age),1.});
        if(suppressMotionVector)blend.previous=blend.current;
    }
    Packet packet(bool enabled=true)const{return blend.packet(enabled);}
};
} // namespace MON01VATV3Trial
