#include "ZMRogueGameMode.h"
#include "ZMRogueRoom.h"
#include "ZMFirstZoneScenery.h"
#include "ZMFirstZoneData.h"
#include "ZMRogueEnemy.h"
#include "ZMPlayerCharacter.h"
#include "ProceduralMeshComponent.h"
#include "Misc/CommandLine.h"
#include "Kismet/GameplayStatics.h"
#include "UnrealClient.h"

bool AZMRogueGameMode::CreateFirstZone()
{
    int32 Seed=1001;
    if (bLegacyFirstZoneLaunch) FParse::Value(FCommandLine::Get(),TEXT("ZoneSeed="),Seed);
    Rng.Initialize(Seed);
    Placement.Initialize(Seed^0x176ab921);
    Behaviour.Initialize(Seed^0x7fc49123);
    FRandomStream Layout(Seed^0x37216325);
    TArray<int32> Order{0,1,2,3,4};
    for (int32 I=3; I>1; --I) Order.Swap(I,Layout.RandRange(1,I));
    if (bLegacyFirstZoneLaunch)
    {
        if (FParse::Param(FCommandLine::Get(),TEXT("ProbeA4"))) Order={3};
        if (FParse::Param(FCommandLine::Get(),TEXT("ProbeA1"))) Order={0,3,0};
    }
    UE_LOG(LogTemp,Display,TEXT("PLAY01B seed=%d isolated"),Seed);
    // Vary set dressing without advancing any of the deterministic gameplay streams.
    FRandomStream Scenery(bLegacyFirstZoneLaunch ? Seed : FGuid::NewGuid().A);
    constexpr double FloorZ = 2500.;
    ZMFirstZone::LightCavern(GetWorld(), FloorZ);
    FVector Center(0,0,FloorZ);
    const auto& Layouts = ZMFirstZone::Layouts();
    const double Bends[] = {0.,-380.,-380.,240.};
    for (int32 I=0; I<Order.Num(); ++I)
    {
        const int32 Id = Order[I];
        const int32 Next = Order.IsValidIndex(I+1) ? Order[I+1] : INDEX_NONE;
        const double Bend = Next == INDEX_NONE ? 0. : Bends[I];
        auto* Room=GetWorld()->SpawnActor<AZMRogueRoom>(Center,FRotator::ZeroRotator);
        if (!Room || !Room->BuildLayout(Id,I>0,Next,Bend)) return false;
        if (Next != INDEX_NONE)
            Center += FVector(Layouts[Id].Front()+ZMFirstZone::PassageLength-Layouts[Next].Back(), Bend, 0);
        ZMFirstZone::DressRoom(*Room, Id, Scenery);
        Room->RoomIndex=Rooms.Add(Room)+1;
        Room->SetOpenDoors(0,0,Room->Entry());
    }
    return true;
}

FVector AZMRogueGameMode::ChasePoint(FVector From, FVector Goal, float Radius) const
{
    if (!bFirstZone) return Goal;
    const auto* Room = ActiveRoom();
    const double NavR = Radius + 1.0;
    const FVector SafeFrom = Room->Fits(From, NavR) ? From : Room->Project(From, NavR);
    const FVector SafeGoal = Room->Fits(Goal, NavR) ? Goal : Room->Project(Goal, NavR);
    FVector Next;
    return Room->Navigate(SafeFrom, SafeGoal, NavR, Next) ? Next : SafeGoal;
}

bool AZMRogueGameMode::ResolveFloor(FVector& Point,double R,double H,double MinDist) const
{
    const auto* Room=ActiveRoom();
    const auto* Player=GetSlimePlayer();
    if (!Room || !Player) return false;
    const FVector Pawn=Player->GetActorLocation();
    auto Reject=[&](FVector P)->const TCHAR*
    {
        if (!Room->Fits(P,R+16)) return TEXT("outside-or-island");
        if (FVector::Dist2D(P,Pawn)<FMath::Max(MinDist,R+60)) return TEXT("distance");
        FHitResult Hit;
        const FCollisionObjectQueryParams Objects(ECC_WorldStatic);
        if (!GetWorld()->LineTraceSingleByObjectType(Hit,P+FVector(0,0,180),P-FVector(0,0,10),Objects) ||
            Hit.GetComponent()!=Room->Surface.Get() || Hit.ImpactNormal.Z<.9 || FMath::Abs(Hit.ImpactPoint.Z-P.Z)>1)
            return TEXT("floor");
        if (GetWorld()->OverlapAnyTestByObjectType(P+FVector(0,0,H+1),FQuat::Identity,Objects,
            FCollisionShape::MakeCapsule(R,H))) return TEXT("blocked");
        for (int32 I : Crowd.Indices())
        {
            const auto& M=Crowd.At(I);
            if (M.HP>0 && FVector::Dist2D(P,M.Pos)<R+M.Radius+4) return TEXT("crowd");
        }
        for (const auto& E : ActiveEnemies)
            if (E.IsValid() && FVector::Dist2D(P,E->GetActorLocation())<R+E->GetTargetRadiusCm_Implementation()+4)
                return TEXT("actor");
        FVector Next;
        if (!Room->Navigate(P,Room->Entry(),R+2,Next)) return TEXT("path");
        return nullptr;
    };
    Point.Z=ArenaCenter.Z;
    for (int32 I=0; I<129; ++I)
    {
        FVector P=Point;
        if (I)
        {
            const float X=Placement.FRandRange(-ArenaHalfExtentX,ArenaHalfExtentX);
            const float Y=Placement.FRandRange(-ArenaHalfExtentY,ArenaHalfExtentY);
            P=ArenaCenter+FVector(X,Y,0);
        }
        const TCHAR* Reason=Reject(P);
        UE_LOG(LogTemp,Display,TEXT("PLAY01B spawn LayoutID=%s room=%d try=%d local=%s R=%.0f H=%.0f distance=%.1f min=%.0f result=%s"),
            *Room->LayoutID,CurrentRoom,I,*(P-ArenaCenter).ToString(),R,H,FVector::Dist2D(P,Pawn),MinDist,
            Reason?Reason:TEXT("accepted-floor-clear-path"));
        if (!Reason) { Point=P; return true; }
    }
    return false;
}

void AZMRogueGameMode::TestFirstZone()
{
#if WITH_EDITOR
    auto* Player=GetSlimePlayer();
    auto* Room=ActiveRoom();
    if (!Player || !Room) return;
    const FVector Here=Player->GetActorLocation();
    const double Now=GetWorld()->GetRealTimeSeconds();
    const double Age=Now-StepStart;
    auto Step=[&]() { ++TestStep; StepStart=Now; };
    auto Shot=[&](FString Name)
    {
        UE_LOG(LogTemp,Display,TEXT("PLAY01B shot=%s local=%s"),*Name,*(Here-ArenaCenter).ToString());
        FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectDir()/(FParse::Param(FCommandLine::Get(),TEXT("WalkQA")) ? TEXT("Saved/RogueArt") : TEXT("Saved/Play01B"))/(Name+TEXT(".png"))),true,false);
    };
    auto End=[&](bool Ok)
    {
        UE_LOG(LogTemp,Display,TEXT("PLAY01B QA %s step=%d LayoutID=%s local=%s"),Ok?TEXT("PASS"):TEXT("FAIL"),TestStep,*Room->LayoutID,*(Here-Room->FloorCenter()).ToString());
        FPlatformMisc::RequestExit(false);
    };
    const bool FinishOnly=FParse::Param(FCommandLine::Get(),TEXT("ProbeFinish"));
    const bool A1=FParse::Param(FCommandLine::Get(),TEXT("ProbeA1"));
    const bool A4=FParse::Param(FCommandLine::Get(),TEXT("ProbeA4"));
    if (Player->IsDead() || Age>100 || Now>420) { End(false); return; }
    if (RunState==EZMRogueRunState::OpeningDraft)
    {
        if (!SelectDraftChoice(0)) { End(false); return; }
        if (FinishOnly && Rooms.Num()==5)
        {
            UE_LOG(LogTemp,Display,TEXT("PLAY01B targeted finish retest: start at pre-boss shop"));
            ClearArenaEntities(false);
            // Exercise the real draft and shop APIs without replaying the four waves.
            for (CurrentRoom=1; CurrentRoom<=4; ++CurrentRoom)
            {
                BindRoom(*ActiveRoom());
                Player->RevivePlayer(PlayerStartLocation);
                Player->SnapRoomCamera();
                RunState=EZMRogueRunState::RoomClearDelay;
                OpenDraftModal(true);
                if (!SelectDraftChoice(0)) { End(false); return; }
                if (CurrentRoom==4) break;
            }
        }
        Step();
        return;
    }
    if (A1)
    {
        const FVector Door=Room->DoorLocation(0);
        if (TestStep==1 && Age>1)
        {
            Shot(TEXT("A1-entry"));
            Room->SetOpenDoors(2,RoomSerial,Door);
            const bool Standing=Room->PollEntrance(Door,RoomSerial)==INDEX_NONE;
            const bool Side=Room->PollEntrance(Door+FVector(120,90,0),RoomSerial)==INDEX_NONE;
            const bool Serial=Room->PollEntrance(Door,RoomSerial+1)==INDEX_NONE;
            const bool Once=Room->PollEntrance(Door,RoomSerial)==0 && Room->PollEntrance(Door,RoomSerial)==INDEX_NONE;
            Room->PollEntrance(Here,RoomSerial);
            const bool Corner=Room->PollEntrance(Door+FVector(120,90,0),RoomSerial)==INDEX_NONE;
            auto* Straight=GetWorld()->SpawnActor<AZMRogueRoom>(FVector(5000,0,2500),FRotator::ZeroRotator);
            Straight->SetOpenDoors(2,RoomSerial,Here);
            const bool Legacy=Straight->PollEntrance(Straight->DoorLocation(1),RoomSerial)==1 &&
                Straight->PollEntrance(Straight->DoorLocation(1),RoomSerial)==INDEX_NONE;
            Straight->Destroy();
            UE_LOG(LogTemp,Display,TEXT("PLAY01B edge=2 standing=%d side=%d staleSerial=%d once=%d corner120x90=%d straight=%d"),Standing,Side,Serial,Once,Corner,Legacy);
            if (!(Standing && Side && Serial && Once && Corner && Legacy)) { End(false); return; }
            Step();
        }
        else if (TestStep==2 && Age>.4)
        {
            Player->SetActorLocation(ArenaCenter+FVector(-800,-320,99));
            Player->SnapRoomCamera();
            Step();
        }
        else if (TestStep==3 && Age>.5) { Shot(TEXT("A1-boundary")); Step(); }
        else if (TestStep==4 && Age>.4)
        {
            Player->SetActorLocation(Door);
            Player->SnapRoomCamera();
            Step();
        }
        else if (TestStep==5 && Age>.5) { Shot(TEXT("A1-door")); Step(); }
        else if (TestStep==6 && Age>.5)
        {
            ClearArenaEntities(false);
            CurrentRouteOptions.SetNum(2);
            PrepareExits();
            CheckDoorEntry();
            if (CurrentRoom!=1) { End(false); return; }
            Player->SetActorLocation(Room->Entry());
            CheckDoorEntry();
            Rooms[1]->RoomIndex=99;
            Player->SetActorLocation(Door+FVector(220,0,0));
            CheckDoorEntry();
            Rooms[1]->RoomIndex=2;
            const bool Preserved=CurrentRoom==1 && CurrentRouteOptions.Num()==2 && LockedOption==INDEX_NONE;
            if (!Preserved) { End(false); return; }
            CheckDoorEntry();
            Step();
        }
        else if (TestStep==7)
        {
            if (CurrentRoom==1)
                Player->AddMovementInput((Room->PassageTarget(0,Here)-Here).GetSafeNormal2D(),1,true);
            else
            {
                UE_LOG(LogTemp,Display,TEXT("PLAY01B transition failure preserved=1 retryRoom=%d"),CurrentRoom);
                End(CurrentRoom==2);
            }
        }
        return;
    }
    if (A4)
    {
        if (TestStep==1 && Age>.35)
        {
            Shot(TEXT("A4-wave"));
            for (double Sign : {-1.,1.})
            {
                const FVector Start=ArenaCenter+FVector(-820,Sign*300,62);
                const FVector Outside=ArenaCenter+FVector(-700,Sign*625,62);
                FHitResult Hit;
                const bool Block=GetWorld()->SweepSingleByObjectType(Hit,Start,Outside,FQuat::Identity,
                    FCollisionObjectQueryParams(ECC_WorldStatic),FCollisionShape::MakeCapsule(42,58));
                UE_LOG(LogTemp,Display,TEXT("PLAY01B concavity side=%.0f blocked=%d time=%.3f"),Sign,Block,Hit.Time);
                if (!Block || Hit.GetActor()!=Room || Hit.bStartPenetrating || Room->Fits(Outside,42)) { End(false); return; }
            }
            for (FVector Bad : {FVector(-1000,-700,0),FVector(-80,20,0),FVector(-800,200,0)})
            {
                FVector Point=ArenaCenter+Bad;
                if (!ResolveFloor(Point,34,44,380) || Point.Equals(ArenaCenter+Bad)) { End(false); return; }
            }
            Step();
        }
        if (TestStep<2) return;
        const FVector Path[]={{-380,-300,0},{430,-300,0},{780,0,0},{430,310,0},{-390,310,0},{-800,0,0}};
        if (TestStep==8) { End(true); return; }
        if (!Room->Fits(Here,25) || Age>12) { End(false); return; }
        const FVector To=ArenaCenter+Path[TestStep-2]-Here;
        Player->AddMovementInput(To.GetSafeNormal2D(),1,true);
        if (To.Size2D()<80)
        {
            Shot(FString::Printf(TEXT("A4-around-%d"),TestStep));
            for (int32 I : Crowd.Indices())
            {
                const auto& M=Crowd.At(I);
                if (!Room->Fits(M.Pos,30)) { End(false); return; }
                UE_LOG(LogTemp,Display,TEXT("PLAY01B around step=%d mob=%d local=%s"),TestStep,I,*(M.Pos-ArenaCenter).ToString());
            }
            Step();
        }
        return;
    }
    if (RunState==EZMRogueRunState::Drafting)
    {
        UE_LOG(LogTemp,Display,TEXT("PLAY01B reward room=%d LayoutID=%s kills=%d choice=0"),CurrentRoom,*Room->LayoutID,RunKills);
        if (!SelectDraftChoice(0)) End(false);
        Step();
        return;
    }
    if (RunState==EZMRogueRunState::Shop)
    {
        if (Age<.5) return;
        if (TestStep!=90)
        {
            Shot(FinishOnly?TEXT("Retest-shop"):TEXT("Free-shop"));
            TestStep=90;
            StepStart=Now;
            return;
        }
        const int32 Before=Gold;
        LeaveShop();
        UE_LOG(LogTemp,Display,TEXT("PLAY01B shop before=%d after=%d next=%d"),Before,Gold,PendingNextRoom);
        if (Before!=Gold || PendingNextRoom!=CurrentRoom+1 ||
            (PendingNextRoom!=5 && PassageRoute()!=1)) End(false);
        Step();
        return;
    }
    if (RunState==EZMRogueRunState::Victory)
    {
        if (TestStep!=100)
        {
            Shot(FinishOnly?TEXT("Retest-victory"):TEXT("B1-victory"));
            TestStep=100;
            StepStart=Now;
        }
        else if (Age>.7) End(CurrentRoom==5 && !GetAliveEnemyCount() && PendingWaveBatches.IsEmpty() && bSawWarning && bSawCharge);
        return;
    }
    if (RunState==EZMRogueRunState::RoomExitReady)
    {
        const bool Alternate=FParse::Param(FCommandLine::Get(),TEXT("ProbeBranch"));
        const int32 Side=LockedOption!=INDEX_NONE ? LockedOption :
            (Alternate && CurrentRoom%2 && CurrentRouteOptions.Num()>1 ? 1 : 0);
        const double Along=Here.X-Room->PassagePoint(0).X;
        if (FParse::Param(FCommandLine::Get(),TEXT("WalkQA")))
        {
            const int32 Stage=CurrentRoom*10+(Along>1050 ? 4 : Along>640 ? 3 : Along>204 ? 2 : Along>-357 ? 1 : 0);
            if (Stage>LastWalkStage)
            {
                LastWalkStage=Stage;
                Shot(FString::Printf(TEXT("Passage-%d-%d"),Side,Stage));
                if (Alternate && Stage==12 && !Player->RequestPuddleSlide(FVector::ForwardVector)) End(false);
            }
            if (Along>190 && (LockedOption!=Side || GetAliveEnemyCount()>0)) { End(false); return; }
        }
        Player->AddMovementInput((Room->PassageTarget(Side,Here)-Here).GetSafeNormal2D(),1,true);
        return;
    }
    if (RunState!=EZMRogueRunState::Combat) return;
    FVector Target;
    double Nearest=DBL_MAX;
    auto Consider=[&](FVector P)
    {
        const double D=FVector::Dist2D(Here,P);
        if (D<Nearest) { Target=P; Nearest=D; }
    };
    for (int32 I : Crowd.Indices())
        if (Crowd.At(I).HP>0) Consider(Crowd.At(I).Pos);
    for (const auto& E : ActiveEnemies)
    {
        if (!E.IsValid() || !E->IsTargetAlive_Implementation()) continue;
        Consider(E->GetActorLocation());
        if (!E->IsBoss()) continue;
        if (!bSawWarning && E->GetBossActionName()==TEXT("charge_windup"))
        {
            bSawWarning=true;
            Shot(FinishOnly?TEXT("Retest-warning"):TEXT("B1-warning"));
        }
        if (!bSawCharge && E->GetBossActionName()==TEXT("charge"))
        {
            bSawCharge=true;
            Shot(FinishOnly?TEXT("Retest-charge"):TEXT("B1-charge"));
        }
    }
    if (Nearest==DBL_MAX) return;
    if (Now>=NextReport)
    {
        UE_LOG(LogTemp,Display,TEXT("PLAY01B combat room=%d local=%s kills=%d enemies=%d hp=%.0f distance=%.0f"),CurrentRoom,*(Here-ArenaCenter).ToString(),RunKills,GetAliveEnemyCount(),Player->GetCurrentHealth(),Nearest);
        NextReport=Now+3;
    }
    const FVector Dir=(Target-Here).GetSafeNormal2D();
    if (Nearest>320)
        Player->AddMovementInput((ChasePoint(Here,Target,42)-Here).GetSafeNormal2D(),1,true);
    else
    {
        const FVector Tangent=FVector::CrossProduct(Dir,FVector::UpVector);
        const FVector Strafe=(Tangent-Dir*(Nearest<180?.7:0)).GetSafeNormal2D();
        Player->AddMovementInput(Room->Fits(Here+Strafe*150,60)?Strafe:-Tangent,1,true);
    }
    if (FinishOnly || CurrentRoom!=5 || bSawCharge)
    {
        if (Now>NextRecall && Player->RequestRecall()) NextRecall=Now+3;
        else Player->RequestAttack(Dir);
    }

#endif
}
