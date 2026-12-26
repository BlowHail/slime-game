#pragma once

#include "CoreMinimal.h"
#include "GameFramework/HUD.h"
#include "ZMRogueHUD.generated.h"

class SZMRogueOverlay;
class SWidget;

/**
 * Roguelike HUD combining:
 * 1. Full Slate overlay (Status gauges, Boss HP bar, 6-slot Skill Dock, 3-Choice Draft Modal, Run Summary/Death Modal)
 * 2. Projected 3D world-space combat cues (Enemy HP bars with emerald devour threshold, floating damage numbers,
 *    enemy charge/spit telegraphs, Boss 3 Vortex blob tethers + [E] callout, Boss 2 Egg tethers, Lunge charge arrow).
 */
UCLASS()
class ZM_API AZMRogueHUD : public AHUD
{
    GENERATED_BODY()

public:
    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void DrawHUD() override;

private:
    TSharedPtr<SZMRogueOverlay> OverlayWidget;
    TSharedPtr<SWidget> ViewportContainer;

    void DrawProjectedText(const FVector2D& ScreenPos, const FString& Text, const FLinearColor& Color, float FontSize, bool bCentered = true);
    void DrawGroundLine(const FVector& A, const FVector& B, const FLinearColor& Color, float Width);
    void DrawGroundCircle(const FVector& Center, float Radius, const FLinearColor& Color, float Width);
    void DrawHazards(class AZMRogueGameMode* GM);
    void DrawWorldEnemyOverlays(class AZMRogueGameMode* GM, class AZMPlayerCharacter* Player);
    void DrawWorldFloatingTexts(class AZMRogueGameMode* GM);
    void DrawPlayerLungeGauge(class AZMPlayerCharacter* Player);
};
