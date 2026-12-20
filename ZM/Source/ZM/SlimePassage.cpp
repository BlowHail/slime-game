#include "SlimePassage.h"

#include "Components/ArrowComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMeshActor.h"

USlimePassageComponent::USlimePassageComponent()
{
    SetCollisionEnabled(ECollisionEnabled::QueryOnly);
    SetCollisionObjectType(ECC_WorldDynamic);
    SetCollisionResponseToAllChannels(ECR_Ignore);
    SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
    SetGenerateOverlapEvents(true);
    SetCanEverAffectNavigation(false);
    ShapeColor = FColor(35, 225, 177);
}

bool USlimePassageComponent::GetRoute(const FVector& Start, const FVector& Input, double Radius, double HalfHeight, FVector& Exit, bool bIsPuddle) const
{
    if (!bPassageEnabled || (bRequirePuddle && !bIsPuddle) || Input.SizeSquared2D() < 0.04 || GetUpVector().Z < 0.999) return false;
    const FVector Axis = GetForwardVector();
    const FVector Delta = Start - GetComponentLocation();
    const double X = FVector::DotProduct(Delta, Axis);
    const double Sign = X < 0 ? 1.0 : -1.0;
    const double MinDot = bIsPuddle ? 0.55 : 0.65;
    if ((!bBidirectional && Sign < 0) || Sign * FVector::DotProduct(Input.GetSafeNormal2D(), Axis) < MinDot)
        return false;

    // Filter side contacts, other floors and input before reaching the entrance.
    const FVector Scale = GetComponentScale().GetAbs();
    const double Face = PassageLength * Scale.X * 0.5;
    const double Lateral = FMath::Abs(FVector::DotProduct(Delta, GetRightVector()));
    const double EntryMargin = bIsPuddle ? 20.0 : 14.0;
    if (FMath::Abs(X) < Face || FMath::Abs(X) > Face + Radius + EntryMargin ||
        Lateral > PassageWidth * Scale.Y * 0.5 ||
        FMath::Abs(Start.Z - HalfHeight - GetOwner()->GetActorLocation().Z) > 18.0)
        return false;

    Exit = GetComponentLocation() + Axis * Sign * (Face + Radius + 12.0);
    Exit.Z = Start.Z;
    return true;
}

ASlimePassage::ASlimePassage()
{
    RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
    PassageComponent = CreateDefaultSubobject<USlimePassageComponent>(TEXT("PassageComponent"));
    PassageComponent->SetupAttachment(RootComponent);

    Gate = CreateDefaultSubobject<UBoxComponent>(TEXT("Gate"));
    Gate->SetupAttachment(RootComponent);
    Gate->SetCollisionProfileName(TEXT("InvisibleWall"));
    Gate->SetGenerateOverlapEvents(false);
    Gate->CanCharacterStepUpOn = ECB_No;

    PassageMesh = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("PassageMesh"));
    PassageMesh->SetupAttachment(RootComponent);
    PassageMesh->SetCollisionProfileName(TEXT("NoCollision"));
    PassageMesh->SetGenerateOverlapEvents(false);
    PassageMesh->SetCanEverAffectNavigation(false);

#if WITH_EDITORONLY_DATA
    ArrowA = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("Arrow_A"));
    ArrowB = CreateEditorOnlyDefaultSubobject<UArrowComponent>(TEXT("Arrow_B"));
    for (auto* Arrow : {ArrowA.Get(), ArrowB.Get()})
    {
        if (!Arrow) continue;
        Arrow->SetupAttachment(RootComponent);
        Arrow->ArrowSize = 0.6f;
        Arrow->ArrowLength = 80.f;
    }
#endif
}

void ASlimePassage::OnConstruction(const FTransform& Transform)
{
    Super::OnConstruction(Transform);
    const float X = PassageComponent->PassageLength * 0.5f;
    const float Y = PassageComponent->PassageWidth * 0.5f;
    PassageComponent->SetRelativeLocation(FVector(0,0,55));
    PassageComponent->SetBoxExtent(FVector(X + 20,Y,55));
    Gate->SetRelativeLocation(FVector(0,0,90));
    Gate->SetBoxExtent(FVector(X,Y,90));

    const ESlimePassageType Type = PassageComponent->PassageType;
    PassageMesh->SetStaticMesh(Type == ESlimePassageType::Hole ? HoleMesh.Get() :
        Type == ESlimePassageType::Grate ? GrateMesh.Get() : GroundCrackMesh.Get());
    PassageMesh->SetRelativeScale3D(FVector(X/32.f, Y/70.f, 1.f));
#if WITH_EDITORONLY_DATA
    if (ArrowA && ArrowB)
    {
        ArrowA->SetRelativeLocation(FVector(-X-45,0,15));
        ArrowA->ArrowColor = FColor(0,225,175);
        ArrowB->SetRelativeLocationAndRotation(FVector(X+45,0,15), FRotator(0,180,0));
        ArrowB->ArrowColor = FColor(255,172,67);
        ArrowB->SetVisibility(PassageComponent->bBidirectional);
    }
#endif
}