// Two Jacobi projections per step. Surface encodes normal times contact weight.
NewPos=PosWS;
NextSurface=float3(0,0,0);
NextField=float3(0,0,0);
#if GPU_SIMULATION
float spacing=clamp(pow(8000.0/max(1.0,float(BodyCount)),1.0/3.0),0.65,1.65);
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
if(x.z<16 && FloorZ>-40.0){
    float wgap; float3 wg; bool wvalid;
    Query.QueryMeshDistanceFieldGPU(PosWS+float3(0,0,10.0),wgap,wg,wvalid);
    if(wvalid && length(wg.xy)>0.00001 && abs(wg.z)<0.7*length(wg.xy) && wgap<radius+3.15){
        float3 wn=float3(normalize(wg.xy),0);
        if(dot(wn,n)<0.75 || wgap-radius-3.15<d){d=wgap-radius-3.15;n=wn;}
    }
}
// Keep the plane as a fallback for missing distance fields on step changes.
float floorBound=(FloorZ<0 && FloorZ>-40 && !usable)?1.75*spacing:FloorZ;
float plane=x.z-floorBound;
if(floorBound>-40 && plane<d){n=float3(0,0,1);d=plane;}
// Complement the coarse scene field with nearby authored collision volumes.
// Project at the candidate position after the field correction, including riser seams.
// An elevated foot can pull the skirt across a riser. Project onto its top
// before the lateral solve, so the skirt cannot get trapped under a step.
if(FloorZ>-40.0 && x.z<1.75*spacing){
    float upper;float3 top,un,uv;
    Rigid.GetClosestPoint(float3(PosWS.xy,LastFoot.z+5.0),dt,1.0,upper,top,un,uv);
    if(un.z>0.35 && upper<13.0 && upper>=0.0){
        float level=5.0-upper*un.z+radius;
        float lift=1.0-smoothstep(0.0,9.5,upper*length(un.xy));
        x.z=max(x.z,lerp(x.z,level,lift));
        d=0.0; n=float3(0,0,1);
    }
}
float3 candidate=LastFoot+x+n*min(max(0.0,-d),12.0);
float sd;float3 cp,cn,cv;
Rigid.GetClosestPoint(candidate,dt,1.0,sd,cp,cn,cv);
bool solid=dot(cn,cn)>0.5 && sd<radius;
if(solid && cn.z< -0.15 && floorBound<0.0 && floorBound>-40.0){
    x.z=1.75*spacing;n=float3(0,0,1);d=0.0;
}else if(solid){
    x=candidate-LastFoot;
    n=cn;
    d=sd-radius;
}
float contact=1.0-smoothstep(0.0,reach,max(d,0.0));
float push=min(max(0.0,-d),24.0);
float pull=contact*max(0.0,d)*saturate(AdhesionStrength)*(1.0-exp(-dt*lerp(1.6,6.0,side)));
x+=n*(push-pull);
x.z=max(x.z,floorBound);
// A correction near a corner may cross the adjacent face. Resolve again
// after the floor bound, using the final position instead of the prediction.
if(x.z<18.0 && floorBound>-40.0 && (solid || d<1.0 || x.z<2.0)){
    [unroll] for(int iter=0;iter<2;iter++){
        float edge;float3 hitPos,hitNormal,hitVelocity;
        Rigid.GetClosestPoint(LastFoot+x,dt,1.0,edge,hitPos,hitNormal,hitVelocity);
        if(edge<radius && dot(hitNormal,hitNormal)>0.5){
            float3 fix=hitNormal*min(radius-edge,28.0);
            if(hitNormal.z< -0.5 && x.z<=2.0){fix=float3(0,0,max(0.0,2.0-x.z));}
            x+=fix;
            x.z=max(x.z,floorBound);
            n=hitNormal;
            contact=1.0;
        }
    }
}
NextField=float3(usable?1.0:0.0,usable?gap:999.0,push);
NextSurface=n*contact;
NewPos=LastFoot+x;
#endif
