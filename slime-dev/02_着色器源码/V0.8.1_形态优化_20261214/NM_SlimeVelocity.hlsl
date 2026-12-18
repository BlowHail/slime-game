NewVel=0;
if(Live==1){
// Recover the free velocity from the projected positions in the moving frame.
// Origin already includes the kinematic guide displacement, so it is not counted twice.
float dt=clamp(DeltaSec,0.0002,0.045);
float3 x=PosWS-LastFoot;
float3 v=(x-Origin)/dt;
v*=min(1.0,185.0/max(length(v),0.001));
if(x.z<=FloorZ+0.001)v.z=max(0.0,v.z);
NewVel=LastSpeed+v;
}