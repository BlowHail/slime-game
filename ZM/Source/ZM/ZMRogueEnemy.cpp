#include "ZMRogueEnemy.h"

#include "Animation/AnimSequence.h"
#include "CollisionQueryParams.h"
#include "Components/CapsuleComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "PhysicsEngine/BodyInstance.h"
#include "SlimeCombatComponent.h"
#include "UObject/ConstructorHelpers.h"
#include "ZMCombatAudioSubsystem.h"
#include "ZMPlayerCharacter.h"
#include "ZMRogueGameMode.h"
#include "ZMRogueRoom.h"
#include "ZMRogueRoomSeparation.h"

DEFINE_LOG_CATEGORY_STATIC(LogZMRoomSeparation, Log, All);

namespace
{
    // A support slab entirely below the planted capsule cannot contain a wall
    // or pillar above the floor. Chaos may count exact tangency as an overlap.
    // Allow at most 0.1cm numerical support contact (0.05cm on either side);
    // never ignore a component whose bounds extend into the playable height.
    bool IsOnlyRoomFloorContact(const UPrimitiveComponent* Component, double LowestFootZ, double FloorZ)
    {
        // Restrict the exemption to a single ordinary static-mesh body.
        // Render bounds are not sufficient: custom collision can extend past
        // them. Use the actual Chaos body bounds, including any welded shapes.
        if (!IsValid(Component) || Component->GetClass() != UStaticMeshComponent::StaticClass()) return false;
        const FBodyInstance* Body = Component->GetBodyInstance();
        if (!Body || !Body->IsValidBodyInstance()) return false;
        const FBox PhysicsBounds = Body->GetBodyBounds();
        return PhysicsBounds.IsValid &&
            ZMRoomSeparation::IsFloorContactBounds(PhysicsBounds.Max.Z, LowestFootZ, FloorZ);
    }

    struct FRoomSeparationAudit
    {
        int32 Candidates = 0, Sweeps = 0, EndpointBlocks = 0, SweepBlocks = 0, FloorContacts = 0;
    };

    // Test real blocking geometry. Ordinary enemy soft separation remains;
    // the caller checks the pawn and any novel path around blocking neighbours
    // using the actual upright capsule geometry before this world sweep.
    bool IsRoomSeparationPathClear(UWorld& World, const AZMRogueRoom& Room,
        const UCapsuleComponent& Capsule, const FVector& Start, const FVector& End,
        const FCollisionQueryParams& BaseQuery, bool bFull, double FloorZ, FRoomSeparationAudit& Audit)
    {
        ++Audit.Candidates;
        const FCollisionShape Shape = FCollisionShape::MakeCapsule(
            Capsule.GetScaledCapsuleRadius(), Capsule.GetScaledCapsuleHalfHeight());
        const ECollisionChannel Channel = Capsule.GetCollisionObjectType();
        const FCollisionResponseParams Responses(Capsule.GetCollisionResponseToChannels());
        const FQuat Rotation = Capsule.GetComponentQuat();

        const double LowestFootZ = FMath::Min(Start.Z, End.Z) - Capsule.GetScaledCapsuleHalfHeight();
        auto IsEndpointClear = [&](const FCollisionQueryParams& Params)
        {
            TArray<FOverlapResult> Overlaps;
            World.OverlapMultiByChannel(Overlaps, End, Rotation, Channel, Shape, Params, Responses);
            for (const FOverlapResult& Overlap : Overlaps)
            {
                if (!Overlap.bBlockingHit) continue;
                if (IsOnlyRoomFloorContact(Overlap.GetComponent(), LowestFootZ, FloorZ))
                {
                    ++Audit.FloorContacts;
                    continue;
                }
                ++Audit.EndpointBlocks;
                return false;
            }
            return true;
        };

        // Full separation must have a completely clear endpoint; no original
        // wall/post is ignored. Partial retreat checks its endpoint after
        // identifying the initial convex blocks below.
        if (bFull && !IsEndpointClear(BaseQuery)) return false;
        if (Start.Equals(End, UE_DOUBLE_SMALL_NUMBER)) return bFull;

        FCollisionQueryParams Query = BaseQuery;
        const FVector Delta = End - Start;
        // Old unswept movement may already overlap a convex room cube. Allow
        // retreat/tangential escape from that initial penetration only, after
        // checking the MTD direction. A convex block's nearest supporting plane
        // cannot become deeper along/towards its outward normal. Only the short
        // partial retreat may retain that initial overlap. New blocks always fail.
        // Re-sweep after each initial overlap, with a strict query budget.
        for (int32 Attempt = 0; Attempt < 4; ++Attempt)
        {
            FHitResult Hit;
            ++Audit.Sweeps;
            if (!World.SweepSingleByChannel(Hit, Start, End, Rotation, Channel, Shape, Query, Responses))
                return bFull || IsEndpointClear(Query);
            if (IsOnlyRoomFloorContact(Hit.GetComponent(), LowestFootZ, FloorZ))
            {
                ++Audit.FloorContacts;
                Query.AddIgnoredComponent(Hit.GetComponent());
                continue;
            }
            const auto* Mesh = Cast<UStaticMeshComponent>(Hit.GetComponent());
            if (!Hit.bStartPenetrating || Hit.PenetrationDepth <= 0.f || Hit.GetActor() != &Room || !Mesh ||
                !Mesh->GetStaticMesh() ||
                Mesh->GetStaticMesh()->GetPathName() != TEXT("/Engine/BasicShapes/Cube.Cube") ||
                Hit.Normal.SizeSquared2D() < 0.25 ||
                FVector::DotProduct(Delta.GetSafeNormal(), Hit.Normal) < -UE_DOUBLE_SMALL_NUMBER)
            {
                ++Audit.SweepBlocks;
                return false;
            }
            Query.AddIgnoredComponent(Hit.GetComponent());
        }
        return false;
    }

    float EnemyRoll(const AZMRogueEnemy& Enemy, float Low, float High)
    {
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
        if (auto* GM = Enemy.GetWorld()->GetAuthGameMode<AZMRogueGameMode>())
            return GM->EnemyRandom(Low, High);
#endif
        return FMath::FRandRange(Low, High);
    }
}

AZMRogueEnemy::AZMRogueEnemy()
{
    PrimaryActorTick.bCanEverTick = true;

    CollisionCapsule = CreateDefaultSubobject<UCapsuleComponent>(TEXT("CollisionCapsule"));
    CollisionCapsule->InitCapsuleSize(38.f, 56.f);
    CollisionCapsule->SetCollisionObjectType(ECC_Pawn);
    CollisionCapsule->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
    CollisionCapsule->SetCollisionResponseToAllChannels(ECR_Block);
    CollisionCapsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    RootComponent = CollisionCapsule;

    BodyMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("BodyMesh"));
    BodyMesh->SetupAttachment(CollisionCapsule);
    BodyMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BodyMesh->SetRelativeLocation(FVector(0.0, 0.0, -4.0));

    CoreEyeMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CoreEyeMesh"));
    CoreEyeMesh->SetupAttachment(BodyMesh);
    CoreEyeMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CoreEyeMesh->SetRelativeLocation(FVector(16.0, 0.0, 14.0));
    CoreEyeMesh->SetRelativeScale3D(FVector(0.28f));

    AccentLeftMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("AccentLeftMesh"));
    AccentLeftMesh->SetupAttachment(BodyMesh);
    AccentLeftMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    AccentLeftMesh->SetCastShadow(false);

    AccentRightMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("AccentRightMesh"));
    AccentRightMesh->SetupAttachment(BodyMesh);
    AccentRightMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    AccentRightMesh->SetCastShadow(false);

    CrownOrShieldMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("CrownOrShieldMesh"));
    CrownOrShieldMesh->SetupAttachment(BodyMesh);
    CrownOrShieldMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    CrownOrShieldMesh->SetCastShadow(false);

    BalkMesh = CreateDefaultSubobject<USkeletalMeshComponent>(TEXT("BalkMesh"));
    BalkMesh->SetupAttachment(CollisionCapsule);
    BalkMesh->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    BalkMesh->SetCanEverAffectNavigation(false);
    BalkMesh->SetCastShadow(true);
    BalkMesh->SetVisibility(false);
    BalkMesh->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::AlwaysTickPoseAndRefreshBones;

    static ConstructorHelpers::FObjectFinder<UStaticMesh> CylObj(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereObj(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
    static ConstructorHelpers::FObjectFinder<UMaterialInterface> MatObj(TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> CrawlerObj(TEXT("/Game/ZM/Combat/SM_CrowdCrawler.SM_CrowdCrawler"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> PrismObj(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Prism.SM_Prism"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> FangObj(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Fang.SM_Fang"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> ScaleObj(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Scale.SM_Scale"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> ObsidianObj(TEXT("/Game/ZM/Scene/Mines/Depths/SM_Obsidian.SM_Obsidian"));
    static ConstructorHelpers::FObjectFinder<UStaticMesh> RibObj(TEXT("/Game/ZM/Scene/Mines/Depths/SM_DrakeRib.SM_DrakeRib"));

    FallbackCylinder = CylObj.Object;
    SharedBaseMaterial = MatObj.Object;
    MeshCrawler = CrawlerObj.Object;
    MeshPrism = PrismObj.Object;
    MeshFang = FangObj.Object;
    MeshDragonScale = ScaleObj.Object;
    MeshObsidian = ObsidianObj.Object;
    MeshDrakeRib = RibObj.Object;

    if (CylObj.Succeeded()) BodyMesh->SetStaticMesh(CylObj.Object);
    if (SphereObj.Succeeded()) CoreEyeMesh->SetStaticMesh(SphereObj.Object);
    if (MatObj.Succeeded())
    {
        BodyMesh->SetMaterial(0, MatObj.Object);
        CoreEyeMesh->SetMaterial(0, MatObj.Object);
        AccentLeftMesh->SetMaterial(0, MatObj.Object);
        AccentRightMesh->SetMaterial(0, MatObj.Object);
        CrownOrShieldMesh->SetMaterial(0, MatObj.Object);
    }
}

FVector2D AZMRogueEnemy::BodySize(EZMRogueEnemyType Type)
{
    switch (Type)
    {
    case EZMRogueEnemyType::Crawler: return {34,44};
    case EZMRogueEnemyType::Spitter: return {38,54};
    case EZMRogueEnemyType::Golem: return {56,72};
    case EZMRogueEnemyType::BossEgg: return {42,52};
    case EZMRogueEnemyType::BossClone: return {54,68};
    case EZMRogueEnemyType::BossJuggernaut: return {86,104};
    case EZMRogueEnemyType::BossPrismQueen: return {78,96};
    case EZMRogueEnemyType::BossDragonCore: return {82,98};
    default: return FVector2D::ZeroVector;
    }
}

void AZMRogueEnemy::InitEnemy(EZMRogueEnemyType InType, float InHpScale, float InGroundZ, int32 InBossTier, AZMRogueEnemy* InOwnerBoss)
{
    EnemyType = InType;
    BossTier = FMath::Max(1, InBossTier);
    OwnerBoss = InOwnerBoss;
    bDead = false;
    BossPhase = 1;
    PhaseInvulnRemaining = 0.f;
    BossStunImmuneRemaining = 0.f;
    BossAction = TEXT("idle");
    BossActionStep = 0;
    BossCastLabel.Reset();
    bCloneSpawned = false;
    GroundZ = InGroundZ;

    const float TierMult = (BossTier > 3) ? (1.f + static_cast<float>(BossTier - 3) * 0.22f) : 1.f;
    const FVector2D Size=BodySize(EnemyType);
    BodyRadiusCm=Size.X;
    const float HalfHeight=Size.Y;
    FVector MeshScale(0.75f, 0.75f, 0.95f);

    switch (EnemyType)
    {
    case EZMRogueEnemyType::Crawler:
        DisplayName = TEXT("爬行者");
        MaxHealth = FMath::RoundToFloat(85.f * InHpScale);
        MoveSpeedCmPerSec = EnemyRoll(*this, 285.f, 335.f);
        KnockbackResistance = 0.05f;
        DevourVolumeReward = 0.20f;
        bIsHeavyEnemy = false;
        AiTimer = EnemyRoll(*this, 0.6f, 1.5f);
        MeshScale = FVector(0.90f, 0.56f, 0.65f);
        break;

    case EZMRogueEnemyType::Spitter:
        DisplayName = TEXT("晶刺吐手");
        MaxHealth = FMath::RoundToFloat(95.f * InHpScale);
        MoveSpeedCmPerSec = 210.f;
        KnockbackResistance = 0.10f;
        DevourVolumeReward = 0.20f;
        bIsHeavyEnemy = false;
        AiTimer = EnemyRoll(*this, 1.1f, 2.2f);
        MeshScale = FVector(0.68f, 0.68f, 1.05f);
        break;

    case EZMRogueEnemyType::Golem:
        DisplayName = TEXT("重甲魔像");
        MaxHealth = FMath::RoundToFloat(260.f * InHpScale);
        MoveSpeedCmPerSec = 170.f;
        KnockbackResistance = 0.65f;
        DevourVolumeReward = 0.36f;
        bIsHeavyEnemy = true;
        AiTimer = EnemyRoll(*this, 1.4f, 2.5f);
        MeshScale = FVector(1.15f, 1.15f, 1.35f);
        break;

    case EZMRogueEnemyType::BossEgg:
        DisplayName = TEXT("母巢晶卵");
        MaxHealth = FMath::Max(90.f, FMath::RoundToFloat((OwnerBoss.IsValid() ? OwnerBoss->MaxHealth : 1850.f) * 0.055f));
        MoveSpeedCmPerSec = 0.f;
        KnockbackResistance = 1.0f;
        DevourVolumeReward = 0.14f;
        bIsHeavyEnemy = false;
        HatchRemaining = 7.2f;
        MeshScale = FVector(0.75f, 0.75f, 1.15f);
        break;

    case EZMRogueEnemyType::BossClone:
        DisplayName = TEXT("龙血镜像");
        MaxHealth = FMath::Max(250.f, FMath::RoundToFloat((OwnerBoss.IsValid() ? OwnerBoss->MaxHealth : 2100.f) * 0.28f));
        MoveSpeedCmPerSec = 240.f;
        KnockbackResistance = 0.70f;
        DevourVolumeReward = 0.f;
        bIsHeavyEnemy = true;
        AiTimer = 1.4f;
        MeshScale = FVector(1.05f, 1.05f, 1.25f);
        break;

    case EZMRogueEnemyType::BossJuggernaut:
        DisplayName = TEXT("晶甲掘岩者 · 巴尔克");
        MaxHealth = FMath::RoundToFloat(1650.f * InHpScale * TierMult);
        MoveSpeedCmPerSec = 190.f;
        KnockbackResistance = 0.92f;
        DevourVolumeReward = 0.45f;
        bIsHeavyEnemy = true;
        BossShield = 100.f;
        BossShieldMax = 100.f;
        AiTimer = 1.5f;
        MeshScale = FVector(1.75f, 1.75f, 1.85f);
        break;

    case EZMRogueEnemyType::BossPrismQueen:
        DisplayName = TEXT("母巢织晶者 · 赛拉");
        MaxHealth = FMath::RoundToFloat(1850.f * InHpScale * TierMult);
        MoveSpeedCmPerSec = 175.f;
        KnockbackResistance = 0.92f;
        DevourVolumeReward = 0.45f;
        bIsHeavyEnemy = true;
        BossShield = 0.f;
        AiTimer = 1.5f;
        MeshScale = FVector(1.55f, 1.55f, 1.80f);
        break;

    case EZMRogueEnemyType::BossDragonCore:
        DisplayName = TEXT("深渊龙血噬核 · 尼德");
        MaxHealth = FMath::RoundToFloat(2100.f * InHpScale * TierMult);
        MoveSpeedCmPerSec = 205.f;
        KnockbackResistance = 0.92f;
        DevourVolumeReward = 0.45f;
        bIsHeavyEnemy = true;
        BossShield = 0.f;
        AiTimer = 1.5f;
        MeshScale = FVector(1.65f, 1.65f, 1.65f);
        break;
    }

    CurrentHealth = MaxHealth;
    VisualAnimTime = EnemyRoll(*this, 0.f, 6.283f);
    BaseMeshScale = MeshScale;
    BaseBodyZ = -4.f;
    if (CollisionCapsule)
    {
        CollisionCapsule->SetCapsuleSize(BodyRadiusCm, HalfHeight);
        SetActorLocation(FVector(GetActorLocation().X, GetActorLocation().Y, static_cast<double>(GroundZ) + HalfHeight));
    }

    auto ApplyMat = [this](UStaticMeshComponent* Comp, TObjectPtr<UMaterialInstanceDynamic>& MID)
    {
        if (!Comp) return;
        if (SharedBaseMaterial) Comp->SetMaterial(0, SharedBaseMaterial);
        if (!MID && Comp->GetMaterial(0))
        {
            MID = Comp->CreateAndSetMaterialInstanceDynamic(0);
        }
        else if (MID)
        {
            Comp->SetMaterial(0, MID);
        }
    };

    // Configure distinct stylized silhouette per archetype using sculpted project meshes
    UStaticMesh* ChosenBody = FallbackCylinder;
    if (AccentLeftMesh) AccentLeftMesh->SetVisibility(false);
    if (AccentRightMesh) AccentRightMesh->SetVisibility(false);
    if (CrownOrShieldMesh) CrownOrShieldMesh->SetVisibility(false);

    switch (EnemyType)
    {
    case EZMRogueEnemyType::Crawler:
        if (MeshCrawler) { ChosenBody = MeshCrawler; BaseMeshScale = FVector(1.0f); BaseBodyZ = 0.f; }
        break;
    case EZMRogueEnemyType::Spitter:
        if (MeshPrism) { ChosenBody = MeshPrism; BaseMeshScale = FVector(0.55f, 0.55f, 0.92f); BaseBodyZ = -18.f; }
        if (AccentLeftMesh && AccentRightMesh && MeshFang)
        {
            AccentLeftMesh->SetStaticMesh(MeshFang);
            AccentLeftMesh->SetRelativeLocationAndRotation(FVector(-6.f, -34.f, 44.f), FRotator(18.f, 0.f, -28.f));
            AccentLeftMesh->SetRelativeScale3D(FVector(0.45f, 0.45f, 0.55f));
            AccentLeftMesh->SetVisibility(true);
            AccentRightMesh->SetStaticMesh(MeshFang);
            AccentRightMesh->SetRelativeLocationAndRotation(FVector(-6.f, 34.f, 44.f), FRotator(18.f, 0.f, 28.f));
            AccentRightMesh->SetRelativeScale3D(FVector(0.45f, 0.45f, 0.55f));
            AccentRightMesh->SetVisibility(true);
        }
        break;
    case EZMRogueEnemyType::Golem:
        if (MeshObsidian) { ChosenBody = MeshObsidian; BaseMeshScale = FVector(0.85f, 0.92f, 0.98f); BaseBodyZ = -18.f; }
        if (AccentLeftMesh && AccentRightMesh && MeshDragonScale)
        {
            AccentLeftMesh->SetStaticMesh(MeshDragonScale);
            AccentLeftMesh->SetRelativeLocationAndRotation(FVector(4.f, -52.f, 36.f), FRotator(0.f, -15.f, -32.f));
            AccentLeftMesh->SetRelativeScale3D(FVector(0.62f, 0.62f, 0.62f));
            AccentLeftMesh->SetVisibility(true);
            AccentRightMesh->SetStaticMesh(MeshDragonScale);
            AccentRightMesh->SetRelativeLocationAndRotation(FVector(4.f, 52.f, 36.f), FRotator(0.f, 15.f, 32.f));
            AccentRightMesh->SetRelativeScale3D(FVector(0.62f, 0.62f, 0.62f));
            AccentRightMesh->SetVisibility(true);
        }
        break;
    case EZMRogueEnemyType::BossEgg:
        if (MeshPrism) { ChosenBody = MeshPrism; BaseMeshScale = FVector(0.62f, 0.62f, 0.85f); BaseBodyZ = -22.f; }
        break;
    case EZMRogueEnemyType::BossJuggernaut:
        if (MeshObsidian) { ChosenBody = MeshObsidian; BaseMeshScale = FVector(1.30f, 1.38f, 1.32f); BaseBodyZ = -22.f; }
        if (AccentLeftMesh && AccentRightMesh && MeshFang)
        {
            AccentLeftMesh->SetStaticMesh(MeshFang);
            AccentLeftMesh->SetRelativeLocationAndRotation(FVector(36.f, -44.f, 34.f), FRotator(-52.f, -18.f, -15.f));
            AccentLeftMesh->SetRelativeScale3D(FVector(0.70f, 0.70f, 0.90f));
            AccentLeftMesh->SetVisibility(true);
            AccentRightMesh->SetStaticMesh(MeshFang);
            AccentRightMesh->SetRelativeLocationAndRotation(FVector(36.f, 44.f, 34.f), FRotator(-52.f, 18.f, 15.f));
            AccentRightMesh->SetRelativeScale3D(FVector(0.70f, 0.70f, 0.90f));
            AccentRightMesh->SetVisibility(true);
        }
        if (CrownOrShieldMesh && MeshPrism)
        {
            CrownOrShieldMesh->SetStaticMesh(MeshPrism);
            CrownOrShieldMesh->SetRelativeLocationAndRotation(FVector(0.f, 0.f, 64.f), FRotator(0.f, 0.f, 0.f));
            CrownOrShieldMesh->SetRelativeScale3D(FVector(0.72f, 0.72f, 0.36f));
            CrownOrShieldMesh->SetVisibility(true);
        }
        break;
    case EZMRogueEnemyType::BossPrismQueen:
        if (MeshPrism) { ChosenBody = MeshPrism; BaseMeshScale = FVector(1.10f, 1.10f, 1.48f); BaseBodyZ = -18.f; }
        if (AccentLeftMesh && AccentRightMesh && MeshPrism)
        {
            AccentLeftMesh->SetStaticMesh(MeshPrism);
            AccentLeftMesh->SetRelativeLocationAndRotation(FVector(-12.f, -60.f, 36.f), FRotator(0.f, 0.f, -38.f));
            AccentLeftMesh->SetRelativeScale3D(FVector(0.45f, 0.45f, 0.85f));
            AccentLeftMesh->SetVisibility(true);
            AccentRightMesh->SetStaticMesh(MeshPrism);
            AccentRightMesh->SetRelativeLocationAndRotation(FVector(-12.f, 60.f, 36.f), FRotator(0.f, 0.f, 38.f));
            AccentRightMesh->SetRelativeScale3D(FVector(0.45f, 0.45f, 0.85f));
            AccentRightMesh->SetVisibility(true);
        }
        if (CrownOrShieldMesh && MeshFang)
        {
            CrownOrShieldMesh->SetStaticMesh(MeshFang);
            CrownOrShieldMesh->SetRelativeLocationAndRotation(FVector(0.f, 0.f, 82.f), FRotator(0.f, 0.f, 0.f));
            CrownOrShieldMesh->SetRelativeScale3D(FVector(0.55f, 0.55f, 0.65f));
            CrownOrShieldMesh->SetVisibility(true);
        }
        break;
    case EZMRogueEnemyType::BossDragonCore:
    case EZMRogueEnemyType::BossClone:
        if (MeshObsidian)
        {
            const float CloneScale = (EnemyType == EZMRogueEnemyType::BossClone) ? 0.78f : 1.18f;
            ChosenBody = MeshObsidian;
            BaseMeshScale = FVector(CloneScale, CloneScale, CloneScale * 1.08f);
            BaseBodyZ = -16.f;
        }
        if (AccentLeftMesh && AccentRightMesh && MeshDrakeRib)
        {
            AccentLeftMesh->SetStaticMesh(MeshDrakeRib);
            AccentLeftMesh->SetRelativeLocationAndRotation(FVector(0.f, -48.f, 14.f), FRotator(0.f, -20.f, -18.f));
            AccentLeftMesh->SetRelativeScale3D(FVector(0.58f, 0.58f, 0.58f));
            AccentLeftMesh->SetVisibility(true);
            AccentRightMesh->SetStaticMesh(MeshDrakeRib);
            AccentRightMesh->SetRelativeLocationAndRotation(FVector(0.f, 48.f, 14.f), FRotator(0.f, 200.f, -18.f));
            AccentRightMesh->SetRelativeScale3D(FVector(0.58f, 0.58f, 0.58f));
            AccentRightMesh->SetVisibility(true);
        }
        if (CrownOrShieldMesh && MeshFang)
        {
            CrownOrShieldMesh->SetStaticMesh(MeshFang);
            CrownOrShieldMesh->SetRelativeLocationAndRotation(FVector(0.f, 0.f, 72.f), FRotator(0.f, 0.f, 0.f));
            CrownOrShieldMesh->SetRelativeScale3D(FVector(0.52f, 0.52f, 0.68f));
            CrownOrShieldMesh->SetVisibility(true);
        }
        break;
    }

    if (BodyMesh)
    {
        if (ChosenBody) BodyMesh->SetStaticMesh(ChosenBody);
        BodyMesh->SetRelativeLocation(FVector(0.0, 0.0, BaseBodyZ));
        BodyMesh->SetRelativeScale3D(BaseMeshScale);
        ApplyMat(BodyMesh, BodyMID);
    }
    if (CoreEyeMesh)
    {
        const bool bShowEye = (EnemyType != EZMRogueEnemyType::BossEgg && !(EnemyType == EZMRogueEnemyType::Crawler && MeshCrawler != nullptr));
        CoreEyeMesh->SetVisibility(bShowEye);
        ApplyMat(CoreEyeMesh, EyeMID);
    }
    ApplyMat(AccentLeftMesh, AccentMID);
    if (AccentRightMesh && AccentMID) AccentRightMesh->SetMaterial(0, AccentMID);
    ApplyMat(CrownOrShieldMesh, CrownMID);

    bUseBalkVisual = false;
    BalkAnimState = NAME_None;
    BalkStateDuration = 0.f;
    BalkRingRecoverRemaining = 0.f;
    BalkHitAnimRemaining = 0.f;
    if (BalkMesh) BalkMesh->SetVisibility(false);
    if (EnemyType == EZMRogueEnemyType::BossJuggernaut)
    {
        if (const AZMRogueGameMode* GM = GetWorld() ? Cast<AZMRogueGameMode>(GetWorld()->GetAuthGameMode()) : nullptr; GM && GM->bFirstZone)
        {
            TryEnableBalkVisual(HalfHeight);
        }
    }

    UpdateVisualAppearance(0.f);
}

void AZMRogueEnemy::TryEnableBalkVisual(float HalfHeight)
{
    if (!BalkMesh) return;
    static const TCHAR* BasePath = TEXT("/Game/ZM/Tests/PlaytestMonsters/MON04_Balk_TEST_ONLY");
    USkeletalMesh* SK = LoadObject<USkeletalMesh>(nullptr, *(FString(BasePath) + TEXT("/SK_MON04_Balk.SK_MON04_Balk")));
    if (!SK) return;

    auto LoadAnim = [&](const TCHAR* Name)
    {
        return LoadObject<UAnimSequence>(nullptr, *(FString(BasePath) + TEXT("/") + Name + TEXT(".") + Name));
    };
    BalkAnimIdle         = LoadAnim(TEXT("AN_MON04_Balk_Idle"));
    BalkAnimMove         = LoadAnim(TEXT("AN_MON04_Balk_Move_InPlace"));
    BalkAnimChargeWindup = LoadAnim(TEXT("AN_MON04_Balk_Charge_Windup"));
    BalkAnimCharge       = LoadAnim(TEXT("AN_MON04_Balk_Charge"));
    BalkAnimRingWindup   = LoadAnim(TEXT("AN_MON04_Balk_Ring_Windup"));
    BalkAnimRingRecover  = LoadAnim(TEXT("AN_MON04_Balk_Ring_ImpactRecover"));
    BalkAnimHit          = LoadAnim(TEXT("AN_MON04_Balk_Hit"));
    BalkAnimDeath        = LoadAnim(TEXT("AN_MON04_Balk_Death"));

    BalkMesh->SetSkeletalMeshAsset(SK);
    BalkMesh->SetRelativeLocation(FVector(0.0, 0.0, -static_cast<double>(HalfHeight)));
    BalkMesh->SetRelativeRotation(FRotator::ZeroRotator);
    BalkMesh->SetRelativeScale3D(FVector::OneVector);
    BalkMesh->SetAnimationMode(EAnimationMode::AnimationSingleNode);
    BalkMesh->SetVisibility(true);

    BalkMIDs.Reset();
    const int32 NumMats = BalkMesh->GetNumMaterials();
    for (int32 Idx = 0; Idx < NumMats; ++Idx)
    {
        if (UMaterialInstanceDynamic* MID = BalkMesh->CreateAndSetMaterialInstanceDynamic(Idx))
        {
            BalkMIDs.Add(MID);
        }
    }

    if (BodyMesh) BodyMesh->SetVisibility(false);
    if (CoreEyeMesh) CoreEyeMesh->SetVisibility(false);
    if (AccentLeftMesh) AccentLeftMesh->SetVisibility(false);
    if (AccentRightMesh) AccentRightMesh->SetVisibility(false);
    if (CrownOrShieldMesh) CrownOrShieldMesh->SetVisibility(false);

    bUseBalkVisual = true;
    UE_LOG(LogTemp, Display, TEXT("PLAY01B MON04 Balk visual enabled: slots=%d halfHeight=%.1f"), NumMats, HalfHeight);
}

bool AZMRogueEnemy::TryInterruptBossVortex()
{
    if (bDead || EnemyType != EZMRogueEnemyType::BossDragonCore) return false;
    if (BossAction != TEXT("vortex_windup") && BossAction != TEXT("vortex")) return false;

    BossAction = TEXT("idle");
    WindupRemaining = 0.f;
    VortexRemaining = 0.f;
    BossCastLabel.Reset();
    AiTimer = 2.0f;
    ShredRemaining = FMath::Max(ShredRemaining, 2.8f);

    if (AZMRogueGameMode* GM = Cast<AZMRogueGameMode>(GetWorld()->GetAuthGameMode()))
    {
        GM->PushFloatingText(
            GetActorLocation() + FVector(0.0, 0.0, 120.0),
            TEXT("★ 反制成功 · 打断吸胶回血!"),
            FLinearColor(0.29f, 0.87f, 0.50f),
            1.42f);
        if (AZMPlayerCharacter* Player = GM->GetSlimePlayer())
        {
            Player->AddCameraPunch(FVector(0.0, 0.0, -14.0));
        }
    }
    return true;
}

void AZMRogueEnemy::ForceSilentKill()
{
    if (bDead) return;
    bDead = true;
    CurrentHealth = 0.f;
    Destroy();
}

void AZMRogueEnemy::ApplyBossPhase2Transition(AZMRogueGameMode* GM)
{
    BossPhase = 2;
    PhaseInvulnRemaining = 1.25f;
    WindupRemaining = 0.f;
    ChargingRemaining = 0.f;
    BossAction = TEXT("idle");
    BossCastLabel.Reset();
    AiTimer = 0.85f;

    if (!GM) return;

    GM->PushFloatingText(
        GetActorLocation() + FVector(0.0, 0.0, 130.0),
        TEXT("[!] 二阶段狂暴！"),
        FLinearColor(0.98f, 0.57f, 0.24f),
        1.55f);
    UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::BossPhase2, 1.0f, 1.0f);

    if (AZMPlayerCharacter* Player = GM->GetSlimePlayer())
    {
        Player->AddCameraPunch(FVector(0.0, 0.0, -18.0));
        const double D = FVector::Dist2D(Player->GetActorLocation(), GetActorLocation());
        if (D < 380.0)
        {
            const FVector PushDir = (Player->GetActorLocation() - GetActorLocation()).GetSafeNormal2D();
            Player->LaunchCharacter(PushDir * 560.0 + FVector(0.0, 0.0, 120.0), false, false);
        }
    }

    const float HpScale = GM->GetRoomHpScale(GM->GetCurrentRoom());
    if (EnemyType == EZMRogueEnemyType::BossJuggernaut)
    {
        BossShield = BossShieldMax;
        GM->SpawnEnemy(EZMRogueEnemyType::Crawler, GM->ClampToArena(GetActorLocation() + FVector(-180.0, -120.0, 0.0)), HpScale * 0.8f);
        GM->SpawnEnemy(EZMRogueEnemyType::Crawler, GM->ClampToArena(GetActorLocation() + FVector(-180.0, 120.0, 0.0)), HpScale * 0.8f);
    }
    else if (EnemyType == EZMRogueEnemyType::BossPrismQueen)
    {
        const FVector Center = FVector(GM->ArenaCenter.X, GM->ArenaCenter.Y, GetActorLocation().Z);
        SetActorLocation(Center);
        for (int32 K = 0; K < 3; ++K)
        {
            const float A = (static_cast<float>(K) / 3.f) * 2.f * PI + 0.5f;
            const FVector EggPos = GM->ClampToArena(GM->ArenaCenter + FVector(FMath::Cos(A) * 520.0, FMath::Sin(A) * 360.0, 0.0));
            GM->SpawnEnemy(EZMRogueEnemyType::BossEgg, EggPos, HpScale, this);
        }
    }
    else if (EnemyType == EZMRogueEnemyType::BossDragonCore && !bCloneSpawned)
    {
        bCloneSpawned = true;
        const FVector MirrorOffset = GM->ArenaCenter - GetActorLocation();
        const FVector ClonePos = GM->ClampToArena(GM->ArenaCenter + FVector(MirrorOffset.X, MirrorOffset.Y, 0.0));
        GM->SpawnEnemy(EZMRogueEnemyType::BossClone, ClonePos, HpScale, this);
        GM->PushFloatingText(
            GetActorLocation() + FVector(0.0, 0.0, 165.0),
            TEXT("分裂出龙血镜像分身!"),
            FLinearColor(0.96f, 0.25f, 0.37f),
            1.25f);
    }
}

float AZMRogueEnemy::ReceiveSlimeDamage_Implementation(const FSlimeDamageInfo& DamageInfo)
{
    if (bDead || DamageInfo.Damage <= 0.f) return 0.f;

    AZMRogueGameMode* GM = GetWorld() ? Cast<AZMRogueGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;

    if (IsBoss() && PhaseInvulnRemaining > 0.f)
    {
        if (GM)
        {
            GM->PushFloatingText(GetActorLocation() + FVector(0.0, 0.0, 100.0), TEXT("霸体免疫"), FLinearColor(0.99f, 0.73f, 0.45f), 0.95f);
        }
        return 0.f;
    }

    // V8.0 Point-blank split-shot decay (0.14s window)
    float SplitScale = 1.0f;
    if (DamageInfo.bIsSplitProjectile)
    {
        if (SplitHitWindowRemaining > 0.f)
        {
            SplitHitsRecent += 1;
            SplitScale = FMath::Max(0.32f, 1.0f / (1.0f + static_cast<float>(SplitHitsRecent) * 0.55f));
        }
        else
        {
            SplitHitWindowRemaining = 0.14f;
            SplitHitsRecent = 0;
        }
    }

    // Armor Shred trigger + Boss Juggernaut shield break + Boss cast interrupt
    if (DamageInfo.bTriggeredArmorShred)
    {
        ShredRemaining = FMath::Max(ShredRemaining, IsBoss() ? 4.2f : 3.2f);
        if (EnemyType == EZMRogueEnemyType::BossJuggernaut && BossShield > 0.f)
        {
            BossShield = 0.f;
            ShredRemaining = FMath::Max(ShredRemaining, 4.8f);
            if (bUseBalkVisual && BossAction == TEXT("idle")) BalkHitAnimRemaining = 0.40f;
            if (GM)
            {
                GM->PushFloatingText(GetActorLocation() + FVector(0.0, 0.0, 125.0), TEXT("绞杀碎盾 · 虚弱!"), FLinearColor(0.22f, 0.74f, 0.97f), 1.4f);
            }
        }
        if (IsBoss() && WindupRemaining > 0.f)
        {
            WindupRemaining = 0.f;
            BossAction = TEXT("idle");
            BossCastLabel.Reset();
            AiTimer = 1.6f;
            if (GM)
            {
                GM->PushFloatingText(GetActorLocation() + FVector(0.0, 0.0, 115.0), TEXT("破甲打断!"), FLinearColor(0.99f, 0.88f, 0.28f), 1.35f);
            }
        }
    }

    float DrMult = 1.0f;
    if (EnemyType == EZMRogueEnemyType::BossJuggernaut && BossShield > 0.f)
    {
        DrMult *= 0.45f;
        BossShield = FMath::Max(0.f, BossShield - FMath::Max(1.2f, DamageInfo.Damage * 0.045f));
        if (BossShield <= 0.f)
        {
            ShredRemaining = FMath::Max(ShredRemaining, 4.5f);
            if (bUseBalkVisual && BossAction == TEXT("idle")) BalkHitAnimRemaining = 0.40f;
            if (GM)
            {
                GM->PushFloatingText(GetActorLocation() + FVector(0.0, 0.0, 125.0), TEXT("晶壳崩碎 · 虚弱 4.5s!"), FLinearColor(0.22f, 0.74f, 0.97f), 1.35f);
            }
        }
    }
    else if (EnemyType == EZMRogueEnemyType::BossPrismQueen && GM)
    {
        const int32 Eggs = GM->GetAliveBossEggCount();
        if (Eggs > 0)
        {
            DrMult *= FMath::Max(0.40f, 1.0f - static_cast<float>(Eggs) * 0.20f);
        }
    }

    const float ShredMult = ShredRemaining > 0.f ? 1.32f : 1.0f;
    float FinalDamage = FMath::Max(1.f, FMath::RoundToFloat(DamageInfo.Damage * SplitScale * ShredMult * DrMult));

    const float HealthBefore = CurrentHealth;
    // Boss 50% HP Phase-2 gate (prevents 1-frame burst skip)
    if (IsBoss() && BossPhase == 1 && (CurrentHealth - FinalDamage) <= MaxHealth * 0.5f)
    {
        CurrentHealth = FMath::RoundToFloat(MaxHealth * 0.5f);
        ApplyBossPhase2Transition(GM);
    }
    else
    {
        CurrentHealth = FMath::Max(0.f, CurrentHealth - FinalDamage);
    }

    FinalDamage = FMath::Max(0.f, HealthBefore - CurrentHealth);
#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    if (GM && GM->Lab.bActive) GM->Lab.RecordHit(GetWorld()->GetTimeSeconds(), FinalDamage);
#endif

    // Boss Clone forwards 75% damage to main Boss
    if (EnemyType == EZMRogueEnemyType::BossClone && OwnerBoss.IsValid() && !OwnerBoss->bDead && OwnerBoss->PhaseInvulnRemaining <= 0.f)
    {
        const float Linked = FMath::Max(1.f, FMath::RoundToFloat(FinalDamage * 0.75f));
        OwnerBoss->CurrentHealth = FMath::Max(1.f, OwnerBoss->CurrentHealth - Linked);
        OwnerBoss->HitFlashRemaining = 0.09f;
    }

    HitFlashRemaining = 0.14f;

    if (DamageInfo.StunSeconds > 0.f)
    {
        if (IsBoss())
        {
            if (BossStunImmuneRemaining <= 0.f)
            {
                StunRemaining = FMath::Max(StunRemaining, DamageInfo.StunSeconds * 0.5f);
                BossStunImmuneRemaining = 6.0f;
                WindupRemaining = 0.f;
            }
        }
        else if (EnemyType != EZMRogueEnemyType::BossEgg)
        {
            StunRemaining = FMath::Max(StunRemaining, DamageInfo.StunSeconds);
            WindupRemaining = 0.f;
        }
    }
    if (DamageInfo.BurnDamagePerSecond > 0.f && DamageInfo.BurnDurationSeconds > 0.f)
    {
        BurnDps = FMath::Max(BurnDps, DamageInfo.BurnDamagePerSecond);
        BurnRemaining = FMath::Max(BurnRemaining, DamageInfo.BurnDurationSeconds);
    }

    FVector HorizImpulse = DamageInfo.Impulse;
    HorizImpulse.Z = 0.0;
    HorizontalVelocity += HorizImpulse * (1.f - FMath::Clamp(KnockbackResistance, 0.f, 1.f));

    if (CurrentHealth <= 0.f)
    {
        HandleDeath(false);
    }
    return FinalDamage;
}

void AZMRogueEnemy::OnSlimeCoated_Implementation(int32 NewCoatCount)
{
    ActiveCoatCount = FMath::Max(0, NewCoatCount);
}

void AZMRogueEnemy::OnSlimeCoatRemoved_Implementation(int32 NewCoatCount)
{
    ActiveCoatCount = FMath::Max(0, NewCoatCount);
}

bool AZMRogueEnemy::CanBeDevoured_Implementation(float DevourHpThreshold, bool bCanEatHeavy) const
{
    if (bDead || CurrentHealth <= 0.f) return false;
    if (EnemyType == EZMRogueEnemyType::BossEgg) return true;
    if (EnemyType == EZMRogueEnemyType::BossClone) return false;
    if (IsBoss())
    {
        return IsBossExecuteReady();
    }
    if (bIsHeavyEnemy && !bCanEatHeavy) return false;
    return CurrentHealth <= DevourHpThreshold;
}

float AZMRogueEnemy::ConsumeByDevour_Implementation(AActor* Devourer)
{
    if (bDead) return 0.f;

    AZMRogueGameMode* GM = GetWorld() ? Cast<AZMRogueGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;
    AZMPlayerCharacter* Player = Cast<AZMPlayerCharacter>(Devourer);

    CurrentHealth = 0.f;
    if (EnemyType == EZMRogueEnemyType::BossEgg)
    {
        if (Player)
        {
            Player->HealPlayer(4.f); // Arena base 10 plus 4 for interrupting the hatch.
        }
        if (OwnerBoss.IsValid() && !OwnerBoss->bDead && OwnerBoss->PhaseInvulnRemaining <= 0.f)
        {
            FSlimeDamageInfo Backfire;
            Backfire.Damage = FMath::RoundToFloat(OwnerBoss->MaxHealth * 0.06f);
            Backfire.HitLocation = OwnerBoss->GetActorLocation();
            Backfire.bIsCrit = true;
            OwnerBoss->ReceiveSlimeDamage_Implementation(Backfire);
            if (GM)
            {
                GM->PushFloatingText(GetActorLocation() + FVector(0.0, 0.0, 80.0), TEXT("吞噬晶卵 · 反噬 Boss!"), FLinearColor(0.29f, 0.87f, 0.50f), 1.32f);
            }
        }
    }
    else if (IsBoss())
    {
        if (Player)
        {
            Player->HealPlayer(30.f); // 40 total with the standard devour heal.
        }
        if (GM)
        {
            const int32 Bonus = FMath::Max(0, (GM->GetCurrentRoom() - 1) / 3);
            const int32 GoldGain = 90 + Bonus * 25;
            GM->AddGold(GoldGain, GetActorLocation() + FVector(0.0, 0.0, 90.0), false);
            GM->PushFloatingText(
                GetActorLocation() + FVector(0.0, 0.0, 120.0),
                FString::Printf(TEXT("终结吞噬 BOSS! +%d金"), GoldGain),
                FLinearColor(0.29f, 0.87f, 0.50f),
                1.65f);
        }
    }
    else if (GM)
    {
        GM->AwardDevourGold(GetActorLocation(), EnemyType);
    }

    HandleDeath(true);
    return DevourVolumeReward;
}

void AZMRogueEnemy::HandleDeath(bool bDevoured)
{
    if (bDead) return;
    bDead = true;
    CurrentHealth = 0.f;

    if (AZMRogueGameMode* GM = GetWorld() ? Cast<AZMRogueGameMode>(GetWorld()->GetAuthGameMode()) : nullptr)
    {
        GM->NotifyEnemyDied(this, bDevoured);
    }

    if (bUseBalkVisual && BalkMesh && BalkAnimDeath)
    {
        HorizontalVelocity = FVector::ZeroVector;
        WindupRemaining = 0.f;
        ChargingRemaining = 0.f;
        if (CollisionCapsule) CollisionCapsule->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        BalkAnimState = TEXT("death");
        BalkMesh->SetTickableWhenPaused(true);
        BalkMesh->PlayAnimation(BalkAnimDeath, false);
        BalkMesh->SetPlayRate(1.25f);
        for (UMaterialInstanceDynamic* MID : BalkMIDs)
        {
            if (!MID) continue;
            MID->SetScalarParameterValue(TEXT("HitFlash"), 0.f);
            MID->SetScalarParameterValue(TEXT("EmissiveStrength"), 0.6f);
        }
        SetLifeSpan(2.0f);
        return;
    }

    Destroy();
}

void AZMRogueEnemy::TickRegularAI(float Dt, float SlowMult, AZMRogueGameMode* GM, AZMPlayerCharacter* Player)
{
    const FVector MyLoc = GetActorLocation();
    const FVector PlayerLoc = Player->GetActorLocation();
    FVector ToPlayer = PlayerLoc - MyLoc;
    ToPlayer.Z = 0.0;
    const double Dist2D = ToPlayer.Size();
    const FVector DirToP = Dist2D > 1.0 ? (ToPlayer / Dist2D) : FVector::ForwardVector;

    if (EnemyType == EZMRogueEnemyType::BossEgg)
    {
        HorizontalVelocity = FVector::ZeroVector;
        HatchRemaining -= Dt;
        if (OwnerBoss.IsValid() && !OwnerBoss->bDead && OwnerBoss->CurrentHealth < OwnerBoss->MaxHealth)
        {
            OwnerBoss->CurrentHealth = FMath::Min(OwnerBoss->MaxHealth, OwnerBoss->CurrentHealth + OwnerBoss->MaxHealth * 0.012f * Dt);
        }
        if (HatchRemaining <= 0.f)
        {
            const float HpScale = GM->GetRoomHpScale(GM->GetCurrentRoom()) * 0.75f;
            const EZMRogueEnemyType SpawnType = (FMath::FRand() < 0.5f) ? EZMRogueEnemyType::Spitter : EZMRogueEnemyType::Crawler;
            GM->SpawnEnemy(SpawnType, MyLoc, HpScale);
            GM->PushFloatingText(MyLoc + FVector(0.0, 0.0, 70.0), TEXT("晶卵孵化!"), FLinearColor(0.75f, 0.52f, 0.99f), 1.1f);
            ForceSilentKill();
        }
        return;
    }

    // A waypoint is a movement target, not the player. Preserve the real
    // attack distance and aim even when navigation detours around a rock.
    FVector PursuitDir = DirToP;
    bool bAttackLaneClear = true;
    if (GM->bFirstZone)
    {
        // Match ClampToArena's 2D island/wall padding so large enemies detour
        // cleanly instead of grazing tapered rock shoulders and stalling.
        const FVector DetourDir = (GM->ChasePoint(MyLoc, PlayerLoc, BodyRadiusCm + 16.f) - MyLoc).GetSafeNormal2D();
        if (!DetourDir.IsNearlyZero()) PursuitDir = DetourDir;

        // Match the projectile's actual height/radius, or sweep a melee lane
        // strictly narrower than the player's capsule so a rock/wall-hugging
        // player never triggers a false static hit at the End endpoint.
        const bool bSpitter = EnemyType == EZMRogueEnemyType::Spitter;
        const double HalfHeight = BodySize(EnemyType).Y;
        const double SweepZ = GM->GetArenaFloorZ() + (bSpitter ? 38.0 : HalfHeight + 3.0);
        const FVector Start(MyLoc.X, MyLoc.Y, SweepZ);
        const FVector End(PlayerLoc.X, PlayerLoc.Y, SweepZ);
        const float MeleeLaneRadius = FMath::Min(BodyRadiusCm, 28.f);
        const FCollisionShape Shape = bSpitter ? FCollisionShape::MakeSphere(20.f) :
            FCollisionShape::MakeCapsule(MeleeLaneRadius, HalfHeight);
        const FCollisionQueryParams Params(SCENE_QUERY_STAT(FirstZoneAttackLane), false, this);
        bAttackLaneClear = !GetWorld()->SweepTestByObjectType(Start, End, FQuat::Identity,
            FCollisionObjectQueryParams(ECC_WorldStatic), Shape, Params);
    }

    if (EnemyType == EZMRogueEnemyType::Spitter)
    {
        AiTimer -= Dt;
        // With a blocked line, approach through the detour to regain sight.
        // Retreat only from the real player, never from a nearby waypoint.
        const float DesiredDirSign = !bAttackLaneClear ? 1.f :
            ((Dist2D < 380.0) ? -1.f : ((Dist2D > 620.0) ? 1.f : 0.f));
        const FVector MoveDir = DesiredDirSign < 0.f ? DirToP : PursuitDir;
        const FVector DesiredVel = MoveDir * (MoveSpeedCmPerSec * DesiredDirSign * SlowMult);
        HorizontalVelocity = FMath::VInterpTo(HorizontalVelocity, DesiredVel, Dt, 4.f);

        if (WindupRemaining > 0.f)
        {
            WindupRemaining -= Dt;
            if (WindupRemaining <= 0.f)
            {
                GM->SpawnEnemyProjectile(
                    MyLoc + ChargeDir * 40.0,
                    ChargeDir,
                    640.f,
                    FMath::RoundToFloat(10.f * GM->GetEnemyDamageScale()),
                    20.f);
                AiTimer = EnemyRoll(*this, 1.9f, 2.6f);
            }
        }
        else if (AiTimer <= 0.f && Dist2D < 940.0 && bAttackLaneClear)
        {
            WindupRemaining = 0.45f;
            ChargeDir = DirToP;
        }
        return;
    }

    // Crawler, Golem, BossClone melee + windup charge
    if (ChargingRemaining > 0.f)
    {
        ChargingRemaining -= Dt;
        const float ChargeSpd = (EnemyType == EZMRogueEnemyType::Golem) ? 720.f : 660.f;
        HorizontalVelocity = FMath::VInterpTo(HorizontalVelocity, ChargeDir * (ChargeSpd * SlowMult), Dt, 12.f);
    }
    else if (WindupRemaining > 0.f)
    {
        WindupRemaining -= Dt;
        HorizontalVelocity *= FMath::Exp(-Dt * 12.f);
        if (WindupRemaining <= 0.f)
        {
            ChargingRemaining = (EnemyType == EZMRogueEnemyType::Golem) ? 0.36f : 0.24f;
            AiTimer = (EnemyType == EZMRogueEnemyType::Golem) ? 2.4f : 1.7f;
        }
    }
    else
    {
        AiTimer -= Dt;
        const double TriggerDist = (EnemyType == EZMRogueEnemyType::Golem) ? 420.0 : 320.0;
        if (AiTimer <= 0.f && Dist2D < TriggerDist && bAttackLaneClear)
        {
            WindupRemaining = (EnemyType == EZMRogueEnemyType::Golem) ? 0.62f : 0.38f;
            ChargeDir = DirToP;
        }
        else
        {
            HorizontalVelocity = FMath::VInterpTo(HorizontalVelocity, PursuitDir * (MoveSpeedCmPerSec * SlowMult), Dt, 4.5f);
        }
    }
}

void AZMRogueEnemy::TickBossAI(float Dt, float SlowMult, AZMRogueGameMode* GM, AZMPlayerCharacter* Player)
{
    const FVector MyLoc = GetActorLocation();
    const FVector PlayerLoc = Player->GetActorLocation();
    FVector ToPlayer = PlayerLoc - MyLoc;
    ToPlayer.Z = 0.0;
    const FVector DirToP = ToPlayer.GetSafeNormal2D();
    const bool bP2 = (BossPhase == 2);

    if (EnemyType == EZMRogueEnemyType::BossJuggernaut)
    {
        if (BossAction == TEXT("charge"))
        {
            ChargingRemaining -= Dt;
            const float Spd = (bP2 ? 1050.f : 880.f) * FMath::Max(0.55f, SlowMult);
            HorizontalVelocity = FMath::VInterpTo(HorizontalVelocity, ChargeDir * Spd, Dt, 14.f);

            const bool bHitWall = GM->bFirstZone ? !GM->IsInsideArenaBounds(MyLoc+ChargeDir*12,BodyRadiusCm+16) :
                (MyLoc.X <= GM->ArenaCenter.X - GM->ArenaHalfExtentX + BodyRadiusCm + 24.f && ChargeDir.X < 0.0) ||
                (MyLoc.X >= GM->ArenaCenter.X + GM->ArenaHalfExtentX - BodyRadiusCm - 24.f && ChargeDir.X > 0.0) ||
                (MyLoc.Y <= GM->ArenaCenter.Y - GM->ArenaHalfExtentY + BodyRadiusCm + 24.f && ChargeDir.Y < 0.0) ||
                (MyLoc.Y >= GM->ArenaCenter.Y + GM->ArenaHalfExtentY - BodyRadiusCm - 24.f && ChargeDir.Y > 0.0);

            if (bHitWall || ChargingRemaining <= 0.f)
            {
                if (bHitWall)
                {
                    Player->AddCameraPunch(FVector(0.0, 0.0, -14.0));
                    for (int32 K = 0; K < 2; ++K)
                    {
                        const FVector CorePos = GM->ClampToArena(MyLoc - ChargeDir * 80.0 + FVector(EnemyRoll(*this, -90.f, 90.f), EnemyRoll(*this, -90.f, 90.f), 0.0));
                        GM->SpawnCoreDrop(CorePos, 0.16f, 18.f);
                    }
                }
                if (DashChargesLeft > 1)
                {
                    DashChargesLeft -= 1;
                    if (GM->bFirstZone) UE_LOG(LogTemp,Display,TEXT("PLAY01B B1 charge warning"));
                    BossAction = TEXT("charge_windup");
                    WindupRemaining = 0.52f;
                    ChargeDir = DirToP;
                    BossCastLabel = TEXT("二连折返冲撞!");
                }
                else
                {
                    BossAction = TEXT("idle");
                    BossCastLabel.Reset();
                    AiTimer = bP2 ? 1.45f : 1.9f;
                }
            }
        }
        else if (BossAction == TEXT("charge_windup"))
        {
            WindupRemaining -= Dt;
            HorizontalVelocity *= FMath::Exp(-Dt * 10.f);
            if (WindupRemaining > 0.25f) ChargeDir = DirToP;
            if (WindupRemaining <= 0.f)
            {
                if (GM->bFirstZone) UE_LOG(LogTemp,Display,TEXT("PLAY01B B1 charging dir=%s"),*ChargeDir.ToString());
                BossAction = TEXT("charge");
                ChargingRemaining = 0.65f;
            }
        }
        else if (BossAction == TEXT("ring_windup"))
        {
            WindupRemaining -= Dt;
            HorizontalVelocity *= FMath::Exp(-Dt * 12.f);
            if (WindupRemaining <= 0.f)
            {
                GM->SpawnBossHazard(
                    EZMRogueHazardKind::ShockwaveRing,
                    MyLoc,
                    BodyRadiusCm + 24.f,
                    FMath::RoundToFloat(16.f * GM->GetEnemyDamageScale()),
                    0.f,
                    3.0f,
                    bP2 ? 540.f : 440.f);
                Player->AddCameraPunch(FVector(0.0, 0.0, -12.0));
                BossAction = TEXT("idle");
                BossCastLabel.Reset();
                AiTimer = bP2 ? 1.55f : 2.05f;
                if (bUseBalkVisual) BalkRingRecoverRemaining = 0.733f;
            }
        }
        else
        {
            AiTimer -= Dt;
            HorizontalVelocity = FMath::VInterpTo(HorizontalVelocity, DirToP * (MoveSpeedCmPerSec * SlowMult), Dt, 4.f);
            if (AiTimer <= 0.f)
            {
                BossActionStep = (BossActionStep + 1) % 2;
                if (BossActionStep == 0)
                {
                    if (GM->bFirstZone) UE_LOG(LogTemp,Display,TEXT("PLAY01B B1 charge warning"));
                    BossAction = TEXT("charge_windup");
                    WindupRemaining = bP2 ? 0.72f : 0.92f;
                    DashChargesLeft = bP2 ? 2 : 1;
                    ChargeDir = DirToP;
                    BossCastLabel = TEXT("蓄力：红线锁头冲撞（化滩或侧移躲避）");
                }
                else
                {
                    BossAction = TEXT("ring_windup");
                    WindupRemaining = 0.85f;
                    BossCastLabel = TEXT("蓄力：贴地岩震波（按 Space 跳跃越过！）");
                }
            }
        }
        return;
    }

    if (EnemyType == EZMRogueEnemyType::BossPrismQueen)
    {
        if (BossAction == TEXT("spiral"))
        {
            BossSubTimer -= Dt;
            HorizontalVelocity *= FMath::Exp(-Dt * 8.f);
            SpiralAngleRad += Dt * (bP2 ? -3.4f : 2.5f);
            WindupRemaining -= Dt;
            if (WindupRemaining <= 0.f)
            {
                WindupRemaining = bP2 ? 0.17f : 0.23f;
                const int32 Arms = bP2 ? 5 : 4;
                for (int32 K = 0; K < Arms; ++K)
                {
                    const float A = SpiralAngleRad + (static_cast<float>(K) / static_cast<float>(Arms)) * 2.f * PI;
                    const FVector BoltDir(FMath::Cos(A), FMath::Sin(A), 0.0);
                    GM->SpawnEnemyProjectile(
                        MyLoc + BoltDir * (BodyRadiusCm + 14.0),
                        BoltDir,
                        540.f,
                        FMath::RoundToFloat(10.f * GM->GetEnemyDamageScale()),
                        22.f);
                }
            }
            if (BossSubTimer <= 0.f)
            {
                BossAction = TEXT("idle");
                BossCastLabel.Reset();
                AiTimer = bP2 ? 1.35f : 1.85f;
            }
        }
        else if (BossAction == TEXT("laser_windup"))
        {
            WindupRemaining -= Dt;
            HorizontalVelocity *= FMath::Exp(-Dt * 10.f);
            if (WindupRemaining <= 0.f)
            {
                BossAction = TEXT("idle");
                BossCastLabel.Reset();
                AiTimer = bP2 ? 1.5f : 2.0f;
            }
        }
        else
        {
            AiTimer -= Dt;
            const float OrbitAngle = FMath::Atan2(MyLoc.Y - GM->ArenaCenter.Y, MyLoc.X - GM->ArenaCenter.X) + Dt * 0.7f;
            const FVector Goal = GM->ArenaCenter + FVector(FMath::Cos(OrbitAngle) * 420.0, FMath::Sin(OrbitAngle) * 290.0, 0.0);
            const FVector OrbitDir = (Goal - MyLoc).GetSafeNormal2D();
            HorizontalVelocity = FMath::VInterpTo(HorizontalVelocity, OrbitDir * (MoveSpeedCmPerSec * SlowMult), Dt, 3.f);

            if (AiTimer <= 0.f)
            {
                BossActionStep = (BossActionStep + 1) % 3;
                const int32 EggCount = GM->GetAliveBossEggCount();
                if (BossActionStep == 0 && EggCount < 2)
                {
                    const int32 SpawnN = bP2 ? 3 : 2;
                    const float HpScale = GM->GetRoomHpScale(GM->GetCurrentRoom());
                    for (int32 K = 0; K < SpawnN; ++K)
                    {
                        const float A = EnemyRoll(*this, 0.f, 2.f * PI);
                        const FVector EggPos = GM->ClampToArena(GM->ArenaCenter + FVector(FMath::Cos(A) * 560.0, FMath::Sin(A) * 380.0, 0.0));
                        GM->SpawnEnemy(EZMRogueEnemyType::BossEgg, EggPos, HpScale, this);
                    }
                    GM->PushFloatingText(MyLoc + FVector(0.0, 0.0, 115.0), TEXT("产下晶卵 · Q 扑砸可一口吞噬!"), FLinearColor(0.29f, 0.87f, 0.50f), 1.2f);
                    AiTimer = 1.6f;
                }
                else if (BossActionStep == 1)
                {
                    BossAction = TEXT("spiral");
                    BossSubTimer = bP2 ? 2.5f : 2.1f;
                    WindupRemaining = 0.1f;
                    BossCastLabel = TEXT("施放：螺旋棱镜弹幕");
                }
                else
                {
                    BossAction = TEXT("laser_windup");
                    WindupRemaining = 1.65f;
                    const float BaseA = FMath::Atan2(PlayerLoc.Y - MyLoc.Y, PlayerLoc.X - MyLoc.X);
                    const int32 Beams = bP2 ? 4 : 2;
                    for (int32 K = 0; K < Beams; ++K)
                    {
                        const float BeamAngle = BaseA + (static_cast<float>(K) / static_cast<float>(Beams)) * PI;
                        GM->SpawnBossHazard(
                            EZMRogueHazardKind::PrismLaser,
                            MyLoc,
                            42.f,
                            FMath::RoundToFloat(18.f * GM->GetEnemyDamageScale()),
                            1.05f,
                            0.55f,
                            BeamAngle);
                    }
                    BossCastLabel = TEXT("蓄力：十字棱镜激光扫射！");
                }
            }
        }
        return;
    }

    // Boss 3: Abyssal Dragonblood Core
    if (BossAction == TEXT("vortex_windup"))
    {
        WindupRemaining -= Dt;
        HorizontalVelocity *= FMath::Exp(-Dt * 10.f);
        BossCastLabel = FString::Printf(TEXT("[!] 吸胶回血预警 %.1fs · 快按 [E] 回抽打断！"), FMath::Max(0.f, WindupRemaining));
        if (WindupRemaining <= 0.f)
        {
            BossAction = TEXT("vortex");
            VortexRemaining = 2.0f;
            VortexEatenCount = 0;
            BossCastLabel = TEXT("吸胶回血中 · 按 [E] 立刻回抽可打断！");
        }
    }
    else if (BossAction == TEXT("vortex"))
    {
        VortexRemaining -= Dt;
        HorizontalVelocity *= FMath::Exp(-Dt * 8.f);

        // Pull player inward during Normal state
        if (Player->GetActionState() == ESlimeActionState::Normal && !Player->IsDead())
        {
            const FVector PullDir = (MyLoc - PlayerLoc).GetSafeNormal2D();
            if (UCharacterMovementComponent* Move = Player->GetCharacterMovement())
            {
                Move->Velocity.X += PullDir.X * 680.0 * static_cast<double>(Dt);
                Move->Velocity.Y += PullDir.Y * 680.0 * static_cast<double>(Dt);
            }
        }

        // Pull un-recalled blobs toward Boss and heal (capped at 5 blobs per vortex!)
        if (USlimeCombatComponent* Combat = Player->GetCombatSystem())
        {
            const int32 EatenNow = Combat->PullAndConsumeUnrecalledBlobs(MyLoc, 450.f, BodyRadiusCm + 14.f, Dt);
            for (int32 K = 0; K < EatenNow; ++K)
            {
                if (VortexEatenCount < 5)
                {
                    VortexEatenCount += 1;
                    const float Heal = FMath::RoundToFloat(MaxHealth * 0.014f);
                    CurrentHealth = FMath::Min(MaxHealth, CurrentHealth + Heal);
                    GM->PushFloatingText(
                        MyLoc + FVector(0.0, 0.0, 110.0),
                        FString::Printf(TEXT("吞噬黏液回血 +%.0f"), Heal),
                        FLinearColor(0.98f, 0.44f, 0.52f),
                        1.05f);
                }
            }
        }

        if (VortexRemaining <= 0.f)
        {
            BossAction = TEXT("idle");
            BossCastLabel.Reset();
            AiTimer = bP2 ? 1.55f : 2.0f;
        }
    }
    else if (BossAction == TEXT("slam_seq"))
    {
        WindupRemaining -= Dt;
        HorizontalVelocity *= FMath::Exp(-Dt * 10.f);
        if (WindupRemaining <= 0.f)
        {
            GM->SpawnBossHazard(
                EZMRogueHazardKind::GroundSlam,
                PlayerLoc,
                bP2 ? 195.f : 165.f,
                FMath::RoundToFloat(18.f * GM->GetEnemyDamageScale()),
                0.78f,
                0.22f);
            SlamChargesLeft -= 1;
            if (SlamChargesLeft > 0)
            {
                WindupRemaining = 0.55f;
            }
            else
            {
                BossAction = TEXT("idle");
                BossCastLabel.Reset();
                AiTimer = 2.0f;
            }
        }
    }
    else
    {
        AiTimer -= Dt;
        HorizontalVelocity = FMath::VInterpTo(HorizontalVelocity, DirToP * (MoveSpeedCmPerSec * SlowMult), Dt, 4.f);
        if (AiTimer <= 0.f)
        {
            BossActionStep = (BossActionStep + 1) % 3;
            if (BossActionStep == 0)
            {
                BossAction = TEXT("vortex_windup");
                WindupRemaining = 1.25f;
                VortexEatenCount = 0;
                BossCastLabel = TEXT("[!] 吸胶回血预警 · 快按 [E] 回抽打断！");
                GM->PushFloatingText(MyLoc + FVector(0.0, 0.0, 125.0), TEXT("[!] 准备吸胶回血！快按 [E] 回抽！"), FLinearColor(0.99f, 0.88f, 0.28f), 1.32f);
                UZMCombatAudioSubsystem::Play(GetWorld(), EZMCombatSfx::BossTelegraph, 1.0f, 1.0f);
            }
            else if (BossActionStep == 1)
            {
                const int32 PoolN = bP2 ? 4 : 3;
                for (int32 K = 0; K < PoolN; ++K)
                {
                    const FVector PoolPos = GM->ClampToArena(PlayerLoc + FVector(EnemyRoll(*this, -280.f, 280.f), EnemyRoll(*this, -220.f, 220.f), 0.0));
                    GM->SpawnBossHazard(
                        EZMRogueHazardKind::DragonPool,
                        PoolPos,
                        128.f,
                        FMath::RoundToFloat(11.f * GM->GetEnemyDamageScale()),
                        0.85f,
                        5.2f);
                }
                GM->PushFloatingText(MyLoc + FVector(0.0, 0.0, 115.0), TEXT("龙血灼烧池 · 跳跃或扑砸跨区!"), FLinearColor(0.98f, 0.57f, 0.24f), 1.15f);
                AiTimer = bP2 ? 1.5f : 1.95f;
            }
            else
            {
                BossAction = TEXT("slam_seq");
                SlamChargesLeft = 3;
                WindupRemaining = 0.25f;
                BossCastLabel = TEXT("施放：裂地三连砸！");
            }
        }
    }
}

void AZMRogueEnemy::UpdateVisualAppearance(float Dt)
{
    if (bUseBalkVisual)
    {
        UpdateBalkVisual(Dt);
        return;
    }
    if (!BodyMesh) return;

    VisualAnimTime += Dt;
    const float FlashAlpha = FMath::Clamp(HitFlashRemaining / 0.14f, 0.f, 1.f);

    // Alive procedural body motion (hover/breathe + hit squash + windup lean)
    const float BreathFreq = IsBoss() ? 3.2f : ((EnemyType == EZMRogueEnemyType::BossEgg) ? 5.5f : 4.8f);
    const float Wave = FMath::Sin(VisualAnimTime * BreathFreq);
    const float HoverZ = (EnemyType == EZMRogueEnemyType::BossPrismQueen || EnemyType == EZMRogueEnemyType::Spitter) ? (Wave * 8.f + 6.f) : (FMath::Abs(Wave) * 3.5f);
    const float HitPop = 1.f + FlashAlpha * 0.12f;
    const float SquashXY = (1.f + Wave * 0.04f) * HitPop;
    const float StretchZ = (1.f - Wave * 0.04f) * (1.f - FlashAlpha * 0.06f);
    BodyMesh->SetRelativeLocation(FVector(0.0, 0.0, BaseBodyZ + HoverZ));
    BodyMesh->SetRelativeScale3D(FVector(BaseMeshScale.X * SquashXY, BaseMeshScale.Y * SquashXY, BaseMeshScale.Z * StretchZ));
    BodyMesh->SetRelativeRotation(FRotator(WindupRemaining > 0.f ? -12.f : (ChargingRemaining > 0.f ? -18.f : 0.f), 0.f, 0.f));

    if (CrownOrShieldMesh)
    {
        if (EnemyType == EZMRogueEnemyType::BossJuggernaut)
        {
            CrownOrShieldMesh->SetVisibility(BossShield > 0.5f);
            CrownOrShieldMesh->SetRelativeRotation(FRotator(0.f, VisualAnimTime * 85.f, 0.f));
        }
        else if (CrownOrShieldMesh->IsVisible())
        {
            const float SpinRate = IsVortexWarningOrActive() ? 240.f : 72.f;
            CrownOrShieldMesh->SetRelativeRotation(FRotator(0.f, VisualAnimTime * SpinRate, 0.f));
        }
    }

    if (BodyMID)
    {
        FLinearColor BaseCol = FLinearColor(0.24f, 0.34f, 0.52f);
        switch (EnemyType)
        {
        case EZMRogueEnemyType::Crawler:        BaseCol = FLinearColor(0.24f, 0.36f, 0.58f); break;
        case EZMRogueEnemyType::Spitter:        BaseCol = FLinearColor(0.45f, 0.22f, 0.62f); break;
        case EZMRogueEnemyType::Golem:          BaseCol = FLinearColor(0.28f, 0.31f, 0.38f); break;
        case EZMRogueEnemyType::BossEgg:        BaseCol = FLinearColor(0.42f, 0.14f, 0.58f); break;
        case EZMRogueEnemyType::BossClone:      BaseCol = FLinearColor(0.65f, 0.14f, 0.18f); break;
        case EZMRogueEnemyType::BossJuggernaut: BaseCol = (BossPhase == 2) ? FLinearColor(0.45f, 0.18f, 0.18f) : FLinearColor(0.22f, 0.26f, 0.38f); break;
        case EZMRogueEnemyType::BossPrismQueen: BaseCol = (BossPhase == 2) ? FLinearColor(0.55f, 0.14f, 0.68f) : FLinearColor(0.32f, 0.14f, 0.52f); break;
        case EZMRogueEnemyType::BossDragonCore: BaseCol = (BossPhase == 2) ? FLinearColor(0.72f, 0.10f, 0.12f) : FLinearColor(0.42f, 0.06f, 0.08f); break;
        }
        if (ShredRemaining > 0.f)
        {
            BaseCol = FLinearColor::LerpUsingHSV(BaseCol, FLinearColor(0.92f, 0.22f, 0.42f), 0.45f);
        }
        const FLinearColor FinalCol = FMath::Lerp(BaseCol, FLinearColor::White, FlashAlpha);
        BodyMID->SetVectorParameterValue(TEXT("Color"), FinalCol);
        if (AccentMID)
        {
            const FLinearColor AccentCol = (EnemyType == EZMRogueEnemyType::BossDragonCore || EnemyType == EZMRogueEnemyType::BossClone)
                ? FLinearColor(0.86f, 0.78f, 0.64f)
                : FMath::Lerp(BaseCol * 1.45f, FLinearColor(0.40f, 0.90f, 1.0f), 0.35f);
            AccentMID->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(AccentCol, FLinearColor::White, FlashAlpha));
        }
        if (CrownMID)
        {
            const FLinearColor CrownCol = (EnemyType == EZMRogueEnemyType::BossJuggernaut)
                ? FLinearColor(0.22f, 0.82f, 1.0f)
                : (EnemyType == EZMRogueEnemyType::BossDragonCore ? FLinearColor(1.0f, 0.22f, 0.28f) : FLinearColor(0.86f, 0.45f, 1.0f));
            CrownMID->SetVectorParameterValue(TEXT("Color"), FMath::Lerp(CrownCol, FLinearColor::White, FlashAlpha));
        }
    }

    if (EyeMID)
    {
        FLinearColor EyeCol = FLinearColor(1.0f, 0.65f, 0.15f);
        if (IsBossExecuteReady()) EyeCol = FLinearColor(0.28f, 0.96f, 0.50f);
        else if (PhaseInvulnRemaining > 0.f) EyeCol = FLinearColor(1.0f, 0.88f, 0.25f);
        else if (WindupRemaining > 0.f || IsBoss()) EyeCol = FLinearColor(0.98f, 0.26f, 0.42f);
        EyeMID->SetVectorParameterValue(TEXT("Color"), EyeCol);
    }
}

void AZMRogueEnemy::UpdateBalkVisual(float Dt)
{
    if (!BalkMesh || bDead) return;

    if (BalkRingRecoverRemaining > 0.f) BalkRingRecoverRemaining = FMath::Max(0.f, BalkRingRecoverRemaining - Dt);
    if (BalkHitAnimRemaining > 0.f) BalkHitAnimRemaining = FMath::Max(0.f, BalkHitAnimRemaining - Dt);

    const float Speed2D = static_cast<float>(HorizontalVelocity.Size2D());
    FName DesiredState = TEXT("idle");
    UAnimSequence* DesiredAnim = BalkAnimIdle;
    bool bLoop = true;
    float PlayRate = 1.0f;

    if (BossAction == TEXT("charge_windup") && BalkAnimChargeWindup)
    {
        DesiredState = TEXT("charge_windup");
        DesiredAnim = BalkAnimChargeWindup;
        bLoop = false;
        if (BalkAnimState != DesiredState) BalkStateDuration = FMath::Max(0.2f, WindupRemaining);
        PlayRate = BalkAnimChargeWindup->GetPlayLength() / FMath::Max(0.2f, BalkStateDuration);
    }
    else if (BossAction == TEXT("charge") && BalkAnimCharge)
    {
        DesiredState = TEXT("charge");
        DesiredAnim = BalkAnimCharge;
        bLoop = true;
        PlayRate = (BossPhase == 2) ? 1.18f : 1.0f;
    }
    else if (BossAction == TEXT("ring_windup") && BalkAnimRingWindup)
    {
        DesiredState = TEXT("ring_windup");
        DesiredAnim = BalkAnimRingWindup;
        bLoop = false;
        if (BalkAnimState != DesiredState) BalkStateDuration = FMath::Max(0.2f, WindupRemaining);
        PlayRate = BalkAnimRingWindup->GetPlayLength() / FMath::Max(0.2f, BalkStateDuration);
    }
    else if (BalkRingRecoverRemaining > 0.f && BalkAnimRingRecover)
    {
        DesiredState = TEXT("ring_recover");
        DesiredAnim = BalkAnimRingRecover;
        bLoop = false;
        PlayRate = 1.0f;
    }
    else if (BalkHitAnimRemaining > 0.f && BalkAnimHit)
    {
        DesiredState = TEXT("hit");
        DesiredAnim = BalkAnimHit;
        bLoop = false;
        PlayRate = 1.0f;
    }
    else if (Speed2D > 35.f && BalkAnimMove)
    {
        DesiredState = TEXT("move");
        DesiredAnim = BalkAnimMove;
        bLoop = true;
        PlayRate = FMath::Clamp(Speed2D / 190.f, 0.55f, 1.65f);
    }

    if (DesiredAnim)
    {
        if (BalkAnimState != DesiredState)
        {
            BalkAnimState = DesiredState;
            BalkMesh->PlayAnimation(DesiredAnim, bLoop);
        }
        BalkMesh->SetPlayRate(PlayRate);
    }

    const float FlashAlpha = FMath::Clamp(HitFlashRemaining / 0.14f, 0.f, 1.f) * 0.28f;
    const bool bHot = (WindupRemaining > 0.f || ChargingRemaining > 0.f);
    const float EmissiveStr = ((BossPhase == 2) ? 3.8f : 2.5f) + (bHot ? 1.2f : 0.f);
    for (UMaterialInstanceDynamic* MID : BalkMIDs)
    {
        if (!MID) continue;
        MID->SetScalarParameterValue(TEXT("HitFlash"), FlashAlpha);
        MID->SetScalarParameterValue(TEXT("EmissiveStrength"), EmissiveStr);
    }
}

void AZMRogueEnemy::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);
    if (bDead) return;

    const float Dt = FMath::Clamp(DeltaSeconds, 0.f, 0.05f);
    if (HitFlashRemaining > 0.f) HitFlashRemaining = FMath::Max(0.f, HitFlashRemaining - Dt);
    if (ShredRemaining > 0.f) ShredRemaining = FMath::Max(0.f, ShredRemaining - Dt);
    if (StunRemaining > 0.f) StunRemaining = FMath::Max(0.f, StunRemaining - Dt);
    if (SplitHitWindowRemaining > 0.f) SplitHitWindowRemaining = FMath::Max(0.f, SplitHitWindowRemaining - Dt);
    if (BossStunImmuneRemaining > 0.f) BossStunImmuneRemaining = FMath::Max(0.f, BossStunImmuneRemaining - Dt);
    if (PhaseInvulnRemaining > 0.f) PhaseInvulnRemaining = FMath::Max(0.f, PhaseInvulnRemaining - Dt);

    UWorld* World = GetWorld();
    AZMRogueGameMode* GM = World ? Cast<AZMRogueGameMode>(World->GetAuthGameMode()) : nullptr;
    AZMPlayerCharacter* Player = GM ? GM->GetSlimePlayer() : nullptr;

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    FZMLabTickScope TickSample(GM && GM->Lab.bActive ? &GM->Lab : nullptr);
#endif
    // Dragonblood Burn DoT
    if (BurnRemaining > 0.f)
    {
        BurnRemaining = FMath::Max(0.f, BurnRemaining - Dt);
        BurnTickAccum += Dt;
        if (BurnTickAccum >= 0.5f)
        {
            BurnTickAccum = 0.f;
            const float RecallMult = (Player && Player->GetCombatSystem())
                ? FMath::Clamp(Player->GetCombatSystem()->BuildStats.RecallDamageMultiplier, 0.5f, 6.5f)
                : 1.f;
            FSlimeDamageInfo BurnHit;
            BurnHit.Damage = FMath::RoundToFloat(BurnDps * 0.5f * RecallMult);
            BurnHit.HitLocation = GetActorLocation();
            const float Applied = ReceiveSlimeDamage_Implementation(BurnHit);
            if (GM && Applied > 0.f)
            {
                GM->PushFloatingText(GetActorLocation() + FVector(0.0, 0.0, 65.0), FString::Printf(TEXT("%.0f"), Applied), FLinearColor(0.98f, 0.57f, 0.24f), 0.92f);
            }
            if (bDead) return;
        }
    }

#if !UE_BUILD_SHIPPING && !UE_BUILD_TEST
    // Keep damage, debuff timers and hit flashes running on stationary targets.
    if (GM && GM->Lab.bActive && GM->Lab.bFrozen)
    {
        HorizontalVelocity = FVector::ZeroVector;
        UpdateVisualAppearance(Dt);
        return;
    }
#endif

    // Slow from attached coating + walking over ground blobs
    bool bGroundSlow = false;
    float TurfSlow = 1.f;
    if (Player && Player->GetCombatSystem())
    {
        bGroundSlow = Player->GetCombatSystem()->IsOverlappingGroundBlob(GetActorLocation(), BodyRadiusCm);
        TurfSlow = Player->GetCombatSystem()->GetTurfSlowMultiplierAt(GetActorLocation(), IsBoss());
    }
    const float CoatSlow = ActiveCoatCount > 0 ? FMath::Max(0.42f, 1.f - static_cast<float>(ActiveCoatCount) * 0.18f) : 1.f;
    const float SlowMult = CoatSlow * (bGroundSlow ? 0.72f : 1.f) * TurfSlow;

    if (GM && IsValid(Player) && !Player->IsDead() && StunRemaining <= 0.f)
    {
        if (IsBoss())
        {
            TickBossAI(Dt, SlowMult, GM, Player);
        }
        else
        {
            TickRegularAI(Dt, SlowMult, GM, Player);
            if (bDead) return;
        }
    }
    else
    {
        HorizontalVelocity *= FMath::Exp(-Dt * 10.f);
    }

    // Enemy-to-enemy separation push
    FVector MyLoc = GetActorLocation();
    if (GM && EnemyType != EZMRogueEnemyType::BossEgg)
    {
        for (const TWeakObjectPtr<AZMRogueEnemy>& OtherWeak : GM->GetActiveEnemies())
        {
            AZMRogueEnemy* Other = OtherWeak.Get();
            if (!Other || Other == this || Other->bDead) continue;
            FVector Diff = MyLoc - Other->GetActorLocation();
            Diff.Z = 0.0;
            const double D = Diff.Size();
            const double MinD = static_cast<double>(BodyRadiusCm + Other->BodyRadiusCm + 8.f);
            if (D > 0.5 && D < MinD)
            {
                const double Push = (MinD - D) * 6.0 * static_cast<double>(Dt);
                MyLoc += (Diff / D) * Push;
            }
        }
    }

    if (GM && GM->Crowd.Num() > 0 && EnemyType != EZMRogueEnemyType::BossEgg)
        MyLoc += GM->Crowd.Separation(MyLoc, BodyRadiusCm) * Dt;
    MyLoc.X += HorizontalVelocity.X * Dt;
    MyLoc.Y += HorizontalVelocity.Y * Dt;
    if (GM)
    {
        const FVector Clamped = GM->ClampToArena(MyLoc, BodyRadiusCm + 16.f);
        MyLoc.X = Clamped.X;
        MyLoc.Y = Clamped.Y;
    }
    const float HalfH = CollisionCapsule ? CollisionCapsule->GetScaledCapsuleHalfHeight() : 54.f;
    if (GM) GroundZ = GM->GetArenaFloorZ();
    MyLoc.Z = static_cast<double>(GroundZ) + static_cast<double>(HalfH);
    // Unswept movement can pin the pawn against a solid wall or a closed gate.
    // Resolve that penetration on the enemy. Keep MyLoc for the original contact test.
    FVector Placement = MyLoc;
    if (const auto* Room = GM ? GM->ActiveRoom() : nullptr; Room && IsValid(Player) && !Player->IsDead())
    {
        const FVector PawnPos = Player->GetActorLocation();
        const auto* PawnCapsule = Player->GetCapsuleComponent();
        const double PawnRadius = PawnCapsule->GetScaledCapsuleRadius();
        const double PawnHalf = PawnCapsule->GetScaledCapsuleHalfHeight();
        const double EnemyRadius = CollisionCapsule->GetScaledCapsuleRadius();
        const double EnemyHalf = HalfH;
        // Exact tangency can repeatedly report a zero-depth penetration in CharacterMovement.
        constexpr double PullbackCm = 0.125;
        const FVector Start = GetActorLocation();
        auto ClearanceAt = [&](const FVector& EnemyPos)
        {
            return ZMRoomSeparation::HorizontalCapsuleClearance(
                EnemyRadius, EnemyHalf, PawnRadius, PawnHalf, PawnPos.Z - EnemyPos.Z, PullbackCm);
        };
        const double StartClearance = ClearanceAt(Start);
        auto ToPoint = [](const FVector& P) { return ZMRoomSeparation::FPoint{P.X, P.Y}; };
        const double AxisSum = FMath::Max(0.0, EnemyHalf - EnemyRadius) + FMath::Max(0.0, PawnHalf - PawnRadius);
        auto PawnAxisDistance = [&](const FVector& End)
        {
            return ZMRoomSeparation::MinimumCapsuleAxisDistanceSquared(
                ToPoint(Start - PawnPos), ToPoint(End - PawnPos),
                Start.Z - PawnPos.Z, End.Z - PawnPos.Z, AxisSum);
        };
        const double RadiusSum = EnemyRadius + PawnRadius + PullbackCm;
        // The 32cm foot-height threshold belongs to contact damage, not to
        // physical capsule collision. A low launch can still intersect the
        // rounded caps. Do not correct a true jump above the enemy capsule.
        // Puddle slide and hydro-lunge intentionally change Pawn response to
        // Ignore/Overlap. Their existing nonblocking traversal is not a pin.
        const bool bPawnBlocks = CollisionCapsule->IsQueryCollisionEnabled() && PawnCapsule->IsQueryCollisionEnabled() &&
            CollisionCapsule->GetCollisionResponseToChannel(PawnCapsule->GetCollisionObjectType()) == ECR_Block &&
            PawnCapsule->GetCollisionResponseToChannel(CollisionCapsule->GetCollisionObjectType()) == ECR_Block;
        // Only active physical rooms, only an actual current or predicted
        // blocking capsule-path penetration. The old endpoint/near-wall check
        // missed centre overlaps and a charge crossing both clear endpoints.
        const double DesiredAxisDist2 = bPawnBlocks ? PawnAxisDistance(MyLoc) : FMath::Square(RadiusSum);
        if (bPawnBlocks && DesiredAxisDist2 < FMath::Square(RadiusSum))
        {
            // A vertical adjustment is rare, but the maximum clearance over
            // the entire segment (not just its endpoints) remains conservative.
            FVector ClosestHeight = Start;
            ClosestHeight.Z = FMath::Clamp(PawnPos.Z, FMath::Min(Start.Z, MyLoc.Z), FMath::Max(Start.Z, MyLoc.Z));
            const double Separation = ClearanceAt(ClosestHeight);
            FCollisionQueryParams Query(SCENE_QUERY_STAT(ZMRoomEnemySeparation), false, this);
            Query.bFindInitialOverlaps = true;
            Query.AddIgnoredActor(Player);
            for (const TWeakObjectPtr<AZMRogueEnemy>& OtherWeak : GM->GetActiveEnemies())
                if (const AZMRogueEnemy* Other = OtherWeak.Get(); Other && Other != this)
                    Query.AddIgnoredActor(Other); // ordinary enemy soft separation remains in charge

            struct FBlockingNeighbour { FVector Position; double Radius, HalfHeight; };
            TArray<FBlockingNeighbour, TInlineAllocator<16>> Neighbours;
            bool bNeighboursReady = false;
            FRoomSeparationAudit Audit;
            int32 NeighbourBlocks = 0;
            const double MinPawnAxisDistance2 = FMath::Min(PawnAxisDistance(Start), FMath::Square(RadiusSum));
            auto IsNaturalSubsegment = [&](const FVector& End)
            {
                const FVector Motion = MyLoc - Start;
                const double T = Motion.SizeSquared() > UE_DOUBLE_SMALL_NUMBER
                    ? FVector::DotProduct(End - Start, Motion) / Motion.SizeSquared() : 0.0;
                return T >= -UE_DOUBLE_SMALL_NUMBER && T <= 1.0 + UE_DOUBLE_SMALL_NUMBER &&
                    End.Equals(Start + Motion * T, 0.001);
            };
            auto IsNeighbourSafe = [&](const FVector& End)
            {
                // Advance clipped to first pawn contact is a subset of the
                // old intended movement, not a new path through a neighbour.
                if (IsNaturalSubsegment(End)) return true;
                // Snapshot only if the cheap original-path clip was insufficient.
                if (!bNeighboursReady)
                {
                    bNeighboursReady = true;
                    for (const TWeakObjectPtr<AZMRogueEnemy>& OtherWeak : GM->GetActiveEnemies())
                    {
                        const AZMRogueEnemy* Other = OtherWeak.Get();
                        if (!Other || Other == this || Other->bDead) continue;
                        const UCapsuleComponent* Cap = Other->CollisionCapsule;
                        if (IsValid(Cap) && Cap->IsQueryCollisionEnabled() &&
                            Cap->GetCollisionResponseToChannel(CollisionCapsule->GetCollisionObjectType()) == ECR_Block &&
                            CollisionCapsule->GetCollisionResponseToChannel(Cap->GetCollisionObjectType()) == ECR_Block)
                            Neighbours.Add(FBlockingNeighbour{Other->GetActorLocation(),
                                Cap->GetScaledCapsuleRadius(), Cap->GetScaledCapsuleHalfHeight()});
                    }
                }
                for (const FBlockingNeighbour& N : Neighbours)
                {
                    auto Clearance = [&](double Z)
                    {
                        return ZMRoomSeparation::HorizontalCapsuleClearance(
                            EnemyRadius, EnemyHalf, N.Radius, N.HalfHeight, N.Position.Z - Z, 0.0);
                    };
                    const double ClosestZ = FMath::Clamp(N.Position.Z, FMath::Min(Start.Z, End.Z), FMath::Max(Start.Z, End.Z));
                    if (!ZMRoomSeparation::IsNovelNeighbourPathSafe(ToPoint(Start), ToPoint(End),
                        ToPoint(N.Position), Clearance(Start.Z), Clearance(ClosestZ)))
                    {
                        ++NeighbourBlocks;
                        return false;
                    }
                }
                return true;
            };
            const auto Resolve = ZMRoomSeparation::Choose(ToPoint(Start), ToPoint(MyLoc),
                ToPoint(PawnPos), Separation,
                [&](ZMRoomSeparation::FPoint P)
                {
                    return ToPoint(GM->ClampToArena(FVector(P.X, P.Y, MyLoc.Z), BodyRadiusCm + 16.f));
                },
                [&](ZMRoomSeparation::FPoint P, bool bFull)
                {
                    if (!bFull && (P - ToPoint(PawnPos)).SizeSquared() >= FMath::Square(StartClearance))
                        return false;
                    const FVector End(P.X, P.Y, bFull ? MyLoc.Z : Start.Z);
                    // The XY solver's conservative maximum clearance cannot
                    // stand in for the actual 3D path if capsule height changes.
                    if (PawnAxisDistance(End) < MinPawnAxisDistance2 - 1.e-6 ||
                        !IsNeighbourSafe(End)) return false;
                    return IsRoomSeparationPathClear(*GetWorld(), *Room, *CollisionCapsule,
                        Start, End, Query, bFull, GroundZ, Audit);
                });

            // If no full placement or strictly improving swept retreat is
            // available, keep the actual previous location and try next tick.
            // Never use the overlapping desired location as the fallback.
            Placement = Resolve.Result == ZMRoomSeparation::EResult::Held
                ? Start : FVector(Resolve.Position.X, Resolve.Position.Y,
                    Resolve.Result == ZMRoomSeparation::EResult::Separated ? MyLoc.Z : Start.Z);
            UE_LOG(LogZMRoomSeparation, Verbose,
                TEXT("R02_SEPARATION enemy=%s foot=%.2f pawnR=%.3f pawnH=%.3f enemyR=%.3f enemyH=%.3f start=%.3f desired=%.3f required=%.3f final=%.3f axisPath=%.3f axisFinalPath=%.3f axisRequired=%.3f result=%d candidates=%d sweeps=%d endpointBlocks=%d sweepBlocks=%d floorContacts=%d neighbourBlocks=%d"),
                *GetName(), PawnPos.Z - PawnHalf - GroundZ, PawnRadius, PawnHalf, EnemyRadius, EnemyHalf,
                FVector::Dist2D(Start, PawnPos), FVector::Dist2D(MyLoc, PawnPos), Separation,
                FVector::Dist2D(Placement, PawnPos), FMath::Sqrt(DesiredAxisDist2),
                FMath::Sqrt(PawnAxisDistance(Placement)), RadiusSum, static_cast<int32>(Resolve.Result),
                Audit.Candidates, Audit.Sweeps, Audit.EndpointBlocks, Audit.SweepBlocks, Audit.FloorContacts, NeighbourBlocks);
        }
    }
    SetActorLocation(Placement);

    if (IsValid(Player) && EnemyType != EZMRogueEnemyType::BossEgg)
    {
        FVector Face = (WindupRemaining > 0.f || ChargingRemaining > 0.f) ? ChargeDir : (Player->GetActorLocation() - MyLoc).GetSafeNormal2D();
        if (!Face.IsNearlyZero())
        {
            SetActorRotation(FRotator(0.f, Face.Rotation().Yaw, 0.f));
        }
    }

    // Contact damage against Player (jumpable over low enemies)
    if (GM && IsValid(Player) && !Player->IsDead() && EnemyType != EZMRogueEnemyType::BossEgg)
    {
        const float FootZ = Player->GetCapsuleComponent()
            ? static_cast<float>(Player->GetActorLocation().Z - Player->GetCapsuleComponent()->GetScaledCapsuleHalfHeight())
            : static_cast<float>(Player->GetActorLocation().Z);
        const float PlayerZAbove = FootZ - GroundZ;
        const double ContactDist = static_cast<double>(BodyRadiusCm + 32.f);
        if (PlayerZAbove < 32.f && FVector::Dist2D(MyLoc, Player->GetActorLocation()) < ContactDist)
        {
            const FVector KnockDir = (Player->GetActorLocation() - MyLoc).GetSafeNormal2D();
            const float BaseContact = IsBoss() ? 17.f : ((EnemyType == EZMRogueEnemyType::Golem) ? 14.f : 7.f);
            Player->ApplySlimePlayerDamage(FMath::RoundToFloat(BaseContact * GM->GetEnemyDamageScale()), KnockDir * 420.f);
        }
    }

    UpdateVisualAppearance(Dt);
}
