// Exit faces cover the screen even when the camera is inside the volume.
if(Face>0)return 0;
float3 dir=-normalize(ViewDir);
float3 halfBox=float3(220.4,220.4,116);
float3 inv=rcp(dir+1.e-7);
float3 a=(-halfBox-Eye)*inv, b=(halfBox-Eye)*inv;
float3 nearP=min(a,b), farP=max(a,b);
float start=max(0,max(nearP.x,max(nearP.y,nearP.z)));
float endT=min(farP.x,min(farP.y,farP.z));
endT=min(endT,SceneZ/max(0.001,dot(dir,ResolvedView.ViewForward)));
if(start>=endT)return 0;
float3 scale=0.5/halfBox;
float3 origin=Eye*scale+0.5;
float3 slope=dir*scale;
float dt=clamp(RayStepSize,0.6,6.0);
float peak=0;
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
float left=max(start,t-dt);
[unroll] for(int j=0;j<4;j++){
 float mid=(left+t)*0.5;
 if(Texture3DSampleLevel(Field,FieldSampler,origin+mid*slope,0).r>=IsoThreshold)t=mid;else left=mid;
}
float3 uvw=origin+t*slope;
// Estimate occupied length in cm. Integrate all lobes and skip air gaps.
// The first segment starts at the refined hit. Opaque geometry clips endT.
float span=endT-t;
float stepLen=max(3.5,span/72.0);
float thickness=0.0;
float moment=0.0;
[loop] for(int i=0;i<72;i++){
 float s=i*stepLen;
 if(s>=span) break;
 float width=min(stepLen,span-s);
 float rho=Texture3DSampleLevel(Field,FieldSampler,uvw+(s+0.5*width)*slope,0).r;
 float mass=width*smoothstep(0.45*IsoThreshold,1.45*IsoThreshold,rho);
 thickness+=mass;
 moment+=(s+0.5*width)*mass;
}
float tau=max(0.0,Absorption)*thickness;
float trans=exp(-tau);

// Blend the axial derivative with a wider, symmetric stencil for clean highlights.
float smoothAmt=saturate(SmoothStrength);
float normalFilter=saturate(NormalSmoothStrength);
float radius=lerp(1.5,8.5,smoothAmt)+4.0*normalFilter;
float3 grad=0;
[unroll] for(int axis=0;axis<3;axis++){
 float3 h=0;h[axis]=scale[axis]*radius;
 grad[axis]=Texture3DSampleLevel(Field,FieldSampler,uvw-h,0).r-Texture3DSampleLevel(Field,FieldSampler,uvw+h,0).r;
}
float3 wide=0;
[unroll] for(int j=0;j<8;j++){
 float3 d=float3((j&1)?1:-1,(j&2)?1:-1,(j&4)?1:-1);
 wide-=d*Texture3DSampleLevel(Field,FieldSampler,uvw+d*scale*radius*0.78,0).r;
}
// Average a second shell of twelve face diagonals for smoother moving highlights.
float3 diagonals=0;
[unroll] for(int side=0;side<3;side++){
 [unroll] for(int q=0;q<4;q++){
  float3 delta=0;
  delta[(side+1)%3]=(q&1)?1.0:-1.0;
  delta[(side+2)%3]=(q&2)?1.0:-1.0;
  diagonals-=delta*Texture3DSampleLevel(Field,FieldSampler,uvw+delta*scale*radius*0.73,0).r;
 }
}
grad=lerp(lerp(grad,wide*0.32,0.72*smoothAmt),grad*0.22+wide*0.10+diagonals*0.16,normalFilter);
float3 V=normalize(ViewDir);
float3 N=normalize(grad+0.0001*V);
N=normalize(lerp(V,N,clamp(NormalStrength,0.1,1.3))+0.0001*V);
// Relative position in cm. The field and normals above are the V0.8.1 geometry.
float3 hit=Eye+t*dir+float3(0,0,55);
float3 inside=hit+dir*(moment/max(0.01,thickness));
float facing=saturate(dot(N,V));
float3 R=reflect(-V,N);
float fres=pow(saturate(1.0-facing),max(0.5,FresnelPower));
float fill=1.0-exp(-0.055*thickness);
float3 dye=saturate(GelColor.rgb);
float3 lightDye=sqrt(dye);
float3 transmission=exp(-tau*max(0.0,AbsorptionColor.rgb));

// Refract the opaque color buffer only. Project a deflected ray at the
// estimated exit distance. Fade invalid taps at foreground edges and borders.
float3 background=Backdrop.rgb;
#if SHADING_PATH_DEFERRED && PIXELSHADER
float2 screen=GetViewportUV(Parameters);
float3 deflection=refract(dir,N,0.754)-dir;
float2 shift=float2(dot(deflection,ResolvedView.ViewRight),-dot(deflection,ResolvedView.ViewUp));
float2 projection=0.5*float2(ResolvedView.ViewToClip[0][0],ResolvedView.ViewToClip[1][1]);
float zHit=t*max(0.01,dot(dir,ResolvedView.ViewForward));
float2 uvOffset=clamp(shift*projection*(1.9*thickness/max(32.0,zHit+thickness))*clamp(RefractionStrength,0,2),-0.12,0.12);
float2 warped=screen+uvOffset;
float2 border=min(warped,1.0-warped);
float safe=smoothstep(0.001,0.025,min(border.x,border.y));
float2 bufferUV=ViewportUVToBufferUV(clamp(warped,0.001,0.999));
safe*=smoothstep(-0.5,2.0,CalcSceneDepth(bufferUV)-zHit);
float3 warpedColor=DecodeSceneColorForMaterialNode(bufferUV);
background=lerp(background,warpedColor,safe);
// Distant objects lose contrast through the thick part of the gel.
// Preserve the sharp bend of nearby floor markings.
float farView=smoothstep(140.0,650.0,CalcSceneDepth(bufferUV)-zHit)*safe;
float haze=farView*smoothstep(2.0,33.0,thickness);
background=lerp(background,float3(0.026,0.17,0.193),0.72*haze);
#endif

float clockGel=GelTime*max(0.0,InternalFlowSpeed);
float skylight=smoothstep(-0.22,0.92,N.z);
float lower=saturate(1.0-1.65*N.z);
float3 body=background*transmission;
float3 scattering=dye*(0.012+0.11*skylight+0.024*lower)*fill;
scattering+=lightDye*float3(0.06,0.38,0.21)*lower*lower*fill*trans;
body+=scattering*max(0.0,ScatterStrength);

// Advected pigment sheets sampled around the occupied ray centroid.
// All coordinates are local to the gel, independent of camera UVs.
float3 p=inside*0.073;
float bend=0.32*sin(p.x*1.17+0.75*p.y-clockGel)+0.34*sin(p.y*1.05-0.63*p.x+clockGel*0.76);
float ribbon=p.z-1.22-bend-0.10*sin(2.8*p.y+p.x+clockGel);
float swirls=0.5+0.5*sin(5.1*p.x+3.0*p.y+1.9*sin(2.2*p.y+clockGel)+clockGel);
float wisps=exp(-abs(ribbon)*3.4)*(0.38+0.31*swirls);
[unroll] for(int j=0;j<4;j++){
 float f=float(j);
 float filament=ribbon+0.118*(f-1.5)+0.12*sin(1.9*p.x+1.4*p.y+f*0.92+clockGel);
 wisps+=exp(-abs(filament)*31.0)*0.44;
}
float3 glowDye=lerp(dye,lightDye*float3(1.74,1.55,0.62),0.65);
body+=glowDye*wisps*fill*(0.68+0.48*trans)*max(0,InternalFlowStrength);

// Small analytical air pockets. Discard any center outside the fluid
// and soften subpixel highlights as distance grows.
float foam=0;
[loop] for(int i=0;i<28;i++){
 float enabled=saturate(28.0*BubbleDensity-i);
 if(enabled<=0)break;
 float k=float(i)+1.0;
 float3 u=frac(k*float3(0.75487766,0.56984029,0.4385791)+float3(0.21,0.74,0.13));
 float phase=frac(u.z+clockGel*(0.036+0.04*u.y));
 float3 center=float3((u.xy-0.5)*62,5+phase*42);
 center.xy+=float2(sin(k+clockGel),cos(2*k+clockGel*0.65))*2.1;
 float size=0.48+1.12*pow(frac(k*0.61803),3.0);
 float3 q=center-hit;
 float along=dot(dir,q);
 float3 radial=q-dir*along;
 float r2=dot(radial,radial)/(size*size);
 if(r2>1.55 || along<size || along>=span)continue;
 float rho=Texture3DSampleLevel(Field,FieldSampler,uvw+q*scale,0).r;
 float edge=smoothstep(IsoThreshold,IsoThreshold+0.22,rho);
 float life=smoothstep(0.0,0.12,min(phase,1.0-phase));
 float r=sqrt(r2);
 float aa=clamp(t/(size*View.ViewSizeAndInvSize.x),0.09,0.48);
 float ring=1.0-smoothstep(0.0,aa,abs(r-0.84));
 float sparkle=saturate(-radial.z/size+0.36);
 foam+=enabled*edge*life*exp(-0.022*along)*(ring*(0.19+sparkle*1.45)-0.078*saturate(1-r2));
}
body+=foam*float3(0.68,1.0,0.94);

// Approximate focused light on the inside of the base. No scene decal.
float nearBase=exp(-0.42*abs(hit.z));
float lensBand=exp(-0.62*abs(hit.z-2.3))*fill;
float floorBand=smoothstep(0.64,0.99,lower)*exp(-abs(hit.z)*0.13);
float backLit=lower*lower*fill*(0.28+0.72*trans);
float2 cp=hit.xy*0.39+hit.z*float2(0.18,-0.51);
float ca=sin(cp.x+1.36*sin(cp.y+clockGel)+clockGel*0.55)+cos(1.42*cp.y+sin(cp.x-clockGel));
float cb=cos(0.91*cp.x-1.2*cp.y+sin(1.5*cp.y-clockGel*0.49));
float focus=exp(-abs(ca)*8.5)+0.53*exp(-abs(cb+0.4*ca)*15.0);
float3 lime=lightDye*float3(1.95,1.25,0.78);
body+=max(CausticsStrength,0)*(lime*backLit*0.22+floorBand*fill*lime*0.64+lensBand*lime*0.44+nearBase*fill*(lime*0.27+focus*float3(0.77,3.35,2.56)));

// Analytic horizon and soft rectangular sky lights in reflection space.
float skyMix=smoothstep(-0.09,0.12,R.z);
float3 env=lerp(float3(0.024,0.036,0.044),lerp(float3(0.19,0.42,0.50),float3(0.018,0.09,0.17),saturate(R.z)),skyMix);
float reflectivity=saturate(ReflectionStrength*(0.027+0.72*fres*fres));
body=lerp(body,env,reflectivity);
float3 key=normalize(float3(-0.51,-0.38,0.87));
float3 axisX=normalize(cross(float3(0,0,1),key));
float3 axisY=cross(key,axisX);
float2 lobe=float2(dot(R,axisX)/0.48,dot(R,axisY)/0.075);
float mainLight=(1.0-smoothstep(0.24,1.12,dot(lobe,lobe)))*saturate(dot(R,key));
float highlight=pow(saturate(dot(R,key)),15.0)*0.08;
float strip=pow(saturate(dot(R,normalize(float3(0.77,0.29,0.62)))),275.0);
float glint=(mainLight*1.26+highlight+strip*1.15)*max(0,GlossStrength);
float rim=(0.065*fres+1.2*pow(fres,4.6))*max(0,RimStrength);
float skyline=exp(-abs(R.z-0.041)*36.0)*smoothstep(0.1,0.86,N.z);
body+=ReflectionStrength*skyline*float3(0.075,0.155,0.17);
body+=float3(0.81,0.97,1.0)*(glint+rim*(0.39+0.86*skylight));
return float4(max(body,0),saturate(GelOpacity));