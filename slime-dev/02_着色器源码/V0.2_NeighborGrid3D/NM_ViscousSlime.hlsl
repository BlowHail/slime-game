// Pass 2. All fields read from the preceding pass. No global particle scan.
NewPos=FootWS+Rest;
NewVel=float3(0,0,0);
NextFoot=FootWS;
NextSpeed=float3(0,0,0);
NextPulse=float3(0,0,0);
NextWake=float3(0,0,0);
NextTrail=float3(0,0,0);
GridStats=float3(0,0,1.0-WriteOk);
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
float dt=clamp(DeltaSec,0.0002,0.045);
float3 travel=FootWS-LastFoot;
if(dot(travel,travel)<19600.0 && DeltaSec<0.15){
    float radius=5.4*spacing;
    float separation=3.64*spacing;
    float3 pressure=float3(0,0,0), shear=float3(0,0,0);
    float sumW=0;
    int checks=0,links=0;
    // The support radius never exceeds a cell width. Visit the 27 adjacent cells only.
    int3 lower=max(cell-int3(1,1,1),int3(0,0,0));
    int3 upper=min(cell+int3(1,1,1),dim-1);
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
                    float q=dot(d,d);
                    if(valid && q>0.00001 && q<radius*radius){
                        ++links;
                        float dist=sqrt(q);
                        float w=saturate(1.0-dist/radius);
                        float push=max(0.0,separation-dist)*clamp(Repulsion,0.0,2.5);
                        float pull=w*saturate((dist-separation)/spacing)*0.43*spacing*clamp(Cohesion,0.0,2.0);
                        pressure+=d*((push-pull)/dist);
                        float3 u;
                        Neighbors.GetVectorByIndex<Attribute="Velocity">(pid,valid,u);
                        if(valid){shear+=w*w*(u-VelWS);sumW+=w*w;}
                    }
                }
            }
        }
    }
    GridStats=float3(float(checks),float(links),1.0-WriteOk);
    float3 speed=travel/max(0.0002,DeltaSec);
    speed*=min(1.0,1800.0/max(1.0,length(speed)));
    float3 dv=speed-LastSpeed;
    float h=saturate((Rest.z-1.91*spacing)/64.1);
    float low=1.0-smoothstep(0.0,0.87,h);
    float drag=clamp(GroundDrag,0.0,1.5);
    float inertiaGain=clamp(Inertia,0.0,2.0);
    float recovery=clamp(TrailRecovery,0.15,1.5);
    // The lower and outer layers retain older samples of the path.
    float shell=saturate(length(Rest.xy)/42.0);
    float lag=recovery*(0.064+0.205*low*(0.4+0.6*shell));
    float2 memory=lerp(Wake.xy,speed.xy,1.0-exp(-dt/lag));
    float glide=saturate(length(memory)/800.0);
    float2 forward=memory/max(15.0,length(memory));
    float along=dot(Rest.xy,forward);
    float rear=saturate((-along+5.0)/45.0);
    float skirt=rear*rear*low;
    float pullback=clamp(TrailLength,0.0,110.0)*glide*drag/0.7;
    float2 offset=-forward*min(108.0,pullback*(0.04+0.96*skirt+0.035*h));
    offset-=(Rest.xy-forward*along)*(glide*skirt*0.42);
    // Keep path history across stops and turns. Advect most of the changing
    // offset directly, leaving the free velocity for local flow.
    float2 newTrail=lerp(Trail.xy,offset,1.0-exp(-dt/0.034));
    NextTrail=float3(newTrail,glide);
    NextWake=float3(memory,0);
    float3 x=localPos;
    x.xy+=(newTrail-Trail.xy)*0.82;
    float3 v=VelWS-LastSpeed;
    v.xy-=dv.xy*(0.048+0.11*h)*inertiaGain;
    v.z-=dv.z*(0.037+0.044*h);
    float age=fmod(Pulse.z+dt,62.831853);
    float flatten=Pulse.x;
    float impact=(LastSpeed.z < -105.0 && speed.z>-40.0) ? saturate(-LastSpeed.z/265.0) : 0.0;
    float launch=(LastSpeed.z<70 && speed.z>155) ? saturate(speed.z/450.0) : 0.0;
    flatten=clamp(flatten+0.19*launch-0.38*impact,-0.39,0.22);
    v.xy+=Rest.xy*1.45*impact;
    v.z-=(Rest.z-1.91*spacing)*2.3*impact;
    float3 force=pressure*510.0+shear/max(sumW,0.025)*(10.0*clamp(Viscosity,0.0,3.0));
    force*=min(1.0,3200.0/max(length(force),1.0));
    float retain=clamp(ShapeRetention,0.0,1.0);
    float stiffness=22.0+97.0*retain+19.0*clamp(Cohesion,0.0,2.0);
    float damping=clamp(Damping,0.65,3.0)*1.25*sqrt(stiffness);
    float sub=dt*0.25;
    float restFloor=1.91*spacing;
    [unroll] for(int k=0;k<4;k++){
        flatten*=exp(-sub*7.0);
        float heightScale=1.0+flatten-0.085*glide+0.013*sin(age*2.3);
        float3 goal=Rest;
        goal.xy*=rsqrt(max(0.60,heightScale));
        goal.xy+=newTrail;
        goal.z=restFloor+(Rest.z-restFloor)*heightScale*(1.0-0.62*glide*rear*low);
        float3 delta=goal-x;
        // Soft interior and a firmer outer envelope: no rigid point pinning.
        float errorLen=length(delta);
        float response=lerp(retain*0.45,1.0,smoothstep(0.0,6.8,errorLen));
        float3 accel=delta*(stiffness*response)+force;
        accel.xy-=v.xy*(drag*low*2.2);
        v=(v+sub*accel)/(1.0+sub*damping);
        x+=sub*v;
        if(x.z<1.75*spacing){x.z=1.75*spacing;v.z=max(v.z,0.0);}
    }
    NextPulse=float3(flatten,0,age);
    NextSpeed=speed;
    NewPos=FootWS+x;
    NewVel=speed+v;
}
#endif
