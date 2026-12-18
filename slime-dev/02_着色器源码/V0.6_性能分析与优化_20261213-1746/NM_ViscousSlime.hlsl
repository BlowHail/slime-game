// Normalized XSPH velocity correction on projected positions, then pair cohesion.
NewVel=0;
NextBonds=float3(-1,-1,-1);
NextLengths=0;
NextStrand=float3(-1,0,0);
GridStats=0;
#if GPU_SIMULATION
if(Live==1){
NextBonds=Bonds;NextLengths=Lengths;
int nx,ny,nz,capacity;
Grid3D.GetNumCells(nx,ny,nz);
Grid3D.MaxNeighborsPerCell(capacity);
float spacing = 1.0;
float cellSize = 5.8*spacing;
int3 dim = int3(nx,ny,nz);
// Grid translates with the owner, all stages read the same position buffer.
float3 localPos = PosWS - LastFoot;
int3 cell = int3(floor((localPos-float3(0,0,55))/cellSize + float3(dim)*0.5));
int checks=0,links=0;
float3 choice=float3(-1,-1,-1);
float3 nearest=float3(100,100,100);
float sumW=1.0;
float3 smoothDelta=float3(0,0,0),attraction=float3(0,0,0);
int3 lower=max(cell-1,int3(0,0,0));
int3 upper=min(cell+1,dim-1);
[loop] for(int iz=lower.z;iz<=upper.z;iz++){
 [loop] for(int iy=lower.y;iy<=upper.y;iy++){
  [loop] for(int ix=lower.x;ix<=upper.x;ix++){
   int n;
   Grid3D.GetParticleNeighborCount(ix+nx*(iy+ny*iz),n);
   n=min(n,capacity);
   int gridCell=ix+nx*(iy+ny*iz);
   // Fetch a small block before the distance tests to overlap dependent reads.
   [loop] for(int baseSlot=0;baseSlot<n;baseSlot+=4){
    // Match NM_PopulateSlimeGrid: consecutive groups of four per cell and plane.
    int pitch=min(4,capacity-baseSlot);
    int firstIndex=baseSlot*(nx*ny*nz)+gridCell*pitch;
    int ids[4];float3 positions[4];
    [unroll] for(int u0=0;u0<4;u0++){
     int id;
     Grid3D.GetParticleNeighbor(firstIndex+min(u0,n-baseSlot-1),id);
     ids[u0]=(baseSlot+u0<n && id!=ExecIndex())?id:-1;
    }
    [unroll] for(int u1=0;u1<4;u1++){
     bool ok;float3 pointPos;
     Neighbors.GetPositionByIndex<Attribute="Position">(max(ids[u1],0),ok,pointPos);
     positions[u1]=pointPos;
     if(!ok)ids[u1]=-1;
    }
    [unroll] for(int u2=0;u2<4;u2++){
    int pid=ids[u2];
    if(pid<0)continue;
    ++checks;
    float3 p=positions[u2];bool valid=true;
    float3 d=PosWS-p;
    float d2=dot(d,d);
    if(!valid || d2>=cellSize*cellSize || d2<0.000001)continue;
    ++links;
    float dist=sqrt(d2);
    float r=dist/cellSize;
    float w=1.0-d2/(cellSize*cellSize);
    float3 outward=d*rsqrt(d2);
    float3 u;
    Neighbors.GetVectorByIndex<Attribute="Velocity">(pid,valid,u);
    if(!valid)continue;
    int bucket=pid%3;
    if(dist<4.7*spacing && dist<nearest[bucket]){choice[bucket]=float(pid);nearest[bucket]=dist;}
    float weight=w*w*w;
    sumW+=weight;
    smoothDelta+=weight*(u-VelWS);
    float t=saturate((dist/spacing-3.20)/2.6);
    attraction-=outward*(4.0*t*(1.0-t));
    }
   }
  }
 }
}

float dt=clamp(DeltaSec,0.0002,0.045);
float c=1.0-exp(-dt*23.0*clamp(Viscosity,0.0,4.0));
float3 v=VelWS-LastSpeed+lerp(1.0,c,Weight)*smoothDelta/sumW;
v+=dt*attraction*(19.0*spacing*clamp(Cohesion,0.0,2.0));
// Three persistent neighbor slots, with plastic rest lengths. The generation is
// one fixed burst, no compaction, births or deaths until reinitialization.
float limit=clamp(BreakDistance,8.0,50.0);
float k=clamp(Elasticity,0.0,2.0);
float strainLimit=clamp(PlasticYield,0.025,1.0);
float3 spring=float3(0,0,0);
float3 best=float3(-1,0,0);
[unroll] for(int b=0;b<3;b++){
    int peer=int(Bonds[b]);
    if(peer<0 || peer>=ActiveCount || peer==ExecIndex()){
        NextBonds[b]=choice[b];NextLengths[b]=choice[b]>=0?nearest[b]:0.0;
    }else{
        bool good;float3 other;
        Neighbors.GetPositionByIndex<Attribute="Position">(peer,good,other);
        float3 axis=other-PosWS;
        float len=length(axis);
        if(!good || len>limit || len<0.0001){
            NextBonds[b]=-2;NextLengths[b]=0;
        }else{
            float base=max(Lengths[b],1.3*spacing);
            float stretch=len-base;
            float yieldExcess=max(0.0,abs(stretch)-base*strainLimit);
            NextLengths[b]=clamp(base+sign(stretch)*yieldExcess*(1.0-exp(-dt*2.9)),2.4*spacing,0.72*limit);
            spring+=axis*(max(0.0,stretch)/len);
            if(len>best.y)best=float3(float(peer),len,stretch);
        }
    }
}
NextStrand=best;
v+=Weight*spring*min(1.0,12.0/max(0.001,length(spring)))*(dt*37.0*k);
float weightWet=saturate(length(Surface));
float3 N=Surface/max(length(Surface),0.0001);
float3 world=v+LastSpeed;
float vn=dot(world,N);
float3 tangential=world-N*vn;
world-=N*min(vn,0.0)*weightWet;
world-=N*max(0.0,vn)*weightWet*saturate(AdhesionStrength)*(1.0-exp(-dt*6.0));
world-=tangential*weightWet*saturate(SurfaceFriction)*(1.0-exp(-dt*1.75));
v=world-LastSpeed;
// Preserve the moving reference frame on ledges.
v*=min(1.0,210.0/max(0.001,length(v)));
if(localPos.z<=FloorZ+0.001)v.z=max(v.z,0.0);
NewVel=LastSpeed+v;
GridStats=float3(float(checks),float(links),Correction.y+1.0-WriteOk);
}
#endif