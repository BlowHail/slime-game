// Eight samples per connected thread.
NewPos=FootWS;
Width=0.0;
Group.Index=IndexInBurst/8;
Group.AcquireTag=1;
Order=float(IndexInBurst % 8);
NextPair=float3(-1,-1,0);
NextPin=float3(0,0,0);
