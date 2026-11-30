#include "ForcedSwapWarningWidget.h"

#include "MyCharacter.h"
#include "MyGameState.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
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

    // 1페이즈가 이만큼(초) 남았을 때부터 예고
    constexpr float PreWarnSeconds = 15.f;

    // 시간 바를 못 찾았을 때 쓰는 높이 / 시간 바 아래 간격
    constexpr float FallbackTop = 190.f;
    constexpr float AnchorGap = 10.f;

    constexpr float CardWidth = 560.f;

    // 강제 교체 규칙 설명(왜 바꿔야 하는지)
    const TCHAR* RuleReason =
        TEXT("숨는 시간·1페이즈에 숨었던 물체는 2페이즈부터 쓸 수 없어요.\n")
        TEXT("한 물체에만 끝까지 숨어 있지 못하게 해서, 술래에게도 찾을 기회를 주는 규칙이에요.");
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
    Card->SetPadding(FMargin(22.f, 10.f, 22.f, 12.f));
    if (UOverlaySlot* S = Root->AddChildToOverlay(Card))
    {
        S->SetHorizontalAlignment(HAlign_Center);
        S->SetVerticalAlignment(VAlign_Top);
        S->SetPadding(FMargin(0.f, FallbackTop, 0.f, 0.f));
    }

    USizeBox* Width = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("Width"));
    Width->SetMaxDesiredWidth(CardWidth);
    Card->SetContent(Width);

    UVerticalBox* Lines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Lines"));
    Width->SetContent(Lines);

    auto MakeFont = [this](bool bBold, int32 Size, int32 Outline)
    {
        const UObject* FontObj = bBold ? BoldFont.Get() : LightFont.Get();
        FSlateFontInfo Font = FontObj ? FSlateFontInfo(FontObj, Size) : FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
        Font.OutlineSettings.OutlineSize = Outline;
        Font.OutlineSettings.OutlineColor = Hex(0, 0, 0, 200);
        return Font;
    };

    TitleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Title"));
    TitleText->SetFont(MakeFont(true, 24, 2));
    TitleText->SetJustification(ETextJustify::Center);
    if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(TitleText))
    {
        S->SetHorizontalAlignment(HAlign_Center);
    }

    ReasonText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Reason"));
    ReasonText->SetFont(MakeFont(false, 15, 1));
    ReasonText->SetColorAndOpacity(FSlateColor(ReasonColor));
    ReasonText->SetJustification(ETextJustify::Center);
    ReasonText->SetAutoWrapText(true);
    if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(ReasonText))
    {
        S->SetHorizontalAlignment(HAlign_Center);
        S->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
    }

    // 클릭을 막지 않는다. 평소에는 카드만 숨긴다(위젯 자체를 숨기면 틱이 멈춘다).
    SetVisibility(ESlateVisibility::HitTestInvisible);
    Card->SetVisibility(ESlateVisibility::Collapsed);
    Mode = EMode::Hidden;
}

UWidget* UForcedSwapWarningWidget::GetCardWidget() const
{
    return Card.Get();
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

    FString Reason;
    switch (NewMode)
    {
    case EMode::PreWarn:
        Reason = FString(TEXT("곧 강제 교체가 시작돼요. 지금 숨은 물체에서 나와 다른 물체로 옮길 준비를 하세요.\n")) + RuleReason;
        break;
    case EMode::MustMove:
        Reason = FString(TEXT("시간 안에 다른 물체로 옮기지 않으면 아무 물체로 강제로 바뀌어요!\n")) + RuleReason;
        break;
    case EMode::RunnerSafe:
        Reason = FString(TEXT("지금 숨은 물체는 괜찮아요. 1페이즈에 썼던 물체로는 다시 들어가지 마세요.\n")) + RuleReason;
        break;
    case EMode::Seeker:
        Reason = TEXT("숨는 사람들이 1페이즈에 숨었던 물체를 떠나 다른 물체로 옮기는 중이에요.\n")
            TEXT("한 곳에만 계속 숨어 있지 못하게 하는 규칙이에요. 움직이는 물체를 노려 보세요!");
        break;
    default:
        Reason = TEXT("숨는 사람들이 1페이즈에 숨었던 물체를 떠나 다른 물체로 옮기는 중이에요.\n")
            TEXT("한 곳에만 계속 숨어 있지 못하게 하는 규칙이에요.");
        break;
    }
    ReasonText->SetText(FText::FromString(Reason));

    Card->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UForcedSwapWarningWidget::UpdateTop(const FGeometry& MyGeometry)
{
    UOverlaySlot* CardSlot = Card ? Cast<UOverlaySlot>(Card->Slot) : nullptr;
    if (!CardSlot)
    {
        return;
    }

    float Top = FallbackTop;
    const UWidget* Anchor = TopAnchor.Get();
    if (Anchor && Anchor->IsVisible())
    {
        const FGeometry& AnchorGeometry = Anchor->GetCachedGeometry();
        const FVector2D AnchorSize = AnchorGeometry.GetLocalSize();
        if (AnchorSize.Y > 1.f)
        {
            const FVector2D Bottom = AnchorGeometry.LocalToAbsolute(FVector2D(0.f, AnchorSize.Y));
            Top = MyGeometry.AbsoluteToLocal(Bottom).Y + AnchorGap;
        }
    }

    if (FMath::Abs(Top - AppliedTop) > 0.5f)
    {
        AppliedTop = Top;
        CardSlot->SetPadding(FMargin(0.f, Top, 0.f, 0.f));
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
        case EMode::MustMove: Title = FString::Printf(TEXT("강제 교체! 다른 물체로 옮기세요 (%d초)"), Seconds); break;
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
