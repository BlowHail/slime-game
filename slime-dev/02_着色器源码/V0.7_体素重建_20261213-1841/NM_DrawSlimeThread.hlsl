// Fixed groups of eight vertices. Track a real spring, keep its endpoints until rupture.
NextPin=float3(0,0,0);
NewPos=FootWS;
Width=0.0;
NextPair=float3(-1,-1,0);
#if GPU_SIMULATION
if(ActiveCount>0){
int strand=IndexInBurst/8;
float t=float(IndexInBurst % 8)/7.0;
float limit=clamp(BreakDistance,8.0,50.0);
int a=int(Pair.x),b=int(Pair.y);
float3 p=FootWS,q=FootWS;
bool va=false,vb=false;
bool keep=false;
float span=0;
// Nine wet contacts each keep a world-space pin and a real body particle.
// While attached, do not move the anchor to a new nearest particle.
if(strand>=9){
    float glue=saturate(AdhesionStrength);
    float age=0.0;
    bool lateral=Pair.y< -1.5;
    if(a>=0 && a<ActiveCount){
        Neighbors.GetPositionByIndex<Attribute="Position">(a,va,p);
        q=Pin;
        span=length(q-p);
        age=span>5.0?Pair.z+DeltaSec:0.0;
        keep=va && span<limit*(lateral?2.20:1.75) && age<0.24;
    }
    if(!keep){
        a=-1;
        float rank=-10000.0;
        bool hasSpeed;
        float3 speed;
        Neighbors.GetVectorByIndex<Attribute="SlimeSpeed">(0,hasSpeed,speed);
        float2 along=speed.xy/max(1.0,length(speed.xy));
        float2 across=float2(-along.y,along.x);
        float band=0.25*float(strand-13);
        [loop] for(int pick=0;pick<128;pick++){
            int index=(strand+18*pick)*613 % max(ActiveCount,1);
            bool good;float3 surface;
            Neighbors.GetVectorByIndex<Attribute="SlimeSurface">(index,good,surface);
            float wet=length(surface);
            if(good && wet>0.76){
                bool valid;float3 pos;
                Neighbors.GetPositionByIndex<Attribute="Position">(index,valid,pos);
                float3 rel=pos-FootWS;
                float3 norm=surface/max(0.001,wet);
                bool wall=length(norm.xy)>0.62;
                float score=wall?220.0-2.0*abs(rel.z-(26.0+20.0*band)):
                    -dot(rel.xy,along)+0.5*length(rel.xy)-abs(dot(rel.xy,across)-band*32.0);
                score+=14.0*wet;
                if(valid && score>rank){
                    rank=score; a=index; p=pos; lateral=wall;
                    q=pos-norm*(wall?3.5:2.9);
                }
            }
        }
        age=0.0;
        span=length(q-p);
    }
    if(a>=0 && glue>0.001){
        NextPair=float3(float(a),lateral?-2.0:-1.0,age);
        NextPin=q;
        float middle=4.0*t*(1.0-t);
        float rupture=limit*(lateral?2.20:1.75);
        float grow=smoothstep(4.6,9.2,span);
        float taper=(1.0-smoothstep(0.64,1.0,span/rupture))*(1.0-smoothstep(0.14,0.24,age));
        float3 pt=lerp(p,q,t);
        pt.z-=middle*min(0.105*span,max(0.0,pt.z-min(p.z,q.z)-0.2));
        NewPos=pt;
        Width=(1.25+3.15*(1.0-middle))*grow*sqrt(max(0.0,taper))*saturate(glue*1.65)*saturate(Elasticity*2.0);
    }
}else{
if(a>=0 && a<ActiveCount && b>=0 && b<ActiveCount){
    Neighbors.GetPositionByIndex<Attribute="Position">(a,va,p);
    Neighbors.GetPositionByIndex<Attribute="Position">(b,vb,q);
    float3 peers;
    bool ok;
    Neighbors.GetVectorByIndex<Attribute="SlimeBonds">(a,ok,peers);
    span=length(q-p);
    keep=ok && any(abs(peers-float(b))<0.1) && va && vb && span>7.2 && span<limit;
}
if(!keep){
    float best=7.2;
    a=-1;b=-1;
    [loop] for(int pick=0;pick<64;pick++){
        int index=(strand+18*pick)*613 % max(ActiveCount,1);
        bool good;float3 link;
        Neighbors.GetVectorByIndex<Attribute="SlimeStrand">(index,good,link);
        if(good && link.x>=0 && link.y>best && link.y<limit && link.z>0.7){
            best=link.y;a=index;b=int(link.x);
        }
    }
    if(a>=0 && b>=0){
        Neighbors.GetPositionByIndex<Attribute="Position">(a,va,p);
        Neighbors.GetPositionByIndex<Attribute="Position">(b,vb,q);
        span=length(q-p);
    }
}
if(a>=0 && b>=0 && va && vb && span>5.0 && span<limit){
    float growth=min(1.0,(keep?Pair.z:0.0)+DeltaSec*17.0);
    NextPair=float3(float(a),float(b),growth);
    float middle=4.0*t*(1.0-t);
    float3 pt=lerp(p,q,t);
    pt.z-=middle*min(0.08*span,max(0.0,pt.z-FootWS.z-1.0));
    NewPos=pt;
    float thinning=1.0-smoothstep(0.64*limit,limit,span);
    Width=(0.70+2.60*(1.0-middle))*sqrt(max(0.0,thinning))*growth*saturate(Elasticity*2.0);
}
}
Width*=min(1.25,pow(max(0.0,Volume),1.0/3.0));
}
#endif