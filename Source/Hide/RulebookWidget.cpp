#include "RulebookWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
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

    const FLinearColor Backdrop = Hex(6, 8, 18, 150);
    const FLinearColor PanelFill = Hex(16, 20, 38, 240);
    const FLinearColor PanelLine = Hex(150, 210, 255);
    const FLinearColor TitleColor = Hex(255, 226, 120);
    const FLinearColor BodyColor = Hex(238, 238, 248);
    const FLinearColor HintColor = Hex(238, 238, 248, 170);

    const FLinearColor GoalColor = Hex(255, 200, 90);
    const FLinearColor PhaseColor = Hex(255, 150, 70);
    const FLinearColor RunnerColor = Hex(110, 170, 255);
    const FLinearColor SeekerColor = Hex(255, 110, 110);
    const FLinearColor ClueColor = Hex(120, 220, 150);
    const FLinearColor GhostColor = Hex(190, 150, 255);
    const FLinearColor EtcColor = Hex(200, 200, 210);

    // 한 단의 폭. 줄은 모두 직접 나눠 두었으므로 이 폭 안에 들어간다.
    constexpr float ColumnWidth = 600.f;
}

TSharedRef<SWidget> URulebookWidget::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        BuildTree();
    }

    return Super::RebuildWidget();
}

FSlateFontInfo URulebookWidget::MakeFont(bool bBold, int32 Size, int32 Outline) const
{
    const UObject* FontObj = bBold ? BoldFont.Get() : LightFont.Get();
    FSlateFontInfo Font = FontObj ? FSlateFontInfo(FontObj, Size) : FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
    Font.OutlineSettings.OutlineSize = Outline;
    Font.OutlineSettings.OutlineColor = Hex(0, 0, 0, 200);
    return Font;
}

void URulebookWidget::AddSection(UVerticalBox* Column, const FString& Heading, const FLinearColor& Color, const FString& Body)
{
    UTextBlock* Head = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
    Head->SetText(FText::FromString(Heading));
    Head->SetFont(MakeFont(true, 18, 1));
    Head->SetColorAndOpacity(FSlateColor(Color));
    if (UVerticalBoxSlot* S = Column->AddChildToVerticalBox(Head))
    {
        S->SetPadding(FMargin(0.f, Column->GetChildrenCount() > 1 ? 14.f : 0.f, 0.f, 4.f));
    }

    UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
    Text->SetText(FText::FromString(Body));
    Text->SetFont(MakeFont(false, 14, 1));
    Text->SetColorAndOpacity(FSlateColor(BodyColor));
    Text->SetLineHeightPercentage(1.12f);
    Column->AddChildToVerticalBox(Text);
}

void URulebookWidget::BuildTree()
{
    BoldFont = LoadObject<UObject>(nullptr, BoldFontPath);
    LightFont = LoadObject<UObject>(nullptr, LightFontPath);

    UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
    WidgetTree->RootWidget = Root;

    // 뒤를 살짝 어둡게
    UBorder* Dim = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Dim"));
    Dim->SetBrushColor(Backdrop);
    if (UOverlaySlot* S = Root->AddChildToOverlay(Dim))
    {
        S->SetHorizontalAlignment(HAlign_Fill);
        S->SetVerticalAlignment(VAlign_Fill);
    }

    // 화면이 작으면 통째로 줄인다(크게 키우지는 않는다)
    UScaleBox* Fit = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("Fit"));
    Fit->SetStretch(EStretch::ScaleToFit);
    Fit->SetStretchDirection(EStretchDirection::DownOnly);
    if (UOverlaySlot* S = Root->AddChildToOverlay(Fit))
    {
        S->SetHorizontalAlignment(HAlign_Center);
        S->SetVerticalAlignment(VAlign_Center);
        S->SetPadding(FMargin(24.f));
    }

    UBorder* Panel = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Panel"));
    Panel->SetBrush(RoundBox(PanelFill, 22.f, PanelLine, 3.f));
    Panel->SetPadding(FMargin(34.f, 22.f, 34.f, 24.f));
    Fit->SetContent(Panel);

    UVerticalBox* Page = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Page"));
    Panel->SetContent(Page);

    // 제목 줄: 왼쪽 제목, 오른쪽 닫기 안내
    UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Header"));
    if (UVerticalBoxSlot* S = Page->AddChildToVerticalBox(Header))
    {
        S->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
    }
    UTextBlock* Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Title"));
    Title->SetText(FText::FromString(TEXT("쮸쮸서치 규칙서")));
    Title->SetFont(MakeFont(true, 28, 2));
    Title->SetColorAndOpacity(FSlateColor(TitleColor));
    if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(Title))
    {
        S->SetVerticalAlignment(VAlign_Center);
        S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    }
    UTextBlock* Close = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("Close"));
    Close->SetText(FText::FromString(TEXT("[F1] 닫기")));
    Close->SetFont(MakeFont(true, 15, 1));
    Close->SetColorAndOpacity(FSlateColor(HintColor));
    if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(Close))
    {
        S->SetVerticalAlignment(VAlign_Center);
    }

    UHorizontalBox* Columns = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Columns"));
    Page->AddChildToVerticalBox(Columns);

    auto MakeColumn = [this, Columns](float LeftPad)
    {
        USizeBox* Width = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass());
        Width->SetWidthOverride(ColumnWidth);
        if (UHorizontalBoxSlot* S = Columns->AddChildToHorizontalBox(Width))
        {
            S->SetPadding(FMargin(LeftPad, 0.f, 0.f, 0.f));
        }
        UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass());
        Width->SetContent(Column);
        return Column;
    };
    UVerticalBox* Left = MakeColumn(0.f);
    UVerticalBox* Right = MakeColumn(36.f);

    // ----- 왼쪽 단 -----
    AddSection(Left, TEXT("게임 목표"), GoalColor,
        TEXT("• 러너: 단서 3개를 모아 탈출구 비밀번호를 풀면 승리\n")
        TEXT("   시간이 끝날 때까지 한 명이라도 살아남아도 승리\n")
        TEXT("• 술래: 러너를 모두 탈락시키면 승리\n")
        TEXT("   술래도 탈출구 비밀번호를 풀면 승리"));

    AddSection(Left, TEXT("진행 순서 (시간은 방장이 로비에서 정해요)"), PhaseColor,
        TEXT("• 숨는 시간: 러너가 숨어요. 술래는 눈을 가린 채 기다려요\n")
        TEXT("• 1페이즈: 술래가 찾기 시작해요\n")
        TEXT("• 강제 교체: 숨는 시간·1페이즈에 숨은 물체에서 나와\n")
        TEXT("   다른 물체로 옮겨야 해요. 못 옮기면 아무 물체로 바뀌고\n")
        TEXT("   5초 동안 못 나와요\n")
        TEXT("• 2페이즈: 1페이즈까지 쓴 물체는 다시 못 써요\n")
        TEXT("• 피버 타임: 10초마다 러너 자리에서 호루라기가 울려요\n")
        TEXT("   모든 물체를 다시 쓸 수 있어요"));

    AddSection(Left, TEXT("러너"), RunnerColor,
        TEXT("• 하트 2개: 마법에 2번 맞으면 탈락하고 유령이 돼요\n")
        TEXT("• 물체에 숨은 채 맞으면 물체가 부서지고 하트가 줄어요\n")
        TEXT("• F / 우클릭으로 가까운 물체에 숨고 나와요\n")
        TEXT("   주변에 나올 자리가 없으면 못 나와요\n")
        TEXT("• 좌클릭 꾹: 물체를 부숴 단서를 찾아요\n")
        TEXT("   같은 팀이 숨은 물체는 부서지지 않아요\n")
        TEXT("• 사람 모습으로 걸으면 발소리가 들려요 (숨으면 안 나요)"));

    // ----- 오른쪽 단 -----
    AddSection(Right, TEXT("술래"), SeekerColor,
        TEXT("• 마법은 맞은 물체를 바로 부숴요. 빈 물체여도 벌칙 없어요\n")
        TEXT("• 좌클릭 꾹: 가까운 물체를 3초 동안 부숴요 (5초에 한 번)\n")
        TEXT("• 숨는 시간에는 움직이거나 공격할 수 없어요"));

    AddSection(Right, TEXT("단서와 탈출구"), ClueColor,
        TEXT("• 단서 3개가 무작위 물체 안에 숨어 있어요. 부수면 나와요\n")
        TEXT("• 닿기만 하면 줍고, 단서는 그 자리에 남아요 (술래도 주워요)\n")
        TEXT("• 화면 아래 칸에는 내가 주운 숫자만 맞는 자리에 보여요\n")
        TEXT("• 탈출구에 다가가 우클릭 → 숫자 3개를 순서대로 입력\n")
        TEXT("• 틀리면 제자리에 맞은 숫자 개수를 알려 주고,\n")
        TEXT("   팀 전체가 잠시 입력할 수 없어요\n")
        TEXT("   러너: 단서 1개 이하 30초 · 2개 20초 · 3개 10초\n")
        TEXT("            (틀린 횟수 × 10초가 더 길면 그만큼)\n")
        TEXT("   술래: 틀린 횟수 × 10초"));

    AddSection(Right, TEXT("유령 (탈락한 러너)"), GhostColor,
        TEXT("• 살아 있는 사람에게는 보이지 않아요\n")
        TEXT("• 부서진 물체를 가짜로 놓아 술래를 속여요 (10초마다)\n")
        TEXT("• 술래가 가짜 물체를 부수면 점수를 얻어요"));

    AddSection(Right, TEXT("그 밖에"), EtcColor,
        TEXT("• Tab(꾹): 점수판과 점수 얻는 방법 · H: 조작법\n")
        TEXT("• 접속이 끊겨도 60초 안에 돌아오면 이어서 해요\n")
        TEXT("• 한 팀이 모두 나가면 60초 뒤 남은 팀이 이겨요"));

    // 입력을 막지 않는다(열어 둔 채로도 움직일 수 있다)
    SetVisibility(ESlateVisibility::HitTestInvisible);
}
