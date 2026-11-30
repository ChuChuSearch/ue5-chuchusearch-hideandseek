#include "RuleTipWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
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

    const FLinearColor CardFill = Hex(18, 24, 44, 225);
    const FLinearColor CardLine = Hex(120, 200, 255);
    const FLinearColor TitleColor = Hex(150, 215, 255);
    const FLinearColor BodyColor = Hex(240, 240, 248);

    // 카드 위치: 화면 왼쪽, 위에서 화면 높이의 이 비율만큼 내려온 곳
    // (위 가운데 시간 바, 오른쪽 강제 교체 카드·탈출구 안내, 왼쪽 아래 조작법·단서 칸과 겹치지 않는 자리)
    constexpr float TopRatio = 0.24f;
    constexpr float LeftOffset = 28.f;

    // 글이 길면 조금 더 오래 보여 준다
    constexpr float MinShowSeconds = 7.f;
    constexpr float MaxShowSeconds = 13.f;
    constexpr float SecondsPerChar = 0.07f;

    // 떠오르는 연출
    constexpr float SlideSeconds = 0.25f;
    constexpr float SlideDistance = 40.f;
}

TSharedRef<SWidget> URuleTipWidget::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        BuildTree();
    }

    return Super::RebuildWidget();
}

void URuleTipWidget::BuildTree()
{
    BoldFont = LoadObject<UObject>(nullptr, BoldFontPath);
    LightFont = LoadObject<UObject>(nullptr, LightFontPath);

    UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
    WidgetTree->RootWidget = Root;

    Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Card"));
    Card->SetBrush(RoundBox(CardFill, 16.f, CardLine, 3.f));
    Card->SetPadding(FMargin(18.f, 10.f, 20.f, 12.f));
    if (UOverlaySlot* S = Root->AddChildToOverlay(Card))
    {
        S->SetHorizontalAlignment(HAlign_Left);
        S->SetVerticalAlignment(VAlign_Top);
        S->SetPadding(FMargin(LeftOffset, 250.f, 0.f, 0.f));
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
    TitleText->SetFont(MakeFont(true, 19, 2));
    TitleText->SetColorAndOpacity(FSlateColor(TitleColor));
    if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(TitleText))
    {
        S->SetHorizontalAlignment(HAlign_Left);
    }

    // 문장마다 직접 줄을 나눠 둔다(자동 줄바꿈은 말 중간에서 끊겨 쓰지 않는다)
    BodyText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Body"));
    BodyText->SetFont(MakeFont(false, 15, 1));
    BodyText->SetColorAndOpacity(FSlateColor(BodyColor));
    BodyText->SetLineHeightPercentage(1.12f);
    if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(BodyText))
    {
        S->SetHorizontalAlignment(HAlign_Left);
        S->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
    }

    // 클릭을 막지 않는다. 평소에는 카드만 숨긴다(위젯 자체를 숨기면 틱이 멈춘다).
    SetVisibility(ESlateVisibility::HitTestInvisible);
    Card->SetVisibility(ESlateVisibility::Collapsed);
}

void URuleTipWidget::ShowTip(FName Key, const FString& Title, const FString& Body, bool bOnceEver)
{
    if (Key.IsNone() || QueuedKeys.Contains(Key))
    {
        return;
    }
    QueuedKeys.Add(Key);

    // 실행 중 한 번만 보여 주는 안내: 맵이 바뀌어 위젯이 새로 만들어져도 기억하도록 프로세스 전체에서 공유한다.
    // (파일에 저장하지 않는다. 한 PC에서 서버·클라이언트를 같이 띄우면 설정 파일을 서로 덮어써서
    //  한쪽에서만 안내가 안 나오는 일이 생긴다. 전체 규칙은 F1 규칙서에서 언제든 다시 볼 수 있다.)
    // 에디터에서 한 프로세스로 여러 명을 띄울 때도 서로 섞이지 않게 GameInstance(플레이어 창)마다 따로 기억한다.
    if (bOnceEver)
    {
        static TMap<TWeakObjectPtr<UGameInstance>, TSet<FName>> ShownThisRun;
        TSet<FName>& Shown = ShownThisRun.FindOrAdd(GetGameInstance());
        if (Shown.Contains(Key))
        {
            return;
        }
        Shown.Add(Key);
    }

    Queue.Add({ Title, Body });
    if (ShowRemain <= 0.f)
    {
        ShowNext();
    }
}

void URuleTipWidget::ResetForNewGame()
{
    QueuedKeys.Reset();
    Queue.Reset();
    ShowRemain = 0.f;
    if (Card)
    {
        Card->SetVisibility(ESlateVisibility::Collapsed);
    }
}

void URuleTipWidget::ShowNext()
{
    if (!Card || Queue.Num() == 0)
    {
        ShowRemain = 0.f;
        if (Card)
        {
            Card->SetVisibility(ESlateVisibility::Collapsed);
        }
        return;
    }

    const FTip Tip = Queue[0];
    Queue.RemoveAt(0);

    TitleText->SetText(FText::FromString(Tip.Title));
    BodyText->SetText(FText::FromString(Tip.Body));
    ShowRemain = FMath::Clamp(MinShowSeconds * 0.5f + Tip.Body.Len() * SecondsPerChar, MinShowSeconds, MaxShowSeconds);
    ShowElapsed = 0.f;
    Card->SetRenderTranslation(FVector2D(-SlideDistance, 0.f));
    Card->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void URuleTipWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);

    if (!Card || ShowRemain <= 0.f)
    {
        return;
    }

    // 화면 크기에 맞춰 왼쪽 위쪽에 둔다
    if (UOverlaySlot* CardSlot = Cast<UOverlaySlot>(Card->Slot))
    {
        const float Top = FMath::RoundToFloat(MyGeometry.GetLocalSize().Y * TopRatio);
        if (Top > 1.f && FMath::Abs(Top - AppliedTop) > 0.5f)
        {
            AppliedTop = Top;
            CardSlot->SetPadding(FMargin(LeftOffset, Top, 0.f, 0.f));
        }
    }

    ShowElapsed += InDeltaTime;
    ShowRemain -= InDeltaTime;

    // 왼쪽에서 미끄러져 들어온다(둥근 상자 테두리는 투명도를 안 따라서 페이드는 쓰지 않는다)
    const float In = FMath::Clamp(ShowElapsed / SlideSeconds, 0.f, 1.f);
    const float Ease = 1.f - FMath::Square(1.f - In);
    Card->SetRenderTranslation(FVector2D(-SlideDistance * (1.f - Ease), 0.f));

    if (ShowRemain <= 0.f)
    {
        ShowNext();
    }
}
