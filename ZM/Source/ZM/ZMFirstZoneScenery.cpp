#include "ZMFirstZoneScenery.h"
#include "ZMFirstZoneData.h"
#include "ZMRogueRoom.h"
#include "DragonBloodPool.h"
#include "GroundMist.h"
#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SkyLightComponent.h"
#include "Engine/DirectionalLight.h"
#include "Engine/ExponentialHeightFog.h"
#include "Engine/PostProcessVolume.h"
#include "Engine/SkyLight.h"
#include "Engine/StaticMesh.h"
#include "EngineUtils.h"
#include "Materials/MaterialInterface.h"
#include "Particles/ParticleSystem.h"
#include "Particles/ParticleSystemComponent.h"
#include "ProceduralMeshComponent.h"

namespace ZMFirstZone
{
// Match LVL_Prologue's authored sRGB light colors and manual camera exposure.
// Only called on the five-room playtest world, never on the source levels.
void LightCavern(UWorld* World, double FloorZ)
{
    auto SetSun = [](ADirectionalLight* Sun, FRotator Angle, FColor Color, float Intensity, bool Shadows)
    {
        auto* Light = CastChecked<UDirectionalLightComponent>(Sun->GetLightComponent());
        Light->SetAtmosphereSunLight(false);
        Light->SetForwardShadingPriority(Shadows ? 1 : 0);
        Light->SetCastShadows(Shadows);
        Light->SetIntensity(Intensity);
        Light->SetLightColor(FLinearColor::FromSRGBColor(Color));
        Sun->SetActorRotation(Angle);
    };
    for (TActorIterator<ADirectionalLight> It(World); It; ++It)
        SetSun(*It, {-46,21,0}, {154,196,255}, 1.6f, true);
    if (auto* Fill = World->SpawnActor<ADirectionalLight>())
    {
        Fill->GetLightComponent()->SetMobility(EComponentMobility::Movable);
        SetSun(Fill, {-37,156,0}, {98,148,224}, .22f, false);
    }
    for (TActorIterator<ASkyLight> It(World); It; ++It)
    {
        It->GetLightComponent()->SetIntensity(.38f);
        It->GetLightComponent()->SetLightColor(FLinearColor::FromSRGBColor({118,172,232}));
    }
    if (auto* Fog = World->SpawnActor<AExponentialHeightFog>(FVector(0,0,FloorZ-40), FRotator::ZeroRotator))
    {
        auto* C = Fog->GetComponent();
        C->SetFogDensity(.0115f);
        C->SetFogHeightFalloff(.27f);
        C->SetFogInscatteringColor({.013f,.026f,.052f});
        C->SetFogMaxOpacity(.52f);
        C->SetStartDistance(720.f);
    }
    for (TActorIterator<APostProcessVolume> It(World); It; ++It)
    {
        if (!It->bUnbound) continue;
        auto& P = It->Settings;
        P.bOverride_AutoExposureMethod = P.bOverride_AutoExposureBias = true;
        P.AutoExposureMethod = AEM_Manual;
        P.AutoExposureBias = -.08f;
        P.bOverride_AutoExposureApplyPhysicalCameraExposure = true;
        P.AutoExposureApplyPhysicalCameraExposure = false;
        P.bOverride_ColorSaturation = P.bOverride_ColorContrast = true;
        P.ColorSaturation.W = .92f;
        P.ColorContrast.W = 1.035f;
        P.bOverride_BloomIntensity = P.bOverride_BloomThreshold = true;
        P.BloomIntensity = .48f;
        P.BloomThreshold = 1.15f;
        P.bOverride_VignetteIntensity = true;
        P.VignetteIntensity = .44f;
    }
}

namespace
{
struct FTheme
{
    const TCHAR* Name;
    FLinearColor Mist;
    float Density, Height, Drift;
    FLinearColor Overhead;
    float Power;
};
// Indexed by layout, not room number. The three middle encounters can be shuffled.
const FTheme Themes[] = {
    {TEXT("MinePassage"), {.27f,.37f,.47f}, .98f,50,23, {.62f,.81f,1}, 3.1f},
    {TEXT("CrystalNest"), {.12f,.45f,.365f}, 1,52,15, {.35f,.92f,.74f}, 4.5f},
    {TEXT("DragonBone"), {.34f,.42f,.51f}, 1,52,21, {.37f,.65f,1}, 4.3f},
    {TEXT("DragonPool"), {.46f,.22f,.13f}, 1.05f,52,17, {1,.73f,.425f}, 3.8f},
    {TEXT("GolemArena"), {.48f,.315f,.15f}, 1.05f,53,14, {1,.71f,.39f}, 4.1f}
};
const FVector PoolCenter(-913,-757,6);
const FLinearColor Flame(1,.37f,.09f);
const FLinearColor Ice(.09f,.56f,1);
const FLinearColor Jade(.065f,.94f,.63f);
constexpr auto Basalt = TEXT("/Game/ZM/Play01B/M_CavernBasalt");
constexpr auto RockA = TEXT("/Game/SoulCave/Environment/Meshes/Rocks/SM_Cave_Rock_Medium01");
constexpr auto RockB = TEXT("/Game/SoulCave/Environment/Meshes/Rocks/SM_Cave_Rock_Medium02");
constexpr auto Rubble = TEXT("/Game/SoulCave/Environment/Meshes/Rocks/SM_Cave_Rock_Small01");
constexpr auto Prism = TEXT("/Game/ZM/Scene/Mines/Depths/SM_Prism");
constexpr auto Plane = TEXT("/Engine/BasicShapes/Plane");
constexpr auto Column = TEXT("/Game/MS/3D/Medieval_Church_Ruin_Column_01_xjsofces/SM_Medieval_Church_Ruin_External_Column_01_xjsofces_N1");
constexpr auto Rail = TEXT("/Game/Scene_OldMine/Assets/Megascans/3D_Assets/Ind_Min_Rail_Tracks_Wood_Modular_01/SM_Ind_Min_Rail_Tracks_Wood_Modular_01_A");

template<class T>
T* Asset(const FString& Path)
{
    return LoadObject<T>(nullptr, *(Path + TEXT(".") + FPaths::GetBaseFilename(Path)));
}

// Geometry is local to the room. Batch the rock meshes only. Keep
// the prologue's non-instanced materials intact. Only the polygon collides.
struct FScenery
{
    AZMRogueRoom& Room;
    AActor& Scenery;
    const FLayout& Data;
    FRandomStream& Rng;
    TMap<FString,UInstancedStaticMeshComponent*> Batches;

    void Place(const FString& Path, FVector Center, FVector Size, FRotator Rotation = FRotator::ZeroRotator,
               const TCHAR* Material = nullptr, bool Shadows = true)
    {
        const bool IsRock = Material && FCString::Strcmp(Material,Basalt)==0;
        auto* Batch = IsRock ? Batches.FindRef(Path) : nullptr;
        UStaticMeshComponent* Component = Batch;
        if (!Component)
        {
            auto* Mesh = Asset<UStaticMesh>(Path);
            if (!Mesh) return;
            if (IsRock)
            {
                Batch = NewObject<UInstancedStaticMeshComponent>(&Scenery);
                Batches.Add(Path,Batch);
                Component = Batch;
            }
            else Component = NewObject<UStaticMeshComponent>(&Scenery);
            Component->SetupAttachment(Scenery.GetRootComponent());
            Component->SetMobility(EComponentMobility::Static);
            Component->SetStaticMesh(Mesh);
            Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Component->SetGenerateOverlapEvents(false);
            Component->SetCanEverAffectNavigation(false);
            Component->SetCastShadow(Shadows);
            if (Material) Component->SetMaterial(0,Asset<UMaterialInterface>(Material));
        }
        const auto Bounds = Component->GetStaticMesh()->GetBounds();
        const FVector Scale = Size / (2*Bounds.BoxExtent).ComponentMax(FVector(.01));
        const FTransform Local(Rotation, Center - Rotation.RotateVector(Scale*Bounds.Origin), Scale);
        if (Batch) Batch->AddInstance(Local);
        else
        {
            Component->SetRelativeTransform(Local);
            Component->RegisterComponent();
        }
    }

    void Light(FVector P, FLinearColor Color, float Power, float Radius, bool Shadows = false)
    {
        auto* L = NewObject<UPointLightComponent>(&Scenery);
        L->SetupAttachment(Scenery.GetRootComponent());
        L->SetRelativeLocation(P);
        L->SetMobility(EComponentMobility::Movable);
        L->SetCastShadows(Shadows);
        L->bUseInverseSquaredFalloff = false;
        L->LightFalloffExponent = 2.6f;
        L->SetSpecularScale(.24f);
        L->SetSourceRadius(Shadows ? 52.f : 12.f);
        L->SetAttenuationRadius(Radius);
        L->SetLightColor(Color);
        L->SetIntensity(Power);
        L->RegisterComponent();
    }

    void Particles(const TCHAR* Path, FVector P, double Scale)
    {
        auto* C = NewObject<UParticleSystemComponent>(&Scenery);
        C->SetupAttachment(Scenery.GetRootComponent());
        C->SetRelativeLocation(P);
        C->SetRelativeScale3D(FVector(Scale));
        C->SetTemplate(Asset<UParticleSystem>(Path));
        C->RegisterComponent();
    }

    void MistLayer(const FTheme& Theme, bool Pool, FVector Center, FVector2D Size)
    {
        UWorld* World = Room.GetWorld();
        const FTransform Origin(Center);
        if (auto* Mist = World->SpawnActorDeferred<AGroundMist>(AGroundMist::StaticClass(),Origin,&Room))
        {
            Mist->MistMaterial = Asset<UMaterialInterface>(TEXT("/Game/ZM/Scene/Mines/Materials/M_GroundMist"));
            Mist->FloorSize = Size;
            Mist->Density = Theme.Density * .72f;
            Mist->LayerHeight = Theme.Height * .94f;
            Mist->WakeStrength = 1.35f;
            Mist->WakeLifetime = 1.45f;
            Mist->VortexStrength = .34f;
            Mist->VortexRadius = 73.f;
            Mist->DriftSpeed = Theme.Drift;
            Mist->MistTint = Theme.Mist;
            Mist->bPoolSteam = Pool;
            Mist->PoolOffset = FVector2D(PoolCenter);
            Mist->FinishSpawning(Origin);
        }
    }

    void Air(const FTheme& Theme, bool Pool)
    {
        MistLayer(Theme,Pool,Room.FloorCenter(),FVector2D(Room.Extent)*2. + FVector2D(240,240));
        Light({-155,12,520},Theme.Overhead,Theme.Power,1450,true);
        Place(Plane,{210,-222,418},{410,1000,.002},{-9,45,90},TEXT("/Game/ZM/Scene/Mines/Depths/M_Ray"),false);
        Particles(TEXT("/Game/SoulCave/Effects/Particles/Dust/P_DustFlow"),{80,-118,160},1.65);
    }

    void Floor(const FTheme& Theme)
    {
        const FString Root = TEXT("/Game/ZM/Scene/Mines/Relief/");
        const FString Tile = Root + TEXT("SM_Relief_") + Theme.Name;
        if (!Asset<UStaticMesh>(Tile)) return;
        Room.Surface->SetVisibility(false);
        Room.Surface->SetCastShadow(false);
        const FVector Span = Room.Extent*2 + FVector(72,72,0);
        const int32 NX = FMath::RoundToInt(Span.X/520);
        const int32 NY = FMath::RoundToInt(Span.Y/510);
        const FVector Size(Span.X/NX, Span.Y/NY, 3);
        for (int32 X=0; X<NX; ++X)
            for (int32 Y=0; Y<NY; ++Y)
                Place(Tile,{(X+.5-NX*.5)*Size.X,(Y+.5-NY*.5)*Size.Y,0},Size,
                    FRotator::ZeroRotator,*(Root+TEXT("M_Relief_")+Theme.Name),false);
    }

    void Crystal(FVector P, double Scale, bool Green = false)
    {
        const TCHAR* Glow = Green ? TEXT("/Game/ZM/Scene/Mines/Depths/M_Jade") : TEXT("/Game/ZM/Scene/Mines/Depths/M_Aqua");
        for (int I=0; I<6; ++I)
        {
            const double H = (I ? Rng.FRandRange(39,94) : 135)*Scale;
            const FRotator Tilt(I ? 26 : 8, I*72, 0);
            const FVector Offset = Tilt.RotateVector(FVector(0,0,H*.43));
            Place(Prism,P+Offset+Tilt.Vector().GetSafeNormal2D()*(I?-24*Scale:0),
                  {H*.37,H*.34,H},Tilt,Glow);
        }
        Light(P+FVector(0,0,105*Scale),Green?Jade:Ice,10*Scale,530*Scale);
    }

    void Fire(FVector P)
    {
        Place(TEXT("/Game/MedievalDungeon/Meshes/Architecture/Dungeon/SM_Fire_Pit"),P+FVector(0,0,4),{114,114,16});
        Particles(TEXT("/Game/MedievalDungeon/Particles/P_Torch_Fire"),P+FVector(0,0,22),1.15);
        Light(P+FVector(0,0,123),Flame,18,665);
    }

    void Perimeter(bool Pool)
    {
        for (int32 E=0; E<Data.Outline.Num(); ++E)
        {
            if ((Room.HasPassage() && E==Data.Doors[0].Edge) ||
                (Room.HasEntrance() && E==Data.Outline.Num()-1)) continue;
            const FVector A=Data.Outline[E], B=Data.Outline[(E+1)%Data.Outline.Num()];
            const FVector T=(B-A).GetSafeNormal(), N(T.Y,-T.X,0);
            const bool NearCamera = N.X < -.32;
            const int32 Count = FMath::CeilToInt((B-A).Size()/132.);
            for (int32 I=0; I<Count; ++I)
            {
                const FVector Edge=FMath::Lerp(A,B,(I+.5)/Count);
                for (int32 Layer=0; Layer<3; ++Layer)
                {
                    const FVector P = Edge+N*(128+Layer*248+Rng.FRandRange(-12,25));
                    if (Pool && FVector::Dist2D(P,PoolCenter)<440) continue;
                    const double Top = NearCamera ? Rng.FRandRange(52,96)+Layer*54 :
                        Rng.FRandRange(95,200)+Layer*106;
                    const double Width=Rng.FRandRange(205,263)+Layer*97;
                    Place(Rng.RandBool()?RockA:RockB,P+FVector(0,0,Top-240),
                        {Width*1.24,Width,480}, {0,T.Rotation().Yaw+Rng.FRandRange(-25,25),0},Basalt);
                }
                if (!Pool || FVector::Dist2D(Edge,PoolCenter)>400)
                    Place(RockB,Edge+N*44-FVector(0,0,35),{184,116,NearCamera?133.:189.},T.Rotation(),Basalt);
                for (int32 J=0; J<6; ++J)
                {
                    const double W=Rng.FRandRange(14,72);
                    const FVector P=Edge+T*Rng.FRandRange(-69,69)-N*Rng.FRandRange(8,85);
                    Place(Rubble,P,{W,W*.78,W*.46},{0,Rng.FRandRange(0,360),0},Basalt);
                }
                const float Dressing=Rng.FRand();
                if (Dressing<.34f)
                    Place(TEXT("/Game/SoulCave/Environment/Meshes/Nature/SM_S_Soul_Plants_Fern"),
                        Edge-N*27+FVector(0,0,20),{112,114,54},{0,Rng.FRandRange(0,360),0});
                else if (Dressing<.46f)
                    Place(TEXT("/Game/SoulCave/Environment/Meshes/Bricks/SM_Cave_Brick_Pile02"),
                        Edge-N*38+FVector(0,0,7),{138,91,31},T.Rotation(),Basalt);
            }
        }
        if (!Room.HasPassage()) return;
        for (const auto& Door : Data.Doors)
        {
            const FVector T=(Data.Outline[(Door.Edge+1)%Data.Outline.Num()]-Data.Outline[Door.Edge]).GetSafeNormal();
            const FVector N(T.Y,-T.X,0);
            for (double Sign : {-1.,1.})
            {
                const FVector P=Door.Mid+T*(Sign*154)-N*58+FVector(0,0,61);
                Place(TEXT("/Game/CustomAssets/Lantern_00/SM_Lantern_00_N1"),P,{37,34,80},N.Rotation());
                Light(P-N*39,Flame,9,375);
            }
            Place(TEXT("/Game/MS/3D/Medieval_ChurchRuin_Floor_Slab_Stone_xjvkfbega/SM_Medieval_Floor_Slab_Stone_xjvkfbega_01_N1"),
                  Door.Threshold,{265,155,5},T.Rotation());
        }
    }

    void Passage(const FTheme& From)
    {
        const FTheme& To=Themes[Room.NextLayoutIndex];
        auto P=[&](double X,double Y=0.,double Z=0.)
        {
            return Room.PassagePoint(X,Y)-Room.FloorCenter()+FVector(0,0,Z);
        };
        // Match the 36 cm skirt on each room's relief tiles.
        const double Length=(PassageLength-72.)/3.;
        const double Width=460.+FMath::Abs(Room.PassageBend)*.27;
        for (int I=0; I<3; ++I)
            for (double S : {-1.,1.})
                Place(TEXT("/Game/ZM/Scene/Mines/Relief/SM_Relief_MinePassage"),
                    P(36+(I+.5)*Length,S*Width*.5),{Length,Width,3},FRotator::ZeroRotator,
                    TEXT("/Game/ZM/Scene/Mines/Relief/M_Relief_MinePassage"),false);

        for (double S : {-1.,1.})
        {
            for (int I=0; I<=10; ++I)
            {
                const double X=I*PassageLength/10.;
                for (int Layer=0; Layer<3; ++Layer)
                {
                    const double Height=Rng.FRandRange(60,145)+Layer*116;
                    Place(Rng.RandBool()?RockA:RockB,P(X,S*(466+Layer*215),Height-242),
                        {258.+Layer*105,243.+Layer*80,484},{0,Rng.FRandRange(-32,32),0},Basalt);
                }
                for (int K=0; K<4; ++K)
                {
                    const double W=Rng.FRandRange(16,57);
                    Place(Rubble,P(X+Rng.FRandRange(-53,53),S*Rng.FRandRange(307,369),0),
                        {W,W*.84,W*.63},{0,Rng.FRandRange(0,360),0},Basalt);
                }
                if (I%3==1)
                    Place(TEXT("/Game/SoulCave/Environment/Meshes/Nature/SM_S_Soul_Plants_Fern"),
                        P(X,S*321,21),{116,92,61},{0,Rng.FRandRange(0,360),0});
            }
            Place(Column,P(PassageLength-24,S*382,87),{98,113,275},{0,S*9,0});
            Place(TEXT("/Game/CustomAssets/Lantern_00/SM_Lantern_00_N1"),
                P(PassageLength-85,S*327,79),{35,33,73});
            Light(P(PassageLength-119,S*297,103),Flame,8,412);
        }
        // A worn sill bridges the change of floor stone at the far gate.
        for (int I=-4; I<=4; ++I)
        {
            const auto Slab=P(PassageLength-36,I*79.,1);
            Place(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Carved"),Slab,
                {Rng.FRandRange(75,102),81,8},{0,Rng.FRandRange(-3,3),0},Basalt);
            if (I%2==0)
                Place(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Carved"),Slab+FVector(0,0,4),
                    {21,21,3},{0,45,0},TEXT("/Game/ZM/Scene/Mines/Depths/M_Patina"));
        }
        for (int I=0; I<8; ++I)
        {
            const double X=36+I*(ForkLength-72)/7.;
            Place(I%2 ? RockA : RockB,P(X,Rng.FRandRange(-11,11),-28),
                {146,Rng.FRandRange(120,165),Rng.FRandRange(148,215)},{0,Rng.FRandRange(-30,30),0},Basalt);
            for (double S : {-1.,1.})
                Place(Rubble,P(X,S*69,5),{54,41,Rng.FRandRange(27,61)},{0,Rng.FRandRange(0,180),0},Basalt);
        }

        // Rail sleepers follow the actual bend. Keep the other lane clear around the jade seams.
        for (int I=0; I<5; ++I)
        {
            const FVector A=P(I*PassageLength/5.,-LaneOffset,4);
            const FVector B=P((I+1)*PassageLength/5.,-LaneOffset,4);
            Place(Rail,(A+B)*.5,{(B-A).Size()+2,131,15},(B-A).Rotation());
        }
        Fire(P(320,-318));
        const FVector Beacon=P(ForkLength-43,0,73);
        Place(RockA,Beacon-FVector(0,0,49),{144,126,115},{0,33,0},Basalt);
        Place(TEXT("/Game/ZM/Play01B/SM_MineBrazier_50cm"),Beacon+FVector(0,0,13),{69,69,58});
        Particles(TEXT("/Game/MedievalDungeon/Particles/P_Torch_Fire"),Beacon+FVector(0,0,44),.93);
        Light(Beacon+FVector(0,0,102),Flame,14,678);
        Crystal(P(209,334),.88,true);
        Crystal(P(636,331),1.13,true);
        if (Room.NextLayoutIndex!=4) Crystal(P(919,-339),.74);
        if (Room.NextLayoutIndex==4)
        {
            for (double S : {-1.,1.})
                Place(TEXT("/Game/MedievalDungeon/Meshes/Props/SM_Gargoyle_Statue"),
                    P(948,S*340,96),{135,112,204},{0,180+S*27,0});
            Particles(TEXT("/Game/SoulCave/EffectsMobile/Sparks/ParticleSystems/P_WeldSparks"),P(983,246,58),1.);
        }
        else if (Room.NextLayoutIndex==2)
        {
            for (int I=0; I<4; ++I)
                Place(TEXT("/Game/ZM/Scene/Mines/Depths/SM_DrakeRib"),P(743+I*93,370,56),
                    {85,214,247},{0,12,0},TEXT("/Game/ZM/Scene/Mines/Depths/M_Ivory"));
        }
        else if (Room.NextLayoutIndex==3)
        {
            for (int I=0; I<6; ++I)
                Place(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Obsidian"),P(813+I*42,346,37),
                    {68,86,Rng.FRandRange(98,160)},{-22.,I*64.,0},TEXT("/Game/ZM/Scene/Mines/Depths/M_Slate"));
            Light(P(899,267,106),{1,.12f,.034f},8,443);
            Particles(TEXT("/Game/SoulCave/EffectsMobile/Sparks/ParticleSystems/P_WeldSparks"),P(946,310,79),.8);
        }
        else if (Room.NextLayoutIndex==1)
        {
            Crystal(P(971,336),1.26,true);
            Crystal(P(817,312),.48);
        }
        FTheme Blend=From;
        Blend.Mist=FMath::Lerp(From.Mist,To.Mist,.5f);
        MistLayer(Blend,false,Room.PassagePoint(PassageLength*.5),
            {PassageLength+430,1130+FMath::Abs(Room.PassageBend)});
        Light(P(600,0,465),FMath::Lerp(From.Overhead,To.Overhead,.5f),3.6f,1080);
        Particles(TEXT("/Game/SoulCave/Effects/Particles/Dust/P_DustFlow"),P(695,54,139),1.2);
    }

    void Mine()
    {
        for (int I=-2; I<=2; ++I)
            Place(Rail,{I*244.,-455,5},{247,140,17});
        Place(TEXT("/Game/Scene_OldMine/Assets/Megascans/3D_Assets/Ind_Min_Cart_Metal_Old_01/SM_Ind_Min_Cart_Metal_Old_01"),
              {-308,-543,57},{92,140,113},{0,76,0});
        Place(TEXT("/Game/Scene_OldMine/Assets/Megascans/3D_Assets/Ind_Min_Tunnel_Wall_Log_Modular_01/SM_Ind_Min_Tunnel_Wall_Log_Modular_01"),
              {200,691,88},{310,232,244},{0,90,0});
        const int32 Barrels=Rng.RandRange(2,4);
        for (int I=0; I<Barrels; ++I)
            Place(TEXT("/Game/MS/3D/Wooden_Barrel_tmgmfeefa/SM_Wooden_Barrel_tmgmfeefa_00_N1"),
                  {-705.+(I%2)*73+(I/2)*22,384.+(I/2)*70,36},{64,64,78},{0,I*51.,0});
        Place(TEXT("/Game/Scene_OldMine/Assets/Megascans/3D_Assets/Ind_Min_Tool_Shovel_Old_01/SM_Ind_Min_Tool_Shovel_Old_01"),
              {-571,342,7},{133,30,16},{0,Rng.FRandRange(-50,-17),0});
        Place(TEXT("/Game/MS/3D/Pile_Of_Chains_uc1ufamhx/SM_Pile_Of_Chains_uc1ufamhx_01_N1"),
              {-486,317,7},{97,83,18});
        Crystal({-748,-455,0},.88);
        Crystal({139,553,0},1.06);
        Fire({-411,453,0});
        Fire({192,-610,0});
        Light({-259,-411,158},Flame,6,435);
    }

    void Nest()
    {
        for (const auto& Rock : Data.Rocks)
            Crystal(Rock.Center+FVector(0,0,Rock.Height*.82),1.12,true);
        for (const FVector P : {FVector(-856,464,0),FVector(-817,-610,0),FVector(716,-360,0),FVector(28,661,0)})
        {
            Crystal(P,1.28,true);
            for (int I=0; I<9; ++I)
            {
                const FVector Q=P+FVector(Rng.FRandRange(-108,108),Rng.FRandRange(-92,92),9);
                Place(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Scale"),Q,{34,49,21},{0,I*40.,0},TEXT("/Game/ZM/Scene/Mines/Depths/M_Shell"));
            }
        }
        Fire({265,-606,0});
        Fire({924,468,0});
    }

    void Bones()
    {
        for (int I=0; I<6; ++I)
        {
            const double S = 1.-FMath::Abs(I-2)*.095;
            Place(TEXT("/Game/ZM/Scene/Mines/Depths/SM_DrakeRib"),{-837.+I*108,440.,65},
                FVector(100,355,388)*S,{0,-7,0},TEXT("/Game/ZM/Scene/Mines/Depths/M_Ivory"));
        }
        for (int I=0; I<15; ++I)
            Place(TEXT("/Game/MedievalDungeon/Meshes/Skeletons/SM_Bones_FemurRight"),
                {Rng.FRandRange(-831,-200),Rng.FRandRange(169,395),6},{28,83,14},{0,Rng.FRandRange(0,180),0});
        for (int I=0; I<5; ++I)
            Place(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Fang"),{30.+I*21,-95.+I*24,129.-I*6},
                {55,63,155},{-26.,I*42.,0},TEXT("/Game/ZM/Scene/Mines/Depths/M_Ivory"));
        Light({-522,341,172},Ice,12,655);
        Crystal({850,553,0},1.25);
        Fire({-592,-525,0});
        Fire({558,-438,0});
    }

    void BloodPool()
    {
        const FTransform Origin(Room.FloorCenter()+PoolCenter);
        if (auto* Pool = Room.GetWorld()->SpawnActorDeferred<ADragonBloodPool>(ADragonBloodPool::StaticClass(),Origin,&Room))
        {
            Pool->PoolRadius = 338;
            Pool->FieldBlurSigma = .83f;
            Pool->IsoThreshold = .33f;
            Pool->SwirlStrength = 1.72f;
            Pool->SplashStrength = 1.82f;
            Pool->MaxRaySteps = 115;
            Pool->MoltenGlowStrength = .92f;
            Pool->SleepDistance = 2720;
            Pool->FinishSpawning(Origin);
        }
        Place(TEXT("/Engine/BasicShapes/Cylinder"),PoolCenter,{685,685,12},FRotator::ZeroRotator,
              TEXT("/Game/ZM/Scene/Mines/Whitebox/MI_WB_Ruby"),false);
        for (int I=0; I<26; ++I)
        {
            const FRotator R(0,I*360./26,0);
            Place(RockB,PoolCenter+R.Vector()*357,{121,124,112},R,Basalt);
        }
        for (int I=0; I<7; ++I)
            Place(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Obsidian"),{-64.+I*44,18,110},
                {109,108,Rng.FRandRange(80,177)},{0,I*45.,0},TEXT("/Game/ZM/Scene/Mines/Depths/M_Slate"));
        Light({60,-82,133},{1,.104f,.033f},12,570);
        Particles(TEXT("/Game/SoulCave/EffectsMobile/Sparks/ParticleSystems/P_WeldSparks"),{36,-20,148},1);
        Fire({-462,629,0});
        Fire({967,-365,0});
        Crystal({718,398,0},1.1);
    }

    void Arena()
    {
        for (int I=0; I<32; ++I)
        {
            const FRotator R(0,I*11.25,0);
            const FVector P=R.Vector()*416;
            Place(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Carved"),P,{28,77,6},R,TEXT("/Game/ZM/Scene/Mines/Depths/M_WarmStone"));
            if (I%2==0)
                Place(TEXT("/Engine/BasicShapes/Cube"),P+FVector(0,0,3),{6,48,2},R,TEXT("/Game/ZM/Scene/Mines/Depths/M_Ember"));
        }
        for (double Sign : {-1.,1.})
        {
            for (int I=0; I<3; ++I)
                Place(Column,{-720.+I*638,Sign*805,73},{146,146,322.+I*56},{0,Sign*16,0});
            Fire({-520,Sign*716,0});
            Crystal({510,Sign*695,0},1.2);
            Place(TEXT("/Game/MedievalDungeon/Meshes/Props/SM_Gargoyle_Statue"),
                {1090,Sign*315,109},{151,122,223},{0,180,0});
            Fire({1010,Sign*220,0});
        }
        Place(TEXT("/Game/MedievalDungeon/Meshes/Props/SM_Alter"),{1111,0,38},{165,308,80});
        Light({82,23,211},Flame,4,661);
        Particles(TEXT("/Game/SoulCave/EffectsMobile/Sparks/ParticleSystems/P_WeldSparks"),{1111,0,95},1.25);
    }
};
}

void DressRoom(AZMRogueRoom& Room, int32 Index, FRandomStream& Random)
{
    static_assert(UE_ARRAY_COUNT(Themes)==5);
    check(Index>=0 && Index<UE_ARRAY_COUNT(Themes));
    // Niagara's rigid mesh query enumerates every mesh on an overlapping actor,
    // even non-colliding decorations. Keep them off the gameplay collision owner.
    FActorSpawnParameters Params;
    Params.Owner = &Room;
    auto* Art = Room.GetWorld()->SpawnActor<AActor>(Params);
    if (!Art) return;
    Art->SetActorEnableCollision(false);
    auto* Root = NewObject<USceneComponent>(Art);
    Root->SetMobility(EComponentMobility::Static);
    Art->SetRootComponent(Root);
    Root->SetWorldLocation(Room.FloorCenter());
    Root->RegisterComponent();
    FScenery Set{Room,*Art,Layouts()[Index],Random,{}};
    Set.Floor(Themes[Index]);
    Set.Air(Themes[Index],Index==3);
    Set.Perimeter(Index==3);
    if (Room.HasPassage()) Set.Passage(Themes[Index]);
    for (const FRock& Rock : Set.Data.Rocks)
    {
        const double R = Rock.Radius;
        Set.Place(RockA,Rock.Center+FVector(0,0,Rock.Height*.31),{R*2.12,R*2.08,Rock.Height*1.44},{0,23,0},Basalt);
        for (int I=0; I<10; ++I)
        {
            const FRotator Angle(0,I*36.,0);
            Set.Place(RockB,Rock.Center+Angle.Vector()*R*.74+FVector(0,0,Rock.Height*.22),
                      {R*.72,R*.83,Rock.Height*Random.FRandRange(.73,1.2)},Angle,Basalt);
        }
    }
    switch (Index)
    {
        case 0: Set.Mine(); break;
        case 1: Set.Nest(); break;
        case 2: Set.Bones(); break;
        case 3: Set.BloodPool(); break;
        case 4: Set.Arena(); break;
    }
    int32 Count=0;
    for (auto& Pair : Set.Batches)
    {
        if (!Pair.Value) continue;
        Pair.Value->RegisterComponent();
        Count+=Pair.Value->GetInstanceCount();
    }
    UE_LOG(LogTemp,Display,TEXT("FirstZone scenery %s: %d instances in %d batches"),Themes[Index].Name,Count,Set.Batches.Num());
}
}
