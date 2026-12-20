// Fixed slots, compact active prefix. Sleeping slots keep immutable seeds only.
NextLive=Slot<min(ActiveCount,BodyCount)?1:0;

// Rendering is a separate mask. Preserve every live simulation slot and its neighbors.
int every = clamp(Stride,1,4);
// A fixed step aliases the spiral seed distribution. Jitter one representative per group.
uint groupKey = uint(Slot / every) * 0x9e3779b9u;
groupKey ^= groupKey >> 16;
groupKey *= 0x7feb352du;
groupKey ^= groupKey >> 15;
int representative = int(groupKey % uint(every));
VisibleSlot = (Stride>0 && NextLive==1 && Slot % every == representative) ? 1 : 0;
NextFoot=FootWS;NextGuide=0;NextPulse=0;NextWake=0;NextTrail=0;NextPlastic=0;
NextSpeed=0;NextCorrection=0;Origin=0;NewPos=FootWS;
Support=0;FloorZ=-80.0;Fade=0;BeadScale=0;
#if GPU_SIMULATION
if(NextLive==1){
bool waking=Live==0;
float scale=pow(max(Volume,0.0),1.0/3.0);
float norm=pow(float(max(1,BodyCount))/float(max(1,ActiveCount)),1.0/3.0);
float3 shape=Rest*(norm*scale);
float3 airShape=AirRest*(norm*scale*38.15);
float3 unit=UnitRest*norm;
float dt=clamp(DeltaSec,0.0002,0.045);
float retiring=Slot>=TargetCount?saturate(float(ActiveCount-Slot)/max(1.0,min(200.0,ActiveCount*0.25))):1.0;
Fade=min(retiring,min(1.0,OldFade+dt*18.0));
float jitter=frac(sin((float(Slot)+0.5)*12.871)*432.345);
BeadScale=float3(1,1,1)*lerp(0.033,0.039,jitter)*1.58740105*sqrt(Fade)*(every>1?1.55:1.0);
float3 travel=FootWS-LastFoot;
float3 speed=travel/max(0.0002,DeltaSec);
speed*=min(1.0,1800.0/max(1.0,length(speed)));
float3 dv=speed-LastSpeed;
float3 x=PosWS-LastFoot;
float3 v=VelWS-LastSpeed;
float h=saturate(unit.z);
float low=1.0-smoothstep(0.0,0.87,h);
float drag=clamp(GroundDrag,0.0,1.5);
float inertiaGain=clamp(Inertia,0.0,2.0);
float recovery=clamp(TrailRecovery,0.15,1.5);
// Dynamic contact plane. No foot-level clipping in flight.
bool flying=Airborne;
float air=lerp(waking && flying?1.0:Pulse.x,flying?1.0:0.0,1.0-exp(-dt*(flying?27.0:32.0)));
float rise=flying?max(0.0,Pulse.y+travel.z):0.0;
float hit=(!flying && Pulse.x>0.65 && LastSpeed.z< -65.0)?saturate(-LastSpeed.z/300.0):0.0;
float compression=max(Pulse.z*exp(-dt*8.5),hit*clamp(LandingSquash,0.0,0.62));
float restFloor=0.05;
NextPulse=float3(air,rise,compression);
float shell=saturate(length(unit.xy));
float lag=recovery*(0.064+0.205*low*(0.4+0.6*shell));
float2 memory=lerp(Wake.xy,speed.xy,1.0-exp(-dt/lag));
float memorySpeed=length(memory);
float glide=saturate(memorySpeed/800.0);
float2 forward=memory/max(15.0,memorySpeed);
float along=dot(shape.xy,forward);
float rear=saturate((-along/max(scale,0.001)+5.0)/45.0);
float front=smoothstep(-5.0,39.0,along/max(scale,0.001));
float skirt=rear*rear*low;
float pullback=clamp(TrailLength,0.0,110.0)*glide*drag/0.7;
float2 offset=-forward*min(108.0,scale*pullback*(0.04+0.96*skirt+0.035*h));
offset-=(shape.xy-forward*along)*(glide*skirt*0.42);
float2 newTrail=lerp(Trail.xy,offset,1.0-exp(-dt/0.042));
NextTrail=float3(newTrail,glide);
NextWake=float3(memory,0.0);
// Ground motion: lower the body and its leading edge, widen the footprint.
float flat=clamp(MoveFlatten,0.0,0.60)*glide;
float nose=clamp(FrontFlatten,0.0,0.55)*glide*front;
float heightScale=max(0.30,(1.0-flat)*(1.0-compression));
float3 ground=shape;
float2 side=shape.xy-forward*along;
ground.xy=(shape.xy+side*(rsqrt(1.0-flat)-1.0)+forward*along*flat*0.20)*rsqrt(max(0.45,1.0-compression));
ground.xy+=newTrail;
ground.z=restFloor+shape.z*heightScale*(1.0-nose)*(1.0-0.50*glide*rear*low);
// V092_SLAP_BEGIN
// Directional pseudopod whip & 3-hit slap deformation. Zero effect when SlapState.x == 0.
float slapMag = abs(SlapState.x);
if (slapMag > 0.001 && !flying) {
    float2 aim = SlapDir.xy;
    float aimLen = length(aim);
    aim = aimLen > 0.001 ? (aim / aimLen) : float2(1.0, 0.0);
    float2 aimRight = float2(-aim.y, aim.x);
    float sideMode = SlapDir.z;
    float phase = clamp(SlapState.x, -1.0, 1.0);
    float sweep = clamp(SlapState.y, -1.0, 1.0);
    float reach = clamp(SlapState.z, 0.0, 155.0);
    float invR = rcp(max(12.0, 42.0 * scale));
    float fCoord = dot(shape.xy, aim) * invR;
    float rCoord = dot(shape.xy, aimRight) * invR;
    float coil = saturate(-phase);
    if (coil > 0.001) {
        float upper = smoothstep(0.05, 0.85, h);
        float backPull = (20.0 * scale) * coil * (0.35 + 0.65 * upper);
        ground.xy -= aim * backPull;
        ground.xy += aimRight * (sideMode * 18.0 * scale * coil * upper);
        ground.xy -= aimRight * (rCoord * 8.0 * scale * coil);
        ground.z *= (1.0 + 0.30 * coil * upper);
    }
    float strike = saturate(phase);
    if (strike > 0.001) {
        float frontMask = smoothstep(-0.25, 0.58, fCoord);
        float tipMask = smoothstep(0.10, 0.88, fCoord);
        float upperMask = smoothstep(0.02, 0.55, h);
        if (abs(sideMode) > 0.25) {
            float swingAngle = sideMode * sweep * 0.96;
            float ca = cos(swingAngle), sa = sin(swingAngle);
            float2 whipDir = float2(aim.x * ca - aim.y * sa, aim.x * sa + aim.y * ca);
            float2 whipRight = float2(-whipDir.y, whipDir.x);
            float armReach = reach * strike * (0.28 * frontMask + 0.72 * tipMask) * (0.55 + 0.45 * upperMask);
            float pinch = frontMask * (1.0 - 0.62 * tipMask) * strike;
            float tipClub = tipMask * strike;
            ground.xy -= aim * ((1.0 - frontMask) * 9.0 * scale * strike);
            ground.xy += whipDir * armReach;
            ground.xy -= whipRight * (dot(shape.xy, whipRight) * 0.40 * pinch);
            ground.xy += whipRight * (dot(shape.xy, whipRight) * 0.32 * tipClub);
            float archLift = sin(saturate(frontMask) * 3.14159) * (10.0 * scale) * strike * upperMask;
            ground.z = max(restFloor + 2.2, ground.z * lerp(1.0, 0.38, tipMask * strike) + archLift);
        } else {
            float slamReach = reach * 1.15 * strike * (0.30 * frontMask + 0.70 * tipMask);
            float fanSpread = (30.0 * scale) * strike * frontMask;
            ground.xy -= aim * ((1.0 - frontMask) * 11.0 * scale * strike);
            ground.xy += aim * slamReach;
            ground.xy += aimRight * (rCoord * fanSpread);
            ground.z = max(restFloor + 2.0, ground.z * lerp(1.0, 0.32, frontMask * strike));
        }
    }
    float gLen = length(ground.xy);
    if (gLen > 202.0) { ground.xy *= (202.0 / gLen); }
}
// V092_SLAP_END
// Air guide has the same volume but a continuous, round underside. The top leads the skirt.
float up=saturate(speed.z/365.0);
float down=saturate(-speed.z/385.0);
float stretch=1.0+clamp(JumpStretch,0.0,0.85)*(up+0.46*down)*smoothstep(0.0,18.0,rise);
float3 freeShape=airShape*float3(rsqrt(stretch),rsqrt(stretch),stretch);
freeShape.z+=(39.0-2.8*up+1.5*down)*scale;
freeShape.xy+=0.12*newTrail;
float flightMix=air*saturate(AirRoundness);
float3 guide=lerp(ground,freeShape,flightMix);
// Probe the actual tread under this column. No infinite virtual floor at the foot.
float maxDepth=clamp(MaxDrop,0.0,38.0)*scale;
if(!flying){
float2 errorXY=x.xy-guide.xy;
float2 column=guide.xy+errorXY*min(0.78,12.0/max(0.001,length(errorXY)));
float3 test=FootWS+float3(waking?guide.xy:column,4.0);
float dist;float3 nearPos,sn,sv;
Rigid.GetClosestPoint(test,dt,1.0,dist,nearPos,sn,sv);
bool valid=dot(sn,sn)>0.5;
float edgeDistance=max(0.0,dist)*length(sn.xy);
float supportRange=max(2.0,SupportDistance);
float coverage=1.0-smoothstep(0.4,supportRange,edgeDistance);
float grade=1.0-smoothstep(4.0,supportRange+5.0,dist*sn.z-4.0);
Support=(valid && sn.z>0.25 && dist>=0.0)?coverage*grade:0.0;
float level=clamp(4.0-dist*sn.z+2.857,-maxDepth,3.0);
// Near a lip, a vertical face or trim can be nearer than the surface supporting
// this column. Check top-facing box projections before deciding it is unsupported.
if(Support<0.999){
    int beginIdx,boxes;
    Rigid.GetNumBoxes(boxes);
    Rigid.GetBoxElementsStartIndex(beginIdx);
    [loop] for(int b=0;b<boxes;b++){
        float3 cp,cn,cv;
        Rigid.GetElementPoint(test,dt,1.0,beginIdx+b,cp,cn,cv);
        float drop=FootWS.z-cp.z;
        if(cn.z>0.55 && drop>=-2.0 && drop<supportRange+4.0){
            float cover=(1.0-smoothstep(0.3,supportRange,length(test.xy-cp.xy)))*(1.0-smoothstep(4.0,supportRange+4.0,drop));
            if(cover>Support){Support=cover;level=clamp(2.857-drop,-maxDepth,3.0);valid=true;}
        }
    }
}
// A vertical wall can be the nearest collider even when standing on solid ground.
float overhang=valid?(1.0-Support)*smoothstep(2.0,7.5,dist):0.0;
float sag=overhang*maxDepth*saturate(EdgeSag)*low*(1.0-air);
    guide.z+=low*Support*level-sag;
    FloorZ=lerp(-maxDepth,level,Support);
    if(valid && abs(sn.z)<0.20 && dist<4.0) FloorZ=max(FloorZ,-1.2);
    // A finite lower safety limit is never considered an adhesive surface.
    if(!valid)FloorZ=-maxDepth;
}
float3 carried=(guide-Guide)*lerp(0.78,0.96,max(max(air,compression),saturate(slapMag)*0.85));
carried.z=clamp(carried.z,-7.0,12.0);
float3 start=x+carried;
if(waking){
    start=guide;v=0.0;dv=0.0;
}
// Advective motion has to respect the same contact as free velocity.
// A small fraction of the wet edge sticks longer, stretching existing neighbor pairs.
float strength=saturate(AdhesionStrength);
float wetLength=length(Surface);
float wet=saturate(wetLength);
float3 normal=Surface/max(wetLength,0.0001);
float3 motion=travel+carried;
float3 slide=motion-normal*dot(normal,motion);
float debt=length(start-guide);
float sticky=step(0.974,frac(0.754877666*float(ExecIndex()+1)));
float strain=1.0-smoothstep(1.0,lerp(4.5,25.0,sticky),debt);
float vertical=1.0-saturate(normal.z);
float attach=wet*strain*(flying?0.0:1.0);
float slidingDrag=saturate(SurfaceFriction)*(0.080+0.20*vertical+0.88*sticky*strength);
float peel=dot(normal,motion);
float3 dragShift=slide*slidingDrag+normal*max(0.0,peel)*strength*(0.16+0.64*vertical+sticky*0.35);
start-=dragShift*attach*min(1.0,15.0/max(1.0,length(dragShift)));
// Limit accumulated carry debt while the core clears a step.
if(!flying){
    float2 drift=start.xy-guide.xy;
    start.xy=guide.xy+drift*min(1.0,15.0/max(0.001,length(drift)));
    start.z=max(start.z,FloorZ);
}
float3 slip=start-guide;
float yield=saturate((length(slip)-1.35)/3.5);
float pliability=saturate(Plasticity);
float3 flow=lerp(Plastic,slip,1.0-exp(-dt*yield*4.2*pliability));
flow*=exp(-dt*(0.55+0.9*air+3.0*(1.0-pliability)));
flow*=min(1.0,7.0/max(0.0001,length(flow)));
NextPlastic=flow;
NextGuide=guide;
float3 err=guide+flow-start;
float retain=saturate(ShapeRetention);
float stiffness=21.0+82.0*retain;
float resistance=lerp(0.09+0.22*retain,1.0,smoothstep(0.0,7.0,length(err)));
v.xy-=dv.xy*(0.046+0.092*h)*inertiaGain;
v.z-=dv.z*(0.025+0.09*low)*inertiaGain;
v.xy+=shape.xy*0.55*hit;
float damp=clamp(Damping,0.65,3.0)*1.18*sqrt(stiffness);
v=(v+dt*(err*(stiffness*resistance)-float3(0,0,clamp(GravityStrength,0.0,980.0)*(1.0-air)*scale*lerp(0.35,1.0,saturate(Settling)))))/(1.0+dt*damp);
v.xy/=1.0+dt*(1.0-air)*drag*low*3.5;
float3 pred=start+v*dt;
pred.z=max(pred.z,FloorZ);
if(dot(travel,travel)>3600.0 || DeltaSec>0.15){
    pred=guide;start=guide;NextGuide=guide;NextPulse=0;NextWake=0;NextTrail=0;NextPlastic=0;speed=0;
}
Origin=start;
NextCorrection=float3(0,0,0);
NextFoot=FootWS;
NextSpeed=speed;
NewPos=FootWS+pred;
}
#endif