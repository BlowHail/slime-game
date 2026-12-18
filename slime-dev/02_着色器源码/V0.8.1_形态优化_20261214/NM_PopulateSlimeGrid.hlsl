// Rebuild before each Jacobi iteration and again before XSPH.
WriteOk=0;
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
if(all(cell>=0) && all(cell<dim)){
    int counter = cell.x + nx*(cell.y+ny*cell.z);
    int slot;
    Grid3D.SetParticleNeighborCount(counter,1,slot);
    if(slot>=0 && slot<capacity) {
        int address,unused;
        // Slice the same index buffer into four-index planes. Only dense cells
        // touch the high planes. Readers use the identical cell and plane order.
        int planeStart = slot & ~3;
        int pitch = min(4, capacity - planeStart);
        address = planeStart * (nx*ny*nz) + counter*pitch + (slot - planeStart);
        Grid3D.SetParticleNeighbor(address,ExecIndex(),unused);
        WriteOk = 1;
    }
}
}
#endif