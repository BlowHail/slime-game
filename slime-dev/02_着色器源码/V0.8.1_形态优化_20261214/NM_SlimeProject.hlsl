// Read the previous stage for every particle. Jacobi writes only this particle.
NewPos=PosWS;
NextCorrection=Correction;
#if GPU_SIMULATION
if(Live==1){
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
// Unit particle mass. Volume in cubic cm, poly6 density and spiky gradient.
float rho0=(0.0315*clamp(RestDensity,0.82,1.25))/(spacing*spacing*spacing);
float h3=cellSize*cellSize*cellSize;
float normW=1.56668147/(rho0*h3);
float normGrad=-14.3239449/(rho0*h3*cellSize);
float3 delta=float3(0,0,0);
int badReads=0;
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
    float3 outward=d*rsqrt(d2);
    float3 other;
    Neighbors.GetVectorByIndex<Attribute="SlimePBF">(pid,valid,other);
    if(!valid || other.y<=0){++badReads;continue;}
    float3 grad=normGrad*(1-r)*(1-r)*outward;
    delta+=(PBF.x+other.x)*grad;
    // Keep distinct samples below the rest separation even on a free surface.
    delta+=outward*(max(0.0,3.05*spacing-dist)*0.23*clamp(Repulsion,0.0,2.5));
    }
   }
  }
 }
}

delta*=0.55;
delta*=min(1.0,0.52*spacing/max(1.e-6,length(delta)));
float3 next=localPos+delta;
next.z=max(next.z,FloorZ);
NewPos=LastFoot+next;
NextCorrection=Correction+float3(length(delta),1.0-WriteOk,float(badReads));
}
#endif