// A stable low-discrepancy direction and volume rank per slot. Each prefix
// forms a solid hemisphere. No index depends on the number of sleeping slots.
Slot=SeedIndex;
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
Fade=NextLive==1?1.0:0.0;
// The same seed positions, reordered within complete blocks to improve spatial locality.
// Keep low counts and the unfinished block at the end of the pool in their native order.
// Sorted by interleaving the high bits of the two fractional direction coordinates.
static const int angularOrder[256]={
0,216,65,179,16,53,167,118,130,244,44,195,81,232,32,146,
4,155,69,220,106,57,20,171,183,134,97,248,48,85,236,199,
150,158,109,72,223,23,211,60,174,125,137,251,51,202,88,239,
153,39,11,162,76,227,113,64,178,190,255,141,27,243,92,208,
8,159,122,73,110,224,24,175,36,187,101,252,138,89,203,61,
212,12,126,163,114,228,240,191,40,77,28,142,93,215,166,15,
52,3,117,68,129,80,43,194,231,31,182,145,96,154,105,219,
19,170,56,207,7,121,133,84,247,47,198,235,35,186,149,100,
165,116,230,2,67,218,79,30,144,181,132,95,246,46,104,55,
18,169,206,6,157,120,71,83,234,34,197,148,185,136,99,250,
50,58,209,172,123,160,9,74,225,25,237,86,37,151,102,188,
139,253,204,111,62,176,127,213,164,13,229,241,90,41,192,78,
143,108,59,222,22,173,210,10,161,124,75,87,238,201,152,38,
189,254,112,226,177,63,214,14,128,140,26,91,205,242,42,193,
115,1,66,217,103,17,168,29,180,94,245,131,82,45,196,54,
5,119,156,107,70,221,21,233,33,184,147,98,135,249,49,200
};
int startSlot=(Slot/256)*256;
int localSlot=Slot-startSlot;
int seed=(Slot>=1024 && startSlot+256<=BodyCount)?startSlot+angularOrder[localSlot]:Slot;
float id=float(seed)+0.5;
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
NewPos=FootWS+NextGuide*Fade*(every>1?1.55:1.0);
NewVel=float3(0,0,0);
NextFoot=FootWS;
NextSpeed=0;NextPulse=0;NextWake=0;NextTrail=0;
NextPlastic=0;GridStats=0;
float jitter=frac(sin(id*12.871)*432.345);
BeadScale=float3(1,1,1)*lerp(0.033,0.039,jitter)*1.58740105*Fade;
float3 dye=lerp(float3(0.006,0.22,0.24),float3(0.055,0.88,0.56),saturate(h*1.15+(jitter-0.5)*0.23));
BeadColor=float4(dye,1);
NextSurface=0;
NextBonds=float3(-1,-1,-1);
NextLengths=0;
NextStrand=float3(-1,0,0);
NextField=0;