// Pass 1. Niagara clears the Neighbor Grid3D counters at the start of this stage.
WriteOk = 0;
#if GPU_SIMULATION
int nx,ny,nz,capacity;
Grid3D.GetNumCells(nx,ny,nz);
Grid3D.MaxNeighborsPerCell(capacity);
float spacing = clamp(pow(8000.0 / max(1.0,float(BodyCount)),1.0/3.0),0.65,1.65);
float cellSize = 5.5*max(1.0,spacing);
int3 dim = int3(nx,ny,nz);
// Sample the same pre-integration coordinates in both passes, even on a sharp turn.
float3 localPos = PosWS - LastFoot;
int3 cell = int3(floor((localPos-float3(0,0,40))/cellSize + float3(dim)*0.5));
if(all(cell>=0) && all(cell<dim)){
    int counter = cell.x + nx*(cell.y+ny*cell.z);
    int slot;
    Grid3D.SetParticleNeighborCount(counter,1,slot);
    if(slot>=0 && slot<capacity) {
        int address,unused;
        Grid3D.NeighborGridIndexToLinear(cell.x,cell.y,cell.z,slot,address);
        Grid3D.SetParticleNeighbor(address,ExecIndex(),unused);
        WriteOk = 1;
    }
}
#endif
