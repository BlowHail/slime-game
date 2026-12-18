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
[loop] for(int i=0;i<72;i++){
 float s=i*stepLen;
 if(s>=span) break;
 float width=min(stepLen,span-s);
 float rho=Texture3DSampleLevel(Field,FieldSampler,uvw+(s+0.5*width)*slope,0).r;
 thickness+=width*smoothstep(0.45*IsoThreshold,1.45*IsoThreshold,rho);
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
float3 L=normalize(float3(-0.46,-0.46,0.82));
float facing=saturate(dot(N,V));
float fres=pow(1.0-facing,3.5);
float wrap=saturate(0.5+0.5*dot(N,L));
float sky=saturate(0.5+0.5*N.z);
float3 dye=saturate(GelColor.rgb);
float3 pale=sqrt(dye);
float3 deep=dye*float3(0.22,0.10,0.20);
float3 tint=lerp(deep,dye,exp(-0.95*tau))*(0.26+0.95*wrap*wrap);
float back=saturate(dot(-L,N)*0.55+0.45);
float3 scatter=(pale*0.40+dye*0.60)*(0.045+0.88*back*back+0.22*sky*sky)*exp(-0.36*tau);
tint+=max(0.0,ScatterStrength)*scatter;
// Simulate the bright transmission band where light exits the lower flank.
float lower=pow(saturate(1.0-N.z*1.8),3.0);
float inner=smoothstep(0.0,0.32,tau)*exp(-0.8*tau);
tint+=max(0.0,ScatterStrength)*inner*lower*(dye*1.7+pale*0.6);
float3 R=reflect(-V,N);
float spec=saturate(dot(R,L));
float softbox=pow(spec,25.0)*0.30+pow(spec,165.0)*2.5;
float strip=pow(saturate(dot(R,normalize(float3(0.86,0.27,0.43)))),38.0);
float gloss=max(0.0,GlossStrength)*(softbox+0.38*strip);
float rim=max(0.0,RimStrength)*fres;
float3 reflection=float3(0.85,0.98,1.0)*gloss+lerp(pale,float3(0.85,1,1),sky)*rim*1.5;
float coverage=1.0-exp(-2.0*rim-1.6*gloss);
float alpha=saturate(GelOpacity)*lerp(1.0-0.77*trans*trans,1.0,coverage);
return float4(tint+reflection,alpha);