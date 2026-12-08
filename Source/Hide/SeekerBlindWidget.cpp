#include "SeekerBlindWidget.h"

#include "MyCharacter.h"
#include "MyGameState.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Styling/CoreStyle.h"

namespace
{
    const TCHAR* BoldFontPath = TEXT("/Game/Game/Fonts/Maplestory_Bold_Font.Maplestory_Bold_Font");

    FLinearColor Hex(uint8 R, uint8 G, uint8 B, uint8 A = 255)
    {
        return FLinearColor::FromSRGBColor(FColor(R, G, B, A));
    }
}

TSharedRef<SWidget> USeekerBlindWidget::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        BuildTree();
    }

    return Super::RebuildWidget();
}

void USeekerBlindWidget::BuildTree()
{
    BoldFont = LoadObject<UObject>(nullptr, BoldFontPath);

    // 화면 전체를 덮는 거의 불투명한 검은 막
    Curtain = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Curtain"));
    Curtain->SetBrushColor(Hex(6, 8, 16, 250));
    Curtain->SetHorizontalAlignment(HAlign_Center);
    Curtain->SetVerticalAlignment(VAlign_Center);
    WidgetTree->RootWidget = Curtain;

    UVerticalBox* Lines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Lines"));
    Curtain->SetContent(Lines);

    auto MakeFont = [this](int32 Size, int32 Outline)
    {
        FSlateFontInfo Font = BoldFont ? FSlateFontInfo(BoldFont.Get(), Size) : FCoreStyle::GetDefaultFontStyle("Bold", Size);
        Font.OutlineSettings.OutlineSize = Outline;
        Font.OutlineSettings.OutlineColor = Hex(0, 0, 0);
        return Font;
    };

    auto AddLine = [&](const TCHAR* Name, int32 Size, const FLinearColor& Color, float TopPad) -> UTextBlock*
    {
        UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), Name);
        Text->SetFont(MakeFont(Size, 2));
        Text->SetColorAndOpacity(FSlateColor(Color));
        Text->SetJustification(ETextJustify::Center);
        if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(Text))
        {
            S->SetHorizontalAlignment(HAlign_Center);
            S->SetPadding(FMargin(0.f, TopPad, 0.f, 0.f));
        }
        return Text;
    };

    TitleText = AddLine(TEXT("Title"), 40, Hex(255, 214, 96), 0.f);
    TitleText->SetText(FText::FromString(TEXT("눈 감고 기다리는 중")));

    DetailText = AddLine(TEXT("Detail"), 22, Hex(220, 228, 245), 10.f);
    DetailText->SetText(FText::FromString(TEXT("숨는 사람들이 숨고 있어요. 시간이 끝나면 찾으러 출발해요!")));

    CountText = AddLine(TEXT("Count"), 72, FLinearColor::White, 24.f);

    // 클릭을 막지 않는다. 평소에는 막만 숨긴다(위젯 자체를 숨기면 틱이 멈춰 다시 켤 수 없다).
    SetVisibility(ESlateVisibility::HitTestInvisible);
    Curtain->SetVisibility(ESlateVisibility::Collapsed);
    bShown = false;
}

void USeekerBlindWidget::SetShown(bool bShow)
{
    if (bShown == bShow)
    {
        return;
    }
    bShown = bShow;
    if (Curtain)
    {
        Curtain->SetVisibility(bShow ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
    }
    if (!bShow)
    {
        LastShownSeconds = -1;
    }
}

void USeekerBlindWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);

    const APlayerController* PC = GetOwningPlayer();
    const AMyCharacter* Char = PC ? Cast<AMyCharacter>(PC->GetPawn()) : nullptr;
    const bool bBlind = Char && Char->IsWaitingForHideTime();
    SetShown(bBlind);
    if (!bBlind)
    {
        return;
    }

    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    // 아직 시작 전(다른 사람 불러오는 중)이면 숫자 대신 비워 둔다
    const int32 Seconds = (GS && GS->GetGamePhase() == EGamePhase::HideTime)
        ? FMath::Max(0, FMath::CeilToInt(GS->GetPhaseRemainingSeconds())) : -2;
    if (Seconds == LastShownSeconds)
    {
        return;
    }
    LastShownSeconds = Seconds;
    CountText->SetText(Seconds < 0 ? FText::GetEmpty() : FText::FromString(FString::Printf(TEXT("%d"), Seconds)));
}
