// V0.8.5 Pass 2 - Delicate Inner Caustic Light Focus (DBM_Emissive)
// Strictly nested INSIDE the dark drop shadow core with smooth feathered decay (ZERO protruding pastel puddle!).
float3 localPos=WorldPos-SlimeCenterWS.xyz;
float3 halfBox=float3(220.4,220.4,116.0);
float3 invSize=0.5/halfBox;
if(abs(localPos.x)>halfBox.x-4.0 || abs(localPos.y)>halfBox.y-4.0 || localPos.z>halfBox.z || localPos.z<-halfBox.z-120.0)
 return float4(0.0,0.0,0.0,0.0);

float3 surfN=normalize(cross(ddx(WorldPos),ddy(WorldPos))+1.e-6);
float upFace=smoothstep(0.35,0.78,abs(surfN.z));
if(upFace<0.01) return float4(0.0,0.0,0.0,0.0);

float bodyScale=max(0.35,BodyScale);
float3 Lraw=normalize(MainLightDir.xyz+1.e-6);
float overheadAmt=smoothstep(0.84,0.98,Lraw.z);
float3 Lshadow=normalize(lerp(Lraw,normalize(float3(0.32,-0.28,0.90)),overheadAmt*0.75));
float3 lightCol=max(MainLightColor.rgb,0.0);
float3 stepDir=Lshadow/max(0.55,Lshadow.z);

float colMass=0.0;
float nearTouch=0.0;
float heights[5]={3.0,11.0,22.0,36.0,52.0};
[unroll] for(int i=0;i<5;i++){
 float h=heights[i]*lerp(1.0,bodyScale,0.6);
 float3 sp=localPos+stepDir*h;
 float3 uv=sp*invSize+0.5;
 if(all(uv>=0.0) && all(uv<=1.0)){
  float rho=Texture3DSampleLevel(Field,FieldSampler,uv,0).r;
  float occ=smoothstep(IsoThreshold*0.58,IsoThreshold*1.45,rho);
  colMass+=occ*11.0*bodyScale;
  if(i<2) nearTouch=max(nearTouch,occ);
 }
}

// Nested strictly INSIDE the thickest shadow core with smooth quadratic feathering -> dark shadow rim stays intact around it!
float coreFocus=pow(smoothstep(18.0*bodyScale,44.0*bodyScale,colMass),1.85);
// Proximity gate so the glow gently hugs the lower contact belly and fades organically into the dark shadow.
float baseGate=smoothstep(0.04,0.70,nearTouch+coreFocus*0.40);
float focusMask=coreFocus*baseGate;
if(focusMask<0.004) return float4(0.0,0.0,0.0,0.0);

float3 dye=saturate(GelColor.rgb);
float3 lightDye=sqrt(dye);
float3 absCol=max(0.0,AbsorptionColor.rgb);

// Delicate translucent glow inside the shadow (never overpowers the dark cast shadow!).
float3 transRGB=exp(-colMass*max(0.0,Absorption)*0.42*absCol);
float3 transGlow=lerp(dye,transRGB,0.35)*transRGB*(0.28+0.72*lightCol)*focusMask*max(0.0,TransmittedLightStrength)*0.24;

// Subtle caustic ripple strictly inside the focused center.
float t=GelTime*max(0.0,InternalFlowSpeed)*0.36;
float2 lp=(localPos.xy-FlowOffset.xy*0.18)*(0.13/lerp(1.0,bodyScale,0.55));
float2 p1=lp+0.38*float2(sin(lp.y*1.05+t),cos(lp.x*1.02-t*0.75));
float2 p2=lp*1.32+float2(2.3,-1.6)+0.34*float2(cos(lp.y*1.20-t*0.65),sin(lp.x*1.15+t*0.80));
float w1=abs(sin(p1.x)+cos(p1.y));
float w2=abs(sin(p2.x+p2.y*0.65)+cos(p2.y-p2.x*0.58));
float ripple=exp(-w1*4.8)*0.50+exp(-w2*5.8)*0.35;

float3 causticColor=lerp(dye,lightDye,0.50)*transRGB;
float3 caustics=causticColor*(0.25+0.75*lightCol)*ripple*focusMask*max(0.0,CausticsStrength)*0.16;

float3 totalEmit=(transGlow+caustics)*upFace;
float lum=max(totalEmit.r,max(totalEmit.g,totalEmit.b));
if(lum<0.001) return float4(0.0,0.0,0.0,0.0);
return float4(totalEmit,1.0);
