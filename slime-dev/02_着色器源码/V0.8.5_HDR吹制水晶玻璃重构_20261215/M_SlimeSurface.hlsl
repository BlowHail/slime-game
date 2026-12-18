// V0.8.5 Pass 2 - True Blown Crystal-Glass Slime Shader
// Clean unjittered Snell chromatic refraction + Fresnel curved skylight reflection + focused jewel lens + hero 3D glass bubbles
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

// Refine front surface hit on the 3D Gaussian-blurred field.
float left=max(start,t-dt);
[unroll] for(int j=0;j<4;j++){
 float mid=(left+t)*0.5;
 if(Texture3DSampleLevel(Field,FieldSampler,origin+mid*slope,0).r>=IsoThreshold)t=mid;else left=mid;
}
float3 uvw=origin+t*slope;

// Silky-smooth normal stencil on the blurred density volume.
float smoothAmt=saturate(SmoothStrength);
float normalFilter=saturate(NormalSmoothStrength);
float radius=lerp(2.6,5.2,smoothAmt)+1.5*normalFilter;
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

// Clean unjittered optical thickness integration (zero noise in refraction or transmission!).
float bodyScale=max(0.35,BodyScale);
float3 absCol=max(0.0,AbsorptionColor.rgb);
float absRate=max(0.0,Absorption);
float clockGel=GelTime*max(0.0,InternalFlowSpeed);
float3 flowShift=FlowOffset.xyz/(bodyScale*34.0);
float3 flowDir=FlowDir.xyz;
float flowSpeed=saturate(FlowSpeed);
bool doFlow=(InternalFlowStrength>0.005);

float span=endT-t;
float stepLen=max(1.8,span/48.0);
float jitter=0.5;
#if PIXELSHADER
jitter=frac(52.9829189*frac(dot(Parameters.SvPosition.xy,float2(0.06711056,0.00583715))));
#endif
float thickness=0.0;
float3 flowAccum=0.0;
[loop] for(int i=0;i<48;i++){
 float s=i*stepLen;
 if(s>=span)break;
 float width=min(stepLen,span-s);
 // Unjittered midpoint for silky smooth optical path & refraction
 float midS=s+0.5*width;
 float rho=Texture3DSampleLevel(Field,FieldSampler,uvw+midS*slope,0).r;
 float occ=smoothstep(0.45*IsoThreshold,1.35*IsoThreshold,rho);
 float mass=width*occ;
 float midTau=absRate*(thickness+0.5*mass);
 thickness+=mass;

 if(doFlow && rho>IsoThreshold*1.25){
  float flowS=s+jitter*width;
  float interior=smoothstep(IsoThreshold*1.25,IsoThreshold*2.55,rho);
  float3 pCM=hit+dir*flowS;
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
  float shellFade=smoothstep(4.0*bodyScale,16.0*bodyScale,flowS);
  float3 atten=exp(-midTau*absCol);
  flowAccum+=atten*strand*interior*shellFade*width*(0.022/bodyScale);
 }
}

// Scene key light + natural ~40-deg studio angle bias when level directional light points straight down.
float3 Lraw=normalize(MainLightDir.xyz+1.e-6);
float overheadAmt=smoothstep(0.84,0.98,Lraw.z);
float3 Lkey=normalize(lerp(Lraw,normalize(float3(0.44,-0.38,0.81)),overheadAmt*0.72));
float3 lightCol=max(MainLightColor.rgb,0.0);
float3 skyCol=max(SkyLightColor.rgb,0.0);
float3 groundCol=max(GroundBounceColor.rgb,0.0);
float3 dye=saturate(GelColor.rgb);

// ============================================================================
// SILKY OPTICAL SNELL REFRACTION + SUBTLE RGB DISPERSION
// Floor-aware depth check: never cuts hard islands on the floor beneath the slime!
// ============================================================================
float3 background=Backdrop.rgb;
#if SHADING_PATH_DEFERRED && PIXELSHADER
float2 screen=GetViewportUV(Parameters);
float3 deflection=refract(dir,N,0.752)-dir;
float2 shift=float2(dot(deflection,ResolvedView.ViewRight),-dot(deflection,ResolvedView.ViewUp));
float2 projection=0.5*float2(ResolvedView.ViewToClip[0][0],ResolvedView.ViewToClip[1][1]);
float zHit=t*max(0.01,dot(dir,ResolvedView.ViewForward));
float lensDepth=min(thickness,90.0*bodyScale)*(0.45+0.55*NdotV)+8.0*bodyScale*NdotV;
float2 baseOffset=clamp(shift*projection*(1.25*lensDepth/max(40.0,zHit+0.5*lensDepth))*clamp(RefractionStrength,0.0,2.0),-0.052,0.052);
float fgTol=58.0*bodyScale;

float3 dispColor=0;
float dispScales[3]={0.988,1.000,1.012};
[unroll] for(int ch=0;ch<3;ch++){
 float2 warped=screen+baseOffset*dispScales[ch];
 float2 border=min(warped,1.0-warped);
 float safe=smoothstep(0.002,0.025,min(border.x,border.y));
 float2 bufferUV=ViewportUVToBufferUV(clamp(warped,0.001,0.999));
 // Only reject genuine foreground occluders well in front of the slime's base!
 safe*=smoothstep(-fgTol-18.0,-fgTol+10.0,CalcSceneDepth(bufferUV)-zHit);
 float3 tapCol=DecodeSceneColorForMaterialNode(bufferUV);
 float3 blended=lerp(Backdrop.rgb,tapCol,safe);
 if(ch==0) dispColor.r=blended.r;
 else if(ch==1) dispColor.g=blended.g;
 else dispColor.b=blended.b;
}
background=dispColor;
#endif

// ============================================================================
// PURE BEER-LAMBERT CRYSTAL TRANSMISSION + DEEP TIR GLASS EDGE
// ============================================================================
// Grazing rays travel deeper along the curved inner wall -> richer jewel edge color, never muddy grey!
float edgePath=1.0+1.45*pow(1.0-NdotV,2.3);
float tau=absRate*thickness*edgePath;
float3 transmission=exp(-tau*absCol);
float3 halfTrans=exp(-0.38*absRate*thickness*absCol);
float fill=1.0-exp(-0.045*thickness);
float darkGlassWall=lerp(0.56,1.0,smoothstep(0.03,0.40,NdotV));
float3 body=background*transmission*darkGlassWall;

// Directional convex-lens caustic focus inside the opposite lower belly!
// Tightly focused on the side opposite Lkey (no uniform flat paint band around the whole rim).
float3 relPosDir=normalize(float3(hit.xy,-14.0*bodyScale));
float3 focusDir=normalize(float3(-Lkey.xy,-0.32));
float focusAlign=saturate(dot(relPosDir,focusDir)*0.5+0.5);
float focusSide=pow(smoothstep(0.20,0.96,focusAlign),2.3);
float lowerArc=smoothstep(0.50,-0.25,N.z)*exp(-max(0.0,hit.z)/(20.0*bodyScale));
float thickLens=smoothstep(4.0*bodyScale,26.0*bodyScale,thickness);
float internalLens=lowerArc*(0.08+0.92*focusSide)*thickLens;

// Razor-thin gleaming lower meniscus rim right where the curved glass meets the floor.
float meniscus=exp(-abs(hit.z-2.0*bodyScale)/(2.9*bodyScale))*smoothstep(0.32,-0.22,N.z)*(0.18+0.82*focusSide)*fill;
float3 jewelCol=lerp(dye,CoreGlowColor.rgb,0.80)*halfTrans;
body+=jewelCol*(0.26+1.00*lightCol)*(internalLens*1.50+meniscus*0.95)*max(0.0,CoreGlowStrength);

// Minimal forward backlit scatter (never milky).
float backlit=pow(saturate(dot(-V,normalize(Lkey+N*0.28))),4.2);
body+=dye*lightCol*backlit*fill*transmission*max(0.0,ScatterStrength)*0.95;

// Optional delicate internal silk shimmer.
if(doFlow){
 float3 flowTint=lerp(dye,CoreGlowColor.rgb*1.2,0.65);
 body+=flowTint*flowAccum*(0.28+0.55*lightCol+0.25*skyCol)*max(0.0,InternalFlowStrength);
}

// ============================================================================
// HERO 3D SUSPENDED GLASS MICRO-BUBBLES
// ============================================================================
float3 camRight=ResolvedView.ViewRight;
float3 camUp=ResolvedView.ViewUp;
float3 Hkey=normalize(Lkey+V);
[loop] for(int i=0;i<16;i++){
 float enabled=saturate(16.0*BubbleDensity-i);
 if(enabled<=0.0)break;
 float k=float(i)+1.0;
 float3 u=frac(k*float3(0.75487766,0.56984029,0.4385791)+float3(0.17,0.61,0.29));
 float phase=frac(u.z+clockGel*(0.016+0.020*u.y));
 float3 center=float3((u.xy-0.5)*36.0*bodyScale,(11.0+phase*27.0)*bodyScale);
 center.xy+=float2(sin(k+clockGel*0.65),cos(2.0*k+clockGel*0.45))*1.1*bodyScale;
 // Mix of 3-4 hero bubbles + delicate micro-bubbles
 float hero=(i<5)?lerp(0.55,1.0,frac(k*0.6180339)):pow(frac(k*0.6180339),2.0)*0.55;
 float size=(0.55+2.05*hero)*lerp(1.0,bodyScale,0.45);
 float3 q=center-hit;
 float along=dot(dir,q);
 float3 radial=q-dir*along;
 float r2=dot(radial,radial)/(size*size);
 if(r2>1.12 || along<size*1.1 || along>=span-size*0.4)continue;
 float rho=Texture3DSampleLevel(Field,FieldSampler,uvw+q*scale,0).r;
 float insideMask=smoothstep(IsoThreshold*1.10,IsoThreshold*1.55,rho);
 float life=smoothstep(0.0,0.12,min(phase,1.0-phase));
 float r=sqrt(r2);
 float aa=clamp(t/(size*View.ViewSizeAndInvSize.x)*1.15,0.05,0.30);
 float disc=1.0-smoothstep(1.0-aa,1.0+aa*0.5,r);
 if(disc<=0.001)continue;

 float2 localXY=float2(dot(radial,camRight),dot(radial,camUp))/size;
 float localZ=sqrt(saturate(1.0-dot(localXY,localXY)));
 float3 bubN=normalize(camRight*localXY.x+camUp*localXY.y+V*localZ);
 float bubNdotV=saturate(dot(bubN,V));

 float bubVis=enabled*insideMask*life*disc;
 // Crisp dark refractive ring around bubble edge
 float darkRing=pow(1.0-bubNdotV,1.10)*0.82+0.12;
 body*=lerp(1.0,1.0-darkRing,bubVis);

 // Pure-white HDR pinpoint specular + luminous refracted opposite crescent
 float bubSpec=pow(saturate(dot(bubN,Hkey)),84.0)*5.2;
 float bubCrescent=pow(saturate(-dot(bubN,Lkey)),2.1)*pow(1.0-bubNdotV,0.90)*1.05;
 float3 bubAtten=exp(-0.55*absRate*along*absCol);
 body+=(lightCol*bubSpec+lerp(CoreGlowColor.rgb,lightCol,0.55)*bubCrescent)*bubAtten*bubVis;
}

// ============================================================================
// TRUE BLOWN-GLASS FRESNEL REFLECTION + CURVED ARCHITECTURAL SKYLIGHT
// Low F0 (0.034) keeps the center crystal-clear; grazing shoulders gleam like curved glass!
// ============================================================================
float3 R=reflect(-V,N);
float normalVar=0.0;
#if PIXELSHADER
normalVar=min(length(fwidth(N)),0.85);
#endif

// Curved skylight placed on the upper key-side sky hemisphere with soft architectural cross-mullion!
float3 Lwin=normalize(float3(Lkey.x*1.10,Lkey.y*1.10,0.74));
float3 upRef=abs(Lwin.z)<0.95?float3(0,0,1):float3(1,0,0);
float3 uAxis=normalize(cross(upRef,Lwin));
float3 vAxis=cross(Lwin,uAxis);
float rDotW=dot(R,Lwin);
float2 winUV=float2(dot(R,uAxis),dot(R,vAxis))/max(0.32,rDotW+0.25);

// Softly tapered wide curved skylight panel (no hard opaque sticker edges!)
float winDist=pow(abs(winUV.x/0.78),2.2)+pow(abs(winUV.y/0.52),2.2);
float winSoft=lerp(0.42,0.85,saturate(normalVar*2.0));
float skyWindow=(1.0-smoothstep(1.0-winSoft,1.0+winSoft,winDist))*smoothstep(0.05,0.42,rDotW);
// Delicate architectural skylight cross-mullion (breaks up flat blob -> reads unmistakably as real glass reflection!)
float mSoft=lerp(0.032,0.11,saturate(normalVar*2.2));
float mullionX=smoothstep(0.015,0.015+mSoft,abs(winUV.x-0.08));
float mullionY=smoothstep(0.015,0.015+mSoft,abs(winUV.y+0.04));
float paneMask=lerp(0.32,1.0,mullionX*mullionY);
// Strong luminance falloff across the curved reflection so it gracefully wraps the dome shoulder
float winGrad=lerp(0.38,1.35,saturate(winUV.y*1.1+0.55))*exp(-winDist*0.52);
float3 hdrWindow=lerp(skyCol,lightCol,0.72)*skyWindow*paneMask*winGrad*4.6;

// Subtle opposing rim skylight ribbon (gives roundness to the shadow shoulder)
float3 Lfill=normalize(float3(-Lkey.x*1.15,-Lkey.y*1.15,0.42));
float fillArc=pow(saturate(dot(R,Lfill)),lerp(18.0,6.0,saturate(normalVar*2.0)))*1.55;

// High-contrast studio environment: gleaming upper sky band + deep dark ground/lower-wall contrast!
float horizSoft=lerp(0.04,0.16,saturate(normalVar*2.2));
float skyMix=smoothstep(-horizSoft,horizSoft*2.2,R.z);
float3 skyHorizon=lerp(skyCol*1.22,lightCol*0.62+skyCol*0.62,0.32);
float3 skyZenith=skyCol*0.34;
float3 skyDome=lerp(skyHorizon,skyZenith,pow(saturate(R.z),0.50));
float3 darkGround=groundCol*0.055;
float3 env=lerp(darkGround,skyDome+hdrWindow+skyCol*fillArc,skyMix);

// True water/glass dielectric Fresnel (F0 = 0.044, power = 4.6):
// Center dome stays crystal-clear; curved upper shoulders & rim gleam with crisp white glass arcs!
float fresPow=pow(saturate(1.0-NdotV),max(2.2,FresnelPower));
float fres=0.044+0.956*fresPow;
float reflW=saturate(fres*max(0.0,ReflectionStrength));
body=body*(1.0-reflW*0.88)+env*reflW;

// Dual-lobe wet-glass GGX specular: razor-bright pinpoint star glint + tight delicate sheen!
float NdotH=saturate(dot(N,Hkey));
float NdotL=saturate(dot(N,Lkey));
float baseR=clamp(SpecularRoughness,0.012,0.45);
float r1=clamp(baseR+0.10*normalVar,0.014,0.18);
float a1=r1*r1; float a1_2=a1*a1;
float d1=NdotH*NdotH*(a1_2-1.0)+1.0;
float D1=a1_2/(3.14159265*d1*d1+1.e-5);
float spec1=(D1*0.0095)*(0.42+0.58*fres)*smoothstep(-0.02,0.12,NdotL);
spec1=spec1/(1.0+0.12*spec1);

float r2=clamp(baseR*3.4+0.16*normalVar,0.055,0.28);
float a2=r2*r2; float a2_2=a2*a2;
float d2=NdotH*NdotH*(a2_2-1.0)+1.0;
float D2=a2_2/(3.14159265*d2*d2+1.e-5);
float spec2=(D2*0.0048)*(0.28+0.72*fres)*smoothstep(-0.02,0.18,NdotL);
spec2=spec2/(1.0+0.42*spec2);

body+=lightCol*(spec1*6.2+spec2*1.10)*max(0.0,GlossStrength);

// Ultra-fine 1-2 px glass silhouette catchlight along upper curved rim.
float rimMask=pow(saturate(1.0-NdotV),7.2)*(0.20+0.80*saturate(dot(N,Lkey)*0.5+0.5))*smoothstep(-0.18,0.40,N.z);
body+=lerp(skyCol,lightCol,0.68)*rimMask*max(0.0,RimStrength)*1.35;

return float4(max(body,0.0),saturate(GelOpacity));
