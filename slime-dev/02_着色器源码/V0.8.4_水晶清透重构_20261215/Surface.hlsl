// V0.8.4 Unified Crystal-Glass Slime Surface Shader
// Double-surface chromatic refraction + pure Beer-Lambert clarity + 3D refractive bubbles + razor-polished glass skin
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

// Refine front hit on the 3D Gaussian-blurred density volume.
float left=max(start,t-dt);
[unroll] for(int j=0;j<4;j++){
 float mid=(left+t)*0.5;
 if(Texture3DSampleLevel(Field,FieldSampler,origin+mid*slope,0).r>=IsoThreshold)t=mid;else left=mid;
}
float3 uvw=origin+t*slope;

// Smooth, compact front normal on the 3D blurred field.
float smoothAmt=saturate(SmoothStrength);
float normalFilter=saturate(NormalSmoothStrength);
float radius=lerp(2.4,5.0,smoothAmt)+1.4*normalFilter;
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
float NdotV=saturate(dot(N,V));
float3 hit=Eye+t*dir+float3(0,0,55);

// Single-pass thickness, exit-surface tracking, and optional delicate internal shimmer.
float bodyScale=max(0.35,BodyScale);
float3 absCol=max(0.0,AbsorptionColor.rgb);
float absRate=max(0.0,Absorption);
float clockGel=GelTime*max(0.0,InternalFlowSpeed);
float3 flowShift=FlowOffset.xyz/(bodyScale*34.0);
float3 flowDir=FlowDir.xyz;
float flowSpeed=saturate(FlowSpeed);
bool doFlow=(InternalFlowStrength>0.005);

float span=endT-t;
float stepLen=max(3.6,span/48.0);
float jitter=0.5;
#if PIXELSHADER
jitter=frac(52.9829189*frac(dot(Parameters.SvPosition.xy,float2(0.06711056,0.00583715))));
#endif
float thickness=0.0;
float lastInsideS=0.0;
float3 flowAccum=0.0;
[loop] for(int i=0;i<48;i++){
 float s=i*stepLen;
 if(s>=span)break;
 float width=min(stepLen,span-s);
 float midS=s+jitter*width;
 float rho=Texture3DSampleLevel(Field,FieldSampler,uvw+midS*slope,0).r;
 float occ=smoothstep(0.45*IsoThreshold,1.35*IsoThreshold,rho);
 float mass=width*occ;
 float midTau=absRate*(thickness+0.5*mass);
 thickness+=mass;
 if(rho>=IsoThreshold*0.85) lastInsideS=midS;

 // Ultra-delicate optional translucent silk currents deep inside (leaves 90% pure crystal clear).
 if(doFlow && rho>IsoThreshold*1.25){
  float interior=smoothstep(IsoThreshold*1.25,IsoThreshold*2.55,rho);
  float3 pCM=hit+dir*midS;
  float3 q=pCM/(bodyScale*32.0)-flowShift;
  q-=flowDir*(pCM.z/(bodyScale*46.0)*0.45*flowSpeed);
  q+=float3(0.10,-0.08,-0.12)*clockGel;
  float3 warp=float3(
   sin(q.y*1.45+q.z*1.15+clockGel*0.45),
   sin(q.z*1.32-q.x*1.22-clockGel*0.36),
   sin(q.x*1.40+q.y*1.08+clockGel*0.40)
  );
  float3 qw=q+0.60*warp;
  float g1=dot(sin(qw*1.55),cos(qw.yzx*1.55));
  float g2=dot(sin(qw*2.80+1.1),cos(qw.zxy*2.65-0.7));
  float strand=exp(-abs(g1+0.22*g2)*5.4);
  float shellFade=smoothstep(4.0*bodyScale,16.0*bodyScale,midS);
  float3 atten=exp(-midTau*absCol);
  flowAccum+=atten*strand*interior*shellFade*width*(0.022/bodyScale);
 }
}

// Compute back-wall exit normal when the ray exits into air (for true double-wall glass depth!).
float3 Nexit=-N;
bool hasBackWall=(lastInsideS>4.5 && (lastInsideS<span-2.5));
if(hasBackWall){
 float3 uvwExit=uvw+lastInsideS*slope;
 float3 gExit=0;
 [unroll] for(int axis=0;axis<3;axis++){
  float3 h=0;h[axis]=scale[axis]*3.8;
  gExit[axis]=Texture3DSampleLevel(Field,FieldSampler,uvwExit-h,0).r-Texture3DSampleLevel(Field,FieldSampler,uvwExit+h,0).r;
 }
 Nexit=normalize(gExit+0.0001*dir);
}

// Scene lighting vectors (synced from DirectionalLight & SkyLight).
float3 L=normalize(MainLightDir.xyz+1.e-6);
float3 lightCol=max(MainLightColor.rgb,0.0);
float3 skyCol=max(SkyLightColor.rgb,0.0);
float3 groundCol=max(GroundBounceColor.rgb,0.0);
float3 dye=saturate(GelColor.rgb);

// True double-surface lens refraction + 3-tap RGB chromatic dispersion!
float3 background=Backdrop.rgb;
#if SHADING_PATH_DEFERRED && PIXELSHADER
float2 screen=GetViewportUV(Parameters);
float3 refrIn=refract(dir,N,0.735);
float3 deflection=(refrIn-dir);
if(hasBackWall){
 float3 refrOut=refract(refrIn,-Nexit,1.36);
 // Smoothly fade out second-surface bend near Total Internal Reflection so no corner ovals pop.
 float validOut=smoothstep(0.10,0.55,dot(refrOut,refrOut))*smoothstep(0.12,0.45,NdotV);
 deflection=lerp(deflection,(refrOut-dir)*0.55+deflection*0.45,validOut*0.48);
}
float2 shift=float2(dot(deflection,ResolvedView.ViewRight),-dot(deflection,ResolvedView.ViewUp));
float2 projection=0.5*float2(ResolvedView.ViewToClip[0][0],ResolvedView.ViewToClip[1][1]);
float zHit=t*max(0.01,dot(dir,ResolvedView.ViewForward));
// Smooth curved-lens bending that stays clean at thin edges & tails without corner artifacts.
float lensDist=max(thickness,16.0*pow(1.0-NdotV,0.85)*smoothstep(0.04,0.28,NdotV)*bodyScale);
float2 baseOffset=clamp(shift*projection*(1.95*lensDist/max(30.0,zHit+thickness))*clamp(RefractionStrength,0.0,2.0),-0.11,0.11);

// Subtle realistic 3-tap chromatic dispersion (prismatic crispness without rainbow stripes).
float3 dispColor=0;
float dispScales[3]={0.982,1.000,1.018};
[unroll] for(int ch=0;ch<3;ch++){
 float2 warped=screen+baseOffset*dispScales[ch];
 float2 border=min(warped,1.0-warped);
 float safe=smoothstep(0.001,0.025,min(border.x,border.y));
 float2 bufferUV=ViewportUVToBufferUV(clamp(warped,0.001,0.999));
 safe*=smoothstep(-8.0,6.0,CalcSceneDepth(bufferUV)-zHit);
 float3 tapCol=DecodeSceneColorForMaterialNode(bufferUV);
 float3 blended=lerp(Backdrop.rgb,tapCol,safe);
 if(ch==0) dispColor.r=blended.r;
 else if(ch==1) dispColor.g=blended.g;
 else dispColor.b=blended.b;
}
background=dispColor;
#endif

// Pure Beer-Lambert crystal transmission (multiplicative clarity, ZERO murky green paint!).
float tau=absRate*thickness;
float trans=exp(-tau);
float3 transmission=exp(-tau*absCol);
float fill=1.0-exp(-0.045*thickness);
float3 body=background*transmission;

// Subtle internal back-wall glass reflection (adds authentic blown-glass shell thickness).
if(hasBackWall){
 float backNdotV=saturate(abs(dot(Nexit,V)));
 float backFres=pow(1.0-backNdotV,3.2);
 float3 backRefl=reflect(dir,-Nexit);
 float backSky=smoothstep(-0.1,0.35,backRefl.z);
 float3 backEnv=lerp(groundCol*0.18,skyCol*0.95+lightCol*0.35,backSky);
 body+=backEnv*backFres*transmission*0.26*max(0.0,ReflectionStrength);
}

// Color-agnostic lower-body optical lens light gathering (warm gold in Amber, bright aqua in Crystal!).
// Overhead light focuses downward through the dome and illuminates the lower curved meniscus.
float lowerWeight=smoothstep(0.55,-0.35,N.z)*exp(-max(0.0,hit.z)/(22.0*bodyScale));
float midBody=fill*smoothstep(4.0*bodyScale,30.0*bodyScale,thickness);
float3 lensCol=lerp(dye,CoreGlowColor.rgb,0.65)*transmission;
float3 lensGather=lensCol*(0.25+0.85*lightCol)*lowerWeight*midBody*max(0.0,CoreGlowStrength)*1.55;
body+=lensGather;

// Restrained translucent forward-scatter (kept minimal so refracted floor stays razor-sharp).
float3 backDir=normalize(L+N*0.32);
float backlit=pow(saturate(dot(-V,backDir)),3.5);
float3 scatter=dye*lightCol*(0.18+0.82*backlit)*fill*transmission*max(0.0,ScatterStrength)*0.85;
body+=scatter;

// Optional delicate internal translucent silk shimmer.
if(doFlow){
 float3 flowTint=lerp(dye,CoreGlowColor.rgb*1.25,0.65);
 body+=flowTint*flowAccum*(0.30+0.60*lightCol+0.25*skyCol)*max(0.0,InternalFlowStrength);
}

// Realistic 3D refractive glass micro-bubbles (dark refractive rim + pinpoint specular + bottom crescent!).
// Directly creates the unmistakable "looking deep into pure glass/water" illusion.
float3 camRight=ResolvedView.ViewRight;
float3 camUp=ResolvedView.ViewUp;
float3 Hlight=normalize(L+V);
[loop] for(int i=0;i<18;i++){
 float enabled=saturate(18.0*BubbleDensity-i);
 if(enabled<=0.0)break;
 float k=float(i)+1.0;
 float3 u=frac(k*float3(0.75487766,0.56984029,0.4385791)+float3(0.19,0.67,0.23));
 float phase=frac(u.z+clockGel*(0.022+0.026*u.y));
 float3 center=float3((u.xy-0.5)*50.0*bodyScale,(8.0+phase*34.0)*bodyScale);
 center.xy+=float2(sin(k+clockGel*0.8),cos(2.0*k+clockGel*0.5))*1.6*bodyScale;
 // Mix a few crisp hero bubbles (1.8–2.8 cm) with tiny micro-bubbles (0.6–1.3 cm).
 float hero=pow(frac(k*0.6180339),2.6);
 float size=(0.55+2.15*hero)*lerp(1.0,bodyScale,0.45);
 float3 q=center-hit;
 float along=dot(dir,q);
 float3 radial=q-dir*along;
 float r2=dot(radial,radial)/(size*size);
 if(r2>1.15 || along<size*1.2 || along>=span-size*0.5)continue;
 float rho=Texture3DSampleLevel(Field,FieldSampler,uvw+q*scale,0).r;
 float insideMask=smoothstep(IsoThreshold*1.15,IsoThreshold*1.60,rho);
 float life=smoothstep(0.0,0.12,min(phase,1.0-phase));
 float r=sqrt(r2);
 float aa=clamp(t/(size*View.ViewSizeAndInvSize.x)*1.2,0.06,0.35);
 float disc=1.0-smoothstep(1.0-aa,1.0+aa*0.5,r);
 if(disc<=0.001)continue;

 // 3D sphere normal on the bubble surface!
 float2 localXY=float2(dot(radial,camRight),dot(radial,camUp))/size;
 float localZ=sqrt(saturate(1.0-dot(localXY,localXY)));
 float3 bubN=normalize(camRight*localXY.x+camUp*localXY.y+V*localZ);
 float bubNdotV=saturate(dot(bubN,V));

 // Dark refractive glass rim around the bubble (critical for 3D glass look!).
 float bubVis=enabled*insideMask*life*disc;
 float darkRing=pow(1.0-bubNdotV,1.35)*0.68+0.12;
 body*=lerp(1.0,1.0-darkRing,bubVis);

 // Tiny pinpoint top specular + bright refracted opposite bottom crescent!
 float bubSpec=pow(saturate(dot(bubN,Hlight)),64.0)*2.8;
 float bubCrescent=pow(saturate(-dot(bubN,L)),2.4)*pow(1.0-bubNdotV,1.2)*0.55;
 float3 bubAtten=exp(-absRate*along*absCol);
 body+=(lightCol*bubSpec+lerp(CoreGlowColor.rgb,lightCol,0.55)*bubCrescent)*bubAtten*bubVis;
}

// Razor-polished glass skin: high-contrast dielectric Fresnel + crisp sky/dark-ground reflection!
float3 R=reflect(-V,N);
float fresPow=pow(saturate(1.0-NdotV),max(1.8,FresnelPower));
float fres=0.038+0.962*fresPow;

float normalVar=0.0;
#if PIXELSHADER
normalVar=min(length(fwidth(N)),0.85);
#endif

// Crisp high-contrast environment: DARK ground contrast right below a sharp bright sky horizon!
float horizSoft=lerp(0.035,0.16,saturate(normalVar*2.2));
float skyMix=smoothstep(-horizSoft,horizSoft*1.8,R.z);
float3 skyHorizon=lerp(skyCol*1.45,lightCol*0.75+skyCol*0.75,0.42);
float3 skyZenith=skyCol*0.48;
float3 skyDome=lerp(skyHorizon,skyZenith,pow(saturate(R.z),0.55));
// Clean crisp sky-window reflection arc (tight & glossy on upper shoulders, never a hazy center cloud).
float3 winDir=normalize(L*0.52+float3(-0.48,0.36,0.68));
float winDot=saturate(dot(R,winDir));
float winExp=lerp(92.0,24.0,saturate(normalVar*2.0));
float skyWindow=pow(winDot,winExp)*1.35;
float3 darkGround=groundCol*0.14;
float3 env=lerp(darkGround,skyDome+lerp(skyCol,lightCol,0.6)*skyWindow,skyMix);

// Center stays ~96% pure crystal refraction; curved grazing glass walls reflect crisp high-contrast env!
float reflWeight=saturate(fres*max(0.0,ReflectionStrength)*0.92);
body=lerp(body,env,reflWeight);

// Razor-tight wet glass GGX sun glint (crisp glass highlight, never a misty balloon blotch).
float NdotH=saturate(dot(N,Hlight));
float NdotL=saturate(dot(N,L));
float baseR=clamp(SpecularRoughness,0.012,0.45);
float r1=clamp(baseR+0.13*normalVar,0.016,0.22);
float a1=r1*r1; float a1_2=a1*a1;
float d1=NdotH*NdotH*(a1_2-1.0)+1.0;
float D1=a1_2/(3.14159265*d1*d1+1.e-5);
float spec1=(D1*0.012)*(0.40+0.60*fres)*smoothstep(-0.02,0.14,NdotL);
spec1=spec1/(1.0+0.24*spec1);

// Crisp secondary shoulder reflection glint (tight exponent, gated by Fresnel).
float3 skyH=normalize(winDir+V);
float skySpec=pow(saturate(dot(N,skyH)),lerp(150.0,28.0,saturate(normalVar*2.2)))*0.65*(0.30+0.70*fres);

float gloss=max(0.0,GlossStrength);
body+=lightCol*(spec1*3.4)*gloss;
body+=lerp(skyCol,lightCol,0.5)*skySpec*gloss*max(0.0,ReflectionStrength);

// Razor-thin outer glass silhouette glint (1-2 px glass edge catchlight, never a thick chalk outline).
float rimMask=pow(saturate(1.0-NdotV),6.5)*(0.25+0.75*saturate(dot(N,L)*0.5+0.5))*smoothstep(-0.15,0.45,N.z);
body+=lerp(skyCol,lightCol,0.55)*rimMask*max(0.0,RimStrength);

return float4(max(body,0.0),saturate(GelOpacity));
