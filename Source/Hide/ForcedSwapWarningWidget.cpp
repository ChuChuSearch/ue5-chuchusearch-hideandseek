#include "ForcedSwapWarningWidget.h"

#include "MyCharacter.h"
#include "MyGameState.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"

namespace
{
    const TCHAR* BoldFontPath = TEXT("/Game/Game/Fonts/Maplestory_Bold_Font.Maplestory_Bold_Font");
    const TCHAR* LightFontPath = TEXT("/Game/Game/Fonts/Maplestory_Light_Font.Maplestory_Light_Font");

    FLinearColor Hex(uint8 R, uint8 G, uint8 B, uint8 A = 255)
    {
        return FLinearColor::FromSRGBColor(FColor(R, G, B, A));
    }

    FSlateBrush RoundBox(const FLinearColor& Fill, float Radius, const FLinearColor& Line, float LineWidth)
    {
        FSlateRoundedBoxBrush Brush(Fill, Line, LineWidth);
        Brush.OutlineSettings.CornerRadii = FVector4(Radius, Radius, Radius, Radius);
        Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
        return Brush;
    }

    // 타임라인 바의 강제 교체 색(주황)과 맞춘다
    const FLinearColor WarnFill = Hex(40, 22, 10, 225);
    const FLinearColor WarnLine = Hex(255, 128, 40);
    const FLinearColor DangerFill = Hex(70, 10, 14, 235);
    const FLinearColor DangerLine = Hex(255, 70, 70);
    const FLinearColor InfoFill = Hex(20, 22, 40, 215);
    const FLinearColor InfoLine = Hex(255, 176, 80);
    const FLinearColor TitleWarn = Hex(255, 200, 90);
    const FLinearColor TitleDanger = Hex(255, 120, 110);
    const FLinearColor ReasonColor = Hex(236, 236, 246);
    const FLinearColor RuleColor = Hex(236, 236, 246, 175);

    // 1페이즈가 이만큼(초) 남았을 때부터 예고
    constexpr float PreWarnSeconds = 15.f;

    // 카드 위치: 화면 오른쪽, 위에서 화면 높이의 이 비율만큼 내려온 곳
    // (위 가운데 시간 바·잡힘 알림, 오른쪽 가운데 탈출구 안내, 아래쪽 단서/하트 칸과 겹치지 않는 자리)
    constexpr float TopRatio = 0.18f;
    constexpr float RightOffset = 28.f;

    // 강제 교체 규칙 설명(왜 바꿔야 하는지). 자동 줄바꿈 대신 뜻이 끊기지 않게 직접 나눈다.
    const TCHAR* RuleReason =
        TEXT("1페이즈까지 숨었던 물체는 2페이즈에 못 써요. (피버 타임부터 다시 가능)\n")
        TEXT("한 곳에만 숨어 있지 못하게 하는 규칙이에요.");
}

TSharedRef<SWidget> UForcedSwapWarningWidget::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        BuildTree();
    }

    return Super::RebuildWidget();
}

void UForcedSwapWarningWidget::BuildTree()
{
    BoldFont = LoadObject<UObject>(nullptr, BoldFontPath);
    LightFont = LoadObject<UObject>(nullptr, LightFontPath);

    UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
    WidgetTree->RootWidget = Root;

    Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Card"));
    Card->SetPadding(FMargin(18.f, 10.f, 20.f, 12.f));
    if (UOverlaySlot* S = Root->AddChildToOverlay(Card))
    {
        S->SetHorizontalAlignment(HAlign_Right);
        S->SetVerticalAlignment(VAlign_Top);
        S->SetPadding(FMargin(0.f, 200.f, RightOffset, 0.f));
    }

    UVerticalBox* Lines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Lines"));
    Card->SetContent(Lines);

    auto MakeFont = [this](bool bBold, int32 Size, int32 Outline)
    {
        const UObject* FontObj = bBold ? BoldFont.Get() : LightFont.Get();
        FSlateFontInfo Font = FontObj ? FSlateFontInfo(FontObj, Size) : FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
        Font.OutlineSettings.OutlineSize = Outline;
        Font.OutlineSettings.OutlineColor = Hex(0, 0, 0, 200);
        return Font;
    };

    TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Title"));
    TitleText->SetFont(MakeFont(true, 20, 2));
    if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(TitleText))
    {
        S->SetHorizontalAlignment(HAlign_Left);
    }

    // 지금 할 일. 문장 단위로 직접 줄을 나눠 두고 자동 줄바꿈은 쓰지 않는다(말 중간에서 끊기지 않게).
    ReasonText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Reason"));
    ReasonText->SetFont(MakeFont(false, 15, 1));
    ReasonText->SetColorAndOpacity(FSlateColor(ReasonColor));
    ReasonText->SetLineHeightPercentage(1.1f);
    if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(ReasonText))
    {
        S->SetHorizontalAlignment(HAlign_Left);
        S->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
    }

    RuleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Rule"));
    RuleText->SetFont(MakeFont(false, 13, 1));
    RuleText->SetColorAndOpacity(FSlateColor(RuleColor));
    RuleText->SetLineHeightPercentage(1.1f);
    if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(RuleText))
    {
        S->SetHorizontalAlignment(HAlign_Left);
        S->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
    }

    // 클릭을 막지 않는다. 평소에는 카드만 숨긴다(위젯 자체를 숨기면 틱이 멈춘다).
    SetVisibility(ESlateVisibility::HitTestInvisible);
    Card->SetVisibility(ESlateVisibility::Collapsed);
    Mode = EMode::Hidden;
}

UForcedSwapWarningWidget::EMode UForcedSwapWarningWidget::ResolveMode(int32& OutSeconds) const
{
    OutSeconds = 0;

    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS)
    {
        return EMode::Hidden;
    }

    const float Remaining = GS->GetPhaseRemainingSeconds();
    OutSeconds = FMath::Max(0, FMath::CeilToInt(Remaining));

    const APlayerController* PC = GetOwningPlayer();
    const AMyCharacter* Char = PC ? Cast<AMyCharacter>(PC->GetPawn()) : nullptr;
    const bool bLiveRunner = Char && !Char->IsSeeker() && !Char->IsEliminated();

    switch (GS->GetGamePhase())
    {
    case EGamePhase::Phase1:
        // 1페이즈에 물체에 숨으면 그 물체는 모두 교체 대상이라, 지금 물체에 숨어 있으면 예고한다
        if (bLiveRunner && Char->GetPossessedProp() && Remaining > 0.f && Remaining <= PreWarnSeconds)
        {
            return EMode::PreWarn;
        }
        return EMode::Hidden;

    case EGamePhase::ForcedSwap:
        if (bLiveRunner)
        {
            return bMustMove ? EMode::MustMove : EMode::RunnerSafe;
        }
        return (Char && Char->IsSeeker()) ? EMode::Seeker : EMode::Observer;

    default:
        return EMode::Hidden;
    }
}

void UForcedSwapWarningWidget::ApplyMode(EMode NewMode)
{
    Mode = NewMode;
    LastSeconds = -1;
    PulseTime = 0.f;

    if (!Card)
    {
        return;
    }

    if (NewMode == EMode::Hidden)
    {
        Card->SetVisibility(ESlateVisibility::Collapsed);
        Card->SetRenderScale(FVector2D(1.f, 1.f));
        return;
    }

    const bool bDanger = NewMode == EMode::MustMove;
    const bool bInfo = NewMode == EMode::RunnerSafe || NewMode == EMode::Seeker || NewMode == EMode::Observer;
    Card->SetBrush(RoundBox(bDanger ? DangerFill : (bInfo ? InfoFill : WarnFill), 16.f,
        bDanger ? DangerLine : (bInfo ? InfoLine : WarnLine), 3.f));
    TitleText->SetColorAndOpacity(FSlateColor(bDanger ? TitleDanger : TitleWarn));

    // 한 줄에는 짧은 한 문장만
    const TCHAR* Reason = TEXT("");
    switch (NewMode)
    {
    case EMode::PreWarn:
        Reason = TEXT("지금 숨은 물체에서 곧 나와야 해요.\n")
            TEXT("다른 물체로 옮길 준비를 하세요.");
        break;
    case EMode::MustMove:
        Reason = TEXT("시간 안에 다른 물체로 옮기세요.\n")
            TEXT("못 옮기면 아무 물체로 바뀌고 5초 동안 못 나와요!");
        break;
    case EMode::RunnerSafe:
        Reason = TEXT("지금 숨은 물체는 괜찮아요.\n")
            TEXT("1페이즈에 쓴 물체로는 다시 들어가지 마세요.");
        break;
    case EMode::Seeker:
        Reason = TEXT("숨는 사람들이 다른 물체로 옮기는 중이에요.\n")
            TEXT("움직이는 물체를 노려 보세요!");
        break;
    default:
        Reason = TEXT("숨는 사람들이 다른 물체로 옮기는 중이에요.");
        break;
    }
    ReasonText->SetText(FText::FromString(Reason));
    RuleText->SetText(FText::FromString(RuleReason));

    Card->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UForcedSwapWarningWidget::UpdateTop(const FGeometry& MyGeometry)
{
    UOverlaySlot* CardSlot = Card ? Cast<UOverlaySlot>(Card->Slot) : nullptr;
    if (!CardSlot)
    {
        return;
    }

    // 화면 크기에 맞춰 오른쪽 위쪽(높이의 TopRatio 지점)에 둔다
    const float Top = FMath::RoundToFloat(MyGeometry.GetLocalSize().Y * TopRatio);
    if (Top > 1.f && FMath::Abs(Top - AppliedTop) > 0.5f)
    {
        AppliedTop = Top;
        CardSlot->SetPadding(FMargin(0.f, Top, RightOffset, 0.f));
    }
}

void UForcedSwapWarningWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);

    int32 Seconds = 0;
    const EMode NewMode = ResolveMode(Seconds);
    if (NewMode != Mode)
    {
        ApplyMode(NewMode);
    }

    if (Mode == EMode::Hidden || !TitleText)
    {
        return;
    }

    UpdateTop(MyGeometry);

    if (Seconds != LastSeconds)
    {
        LastSeconds = Seconds;
        FString Title;
        switch (Mode)
        {
        case EMode::PreWarn:  Title = FString::Printf(TEXT("%d초 뒤 강제 교체!"), Seconds); break;
        case EMode::MustMove: Title = FString::Printf(TEXT("강제 교체! 다른 물체로 (%d초)"), Seconds); break;
        default:              Title = FString::Printf(TEXT("강제 교체 시간 (%d초)"), Seconds); break;
        }
        TitleText->SetText(FText::FromString(Title));
    }

    // 옮겨야 하는 사람에게는 카드가 살짝 두근거린다
    if (Mode == EMode::MustMove || Mode == EMode::PreWarn)
    {
        PulseTime += InDeltaTime;
        const float Speed = Mode == EMode::MustMove ? 6.f : 3.f;
        const float Scale = 1.f + 0.025f * (0.5f + 0.5f * FMath::Sin(PulseTime * Speed));
        Card->SetRenderScale(FVector2D(Scale, Scale));
    }
}
