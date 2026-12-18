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
float3 grad=0;
[unroll] for(int axis=0;axis<3;axis++){
 float3 h=0;h[axis]=scale[axis]*lerp(1.5,6.0,saturate(SmoothStrength));
 grad[axis]=Texture3DSampleLevel(Field,FieldSampler,uvw-h,0).r-Texture3DSampleLevel(Field,FieldSampler,uvw+h,0).r;
}
float3 N=normalize(grad+0.00001*ViewDir);
N=normalize(lerp(ViewDir,N,clamp(NormalStrength,0.1,1.3)));
float3 L=normalize(float3(-0.38,-0.42,0.85));
float rim=pow(1-saturate(dot(N,ViewDir)),3);
float ndl=saturate(dot(N,L)*0.65+0.35);
float spec=saturate(dot(N,normalize(L+ViewDir)));
float3 tint=lerp(float3(0.003,0.08,0.092),float3(0.012,0.72,0.41),ndl*ndl);
tint+=float3(0.15,0.60,0.47)*rim+float3(0.78,1,0.91)*(pow(spec,60)*1.45+0.14*pow(spec,9));
return float4(tint,1);