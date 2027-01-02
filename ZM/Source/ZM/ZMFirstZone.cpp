#include "ZMRogueRoom.h"
#include "Components/BoxComponent.h"
#include "Components/StaticMeshComponent.h"
#include "ProceduralMeshComponent.h"
#include "ZMFirstZoneData.h"
#include "Materials/MaterialInterface.h"

bool AZMRogueRoom::Contains(int32 Side, FVector World) const
{
    const auto* Box = Thresholds[Side].Get();
    const FVector P = Box->GetComponentTransform().InverseTransformPosition(World).GetAbs();
    const FVector E = Box->GetUnscaledBoxExtent();
    return P.X < E.X && P.Y < E.Y && P.Z < E.Z;
}

namespace
{
    // Positive distance inside a loop, negative outside.
    double Clearance(const TArray<FVector>& Loop, FVector P)
    {
        bool Inside = false;
        double D = BIG_NUMBER;
        for (int32 I=0, J=Loop.Num()-1; I<Loop.Num(); J=I++)
        {
            const FVector A=Loop[J], B=Loop[I];
            if ((A.Y>P.Y)!=(B.Y>P.Y) && P.X < A.X+(B.X-A.X)*(P.Y-A.Y)/(B.Y-A.Y))
                Inside = !Inside;
            D = FMath::Min(D, FMath::PointDistToSegmentSquared(P,A,B));
        }
        return (Inside ? 1 : -1)*FMath::Sqrt(D);
    }

    double SegmentDistSquared2D(FVector A, FVector B, FVector P, FVector Q)
    {
        auto Cross2D = [](FVector O, FVector U, FVector V)
        {
            return (U.X - O.X) * (V.Y - O.Y) - (U.Y - O.Y) * (V.X - O.X);
        };
        const double C1 = Cross2D(A, B, P), C2 = Cross2D(A, B, Q);
        const double C3 = Cross2D(P, Q, A), C4 = Cross2D(P, Q, B);
        if (((C1 > 0 && C2 < 0) || (C1 < 0 && C2 > 0)) &&
            ((C3 > 0 && C4 < 0) || (C3 < 0 && C4 > 0)))
            return 0.0;
        double D = FMath::PointDistToSegmentSquared(A, P, Q);
        D = FMath::Min(D, FMath::PointDistToSegmentSquared(B, P, Q));
        D = FMath::Min(D, FMath::PointDistToSegmentSquared(P, A, B));
        return FMath::Min(D, FMath::PointDistToSegmentSquared(Q, A, B));
    }

    bool SegmentClearsLoop(const TArray<FVector>& Loop, FVector A, FVector B, double MinDistSq)
    {
        for (int32 I = 0, J = Loop.Num() - 1; I < Loop.Num(); J = I++)
            if (SegmentDistSquared2D(A, B, Loop[J], Loop[I]) < MinDistSq) return false;
        return true;
    }
}

bool AZMRogueRoom::Fits(FVector World, double Radius) const
{
    FVector P = World - FloorCenter();
    P.Z = 0;
    if (Clearance(Outline,P) < Radius) return false;
    for (const auto& Loop : Islands)
        if (Clearance(Loop,P) >= -Radius) return false;
    return true;
}

FVector AZMRogueRoom::Project(FVector World, double Radius) const
{
    if (Fits(World,Radius)) return World;
    FVector Best = Entry();
    Best.Z = World.Z;
    double Dist = DBL_MAX;
    auto Try = [&](const TArray<FVector>& Loop, double Sign)
    {
        for (int32 I=0; I<Loop.Num(); ++I)
        {
            const FVector A=FloorCenter()+Loop[I], B=FloorCenter()+Loop[(I+1)%Loop.Num()];
            const FVector N = FVector::CrossProduct(FVector::UpVector,B-A).GetSafeNormal()*Sign;
            FVector Q = FMath::ClosestPointOnSegment(World,A,B) + N*(Radius+1);
            Q.Z = World.Z;
            const double D = FVector::DistSquared2D(World,Q);
            if (D<Dist && Fits(Q,Radius)) { Best=Q; Dist=D; }
        }
    };
    Try(Outline,1);
    for (const auto& Loop : Islands) Try(Loop,-1);
    // At corners the nearest face projection can fall outside the adjacent edge.
    if (Dist > FMath::Square(Radius+10))
    {
        for (int32 I=0; I<24; ++I)
        {
            const FVector Dir = FRotator(0,I*15,0).Vector();
            for (double R=2; R<2*Radius+40 && R*R<Dist; R+=5)
                if (Fits(World+Dir*R,Radius)) { Best=World+Dir*R; Dist=R*R; break; }
        }
    }
    return Best;
}

// Visibility graph around convex obstacles and concave corners. Every link checks 2D polygon clearance and static sweep.
bool AZMRogueRoom::Navigate(FVector From, FVector Target, double Radius, FVector& Next) const
{
    const double SweepRadius = FMath::Min(Radius, 36.0);
    const double Z = FloorCenter().Z + SweepRadius + 4.0;
    const FVector Origin = FloorCenter();
    const double ClearR = FMath::Max(0.0, Radius - 1.5);
    const double ClearRSq = ClearR * ClearR;
    From.Z = Target.Z = Z;
    auto Visible = [&](FVector A, FVector B)
    {
        if (!Outline.IsEmpty())
        {
            FVector LA = A - Origin, LB = B - Origin;
            LA.Z = LB.Z = 0.0;
            if (Clearance(Outline, LA) < ClearR || Clearance(Outline, LB) < ClearR ||
                !SegmentClearsLoop(Outline, LA, LB, ClearRSq))
                return false;
            for (const auto& Loop : Islands)
                if (Clearance(Loop, LA) > -ClearR || Clearance(Loop, LB) > -ClearR ||
                    !SegmentClearsLoop(Loop, LA, LB, ClearRSq))
                    return false;
        }
        return !GetWorld()->SweepTestByObjectType(A, B, FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic),
            FCollisionShape::MakeSphere(SweepRadius));
    };
    Next = Target;
    if (Visible(From,Target)) return true;
    TArray<FVector> Nodes{From,Target};
    auto Add = [&](FVector P)
    {
        P += FloorCenter();
        P.Z=Z;
        if (Fits(P,Radius+2)) Nodes.Add(P);
    };
    for (const auto& Loop : Islands)
    {
        FBox Box(Loop);
        Box = Box.ExpandBy(Radius+30);
        for (double X : {Box.Min.X,Box.Max.X})
            for (double Y : {Box.Min.Y,Box.Max.Y}) Add({X,Y,0});
    }
    for (int32 I=0; I<Outline.Num(); ++I)
    {
        const FVector A=Outline[I], B=Outline[(I+1)%Outline.Num()], C=Outline[(I+2)%Outline.Num()];
        if (((B-A)^(C-B)).Z < 0)
            Add(B+((B-A).GetSafeNormal()-(C-B).GetSafeNormal()).GetSafeNormal()*(Radius+35));
    }
    TArray<double> D;
    D.Init(DBL_MAX,Nodes.Num());
    D[0]=0;
    TArray<int32> First;
    First.Init(0,Nodes.Num());
    TBitArray<> Done(false,Nodes.Num());
    for (;;)
    {
        int32 I=INDEX_NONE;
        for (int32 J=0; J<Nodes.Num(); ++J)
            if (!Done[J] && D[J]<DBL_MAX && (I<0 || D[J]<D[I])) I=J;
        if (I<0) return false;
        if (I==1) { Next=Nodes[First[I]]; return true; }
        Done[I]=true;
        for (int32 J=1; J<Nodes.Num(); ++J)
        {
            const double Cost = D[I]+FVector::Dist(Nodes[I],Nodes[J]);
            if (!Done[J] && Cost<D[J] && Visible(Nodes[I],Nodes[J]))
            {
                D[J]=Cost;
                First[J]=I ? First[I] : J;
            }
        }
    }
}

bool AZMRogueRoom::BuildLayout(int32 Index)
{
    const auto& Rows=ZMFirstZone::Layouts();
    if (!Rows.IsValidIndex(Index)) return false;
    const auto& Data=Rows[Index];
    LayoutID=Data.ID;
    EntryOffset=Data.Entry+FVector(0,0,99);
    Extent=FVector::ZeroVector;
    Outline=Data.Outline;
    for (const auto& V : Outline) Extent=Extent.ComponentMax(V.GetAbs());
    Reward=Data.Reward;
    Anchors=Data.Spawns;
    const auto& Doors=Data.Doors;
    if (Outline.Num()<3 || Doors.Num()!=2 || Anchors.IsEmpty()) return false;

    TInlineComponentArray<UStaticMeshComponent*> Old(this);
    for (auto* C : Old)
    {
        C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        C->SetVisibility(false);
    }
    auto Place = [](USceneComponent* C, FVector P, FRotator R)
    {
        C->UnregisterComponent();
        C->SetRelativeLocationAndRotation(P,R);
        C->SetVisibility(true);
        C->RegisterComponent();
    };
    for (int32 I=0; I<2; ++I)
    {
        const auto& Gate=Doors[I];
        const int32 E=Edges[I]=Gate.Edge;
        if (!Outline.IsValidIndex(E)) return false;
        const FVector T=(Outline[(E+1)%Outline.Num()]-Outline[E]).GetSafeNormal();
        const FVector N(T.Y,-T.X,0);
        const FVector Mid=Gate.Mid;
        const FRotator R=N.Rotation();
        Place(Thresholds[I],Gate.Threshold+FVector(0,0,105),R);
        Closed[I]=Mid-N*32+FVector(0,0,100);
        Place(Gates[I],Closed[I],R);
        for (int32 S=0; S<2; ++S)
        {
            auto* Post=GatePosts[2*I+S].Get();
            Place(Post,Mid-N*25+T*(S?132:-132)+FVector(0,0,108),R);
            Post->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        }
        Place(Lintels[I],Mid-N*25+FVector(0,0,218),R);
    }
    for (int32 I=0; I<Outline.Num(); ++I)
    {
        const FVector A=Outline[I], B=Outline[(I+1)%Outline.Num()];
        // All five polygons are star-shaped about the local origin.
        if ((A^B).Z<=0) return false;
        const FVector T=(B-A).GetSafeNormal();
        auto* Wall=NewObject<UBoxComponent>(this);
        Wall->SetupAttachment(RootComponent);
        Wall->SetMobility(EComponentMobility::Static);
        Wall->SetRelativeLocationAndRotation((A+B)*.5+FVector(T.Y,-T.X,0)*10+FVector(0,0,150),T.Rotation());
        Wall->InitBoxExtent({FVector::Dist(A,B)*.5+1,10,160});
        Wall->SetCollisionProfileName(TEXT("BlockAll"));
        Wall->RegisterComponent();
    }
    auto MakeSurface = [&](const TArray<FVector>& Loop, FVector Center, double Height, const TCHAR* Material)
    {
        auto* Mesh=NewObject<UProceduralMeshComponent>(this);
        Mesh->SetupAttachment(RootComponent);
        Mesh->SetMobility(EComponentMobility::Static);
        Mesh->SetCollisionProfileName(TEXT("BlockAll"));
        Mesh->SetCollisionObjectType(ECC_WorldStatic);
        Mesh->bUseComplexAsSimpleCollision=true;
        TArray<FVector> V,Normals;
        TArray<FVector2D> UV;
        TArray<int32> Triangles;
        auto Triangle=[&](FVector A,FVector B,FVector C)
        {
            const FVector Normal=((C-A)^(B-A)).GetSafeNormal();
            for (FVector P : {A,B,C})
            {
                Triangles.Add(V.Add(P));
                Normals.Add(Normal);
                UV.Add(FVector2D(P.X+P.Z,P.Y+P.Z)/(Height>0?340.:800.));
            }
        };
        for (int32 I=0; I<Loop.Num(); ++I)
        {
            const FVector A=Loop[I], B=Loop[(I+1)%Loop.Num()];
            if (Height==0) Triangle(Center,B,A);
            else
            {
                const FVector U=Center+(A-Center)*.76+FVector(0,0,Height*.8);
                const FVector W=Center+(B-Center)*.76+FVector(0,0,Height*.8);
                Triangle(A,U,B);
                Triangle(B,U,W);
                Triangle(Center+FVector(0,0,Height),W,U);
            }
        }
        Mesh->CreateMeshSection(0,V,Triangles,Normals,UV,TArray<FColor>(),TArray<FProcMeshTangent>(),true);
        Mesh->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,Material));
        Mesh->RegisterComponent();
        return Mesh;
    };
    Surface=MakeSurface(Outline,FVector::ZeroVector,0,TEXT("/Game/ZM/Play01B/M_MineFloor_Slate.M_MineFloor_Slate"));
    const auto& Rocks=Data.Rocks;
    // Support points of the convex hull join the two A4 rocks into one impassable island.
    for (int32 I=0; I<Rocks.Num(); ++I)
    {
        const auto& Rock=Rocks[I];
        const bool Join=LayoutID==TEXT("A4");
        TArray<FVector>& Loop=Islands.AddDefaulted_GetRef();
        FVector Center=FVector::ZeroVector;
        for (int32 K=0; K<24; ++K)
        {
            const FVector Dir=FRotator(0,K*15,0).Vector();
            auto Point=[&](const ZMFirstZone::FRock& R)
            {
                return R.Center+Dir*R.Radius;
            };
            FVector P=Point(Rock);
            if (Join)
            {
                const FVector Q=Point(Rocks[1]);
                if (((Q-P)|Dir)>0) P=Q;
            }
            Center+=P/24.;
            Loop.Add(P);
        }
        MakeSurface(Loop,Center,Rock.Height,TEXT("/Game/ZM/Play01B/M_MineRock_Slate.M_MineRock_Slate"));
        if (Join) break;
    }
    // Recessed, non-walkable rock beneath the set hides the host map through perimeter gaps.
    auto* Bed=NewObject<UStaticMeshComponent>(this);
    Bed->SetupAttachment(RootComponent);
    Bed->SetMobility(EComponentMobility::Static);
    Bed->SetCollisionProfileName(TEXT("NoCollision"));
    Bed->SetCanEverAffectNavigation(false);
    Bed->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Game/ZM/Play01B/SM_MineFloor_800_Tile.SM_MineFloor_800_Tile")));
    Bed->SetMaterial(0,LoadObject<UMaterialInterface>(nullptr,TEXT("/Game/ZM/Play01B/M_MineRock_Slate.M_MineRock_Slate")));
    Bed->SetRelativeScale3D(FVector(6.5,6.5,1));
    Bed->SetRelativeLocation(FVector(0,0,-3));
    Bed->RegisterComponent();
    for (const auto& Item : Data.Instances)
    {
        const FString Name=Item.Asset;
        auto* Asset=LoadObject<UStaticMesh>(nullptr,*(TEXT("/Game/ZM/Play01B/")+Name+TEXT(".")+Name));
        if (!Asset) return false;
        auto* M=NewObject<UStaticMeshComponent>(this);
        M->SetupAttachment(RootComponent);
        M->SetMobility(EComponentMobility::Static);
        M->SetCollisionProfileName(TEXT("NoCollision"));
        M->SetCanEverAffectNavigation(false);
        M->SetStaticMesh(Asset);
        M->SetRelativeLocationAndRotation(Item.Position,FRotator(0,Item.Yaw,0));
        M->SetRelativeScale3D(Item.Scale*FVector(1,-1,1));
        M->RegisterComponent();
    }
    UE_LOG(LogTemp,Display,TEXT("PLAY01B LayoutID=%s instances=%d"),*LayoutID,Data.Instances.Num());
    return Fits(Entry(),60);
}
