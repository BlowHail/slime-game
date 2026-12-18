// Refresh local static colliders once per system tick, including while airborne.
bool actorsChanged;
Rigid.FindActors(FootWS,float4(0,0,0,1),float3(390,390,265),0,IndexInBurst!=0,actorsChanged);
// Bounded world-space pool. Only one of the 48 decal slots is reused per stamp.
// The slot clock is identical on all particles and accumulates traveled distance.
float dt=clamp(DeltaSec,0.0002,0.1);
float2 motion=FootWS.xy-LastFoot.xy;
float travel=length(motion);
float speed=travel/dt;
float2 dir=motion/max(travel,0.001);
float2 previous=OldStamp.yz;
float turn=saturate(1.0-dot(dir,previous))*saturate(speed/180.0);
float landed=(!Airborne && ClockIn.z>0.5)?1.0:0.0;
float distance=(Airborne || travel>125.0)?0.0:(ClockIn.x+travel);
bool lay=ActiveCount>0 && !Airborne && Lifetime>0.0 && (distance>=21.5 || landed>0.5 || (turn>0.28 && distance>8.0));
float slot=ClockIn.y;
bool replace=lay && abs(float(IndexInBurst)-slot)<0.25;
float next=lay?(slot+1.0):slot;
ClockOut=float3(lay?0.0:distance,next>=48.0?0.0:next,Airborne?1.0:0.0);
float age=replace?0.0:OldStamp.x+dt;
Stamp=float3(age,travel>0.001?dir.x:previous.x,travel>0.001?dir.y:previous.y);
NextFoot=FootWS;
NewPos=replace?FootWS:PosWS;
float span=78.0+4.0*frac(float(IndexInBurst)*0.731)+26.0*landed+13.0*turn;
span*=pow(max(0.0,Volume),1.0/3.0);
Size=replace?float3(13,span,span):PreviousSize;
float life=saturate(1.0-age/max(0.01,Lifetime));
Fade=life*life*(3.0-2.0*life);
Visible=life>0.01 && Lifetime>0.0;