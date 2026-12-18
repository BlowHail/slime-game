// A stable low-discrepancy direction and volume rank per slot. Each prefix
// forms a solid hemisphere. No index depends on the number of sleeping slots.
Slot=SeedIndex;
NextLive=Slot<min(ActiveCount,BodyCount)?1:0;
Fade=NextLive==1?1.0:0.0;
float id=float(Slot)+0.5;
float h=frac(id*0.754877666);
float a=6.283185307*frac(id*0.569840296);
float2 axis=float2(cos(a),sin(a));
float radial=pow(id/max(1.0,float(BodyCount)),1.0/3.0);
UnitRest=float3(axis*sqrt(max(0.0,1.0-h*h)),h)*radial;
float z=2.0*h-1.0;
float3 freeUnit=float3(axis*sqrt(max(0.0,1.0-z*z)),z)*radial;
// Break up angular bands without changing slot order or the mean volume.
float3 noise=frac(sin(id*float3(17.453,53.749,79.113))*713.17)-0.5;
float3 off=noise*2.65/pow(float(max(BodyCount,1))/8000.0,1.0/3.0);
UnitRest+=off/float3(42,42,64.1);
UnitRest.z=abs(UnitRest.z);
freeUnit+=off/38.15;
float norm=pow(float(max(BodyCount,1))/max(float(ActiveCount),1.0),1.0/3.0);
float scale=pow(max(Volume,0.0),1.0/3.0);
Rest=UnitRest*float3(42,42,64.1); AirRest=freeUnit;
NextGuide=UnitRest*(scale*norm)*float3(42,42,64.1);
NextGuide.z+=0.05;
NewPos=FootWS+NextGuide*Fade;
NewVel=float3(0,0,0);
NextFoot=FootWS;
NextSpeed=0;NextPulse=0;NextWake=0;NextTrail=0;
NextPlastic=0;GridStats=0;
float jitter=frac(sin(id*12.871)*432.345);
BeadScale=float3(1,1,1)*lerp(0.033,0.039,jitter)*Fade;
float3 dye=lerp(float3(0.006,0.22,0.24),float3(0.055,0.88,0.56),saturate(h*1.15+(jitter-0.5)*0.23));
BeadColor=float4(dye,1);
NextSurface=0;
NextBonds=float3(-1,-1,-1);
NextLengths=0;
NextStrand=float3(-1,0,0);
NextField=0;