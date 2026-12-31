#pragma once
// TEST_ONLY immutable version dispatch. Original V2 and approved V3 cores unchanged.
#include "Mon01VATDriveTest.h"
#include "Mon01VATDriveV3Trial.h"
namespace MON01VATVersioned {
using Input=MON01VATTest::Input;
using Packet=MON01VATTest::Packet;
inline MON01VATV3Trial::Input ToV3(const Input& i) {
    MON01VATV3Trial::Input v;
    v.dt=i.dt;v.dx=i.dx;v.dy=i.dy;v.forwardX=i.forwardX;v.forwardY=i.forwardY;
    v.scale=i.scale;v.windupRemaining=i.windupRemaining;v.chargeRemaining=i.chargeRemaining;
    v.wpoEnabled=i.wpoEnabled;v.frozen=i.frozen;return v;
}
template<class P> inline Packet Convert(P p){return {p.row,p.weight,p.previousRow,p.previousWeight};}
struct Drive {
    MON01VATTest::Drive v2;
    MON01VATV3Trial::Drive v3;
    bool useV3=false,initialized=false,enabledLast=true,suppressMotionVector=false;
    uint64_t serial=0;
    double yaw=0,previousYaw=0;
    template<class D> void sync(const D& d){
        initialized=d.initialized;enabledLast=d.enabledLast;suppressMotionVector=d.suppressMotionVector;
        serial=d.serial;yaw=d.yaw;previousYaw=d.previousYaw;
    }
    void spawn(uint64_t id,double phase,double fx,double fy,bool enabled,double stamp,bool version3=false){
        useV3=version3;
        if(useV3){v3.spawn(id,phase,fx,fy,enabled,stamp);sync(v3);}
        else {v2.spawn(id,phase,fx,fy,enabled,stamp);sync(v2);}
    }
    void onWindupStart(double s){if(useV3)v3.onWindupStart(s);else v2.onWindupStart(s);}
    void onChargeStart(double s){if(useV3)v3.onChargeStart(s);else v2.onChargeStart(s);}
    void onWindupCancel(double s){if(useV3)v3.onWindupCancel(s);else v2.onWindupCancel(s);}
    void freeze(){if(useV3){v3.freeze();sync(v3);}else{v2.freeze();sync(v2);}}
    void step(const Input& i,double t){if(useV3){v3.step(ToV3(i),t);sync(v3);}else{v2.step(i,t);sync(v2);}}
    Packet packet(bool enabled=true)const{return useV3?Convert(v3.packet(enabled)):v2.packet(enabled);}
};
struct GhostDrive {
    MON01VATTest::GhostDrive v2;
    MON01VATV3Trial::GhostDrive v3;
    bool useV3=false,init=false,suppressMotionVector=false;
    double yaw=0,previousYaw=0;
    template<class D> void sync(const D& d){init=d.init;suppressMotionVector=d.suppressMotionVector;yaw=d.yaw;previousYaw=d.previousYaw;}
    void start(const Drive& d,bool enabled){
        useV3=d.useV3;
        if(useV3){v3.start(d.v3,enabled);sync(v3);}else{v2.start(d.v2,enabled);sync(v2);}
    }
    void step(double age,bool enabled){if(useV3){v3.step(age,enabled);sync(v3);}else{v2.step(age,enabled);sync(v2);}}
    Packet packet(bool enabled=true)const{return useV3?Convert(v3.packet(enabled)):v2.packet(enabled);}
};
}
