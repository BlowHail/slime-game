// V0.8.5 Pass 2 - Crisp Grounded Contact Shadow & Cast Drop Shadow (DBM_Stain)
// Tight natural ~26-deg shadow cast + deep contact seam -> solidly plants the glass dome on the floor!
float3 localPos=WorldPos-SlimeCenterWS.xyz;
float3 halfBox=float3(220.4,220.4,116.0);
float3 invSize=0.5/halfBox;
if(abs(localPos.x)>halfBox.x-4.0 || abs(localPos.y)>halfBox.y-4.0 || localPos.z>halfBox.z || localPos.z<-halfBox.z-160.0)
 return float4(1.0,1.0,1.0,0.0);

float3 surfN=normalize(cross(ddx(WorldPos),ddy(WorldPos))+1.e-6);
float upFace=smoothstep(0.35,0.78,abs(surfN.z));
if(upFace<0.01) return float4(1.0,1.0,1.0,0.0);

float bodyScale=max(0.35,BodyScale);
float3 Lraw=normalize(MainLightDir.xyz+1.e-6);
float overheadAmt=smoothstep(0.84,0.98,Lraw.z);
// Tight natural shadow projection (~26-deg tilt when sun is overhead so shadow hugs the base cleanly)
float3 Lshadow=normalize(lerp(Lraw,normalize(float3(0.32,-0.28,0.90)),overheadAmt*0.75));
float3 stepDir=Lshadow/max(0.55,Lshadow.z);

// 1. Crisp dark contact crease directly under the base seam.
float3 uvC0=(localPos+float3(0,0,2.2))*invSize+0.5;
float3 uvC1=(localPos+float3(0,0,6.5))*invSize+0.5;
float rhoNear=0.0;
if(all(uvC0>=0.0) && all(uvC0<=1.0)) rhoNear=max(rhoNear,Texture3DSampleLevel(Field,FieldSampler,uvC0,0).r);
if(all(uvC1>=0.0) && all(uvC1<=1.0)) rhoNear=max(rhoNear,Texture3DSampleLevel(Field,FieldSampler,uvC1,0).r*0.92);

float ringMax=0.0;
float ringOff=2.8*lerp(1.0,bodyScale,0.45);
float2 offsets[4]={float2(ringOff,0),float2(-ringOff,0),float2(0,ringOff),float2(0,-ringOff)};
[unroll] for(int r=0;r<4;r++){
 float3 uvr=(localPos+float3(offsets[r],3.0))*invSize+0.5;
 if(all(uvr>=0.0) && all(uvr<=1.0)) ringMax=max(ringMax,Texture3DSampleLevel(Field,FieldSampler,uvr,0).r);
}
float contactAO=smoothstep(IsoThreshold*0.26,IsoThreshold*1.12,max(rhoNear,ringMax*0.52));

// 2. Grounded directional drop shadow along Lshadow.
float colMass=0.0;
float minH=200.0;
float heights[6]={4.0,13.0,26.0,44.0,68.0,98.0};
float weights[6]={1.0,1.0,0.95,0.85,0.65,0.45};
[unroll] for(int i=0;i<6;i++){
 float h=heights[i]*lerp(1.0,bodyScale,0.55);
 float3 sp=localPos+stepDir*h;
 float3 uv=sp*invSize+0.5;
 if(all(uv>=0.0) && all(uv<=1.0)){
  float rho=Texture3DSampleLevel(Field,FieldSampler,uv,0).r;
  float occ=smoothstep(IsoThreshold*0.32,IsoThreshold*1.22,rho);
  colMass+=occ*weights[i];
  if(occ>0.12) minH=min(minH,h);
 }
}

float heightFade=exp(-max(0.0,minH-6.0)*0.011);
float castAlpha=(1.0-exp(-colMass*0.92))*0.70*heightFade;
float contactAlpha=contactAO*0.90;
float totalAlpha=saturate(max(contactAlpha,castAlpha))*saturate(ShadowStrength)*upFace;
if(totalAlpha<0.002) return float4(1.0,1.0,1.0,0.0);

// Rich dark grounded shadow (neutral dark charcoal with a faint translucent jewel tint, never washed-out!).
float3 dye=saturate(GelColor.rgb);
float3 castTint=lerp(float3(0.07,0.08,0.10),dye*0.18+float3(0.04,0.04,0.05),0.38);
float3 creaseTint=dye*0.03+float3(0.012,0.014,0.018);
float creaseMix=smoothstep(0.24,0.85,contactAO);
float3 stainColor=lerp(castTint,creaseTint,creaseMix);
return float4(stainColor,totalAlpha);
