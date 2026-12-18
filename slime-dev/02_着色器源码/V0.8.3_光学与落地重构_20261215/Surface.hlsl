// V0.8.3 Optical & Grounded Slime Surface Shader
// Local-space viscous 3D depth-layered currents + GGX Specular AA + Scene Lighting
if(Face>0)return 0;
float3 dir=-normalize(ViewDir);
float3 halfBox=float3(220.4,220.4,116.0);
float3 inv=rcp(dir+1.e-7);
float3 a=(-halfBox-Eye)*inv, b=(halfBox-Eye)*inv;
float3 nearP=min(a,b), farP=max(a,b);
float start=max(0.0,max(nearP.x,max(nearP.y,nearP.z)));
float endT=min(farP.x,min(farP.y,farP.z));
endT=min(endT,SceneZ/max(0.001,dot(dir,ResolvedView.ViewForward)));
if(start>=endT)return 0;

float3 scale=0.5/halfBox;
float3 origin=Eye*scale+0.5;
float3 slope=dir*scale;
float dt=clamp(RayStepSize,0.6,6.0);
float peak=0.0;
float t=start;
bool found=false;
[loop] for(int k=0;k<min(512,(int)MaxRaySteps)&&t<endT;k++,t+=dt){
 float v=Texture3DSampleLevel(Field,FieldSampler,origin+t*slope,0).r;
 peak=max(peak,v);
 if(DebugDensity<0.5 && v>=IsoThreshold){found=true;break;}
}
if(DebugDensity>0.5){
 float3 c=lerp(float3(0.01,0.09,0.38),float3(0.0,0.95,0.71),saturate(peak*1.6));
 return float4(lerp(c,float3(1,0.45,0.035),saturate((peak-0.66)*1.8)),smoothstep(0.01,0.4,peak));
}
if(!found)return 0;

// Refine hit point on the 3D Gaussian-blurred density volume.
float left=max(start,t-dt);
[unroll] for(int j=0;j<4;j++){
 float mid=(left+t)*0.5;
 if(Texture3DSampleLevel(Field,FieldSampler,origin+mid*slope,0).r>=IsoThreshold)t=mid;else left=mid;
}
float3 uvw=origin+t*slope;

// Compact, smooth gradient stencil on the blurred 3D field.
float smoothAmt=saturate(SmoothStrength);
float normalFilter=saturate(NormalSmoothStrength);
float radius=lerp(2.4,5.2,smoothAmt)+1.5*normalFilter;
float3 grad=0;
[unroll] for(int axis=0;axis<3;axis++){
 float3 h=0;h[axis]=scale[axis]*radius;
 grad[axis]=Texture3DSampleLevel(Field,FieldSampler,uvw-h,0).r-Texture3DSampleLevel(Field,FieldSampler,uvw+h,0).r;
}
float3 wide=0;
[unroll] for(int j=0;j<8;j++){
 float3 d=float3((j&1)?1:-1,(j&2)?1:-1,(j&4)?1:-1);
 wide-=d*Texture3DSampleLevel(Field,FieldSampler,uvw+d*scale*radius*0.82,0).r;
}
grad=lerp(grad,grad*0.42+wide*0.145,normalFilter);
float3 V=normalize(ViewDir);
float3 N=normalize(grad+0.0001*V);
N=normalize(lerp(V,N,clamp(NormalStrength,0.1,1.3))+0.0001*V);
float3 hit=Eye+t*dir+float3(0,0,55);

// Single-pass thickness + local-space viscous 3D silky currents integration.
float bodyScale=max(0.35,BodyScale);
float3 absCol=max(0.0,AbsorptionColor.rgb);
float absRate=max(0.0,Absorption);
float clockGel=GelTime*max(0.0,InternalFlowSpeed);
// FlowOffset is heavily damped & velocity-capped in C++ so currents travel WITH the slime
// and only churn slowly like thick viscous syrup (no rapid world-space scrolling).
float3 flowShift=FlowOffset.xyz/(bodyScale*34.0);
float3 flowDir=FlowDir.xyz;
float flowSpeed=saturate(FlowSpeed);
bool doFlow=(InternalFlowStrength>0.001);

float span=endT-t;
float stepLen=max(3.8,span/48.0);
float jitter=0.5;
#if PIXELSHADER
jitter=frac(52.9829189*frac(dot(Parameters.SvPosition.xy,float2(0.06711056,0.00583715))));
#endif
float thickness=0.0;
float coreMass=0.0;
float3 flowAccum=0.0;
[loop] for(int i=0;i<48;i++){
 float s=i*stepLen;
 if(s>=span)break;
 float width=min(stepLen,span-s);
 float midS=s+jitter*width;
 float rho=Texture3DSampleLevel(Field,FieldSampler,uvw+midS*slope,0).r;
 float occ=smoothstep(0.42*IsoThreshold,1.38*IsoThreshold,rho);
 float mass=width*occ;
 float midTau=absRate*(thickness+0.5*mass);
 thickness+=mass;
 float interior=smoothstep(IsoThreshold*1.12,IsoThreshold*2.45,rho);
 coreMass+=width*interior;

 // Depth-layered 3D sweeping silk currents anchored in local body space.
 if(doFlow && interior>0.01){
  float3 pCM=hit+dir*midS;
  float3 q=pCM/(bodyScale*32.0)-flowShift;
  // Gently lean/stream currents along movement direction without rapid texture scrolling.
  q-=flowDir*(pCM.z/(bodyScale*46.0)*0.48*flowSpeed);
  q+=float3(0.11,-0.09,-0.13)*clockGel;
  float3 warp=float3(
   sin(q.y*1.45+q.z*1.15+clockGel*0.48),
   sin(q.z*1.32-q.x*1.22-clockGel*0.38),
   sin(q.x*1.40+q.y*1.08+clockGel*0.42)
  );
  float3 qw=q+0.62*warp;
  float g1=dot(sin(qw*1.50),cos(qw.yzx*1.50));
  float g2=dot(sin(qw*2.75+1.1),cos(qw.zxy*2.60-0.7));
  float veil=pow(exp(-abs(g1)*2.8),1.35);
  float strand=exp(-abs(g1+0.24*g2)*4.8)*0.68;
  // Clear outer glass skin (~10 cm scaled), luminous jade currents inside the core.
  float shellFade=smoothstep(2.5*bodyScale,14.0*bodyScale,midS);
  float layerEmit=(veil*0.46+strand)*interior*shellFade;
  float3 atten=exp(-midTau*absCol*0.85);
  flowAccum+=atten*layerEmit*width*(0.030/bodyScale);
 }
}

float tau=absRate*thickness;
float trans=exp(-tau);
float3 transmission=exp(-tau*absCol);
float fill=1.0-exp(-0.048*thickness);
float3 dye=saturate(GelColor.rgb);
float3 lightDye=sqrt(dye);

// Scene lighting vectors (synced from DirectionalLight & SkyLight).
float3 L=normalize(MainLightDir.xyz+1.e-6);
float lightMag=max(0.0,MainLightStrength);
float3 lightCol=max(MainLightColor.rgb,0.0);
float3 skyCol=max(SkyLightColor.rgb,0.0);
float3 groundCol=max(GroundBounceColor.rgb,0.0);

// Screen-space background refraction (automatically bends floor shadows & subtle caustics!).
float3 background=Backdrop.rgb;
#if SHADING_PATH_DEFERRED && PIXELSHADER
float2 screen=GetViewportUV(Parameters);
float3 deflection=refract(dir,N,0.750)-dir;
float2 shift=float2(dot(deflection,ResolvedView.ViewRight),-dot(deflection,ResolvedView.ViewUp));
float2 projection=0.5*float2(ResolvedView.ViewToClip[0][0],ResolvedView.ViewToClip[1][1]);
float zHit=t*max(0.01,dot(dir,ResolvedView.ViewForward));
float2 uvOffset=clamp(shift*projection*(1.90*thickness/max(32.0,zHit+thickness))*clamp(RefractionStrength,0.0,2.0),-0.12,0.12);
float2 warped=screen+uvOffset;
float2 border=min(warped,1.0-warped);
float safe=smoothstep(0.001,0.025,min(border.x,border.y));
float2 bufferUV=ViewportUVToBufferUV(clamp(warped,0.001,0.999));
safe*=smoothstep(-0.5,2.0,CalcSceneDepth(bufferUV)-zHit);
float3 warpedColor=DecodeSceneColorForMaterialNode(bufferUV);
background=lerp(background,warpedColor,safe);
#endif

// Beer-Lambert crystal transmission.
float3 body=background*transmission;

// Restrained volume scattering + backlit forward translucency.
float wrapL=saturate((dot(N,L)+0.45)/1.45);
float hemi=saturate(N.z*0.5+0.5);
float3 envIrr=lerp(groundCol*0.45,skyCol*0.55,hemi)+lightCol*wrapL*0.42;
float3 scattering=dye*envIrr*fill*(0.24+0.76*trans);
float3 backDir=normalize(L+N*0.36);
float backlit=pow(saturate(dot(-V,backDir)),3.2);
float thinTrans=fill*exp(-0.34*tau);
scattering+=lightDye*lightCol*backlit*thinTrans*0.72;
float bottomBounce=saturate(-N.z*0.5+0.5)*exp(-abs(hit.z)/(12.0*bodyScale))*fill*trans;
scattering+=lightDye*(lightCol*0.35+skyCol*0.18)*bottomBounce*0.24;
body+=scattering*max(0.0,ScatterStrength);

// Deep luminous jade core glow.
float coreRatio=pow(smoothstep(0.08,0.88,coreMass/(28.0*bodyScale)),1.55)*(1.0-exp(-0.042*thickness));
float envLuma=clamp(0.30+0.40*lightMag+0.22*dot(skyCol,float3(0.3,0.6,0.1)),0.35,1.35);
body+=CoreGlowColor.rgb*coreRatio*envLuma*max(0.0,CoreGlowStrength)*0.42;

// Sweeping 3D depth-layered silk currents.
float3 flowTint=lerp(dye*float3(0.8,1.2,0.95),CoreGlowColor.rgb*float3(1.35,1.60,1.22),0.66);
float3 flowLight=0.28+0.48*lightCol+0.28*skyCol;
body+=flowTint*flowAccum*flowLight*max(0.0,InternalFlowStrength);

// Suspended micro air bubbles (scaled by BodyScale).
float foam=0.0;
[loop] for(int i=0;i<24;i++){
 float enabled=saturate(24.0*BubbleDensity-i);
 if(enabled<=0.0)break;
 float k=float(i)+1.0;
 float3 u=frac(k*float3(0.75487766,0.56984029,0.4385791)+float3(0.21,0.74,0.13));
 float phase=frac(u.z+clockGel*(0.032+0.038*u.y));
 float3 center=float3((u.xy-0.5)*56.0*bodyScale,(5.0+phase*40.0)*bodyScale);
 center.xy+=float2(sin(k+clockGel),cos(2.0*k+clockGel*0.65))*2.0*bodyScale;
 float size=(0.42+0.92*pow(frac(k*0.61803),3.0))*lerp(1.0,bodyScale,0.45);
 float3 q=center-hit;
 float along=dot(dir,q);
 float3 radial=q-dir*along;
 float r2=dot(radial,radial)/(size*size);
 if(r2>1.55 || along<size || along>=span)continue;
 float rho=Texture3DSampleLevel(Field,FieldSampler,uvw+q*scale,0).r;
 float edge=smoothstep(IsoThreshold*1.08,IsoThreshold*1.50,rho);
 float life=smoothstep(0.0,0.12,min(phase,1.0-phase));
 float r=sqrt(r2);
 float aa=clamp(t/(size*View.ViewSizeAndInvSize.x),0.09,0.48);
 float ring=1.0-smoothstep(0.0,aa,abs(r-0.84));
 float sparkle=saturate(dot(-radial/max(size,0.01),L)*0.6+0.4);
 foam+=enabled*edge*life*exp(-0.028*along)*(ring*(0.14+sparkle*1.05)-0.045*saturate(1.0-r2));
}
body+=foam*lerp(float3(0.55,0.95,0.88),lightCol+skyCol*0.5,0.5)*0.55;

// Crisp dielectric Fresnel & high-contrast sky/ground reflection.
float NdotV=saturate(dot(N,V));
float3 R=reflect(-V,N);
float fresPow=pow(saturate(1.0-NdotV),max(1.8,FresnelPower));
float fres=0.028+0.972*fresPow;
float skyMix=smoothstep(-0.05,0.18,R.z);
float3 skyHorizon=lerp(skyCol*1.20,lightCol*0.65+skyCol*0.55,0.40);
float3 skyZenith=skyCol*0.55;
float3 skyDome=lerp(skyHorizon,skyZenith,pow(saturate(R.z),0.60));
float sunHalo=pow(saturate(dot(R,L)),10.0)*0.45;
float3 env=lerp(groundCol*0.26,skyDome+lightCol*sunHalo,skyMix);
float reflWeight=saturate(fres*max(0.0,ReflectionStrength)*0.90);
body=lerp(body,env,reflWeight);

// Crisp liquid-glass dual-lobe GGX specular + fwidth(N) Specular AA.
float3 H=normalize(L+V);
float NdotH=saturate(dot(N,H));
float NdotL=saturate(dot(N,L));
float normalVar=0.0;
#if PIXELSHADER
normalVar=min(length(fwidth(N)),0.85);
#endif
float baseR=clamp(SpecularRoughness,0.02,0.45);
float r1=clamp(baseR+0.24*normalVar,0.032,0.38);
float a1=r1*r1; float a1_2=a1*a1;
float d1=NdotH*NdotH*(a1_2-1.0)+1.0;
float D1=a1_2/(3.14159265*d1*d1+1.e-5);
float spec1=(D1*0.032)*(0.32+0.68*fres)*smoothstep(-0.03,0.18,NdotL);
spec1=spec1/(1.0+0.34*spec1);

float r2=clamp(0.16+0.30*normalVar,0.14,0.55);
float a2=r2*r2; float a2_2=a2*a2;
float d2=NdotH*NdotH*(a2_2-1.0)+1.0;
float D2=a2_2/(3.14159265*d2*d2+1.e-5);
float spec2=(D2*0.045)*smoothstep(-0.06,0.28,NdotL);

float3 skyH=normalize(normalize(L*0.45+float3(0.0,0.0,1.0))+V);
float skyExp=lerp(72.0,16.0,saturate(normalVar*2.5));
float skySheen=pow(saturate(dot(N,skyH)),skyExp)*0.22*(0.30+0.70*fres);

float gloss=max(0.0,GlossStrength);
body+=lightCol*(spec1*2.55+spec2*0.35)*gloss;
body+=skyCol*skySheen*gloss*max(0.0,ReflectionStrength);

float rimMask=pow(saturate(1.0-NdotV),5.2)*(0.20+0.80*saturate(dot(N,L)*0.5+0.5))*smoothstep(-0.1,0.5,N.z);
body+=lerp(skyCol,lightCol,0.5)*rimMask*max(0.0,RimStrength);

return float4(max(body,0.0),saturate(GelOpacity));
