#include "ZMRogueHUD.h"

#include "CanvasItem.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "SlimeCombatComponent.h"
#include "Styling/CoreStyle.h"
#include "Widgets/SWeakWidget.h"
#include "ZMPlayerCharacter.h"
#include "ZMPlayerController.h"
#include "ZMRogueEnemy.h"
#include "ZMRogueGameMode.h"
#include "ZMRogueRoom.h"
#include "ZMRogueHazard.h"
#include "SZMRogueOverlay.h"

void AZMRogueHUD::BeginPlay()
{
    Super::BeginPlay();

    if (GEngine && GEngine->GameViewport)
    {
        AZMRogueGameMode* GM = GetWorld() ? Cast<AZMRogueGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;
        SAssignNew(OverlayWidget, SZMRogueOverlay)
            .GameMode(GM);

        ViewportContainer = SNew(SWeakWidget).PossiblyNullContent(OverlayWidget.ToSharedRef());
        GEngine->GameViewport->AddViewportWidgetContent(ViewportContainer.ToSharedRef(), 15);
    }
}

void AZMRogueHUD::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    if (GEngine && GEngine->GameViewport && ViewportContainer.IsValid())
    {
        GEngine->GameViewport->RemoveViewportWidgetContent(ViewportContainer.ToSharedRef());
    }
    ViewportContainer.Reset();
    OverlayWidget.Reset();
    Super::EndPlay(EndPlayReason);
}

void AZMRogueHUD::DrawProjectedText(const FVector2D& ScreenPos, const FString& Text, const FLinearColor& Color, float FontSize, bool bCentered)
{
    if (!Canvas || Text.IsEmpty()) return;

    // Canvas validates UFont before consulting the Slate style. A composite
    // CoreStyle font on its own has no FontObject and silently drops all tags.
    if (!GEngine || !GEngine->GetSmallFont()) return;
    FCanvasTextItem Item(ScreenPos, FText::FromString(Text), GEngine->GetSmallFont(), Color);
    Item.SlateFontInfo = FCoreStyle::GetDefaultFontStyle("Bold", FMath::Clamp(FMath::RoundToInt(FontSize), 9, 32));
    Item.bCentreX = bCentered;
    Item.bCentreY = true;
    Item.EnableShadow(FLinearColor(0.f, 0.f, 0.f, 0.82f), FVector2D(1.5f, 1.5f));
    Canvas->DrawItem(Item);
}

void AZMRogueHUD::DrawGroundLine(const FVector& A, const FVector& B, const FLinearColor& Color, float Width)
{
    const FVector Start = Project(A), End = Project(B);
    if (Start.Z > 0 && End.Z > 0) DrawLine(Start.X, Start.Y, End.X, End.Y, Color, Width);
}

void AZMRogueHUD::DrawGroundCircle(const FVector& Center, float Radius, const FLinearColor& Color, float Width)
{
    if (Radius < 1.f) return;
    // Cache a unit circle; project each vertex once to preserve perspective on the ground.
    static const auto Points = []()
    {
        TArray<FVector> Ring;
        for (int32 I = 0; I < 40; ++I)
        {
            const float Angle = I * UE_TWO_PI / 40.f;
            Ring.Emplace(FMath::Cos(Angle), FMath::Sin(Angle), 0.);
        }
        return Ring;
    }();
    FVector Prev = Project(Center + Points.Last() * Radius);
    for (const FVector& Point : Points)
    {
        const FVector Next = Project(Center + Point * Radius);
        if (Prev.Z > 0 && Next.Z > 0) DrawLine(Prev.X, Prev.Y, Next.X, Next.Y, Color, Width);
        Prev = Next;
    }
}

void AZMRogueHUD::DrawHazards(AZMRogueGameMode* GM)
{
    for (const auto& Weak : GM->GetActiveHazards())
    {
        const AZMRogueHazard* H = Weak.Get();
        if (!H) continue;
        const FVector Origin = H->GetActorLocation();
        const float Extent = H->GetDangerExtent();
        const bool bActive = H->IsActivePhase();
        const float Progress = FMath::Min(1.f, H->GetAge() / FMath::Max(0.001f, H->GetTelegraphSeconds()));
        const FLinearColor Col = bActive ? FLinearColor(1.f, .09f, .11f, .93f) : FLinearColor(1.f, .56f, .08f, .88f);
        if (H->GetHazardKind() == EZMRogueHazardKind::ShockwaveRing)
        {
            const float R = H->GetCurrentRadiusCm();
            DrawGroundCircle(Origin, R + Extent, FLinearColor(1.f, .46f, .06f), 3.f);
            DrawGroundCircle(Origin, R - Extent, FLinearColor(1.f, .8f, .38f, .8f), 1.5f);
        }
        else if (H->GetHazardKind() == EZMRogueHazardKind::PrismLaser)
        {
            const float Angle = H->GetBeamAngleRad();
            const FVector Dir(FMath::Cos(Angle), FMath::Sin(Angle), 0.);
            const FVector Span = Dir * (2.f * FMath::Sqrt(FMath::Square(GM->ArenaHalfExtentX) + FMath::Square(GM->ArenaHalfExtentY)));
            const FVector Side(-Dir.Y * Extent, Dir.X * Extent, 0.);
            DrawGroundLine(Origin - Span + Side, Origin + Span + Side, Col, 2.f);
            DrawGroundLine(Origin - Span - Side, Origin + Span - Side, Col, 2.f);
            DrawGroundLine(Origin - Span, Origin + Span, Col, 1.f + 3.f * Progress);
        }
        else
        {
            DrawGroundCircle(Origin, Extent, Col, 2.f);
            if (!bActive) DrawGroundCircle(Origin, Extent * Progress, Col, 1.25f);
        }
    }
}

void AZMRogueHUD::DrawWorldEnemyOverlays(AZMRogueGameMode* GM, AZMPlayerCharacter* Player)
{
    if (!GM || !Canvas) return;

    const USlimeCombatComponent* Combat = Player ? Player->GetCombatSystem() : nullptr;
    AZMRogueEnemy* ActiveBoss = GM->GetActiveBoss();

    for (int32 I : GM->Crowd.Indices())
    {
        const auto& M = GM->Crowd.At(I);
        if (M.HP <= 0) continue;
        if (M.Windup > 0)
            DrawGroundLine(M.Pos, M.Pos + M.ChargeDir * 220., FLinearColor(1,.42f,.1f), 2.f);
        if (M.HP == M.MaxHP && !M.Coats && GM->Crowd.Num() > 12) continue;
        const FVector S = Project(M.Pos + FVector(0,0,86));
        if (S.Z <= 0) continue;
        const auto Ref = GM->Crowd.Target(*GM,I);
        const bool bEat = Combat && Combat->CanDevourRef(Ref, Player->GetDevourPreviewPower());
        const int32 Need = Combat ? Combat->ShredRequirementFor(Ref) : 3;
        const FLinearColor Green(.29f,.87f,.5f), Cyan(.06f,.79f,.92f);
        DrawRect(FLinearColor::Black, S.X-25, S.Y-1, 50, 8);
        DrawRect(bEat ? Green : FLinearColor(.96f,.25f,.37f), S.X-24, S.Y, 48.f*M.HP/M.MaxHP, 6);
        for (int32 K=0; K<FMath::Min(Need,M.Coats); ++K)
            DrawRect(M.Coats >= Need ? FLinearColor(1,.67f,.12f) : Cyan, S.X-24+K*48.f/Need, S.Y+8, 48.f/Need-1, 3);
        const TCHAR* Tag = bEat ? TEXT("Q 吞噬") : M.Shred > 0 ? TEXT("破甲") : M.Coats >= Need ? TEXT("E 绞杀") : nullptr;
        if (Tag) DrawProjectedText(FVector2D(S.X,S.Y-12), Tag, bEat ? Green : Cyan, 10, true);
    }

    for (const TWeakObjectPtr<AZMRogueEnemy>& EnemyWeak : GM->GetActiveEnemies())
    {
        AZMRogueEnemy* E = EnemyWeak.Get();
        if (!IsValid(E) || !IZMDamageable::Execute_IsTargetAlive(E)) continue;

        const FVector Loc = E->GetActorLocation();
        const float Radius = E->GetTargetRadiusCm_Implementation();

        if (E->IsBoss())
        {
            const FVector Floor(Loc.X, Loc.Y, GM->ArenaCenter.Z + 6.0);
            if (E->IsBossExecuteReady()) DrawGroundCircle(Floor, Radius + 24.f, FLinearColor(.2f, 1.f, .42f), 3.f);
            else if (E->GetBossShield() > 0.f) DrawGroundCircle(Floor, Radius + 18.f, FLinearColor(.12f, .69f, 1.f), 2.f);
            if (E->IsVortexWarningOrActive())
            {
                const bool bWarning = E->GetBossActionName() == TEXT("vortex_windup");
                const FLinearColor Danger = bWarning ? FLinearColor(1.f, .65f, .1f) : FLinearColor(1.f, .12f, .2f);
                DrawGroundCircle(Floor, 420.f, Danger, 1.5f);
                DrawGroundCircle(Floor, FMath::Lerp(420.f, Radius + 14.f, FMath::Frac(GetWorld()->GetTimeSeconds())), Danger, 2.f);
            }
        }

        // 1. Enemy Windup Aim Telegraph Line (projected 3D -> 2D)
        if (E->GetWindupRemaining() > 0.f && (!E->IsBoss() || E->GetBossActionName() == TEXT("charge_windup")))
        {
            const float LineLen = E->IsBoss() ? 680.f
                : ((E->GetEnemyType() == EZMRogueEnemyType::Golem) ? 310.f
                : ((E->GetEnemyType() == EZMRogueEnemyType::Spitter) ? 940.f : 220.f));
            const FVector Start = Project(Loc);
            const FVector End = Project(Loc + E->GetChargeDirection() * LineLen);
            if (Start.Z > 0.0 && End.Z > 0.0)
            {
                const FLinearColor LineCol = (E->GetEnemyType() == EZMRogueEnemyType::Spitter)
                    ? FLinearColor(0.75f, 0.52f, 0.99f, 0.85f)
                    : FLinearColor(0.96f, 0.25f, 0.37f, 0.88f);
                DrawLine(Start.X, Start.Y, End.X, End.Y, LineCol, E->IsBoss() ? 4.5f : 2.8f);
            }
        }

        // 2. Boss 2 Egg tether line to Boss
        if (E->GetEnemyType() == EZMRogueEnemyType::BossEgg && IsValid(ActiveBoss))
        {
            const FVector P0 = Project(Loc);
            const FVector P1 = Project(ActiveBoss->GetActorLocation());
            if (P0.Z > 0.0 && P1.Z > 0.0)
            {
                DrawLine(P0.X, P0.Y, P1.X, P1.Y, FLinearColor(0.75f, 0.52f, 0.99f, 0.55f), 2.5f);
            }
        }

        // 3. Boss 3 Vortex: danger tether lines to every un-recalled slime blob + bold [E] callout
        if (E->IsVortexWarningOrActive() && Player && Player->GetCombatSystem())
        {
            const bool bWarn = (E->GetBossActionName() == TEXT("vortex_windup"));
            const FVector BossScr = Project(Loc);
            if (BossScr.Z > 0.0)
            {
                TArray<FVector> BlobPositions;
                Player->GetCombatSystem()->GetUnrecalledBlobPositions(BlobPositions);
                const FLinearColor TetherCol = bWarn
                    ? FLinearColor(0.99f, 0.88f, 0.28f, 0.78f)
                    : FLinearColor(0.96f, 0.25f, 0.37f, 0.85f);
                for (const FVector& BPos : BlobPositions)
                {
                    const FVector BScr = Project(BPos);
                    if (BScr.Z > 0.0)
                    {
                        DrawLine(BossScr.X, BossScr.Y, BScr.X, BScr.Y, TetherCol, bWarn ? 2.4f : 3.2f);
                    }
                }

                const FVector CalloutWorld = Loc + FVector(0.0, 0.0, Radius + 95.0);
                const FVector CalloutScr = Project(CalloutWorld);
                if (CalloutScr.Z > 0.0)
                {
                    const FString Badge = Combat->GetReadyRecallBlobCount() == 0
                        ? TEXT("吸胶 · 先射出黏液再按 E")
                        : bWarn
                        ? FString::Printf(TEXT("[!] 吸胶回血 %.1fs · 按 [E] 回抽打断!"), FMath::Max(0.f, E->GetWindupRemaining()))
                        : TEXT("吸胶回血中 · 按 [E] 立刻回抽打断!");
                    DrawRect(bWarn ? FLinearColor(0.45f, 0.20f, 0.04f, 0.88f) : FLinearColor(0.52f, 0.07f, 0.20f, 0.88f),
                        CalloutScr.X - 148.f, CalloutScr.Y - 14.f, 296.f, 28.f);
                    DrawProjectedText(FVector2D(CalloutScr.X, CalloutScr.Y), Badge,
                        bWarn ? FLinearColor(1.0f, 0.94f, 0.54f) : FLinearColor(1.0f, 0.89f, 0.91f), 13.f, true);
                }
            }
        }

        // 4. Overhead HP Bar (non-Boss uses overhead bar; Boss uses top HUD bar)
        if (!E->IsBoss())
        {
            const FVector HeadScr = Project(Loc + FVector(0.0, 0.0, Radius + 52.0));
            if (HeadScr.Z > 0.0)
            {
                const float BarW = (E->GetEnemyType() == EZMRogueEnemyType::Golem || E->GetEnemyType() == EZMRogueEnemyType::BossClone) ? 68.f : 48.f;
                const float BarH = 6.f;
                const float Pct = FMath::Clamp(E->GetCurrentHealth() / FMath::Max(1.f, E->GetMaxHealth()), 0.f, 1.f);
                const bool bCanDevour = Combat && Combat->CanDevourTarget(E, Player->GetDevourPreviewPower());

                DrawRect(FLinearColor(0.f, 0.f, 0.f, 0.72f), HeadScr.X - BarW * 0.5f - 1.f, HeadScr.Y - 1.f, BarW + 2.f, BarH + 2.f);
                const FLinearColor FillCol = bCanDevour ? FLinearColor(0.29f, 0.87f, 0.50f, 0.95f) : FLinearColor(0.96f, 0.25f, 0.37f, 0.95f);
                DrawRect(FillCol, HeadScr.X - BarW * 0.5f, HeadScr.Y, BarW * Pct, BarH);

                if (Combat && E->GetCoatCount() > 0)
                {
                    const int32 Need = Combat->GetShredRequirement(E);
                    const bool bReady = E->GetCoatCount() >= Need;
                    const float Cell = BarW / Need;
                    for (int32 I = 0; I < Need; ++I)
                    {
                        const FLinearColor Dot = I >= E->GetCoatCount() ? FLinearColor(.05f,.08f,.1f) :
                            (bReady ? FLinearColor(1.f,.67f,.12f) : FLinearColor(.06f,.79f,.92f));
                        DrawRect(Dot, HeadScr.X - BarW * .5f + I * Cell, HeadScr.Y + BarH + 2.f, Cell - 1.f, 3.f);
                    }
                }

                // Compact status tags
                FString Tag;
                if (E->GetEnemyType() == EZMRogueEnemyType::BossEgg)
                {
                    Tag = FString::Printf(TEXT("Q吞 %.1fs"), FMath::Max(0.f, E->GetHatchTimer()));
                }
                else
                {
                    if (bCanDevour) Tag = TEXT("Q 吞噬");
                    else if (E->GetShredRemaining() > 0.f) Tag = TEXT("破甲");
                    else if (Combat && E->GetCoatCount() >= Combat->GetShredRequirement(E)) Tag = TEXT("E 绞杀");
                    else if (E->GetStunRemaining() > 0.f) Tag = TEXT("眩晕");
                    else if (E->GetBurnRemaining() > 0.f) Tag = TEXT("灼烧");
                }

                if (!Tag.IsEmpty())
                {
                    const FLinearColor TagCol = (E->GetEnemyType() == EZMRogueEnemyType::BossEgg)
                        ? FLinearColor(0.85f, 0.71f, 1.0f)
                        : (bCanDevour ? FLinearColor(.29f,.97f,.55f) : FLinearColor(0.49f, 0.95f, 0.88f));
                    DrawProjectedText(FVector2D(HeadScr.X, HeadScr.Y - 12.f), Tag, TagCol, 10.f, true);
                }
            }
        }
    }
}

void AZMRogueHUD::DrawWorldFloatingTexts(AZMRogueGameMode* GM)
{
    if (!GM || !Canvas) return;

    for (const FZMRogueFloatingText& FT : GM->GetFloatingTexts())
    {
        const FVector Scr = Project(FT.WorldPos);
        if (Scr.Z <= 0.0) continue;

        const float T = FMath::Clamp(FT.Age / FMath::Max(0.01f, FT.Lifetime), 0.f, 1.f);
        FLinearColor Col = FT.Color;
        Col.A = FMath::Clamp(1.f - T * T, 0.f, 1.f);
        // Leave space for the health bar and move older hits up by one line
        // per merge window, even when the camera is far from the target.
        const bool bDamage = FT.DamageTotal > 0.f;
        const float Offset = bDamage ? (FT.bRecall ? (FT.bBreak ? 84.f : 56.f) : -56.f) : 0.f;
        const float Rise = bDamage ? 54.f : 12.f;
        DrawProjectedText(FVector2D(Scr.X + Offset, Scr.Y - Rise * T), FT.Text, Col, 12.f * FT.Scale, true);
    }
}

void AZMRogueHUD::DrawPlayerLungeGauge(AZMPlayerCharacter* Player)
{
    if (!Player || !Player->IsChargingLunge() || !Canvas) return;

    const float Alpha = Player->GetLungeChargeAlpha();
    if (Alpha <= 0.05f) return;

    const FVector Origin = Player->GetActorLocation();
    const FVector Dir = Player->GetAimDirection().GetSafeNormal2D();
    const float Len = Player->GetLungeTravelEstimate(Alpha);
    const FVector P0 = Project(Origin + Dir * 40.0);
    const FVector P1 = Project(Origin + Dir * Len);
    if (P0.Z > 0.0 && P1.Z > 0.0)
    {
        const FLinearColor Col = (Alpha >= 0.75f)
            ? FLinearColor(1.0f, 0.92f, 0.45f, 0.92f)
            : FLinearColor(0.40f, 0.91f, 0.98f, 0.82f);
        DrawLine(P0.X, P0.Y, P1.X, P1.Y, Col, 4.f + Alpha * 5.f);
    }
}

void AZMRogueHUD::DrawHUD()
{
    Super::DrawHUD();

    AZMRogueGameMode* GM = GetWorld() ? Cast<AZMRogueGameMode>(GetWorld()->GetAuthGameMode()) : nullptr;
    if (!GM) return;

    AZMPlayerCharacter* Player = GM->GetSlimePlayer();
    if (!Canvas) return;
    if (GM->bEnableArenaBoundaryWalls)
    {
        const double Z = static_cast<double>(GM->GetArenaFloorZ()) + 5.0;
        const FVector C = GM->ArenaCenter;
        const double HX = static_cast<double>(GM->ArenaHalfExtentX);
        const double HY = static_cast<double>(GM->ArenaHalfExtentY);
        const FVector P0(C.X - HX, C.Y - HY, Z);
        const FVector P1(C.X + HX, C.Y - HY, Z);
        const FVector P2(C.X + HX, C.Y + HY, Z);
        const FVector P3(C.X - HX, C.Y + HY, Z);
        const FLinearColor BorderCol(0.24f, 0.78f, 0.90f, 0.34f);
        DrawGroundLine(P0, P1, BorderCol, 2.f);
        DrawGroundLine(P1, P2, BorderCol, 2.f);
        DrawGroundLine(P2, P3, BorderCol, 2.f);
        DrawGroundLine(P3, P0, BorderCol, 2.f);
    }
    if (auto* Room = GM->ActiveRoom(); Room && GM->PassageRoute()==INDEX_NONE &&
        (Room->LayoutID.IsEmpty() || Room->HasPassage()))
    {
        const auto& Options = GM->GetCurrentRouteOptions();
        const bool bReady = GM->GetRunState() == EZMRogueRunState::RoomExitReady;
        for (int32 Side = 0; Side < 2; ++Side)
        {
            const bool bOpen = bReady && Options.IsValidIndex(Side);
            const auto P = Project(Room->DoorLocation(Side) + FVector(0,0,45));
            const FLinearColor Tint = !bOpen ? FLinearColor(1,.38f,.3f) :
                (Side ? FLinearColor(1,.78f,.26f) : FLinearColor(.25f,1,.8f));
            if (P.Z > 0 && P.Y > 112 && P.Y < Canvas->SizeY && P.X > 0 && P.X < Canvas->SizeX)
            {
                DrawGroundCircle(Room->DoorLocation(Side) - FVector(0,0,99), 91.f, Tint, 3.f);
                DrawProjectedText(FVector2D(P.X,P.Y), bOpen ? TEXT("进入") : TEXT("锁定"), Tint, 14, true);
            }
            if (!bOpen) continue;
            const float X = Canvas->SizeX * (Side ? .63f : .37f);
            const float Width = Canvas->SizeX * .245f;
            const float Font = FMath::Clamp(Canvas->SizeX / 80.f, 11.f, 18.f);
            const float Height = Font * 4.6f;
            DrawRect(FLinearColor(.012f,.024f,.048f,.9f), X-Width/2, 14, Width, Height);
            DrawRect(Tint, X-Width/2, 14, Width, 3);
            const FString Label = FString(Side ? TEXT("右门  ") : TEXT("左门  ")) + Options[Side].Title;
            DrawProjectedText({X, 14+Height*.37f}, Label, Tint, Font, true);
            DrawProjectedText({X, 14+Height*.74f}, Options[Side].RewardTag, FLinearColor::White, Font-1, true);
        }
    }
    DrawHazards(GM);
    DrawWorldEnemyOverlays(GM, Player);
    DrawPlayerLungeGauge(Player);
    DrawWorldFloatingTexts(GM);

    const auto* PC = Cast<AZMPlayerController>(PlayerOwner);
    float X, Y;
    if (PC && PC->ShowArenaReticle() && PC->GetMousePosition(X, Y))
    {
        const float Scale = FMath::Clamp(Canvas->SizeY / 900.f, 0.85f, 2.f);
        const float Charge = Player && Player->IsChargingLunge() ? Player->GetLungeChargeAlpha() : 0.f;
        const float R = (7.f + 5.f * Charge) * Scale;
        const FLinearColor Tint = Charge > 0.75f ? FLinearColor(1.f, .82f, .2f) : FLinearColor(.5f, 1.f, .9f);
        const FLinearColor Rim(.015f, .04f, .05f, .85f);
        for (int32 I = 0; I < 4; ++I)
        {
            const FVector2D D(I == 0 ? 1 : I == 1 ? -1 : 0, I == 2 ? 1 : I == 3 ? -1 : 0);
            const FVector2D A = FVector2D(X,Y) + D * (R - 3.f * Scale);
            const FVector2D B = FVector2D(X,Y) + D * (R + 2.f * Scale);
            DrawLine(A.X, A.Y, B.X, B.Y, Rim, 3.5f * Scale);
            DrawLine(A.X, A.Y, B.X, B.Y, Tint, 1.7f * Scale);
        }
        DrawRect(Rim, X-2*Scale, Y-2*Scale, 4*Scale, 4*Scale);
        DrawRect(Tint, X-Scale, Y-Scale, 2*Scale, 2*Scale);
    }
}
