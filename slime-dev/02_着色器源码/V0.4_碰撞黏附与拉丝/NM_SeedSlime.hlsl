// Equal volume slices of a sphere cap. Put the flat side on the capsule floor.
float count = max(1.0,float(BodyCount));
float scaleFactor = clamp(pow(8000.0/count,1.0/3.0),0.65,1.65);
float id = float(SeedIndex % max(BodyCount,1)) + 0.5;
float h = frac(id * 0.754877666);
float lo = -0.34, hi = 1.0;
float c = lerp(-0.34 + 0.34 * 0.34 * 0.34 / 3.0, 2.0 / 3.0, h);
[unroll] for(int i=0; i<11; ++i) {
    float m = (lo+hi)*0.5;
    if(m - m*m*m/3.0 < c) lo=m; else hi=m;
}
float z = 0.5*(lo+hi);
float t = (z + 0.34) / 1.34;
float a = 6.283185307 * frac(id * 0.569840296);
float r = 42.0 * sqrt(max((1.0-z*z) * (id / count),0.0));
float jitter = frac(sin(id * 12.871) * 432.345);
Rest = float3(r*cos(a), r*sin(a), 1.91*scaleFactor + 64.1*t);
// Break up the visible spiral while keeping a stratified volume distribution.
float3 jitter3 = frac(sin(id*float3(17.453,53.749,79.113))*713.17) - 0.5;
Rest += jitter3 * (2.05*scaleFactor);
Rest.z = max(1.91*scaleFactor, Rest.z);
// Same volume rank and azimuth on a full sphere. Offsets can flow about these guides.
lo=-1.0;hi=1.0;
float target=(h*2.0-1.0)*(2.0/3.0);
[unroll] for(int j=0;j<12;j++){
    float m=(lo+hi)*0.5;
    if(m-m*m*m/3.0<target)lo=m;else hi=m;
}
float az=0.5*(lo+hi);
float ar=sqrt(max((1.0-az*az)*id/count,0.0));
AirRest=38.15*float3(ar*cos(a),ar*sin(a),az)+jitter3*(1.8*scaleFactor);
NextGuide=Rest;
NextPlastic=float3(0,0,0);
NewPos = FootWS + Rest;
NewVel = float3(0,0,0);
NextFoot = FootWS;
NextSpeed = float3(0,0,0);
NextPulse = float3(0,0,0);
NextWake = float3(0,0,0);
NextTrail = float3(0,0,0);
GridStats = float3(0,0,0);
BeadScale = float3(1,1,1) * lerp(0.033,0.039,jitter)*scaleFactor;
float3 dye = lerp(float3(0.006,0.22,0.24),float3(0.055,0.88,0.56),saturate(t*1.23 + (jitter-0.5)*0.23));
BeadColor = float4(dye,1.0);
NextSurface=0;
NextBonds=float3(-1,-1,-1);
NextLengths=0;
NextStrand=float3(-1,0,0);
NextField=0;
