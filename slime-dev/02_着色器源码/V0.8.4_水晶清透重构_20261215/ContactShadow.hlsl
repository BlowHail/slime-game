// V0.8.4 Color-Agnostic Volume-Driven Ground Contact Shadow & AO Decal (DBM_Stain)
// Automatically matches Aqua, Amber, Emerald, or any custom GelColor!
float3 localPos=WorldPos-SlimeCenterWS.xyz;
float3 halfBox=float3(220.4,220.4,116.0);
float3 invSize=0.5/halfBox;
if(abs(localPos.x)>halfBox.x-4.0 || abs(localPos.y)>halfBox.y-4.0 || localPos.z>halfBox.z || localPos.z<-halfBox.z-160.0)
 return float4(1.0,1.0,1.0,0.0);

// Mask out vertical walls / stair risers.
float3 surfN=normalize(cross(ddx(WorldPos),ddy(WorldPos))+1.e-6);
float upFace=smoothstep(0.35,0.78,abs(surfN.z));
if(upFace<0.01) return float4(1.0,1.0,1.0,0.0);

float bodyScale=max(0.35,BodyScale);
float3 L=normalize(MainLightDir.xyz+1.e-6);
float3 stepDir=L/max(0.38,L.z);

// 1. Tight contact AO hugging the exact contact seam (vanishes cleanly when airborne).
float3 uvC0=(localPos+float3(0,0,2.6))*invSize+0.5;
float3 uvC1=(localPos+float3(0,0,7.2))*invSize+0.5;
float rhoNear=0.0;
if(all(uvC0>=0.0) && all(uvC0<=1.0)) rhoNear=max(rhoNear,Texture3DSampleLevel(Field,FieldSampler,uvC0,0).r);
if(all(uvC1>=0.0) && all(uvC1<=1.0)) rhoNear=max(rhoNear,Texture3DSampleLevel(Field,FieldSampler,uvC1,0).r*0.92);

float ringMax=0.0;
float ringOff=4.0*lerp(1.0,bodyScale,0.45);
float2 offsets[4]={float2(ringOff,0),float2(-ringOff,0),float2(0,ringOff),float2(0,-ringOff)};
[unroll] for(int r=0;r<4;r++){
 float3 uvr=(localPos+float3(offsets[r],3.8))*invSize+0.5;
 if(all(uvr>=0.0) && all(uvr<=1.0)) ringMax=max(ringMax,Texture3DSampleLevel(Field,FieldSampler,uvr,0).r);
}
float contactAO=smoothstep(IsoThreshold*0.20,IsoThreshold*1.12,max(rhoNear,ringMax*0.62));

// 2. Directional translucent cast shadow marching upward toward MainLightDir.
float colMass=0.0;
float minH=200.0;
float heights[6]={5.0,16.0,32.0,54.0,86.0,130.0};
float weights[6]={1.0,1.0,0.95,0.85,0.65,0.45};
[unroll] for(int i=0;i<6;i++){
 float h=heights[i]*lerp(1.0,bodyScale,0.55);
 float3 sp=localPos+stepDir*h;
 float3 uv=sp*invSize+0.5;
 if(all(uv>=0.0) && all(uv<=1.0)){
  float rho=Texture3DSampleLevel(Field,FieldSampler,uv,0).r;
  float occ=smoothstep(IsoThreshold*0.30,IsoThreshold*1.25,rho);
  colMass+=occ*weights[i];
  if(occ>0.12) minH=min(minH,h);
 }
}

float heightFade=exp(-max(0.0,minH-8.0)*0.009);
float castAlpha=(1.0-exp(-colMass*0.72))*0.56*heightFade;
float contactAlpha=contactAO*0.82;
float totalAlpha=saturate(max(contactAlpha,castAlpha))*saturate(ShadowStrength)*upFace;
if(totalAlpha<0.002) return float4(1.0,1.0,1.0,0.0);

// Color-agnostic shadow tint derived from GelColor + Beer-Lambert absorption!
float3 dye=saturate(GelColor.rgb);
float3 absCol=max(0.0,AbsorptionColor.rgb);
float3 beerTint=exp(-0.55*absCol);
float3 castTint=lerp(float3(0.16,0.17,0.19),lerp(dye,beerTint,0.5)*0.45+float3(0.06,0.06,0.07),0.55);
float3 creaseTint=dye*0.07+float3(0.025,0.025,0.03);
float creaseMix=smoothstep(0.22,0.85,contactAO);
float3 stainColor=lerp(castTint,creaseTint,creaseMix);
return float4(stainColor,totalAlpha);
