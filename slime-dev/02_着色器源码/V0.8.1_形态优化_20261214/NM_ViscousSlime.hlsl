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
float spacing = 1.58740105;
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
            
        }
    }
}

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

// Each lane owns a disjoint set of voxels, including empty voxels that must be reset.
// The final neighbor grid contains only active slots. Never filter by renderer tags.
#if GPU_SIMULATION
if(BuildField==1 && ActiveCount>0){
 int sx,sy,sz;
 FieldOut.GetRenderTargetSize(sx,sy,sz);
 int gx,gy,gz,cap;
 Grid3D.GetNumCells(gx,gy,gz);
 Grid3D.MaxNeighborsPerCell(cap);
 int3 dims=int3(gx,gy,gz);
 int cells=gx*gy*gz;
 float radius=clamp(Kernel,8.0,13.7);
 float invR2=rcp(radius*radius);
 float3 stepSize=float3(440.8,440.8,232.0)/float3(sx,sy,sz);
 // Largest field is 160*160*96. 8000 fixed lanes cover it in 308 tiles.
 int stride0=clamp(BodyCount,1,8000);
 [loop] for(int tile0=0;tile0<308;tile0++){
  int flatVoxel=ExecIndex()+tile0*stride0;
  if(flatVoxel>=sx*sy*sz)break;
  int3 voxel=int3(flatVoxel%sx,(flatVoxel/sx)%sy,flatVoxel/(sx*sy));
  float3 rel=(float3(voxel)+0.5)*stepSize-float3(220.4,220.4,116);
  float3 worldPoint=LastFoot+float3(0,0,55)+rel;
  int3 lo=max(0,int3(floor((rel-radius)/(5.8*1.58740105)+float3(dims)*0.5)));
  int3 hi=min(lo+3,min(dims-1,int3(floor((rel+radius)/(5.8*1.58740105)+float3(dims)*0.5))));
  float value=0;
  [loop] for(int z0=lo.z;z0<=hi.z;z0++)
  [loop] for(int y0=lo.y;y0<=hi.y;y0++)
  [loop] for(int x0=lo.x;x0<=hi.x;x0++){
    int cid=x0+gx*(y0+gy*z0);
    int total;Grid3D.GetParticleNeighborCount(cid,total);
    [loop] for(int j=0;j<min(total,min(cap,36));j++){
     int plane=j & ~3;
     int address0=plane*cells+cid*min(4,cap-plane)+j-plane;
     int neighborId;Grid3D.GetParticleNeighbor(address0,neighborId);
     if(neighborId<0 || neighborId>=ActiveCount)continue;
     float3 pos0;bool ok0;
     Neighbors.GetPositionByIndex<Attribute="Position">(neighborId,ok0,pos0);
     float3 offset0=pos0-worldPoint;
     float w0=saturate(1.0-dot(offset0,offset0)*invR2);
     if(ok0)value+=w0*w0*w0;
    }
  }
  FieldOut.SetRenderTargetValue(true,voxel.x,voxel.y,voxel.z,float4(value*Gain*0.255,0,0,1));
 }
}
#endif
