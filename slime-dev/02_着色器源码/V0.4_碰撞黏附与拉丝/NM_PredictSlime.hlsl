// Work relative to the character's foot. The movement component supplies the flight state.
// A changing guide carries deformation, a yielded offset stores local plastic flow.
float dt=clamp(DeltaSec,0.0002,0.045);
float stepScale=clamp(pow(8000.0/max(float(BodyCount),1.0),1.0/3.0),0.65,1.65);
float3 travel=FootWS-LastFoot;
float3 speed=travel/max(0.0002,DeltaSec);
speed*=min(1.0,1800.0/max(1.0,length(speed)));
float3 dv=speed-LastSpeed;
float3 x=PosWS-LastFoot;
float3 v=VelWS-LastSpeed;
float h=saturate((Rest.z-1.91*stepScale)/64.1);
float low=1.0-smoothstep(0.0,0.87,h);
float drag=clamp(GroundDrag,0.0,1.5);
float inertiaGain=clamp(Inertia,0.0,2.0);
float recovery=clamp(TrailRecovery,0.15,1.5);
// Dynamic contact plane. No foot-level clipping in flight.
bool flying=Airborne;
float air=lerp(Pulse.x,flying?1.0:0.0,1.0-exp(-dt*(flying?27.0:32.0)));
float rise=flying?max(0.0,Pulse.y+travel.z):0.0;
float hit=(!flying && Pulse.x>0.65 && LastSpeed.z< -65.0)?saturate(-LastSpeed.z/300.0):0.0;
float compression=max(Pulse.z*exp(-dt*8.5),hit*clamp(LandingSquash,0.0,0.62));
float restFloor=1.91*stepScale;
FloorZ=flying?-47.0:1.75*stepScale;
NextPulse=float3(air,rise,compression);
float shell=saturate(length(Rest.xy)/42.0);
float lag=recovery*(0.064+0.205*low*(0.4+0.6*shell));
float2 memory=lerp(Wake.xy,speed.xy,1.0-exp(-dt/lag));
float glide=saturate(length(memory)/800.0);
float2 forward=memory/max(15.0,length(memory));
float along=dot(Rest.xy,forward);
float rear=saturate((-along+5.0)/45.0);
float front=smoothstep(-5.0,39.0,along);
float skirt=rear*rear*low;
float pullback=clamp(TrailLength,0.0,110.0)*glide*drag/0.7;
float2 offset=-forward*min(108.0,pullback*(0.04+0.96*skirt+0.035*h));
offset-=(Rest.xy-forward*along)*(glide*skirt*0.42);
float2 newTrail=lerp(Trail.xy,offset,1.0-exp(-dt/0.042));
NextTrail=float3(newTrail,glide);
NextWake=float3(memory,0.0);
// Ground motion: lower the body and its leading edge, widen the footprint.
float flat=clamp(MoveFlatten,0.0,0.60)*glide;
float nose=clamp(FrontFlatten,0.0,0.55)*glide*front;
float heightScale=max(0.30,(1.0-flat)*(1.0-compression));
float3 ground=Rest;
float2 side=Rest.xy-forward*along;
ground.xy=(Rest.xy+side*(rsqrt(1.0-flat)-1.0)+forward*along*flat*0.20)*rsqrt(max(0.45,1.0-compression));
ground.xy+=newTrail;
ground.z=restFloor+(Rest.z-restFloor)*heightScale*(1.0-nose)*(1.0-0.50*glide*rear*low);
// Air guide has the same volume but a continuous, round underside. The top leads the skirt.
float up=saturate(speed.z/365.0);
float down=saturate(-speed.z/385.0);
float stretch=1.0+clamp(JumpStretch,0.0,0.85)*(up+0.46*down)*smoothstep(0.0,18.0,rise);
float3 freeShape=AirRest*float3(rsqrt(stretch),rsqrt(stretch),stretch);
freeShape.z+=39.0-2.8*up+1.5*down;
freeShape.xy+=0.12*newTrail;
float flightMix=air*saturate(AirRoundness);
float3 guide=lerp(ground,freeShape,flightMix);
float3 carried=(guide-Guide)*lerp(0.84,0.98,max(air,compression));
float3 start=x+carried;
// On a traversable rise keep the lower trailing particles on their own tread.
// Landing and airborne motion retain the original soft recovery and round guide.
if(!flying && Pulse.x<0.12 && (travel.z>0.05 || x.z<1.70*stepScale)){
    float lagZ=low*smoothstep(5.0,66.0,-dot(x.xy,forward));
    start.z-=clamp(travel.z,0.0,33.0)*lagZ;
    FloorZ=-10.0-10.0*smoothstep(73.0,105.0,-dot(x.xy,forward));
}
// Advective motion has to respect the same contact as free velocity.
// A small fraction of the wet edge sticks longer, stretching existing neighbor pairs.
float strength=saturate(AdhesionStrength);
float wet=saturate(length(Surface));
float3 normal=Surface/max(length(Surface),0.0001);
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
if(FloorZ<0.0 && !flying){
    float2 drift=start.xy-guide.xy;
    start.xy=guide.xy+drift*min(1.0,15.0/max(0.001,length(drift)));
    start.z=max(start.z,FloorZ+0.15);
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
float stiffness=24.0+94.0*retain;
float resistance=lerp(0.09+0.22*retain,1.0,smoothstep(0.0,7.0,length(err)));
v.xy-=dv.xy*(0.046+0.092*h)*inertiaGain;
v.z-=dv.z*(0.025+0.09*low)*inertiaGain;
v.xy+=Rest.xy*0.55*hit;
float damp=clamp(Damping,0.65,3.0)*1.18*sqrt(stiffness);
v=(v+dt*(err*(stiffness*resistance)-float3(0,0,15.0*(1.0-air))))/(1.0+dt*damp);
v.xy/=1.0+dt*(1.0-air)*drag*low*3.5;
float3 pred=start+v*dt;
pred.z=max(pred.z,FloorZ);
if(dot(travel,travel)>19600.0 || DeltaSec>0.15){
    pred=Rest;start=Rest;NextGuide=Rest;NextPulse=0;NextWake=0;NextTrail=0;NextPlastic=0;speed=0;
}
Origin=start;
NextCorrection=float3(0,0,0);
NextFoot=FootWS;
NextSpeed=speed;
NewPos=FootWS+pred;
