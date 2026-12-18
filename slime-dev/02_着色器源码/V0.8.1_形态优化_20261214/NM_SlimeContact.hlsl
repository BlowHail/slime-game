// Two Jacobi projections per step. Surface encodes normal times contact weight.
NewPos=PosWS;
NextSurface=float3(0,0,0);
NextField=float3(0,0,0);
#if GPU_SIMULATION
if(Live==1){
float spacing=1.58740105;
float dt=clamp(DeltaSec,0.0002,0.045);
float reach=max(0.1,clamp(AdhesionDistance,0.0,18.0));
float gap;float3 gradient;bool usable;
Query.QueryMeshDistanceFieldGPU(PosWS,gap,gradient,usable);
float g=length(gradient);
usable=usable && g>0.00001 && gap> -45.0 && gap<100.0;
float3 n=usable?gradient/max(g,1.e-6):float3(0,0,1);
float3 x=PosWS-LastFoot;
float radius=1.80*spacing;
// Offset the lateral SDF isosurface to account for narrow-band filtering.
// Sample again above floor/wall seams so rounded field corners do not leak.
float side=smoothstep(0.10,0.64,length(n.xy));
float d=usable?gap-radius-3.15*side:1000;
// A valid local floor is more accurate than the blurred field for flat surfaces.
if(Support>0.90 && n.z>0.70 && x.z<18.0)d=1000;
if(x.z<16 && FloorZ>-70.0){
    float wgap; float3 wg; bool wvalid;
    Query.QueryMeshDistanceFieldGPU(PosWS+float3(0,0,10.0),wgap,wg,wvalid);
    if(wvalid && dot(wg.xy,wg.xy)>1.e-10 && wg.z*wg.z<0.49*dot(wg.xy,wg.xy) && wgap<radius+3.15){
        float3 wn=float3(normalize(wg.xy),0);
        if(dot(wn,n)<0.75 || wgap-radius-3.15<d){d=wgap-radius-3.15;n=wn;}
    }
}
// Keep the plane as a fallback for missing distance fields on step changes.
float floorBound=FloorZ;
float plane=x.z-floorBound;
if(Support>0.95 && plane<d){n=float3(0,0,1);d=plane;}
// Complement the coarse scene field with nearby authored collision volumes.
// Project at the candidate position after the field correction, including riser seams.
// An elevated foot can pull the skirt across a riser. Project onto its top
// before the lateral solve, so the skirt cannot get trapped under a step.
if(FloorZ>-70.0 && x.z<0.1){
    float upper;float3 top,un,uv;
    Rigid.GetClosestPoint(float3(PosWS.xy,LastFoot.z+5.0),dt,1.0,upper,top,un,uv);
    if(un.z>0.35 && upper<13.0 && upper>=0.0){
        float level=5.0-upper*un.z+radius;
        float lift=1.0-smoothstep(0.0,6.0,upper*length(un.xy));
        floorBound=max(floorBound,lerp(x.z,level,lift)); x.z=max(x.z,floorBound);
        d=0.0; n=float3(0,0,1);
    }
}
// If a fast horizontal correction takes a low particle onto a tread, always
// check the top of the new column before applying the nearest-side correction.
if(x.z< -0.25 && FloorZ>-70.0){
    int firstBox,numBox;
    Rigid.GetNumBoxes(numBox);
    Rigid.GetBoxElementsStartIndex(firstBox);
    float3 probe=LastFoot+float3(x.xy,5.0);
    [loop] for(int b=0;b<numBox;b++){
        float3 posB,nB,vB;
        Rigid.GetElementPoint(probe,dt,1.0,firstBox+b,posB,nB,vB);
        if(nB.z>0.7 && dot(probe.xy-posB.xy,probe.xy-posB.xy)<2.25 && posB.z<=LastFoot.z+2.0){
            floorBound=max(floorBound,posB.z-LastFoot.z+radius);
        }
    }
    if(x.z<floorBound){x.z=floorBound;d=0;n=float3(0,0,1);}
}
float3 candidate=LastFoot+x+n*min(max(0.0,-d),8.0);
float sd;float3 cp,cn,cv;
Rigid.GetClosestPoint(candidate,dt,1.0,sd,cp,cn,cv);
bool solid=dot(cn,cn)>0.5 && sd<radius;
if(solid && cn.z< -0.15 && floorBound<0.0 && floorBound>-70.0){
    x.z=1.75*spacing;n=float3(0,0,1);d=0.0;
}else if(solid){
    x=candidate-LastFoot;
    n=cn;
    d=sd-radius;
}
float contact=1.0-smoothstep(0.0,reach,max(d,0.0));
float push=min(max(0.0,-d),solid?20.0:8.0);
float pull=lerp(0.15,1.0,side)*contact*max(0.0,d)*saturate(AdhesionStrength)*(1.0-exp(-dt*lerp(1.6,6.0,side)));
x+=n*(push-pull);
x.z=max(x.z,floorBound);
// A correction near a corner may cross the adjacent face. Resolve again
// after the floor bound, using the final position instead of the prediction.
if(x.z<18.0 && floorBound>-70.0 && (solid || d<1.0 || x.z<2.0)){
    // Only query a second time if the first projection actually moved us.
    [loop] for(int iter=0;iter<2;iter++){
        float edge;float3 hitPos,hitNormal,hitVelocity;
        Rigid.GetClosestPoint(LastFoot+x,dt,1.0,edge,hitPos,hitNormal,hitVelocity);
        if(edge<radius && dot(hitNormal,hitNormal)>0.5){
            float3 fix=hitNormal*min(radius-edge,12.0);
            if(hitNormal.z< -0.5 && x.z<=2.0){fix=float3(0,0,max(0.0,2.0-x.z));}
            x+=fix;
            x.z=max(x.z,floorBound);
            n=hitNormal;
            contact=1.0;
            if(dot(fix,fix)==0.0)break;
        }else break;
    }
}
NextField=float3(usable?1.0:0.0,usable?gap:999.0,push);
NextSurface=n*contact;
NewPos=LastFoot+x;
}
#endif