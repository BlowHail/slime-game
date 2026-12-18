// PBF. Compression-only constraints keep the free surface from tensile clumping.
// SlimePBF contains (lambda, density / restDensity, positive density error).
PBF=float3(0,1,0);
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
// Unit particle mass. Volume in cubic cm, poly6 density and spiky gradient.
float rho0=(0.0315*clamp(RestDensity,0.82,1.25))/(spacing*spacing*spacing);
float h3=cellSize*cellSize*cellSize;
float normW=1.56668147/(rho0*h3);
float normGrad=-14.3239449/(rho0*h3*cellSize);
float rho=normW; // self
float3 selfGrad=float3(0,0,0);
float sumGrad2=0;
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
    rho+=normW*w*w*w;
    float3 g=normGrad*(1-r)*(1-r)*outward;
    selfGrad+=g;
    sumGrad2+=dot(g,g);
   }
  }
 }
}

float C=max(0.0,rho-1.0);
float denom=sumGrad2+dot(selfGrad,selfGrad)+0.012/(spacing*spacing);
PBF=float3(-C/denom,rho,C);
#endif
