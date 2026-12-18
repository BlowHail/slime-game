// V0.8.3 Volume-Driven Floor Transmitted Light & Subtle Caustics Decal (DBM_Emissive)
// Confined strictly to the slime's real optical light footprint (zero artificial outer halo ring!).
float3 localPos=WorldPos-SlimeCenterWS.xyz;
float3 halfBox=float3(220.4,220.4,116.0);
float3 invSize=0.5/halfBox;
if(abs(localPos.x)>halfBox.x-4.0 || abs(localPos.y)>halfBox.y-4.0 || localPos.z>halfBox.z || localPos.z<-halfBox.z-120.0)
 return float4(0.0,0.0,0.0,0.0);

// Mask out vertical walls / stair risers.
float3 surfN=normalize(cross(ddx(WorldPos),ddy(WorldPos))+1.e-6);
float upFace=smoothstep(0.35,0.78,abs(surfN.z));
if(upFace<0.01) return float4(0.0,0.0,0.0,0.0);

float bodyScale=max(0.35,BodyScale);
float3 L=normalize(MainLightDir.xyz+1.e-6);
float3 lightCol=max(MainLightColor.rgb,0.0);
float3 stepDir=L/max(0.38,L.z);

// March along MainLightDir: only pixels where light actually passes THROUGH the slime receive light.
float colMass=0.0;
float nearTouch=0.0;
float heights[5]={3.5,13.0,26.0,44.0,66.0};
[unroll] for(int i=0;i<5;i++){
 float h=heights[i]*lerp(1.0,bodyScale,0.6);
 float3 sp=localPos+stepDir*h;
 float3 uv=sp*invSize+0.5;
 if(all(uv>=0.0) && all(uv<=1.0)){
  float rho=Texture3DSampleLevel(Field,FieldSampler,uv,0).r;
  float occ=smoothstep(IsoThreshold*0.35,IsoThreshold*1.30,rho);
  colMass+=occ*11.0*bodyScale;
  if(i<2) nearTouch=max(nearTouch,occ);
 }
}

// Strict optical footprint mask: smoothly fades to 0 right at the base edge (no external glowing ring!).
float insideMask=smoothstep(4.5*bodyScale,22.0*bodyScale,colMass);
if(insideMask<0.005) return float4(0.0,0.0,0.0,0.0);

float3 dye=saturate(GelColor.rgb);
float3 lightDye=sqrt(dye);
float3 absCol=max(0.0,AbsorptionColor.rgb);

// 1. Subtle soft emerald light transmitted onto the floor directly beneath the slime.
float3 transRGB=exp(-colMass*max(0.0,Absorption)*0.55*absCol);
float3 transGlow=dye*transRGB*(0.35+0.65*lightCol)*insideMask*(0.30+0.70*nearTouch)*max(0.0,TransmittedLightStrength)*0.36;

// 2. Delicate, understated liquid caustics strictly inside the optical footprint (local coords = no fast sliding).
float t=GelTime*max(0.0,InternalFlowSpeed)*0.45;
float2 lp=(localPos.xy-FlowOffset.xy*0.18)*(0.125/lerp(1.0,bodyScale,0.55));
float2 p1=lp+0.42*float2(sin(lp.y*1.05+t),cos(lp.x*1.02-t*0.75));
float2 p2=lp*1.34+float2(2.3,-1.6)+0.38*float2(cos(lp.y*1.20-t*0.65),sin(lp.x*1.15+t*0.80));
float w1=abs(sin(p1.x)+cos(p1.y));
float w2=abs(sin(p2.x+p2.y*0.65)+cos(p2.y-p2.x*0.58));
// Soft organic refraction ripples (no harsh glowing star-grid spikes).
float ripple=exp(-w1*4.2)*0.55+exp(-w2*5.2)*0.38+exp(-(w1+w2)*4.5)*0.42;

// Fade cleanly when airborne; keep strongest right under the transparent lower body.
float groundGate=smoothstep(0.05,0.65,nearTouch);
float3 causticColor=lerp(dye*float3(0.45,1.25,0.95),lightDye*float3(0.55,1.05,0.88),0.45);
float3 caustics=causticColor*(0.28+0.72*lightCol)*ripple*insideMask*groundGate*max(0.0,CausticsStrength)*0.22;

float3 totalEmit=(transGlow+caustics)*upFace;
float lum=max(totalEmit.r,max(totalEmit.g,totalEmit.b));
if(lum<0.001) return float4(0.0,0.0,0.0,0.0);
return float4(totalEmit,1.0);
