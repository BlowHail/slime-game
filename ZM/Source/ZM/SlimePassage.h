#pragma once

#include "CoreMinimal.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Actor.h"
#include "SlimePassage.generated.h"

class UArrowComponent;
class UStaticMeshComponent;
class AStaticMeshActor;

UENUM(BlueprintType)
enum class ESlimePassageType : uint8
{
    Hole UMETA(DisplayName="洞口"),
    Grate UMETA(DisplayName="栅栏"),
    GroundCrack UMETA(DisplayName="特殊地缝")
};

/** Authored entry zone. Local +X is A to B. The pivot is at floor level. */
UCLASS(ClassGroup=(Slime), meta=(DisplayName="史莱姆通道"))
class ZM_API USlimePassageComponent : public UBoxComponent
{
    GENERATED_BODY()
public:
    USlimePassageComponent();

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Passage", meta=(DisplayName="通行类型"))
    ESlimePassageType PassageType = ESlimePassageType::Hole;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Passage", meta=(DisplayName="通行宽度", ClampMin="20", Units="cm"))
    float PassageWidth = 140.f;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Passage", meta=(DisplayName="通行长度（墙厚）", ClampMin="8", Units="cm"))
    float PassageLength = 64.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Passage", meta=(DisplayName="通行速度", ClampMin="50", Units="cm/s"))
    float PassageSpeed = 380.f;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Passage", meta=(DisplayName="允许双向通行"))
    bool bBidirectional = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Passage", meta=(DisplayName="启用通行"))
    bool bPassageEnabled = true;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Passage", meta=(DisplayName="需化滩穿过"))
    bool bRequirePuddle = false;

    /** Optional. Select only the wall segment containing this passage, never the entire room. */
    UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="Passage", meta=(DisplayName="所在墙段（可选）"))
    TObjectPtr<AStaticMeshActor> WallSegment;

    bool GetRoute(const FVector& Start, const FVector& Input, double Radius, double HalfHeight, FVector& Exit, bool bIsPuddle = false) const;
};

/** Blueprint base. Only this gate and an explicitly selected wall can be crossed. */
UCLASS()
class ZM_API ASlimePassage : public AActor
{
    GENERATED_BODY()
public:
    ASlimePassage();
    virtual void OnConstruction(const FTransform& Transform) override;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Passage")
    TObjectPtr<USlimePassageComponent> PassageComponent;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Passage")
    TObjectPtr<UBoxComponent> Gate;

    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Passage")
    TObjectPtr<UStaticMeshComponent> PassageMesh;

    /** Optional meshes. Local size 64 x 140 cm, origin on the ground. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Passage|Appearance")
    TObjectPtr<UStaticMesh> HoleMesh;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Passage|Appearance")
    TObjectPtr<UStaticMesh> GrateMesh;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Passage|Appearance")
    TObjectPtr<UStaticMesh> GroundCrackMesh;

#if WITH_EDITORONLY_DATA
    UPROPERTY()
    TObjectPtr<UArrowComponent> ArrowA;
    UPROPERTY()
    TObjectPtr<UArrowComponent> ArrowB;
#endif
};