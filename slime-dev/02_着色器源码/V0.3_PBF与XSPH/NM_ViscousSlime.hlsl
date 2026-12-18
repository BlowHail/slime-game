// Normalized XSPH velocity correction on projected positions, then pair cohesion.
NewVel=VelWS;
GridStats=float3(0,0,Correction.y+1.0-WriteOk);
#if GPU_SIMULATION
int nx,ny,nz,capacity;
Grid3D.GetNumCells(nx,ny,nz);
Grid3D.MaxNeighborsPerCell(capacity);
float spacing = clamp(pow(8000.0 / max(1.0,float(BodyCount)),1.0/3.0),0.65,1.65);
float cellSize = 5.8*spacing;
int3 dim = int3(nx,ny,nz);
// Grid translates with the owner, all stages read the same position buffer.
float3 localPos = PosWS - LastFoot;
int3 cell = int3(floor((localPos-float3(0,0,40))/cellSize + float3(dim)*0.5));
int checks=0,links=0;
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
   [loop] for(int s=0;s<n;s++){
    int address,pid;
    Grid3D.NeighborGridIndexToLinear(ix,iy,iz,s,address);
    Grid3D.GetParticleNeighbor(address,pid);
    if(pid<0 || pid==ExecIndex())continue;
    ++checks;
    float3 p;bool valid;
    Neighbors.GetPositionByIndex<Attribute="Position">(pid,valid,p);
    float3 d=PosWS-p;
    float d2=dot(d,d);
    if(!valid || d2>=cellSize*cellSize || d2<0.000001)continue;
    ++links;
    float dist=sqrt(d2);
    float r=dist/cellSize;
    float w=1.0-r*r;
    float3 outward=d/dist;
    float3 u;
    Neighbors.GetVectorByIndex<Attribute="Velocity">(pid,valid,u);
    if(!valid)continue;
    float weight=w*w*w;
    sumW+=weight;
    smoothDelta+=weight*(u-VelWS);
    float t=saturate((dist/spacing-3.20)/2.6);
    attraction-=outward*(4.0*t*(1.0-t));
   }
  }
 }
}

float dt=clamp(DeltaSec,0.0002,0.045);
float c=1.0-exp(-dt*23.0*clamp(Viscosity,0.0,4.0));
float3 v=VelWS-LastSpeed+c*smoothDelta/sumW;
v+=dt*attraction*(19.0*spacing*clamp(Cohesion,0.0,2.0));
if(localPos.z<=FloorZ+0.001)v.z=max(v.z,0.0);
NewVel=LastSpeed+v;
GridStats=float3(float(checks),float(links),Correction.y+1.0-WriteOk);
#endif
