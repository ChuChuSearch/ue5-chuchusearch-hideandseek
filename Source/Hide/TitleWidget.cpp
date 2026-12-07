#include "TitleWidget.h"

#include "NicknameLocalSubsystem.h"
#include "ConnectionNoticeSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/LocalPlayer.h"
#include "Engine/Texture2D.h"
#include "FileMediaSource.h"
#include "MediaPlayer.h"
#include "MediaSoundComponent.h"
#include "MediaTexture.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Sound/SoundBase.h"
#include "Styling/CoreStyle.h"

namespace
{
    const TCHAR* BoldFontPath = TEXT("/Game/Game/Fonts/Maplestory_Bold_Font.Maplestory_Bold_Font");
    const TCHAR* LightFontPath = TEXT("/Game/Game/Fonts/Maplestory_Light_Font.Maplestory_Light_Font");
    const TCHAR* ClickSoundPath = TEXT("/Game/Game/Sounds/UI/SFX_UI_Click.SFX_UI_Click");
    const TCHAR* BackgroundPath = TEXT("/Game/Game/Textures/MainScreenUI/Mainscreen_Background.Mainscreen_Background");
    const TCHAR* LogoPath = TEXT("/Game/Game/Textures/MainScreenUI/Title.Title");
    const TCHAR* WaitRoomMapPath = TEXT("/Game/Game/Levels/WaitRoomMap");

    const TCHAR* ConfigSection = TEXT("Hide.Title");
    const TCHAR* NicknameKey = TEXT("Nickname");
    const TCHAR* AddressKey = TEXT("LastAddress");
    constexpr int32 MaxNicknameLen = 16; // 서버(ServerSetNickname)와 같은 길이

    FLinearColor Hex(uint8 R, uint8 G, uint8 B, uint8 A = 255)
    {
        return FLinearColor::FromSRGBColor(FColor(R, G, B, A));
    }

    // 대기실 패널 / 설정 창과 같은 색
    const FLinearColor PanelOuterFill = Hex(255, 236, 196);
    const FLinearColor PanelOuterLine = Hex(236, 152, 42);
    const FLinearColor PanelInnerFill = Hex(255, 252, 242);
    const FLinearColor PanelInnerLine = Hex(240, 196, 128);
    const FLinearColor RibbonFill = Hex(146, 92, 232);
    const FLinearColor RibbonLine = Hex(92, 46, 170);
    const FLinearColor LabelColor = Hex(122, 74, 30);
    const FLinearColor SubLabelColor = Hex(122, 74, 30, 150);
    const FLinearColor ErrorColor = Hex(214, 64, 70);
    const FLinearColor TrackFill = Hex(244, 228, 198);
    const FLinearColor TrackLine = Hex(218, 180, 120);
    const FLinearColor HostFill = Hex(255, 128, 128);
    const FLinearColor HostHover = Hex(255, 158, 150);
    const FLinearColor HostLine = Hex(214, 82, 90);
    const FLinearColor JoinFill = Hex(96, 156, 236);
    const FLinearColor JoinHover = Hex(128, 178, 246);
    const FLinearColor JoinLine = Hex(52, 104, 190);
    const FLinearColor QuitFill = Hex(150, 140, 156);
    const FLinearColor QuitHover = Hex(176, 166, 182);
    const FLinearColor QuitLine = Hex(96, 86, 104);

    constexpr float CardWidth = 520.f;

    // ----- 오프닝 영상(1280x720, 5초) -----
    // 영상 파일은 Content/Movies에 두면 패키징 때 pak 밖 일반 파일로 같이 들어간다(bSkipMovies=False, 데디 서버는 제외)
    const TCHAR* IntroVideoFile = TEXT("Movies/StartVideo.mp4");
    const FVector2D IntroVideoSize(1280.f, 720.f);
    // 영상 속 하트: 3.5초쯤 생기기 시작해 3.9초에 다 커지고, 끝(5초)까지 이 자리(영상 픽셀 기준 가운데)에 머문다
    const FVector2D IntroHeartCenter(430.f, 195.f);
    // 하트(가로 약 310) 안에 들어가는 크기(영상 픽셀 기준). 타이틀 배경이 영상 마지막 장면과 같아서
    // 원래 로고(1080p에서 340 = 영상 픽셀 약 227)와 거의 같은 크기로 두면 영상에서 화면으로 자연스럽게 이어진다.
    constexpr float IntroLogoWidth = 250.f;
    constexpr float IntroLogoAppearTime = 3.85f; // 영상 시각: 하트가 터지듯 커질 때 로고 등장
    constexpr float IntroRevealTime = 4.55f;     // 영상 시각: 영상이 걷히기 시작(끝나서 검게 지워지기 전에)
    constexpr float IntroLogoPopSeconds = 0.45f;
    constexpr float IntroStartTimeout = 5.f;     // 이 시간 안에 영상이 안 움직이면 연출 없이 UI를 보인다
    constexpr float IntroMaxSeconds = 9.f;       // 영상이 중간에 멈춰도 이 시간이 지나면 넘어간다

    // 영상이 걷힌 뒤 UI 등장 순서(초)
    constexpr float RevealVideoFade = 0.6f;
    constexpr float RevealLogoFly = 0.8f;
    constexpr float RevealCardDelay = 0.45f;
    constexpr float RevealCardSeconds = 0.5f;
    constexpr float RevealCardRise = 40.f;
    // 둥근 테두리 브러시의 테두리 선은 렌더 투명도를 따르지 않아(5.4) 천천히 흐려지게 하면 선만 먼저 보인다.
    // 카드 / 게임 종료 버튼은 차례가 오기 전까지 숨겨 두고, 나타날 때는 빠르게 진해지며 떠오르게 한다.
    constexpr float RevealOutlinedFadeScale = 4.f;
    constexpr float RevealCornerDelay = 0.8f;
    constexpr float RevealCornerSeconds = 0.4f;
    constexpr float RevealTotal = 1.3f;

    // 이번 실행에서 영상을 이미 보여 준 게임 인스턴스(재접속 등으로 돌아오면 다시 틀지 않는다. PIE는 실행마다 새로)
    TWeakObjectPtr<UGameInstance> GIntroShownFor;

    FString GetIntroVideoPath()
    {
        return FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / IntroVideoFile);
    }

    float EaseOutCubic(float X)
    {
        X = FMath::Clamp(X, 0.f, 1.f);
        return 1.f - FMath::Pow(1.f - X, 3.f);
    }

    // 살짝 넘쳤다 돌아오는 튀어나오기
    float EaseOutBack(float X)
    {
        X = FMath::Clamp(X, 0.f, 1.f);
        constexpr float C1 = 1.70158f;
        constexpr float C3 = C1 + 1.f;
        return 1.f + C3 * FMath::Pow(X - 1.f, 3.f) + C1 * FMath::Pow(X - 1.f, 2.f);
    }

    // 위젯의 (렌더 변환을 뺀) 화면 위 가운데와 크기 배율
    FVector2D LayoutCenter(const FGeometry& Geo, float& OutScale)
    {
        const FSlateLayoutTransform Layout = Geo.GetAccumulatedLayoutTransform();
        OutScale = Layout.GetScale();
        return Layout.TransformPoint(FVector2D(Geo.GetLocalSize()) * 0.5);
    }

    FSlateBrush RoundBox(const FLinearColor& Fill, float Radius, const FLinearColor& Line = FLinearColor::Transparent, float LineWidth = 0.f)
    {
        FSlateRoundedBoxBrush Brush(Fill, Line, LineWidth);
        Brush.OutlineSettings.CornerRadii = FVector4(Radius, Radius, Radius, Radius);
        Brush.OutlineSettings.RoundingType = ESlateBrushRoundingType::FixedRadius;
        return Brush;
    }
}

TSharedRef<SWidget> UTitleWidget::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        BuildTree();
    }
    return Super::RebuildWidget();
}

FSlateFontInfo UTitleWidget::MakeFont(bool bBold, int32 Size, const FLinearColor& OutlineColor, int32 OutlineSize) const
{
    const UObject* FontObj = bBold ? BoldFont.Get() : LightFont.Get();
    FSlateFontInfo Font = FontObj ? FSlateFontInfo(FontObj, Size) : FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
    if (OutlineSize > 0)
    {
        Font.OutlineSettings.OutlineSize = OutlineSize;
        Font.OutlineSettings.OutlineColor = OutlineColor;
    }
    return Font;
}

UTextBlock* UTitleWidget::MakeLabel(const FString& Text)
{
    UTextBlock* Label = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
    Label->SetText(FText::FromString(Text));
    Label->SetFont(MakeFont(true, 17));
    Label->SetColorAndOpacity(FSlateColor(LabelColor));
    return Label;
}

UEditableTextBox* UTitleWidget::MakeField(const FName Name, const FString& Hint)
{
    UEditableTextBox* Box = WidgetTree->ConstructWidget<UEditableTextBox>(UEditableTextBox::StaticClass(), Name);
    FEditableTextBoxStyle Style = Box->WidgetStyle;
    Style.SetBackgroundImageNormal(RoundBox(TrackFill, 14.f, TrackLine, 2.f));
    Style.SetBackgroundImageHovered(RoundBox(TrackFill, 14.f, PanelOuterLine, 2.f));
    Style.SetBackgroundImageFocused(RoundBox(Hex(255, 255, 255), 14.f, PanelOuterLine, 2.f));
    Style.SetBackgroundImageReadOnly(RoundBox(TrackFill, 14.f, TrackLine, 2.f));
    Style.SetPadding(FMargin(16.f, 11.f));
    Style.TextStyle.SetFont(MakeFont(false, 19));
    Style.SetForegroundColor(FSlateColor(LabelColor));
    Style.SetFocusedForegroundColor(FSlateColor(LabelColor));
    Style.SetBackgroundColor(FSlateColor(FLinearColor::White));
    Box->WidgetStyle = Style;
    Box->SetHintText(FText::FromString(Hint));
    return Box;
}

UButton* UTitleWidget::MakeButton(const FName Name, const FString& Label, const FLinearColor& Fill, const FLinearColor& Hover, const FLinearColor& Line)
{
    UButton* Button = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), Name);
    FButtonStyle Style = Button->GetStyle();
    Style.SetNormal(RoundBox(Fill, 20.f, Line, 3.f));
    Style.SetHovered(RoundBox(Hover, 20.f, Line, 3.f));
    Style.SetPressed(RoundBox(Line, 20.f, Line, 3.f));
    Style.SetDisabled(RoundBox(Hex(210, 200, 190), 20.f, Hex(170, 160, 150), 3.f));
    Style.SetNormalPadding(FMargin(10.f, 10.f, 10.f, 12.f));
    Style.SetPressedPadding(FMargin(10.f, 11.f, 10.f, 11.f));
    if (ClickSound)
    {
        FSlateSound Click;
        Click.SetResourceObject(ClickSound);
        Style.SetPressedSound(Click);
    }
    Button->SetStyle(Style);

    UTextBlock* Text = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
    Text->SetText(FText::FromString(Label));
    Text->SetFont(MakeFont(true, 22, Line, 2));
    Text->SetColorAndOpacity(FSlateColor(FLinearColor::White));
    Text->SetJustification(ETextJustify::Center);
    Button->SetContent(Text);
    return Button;
}

void UTitleWidget::BuildTree()
{
    BoldFont = LoadObject<UObject>(nullptr, BoldFontPath);
    LightFont = LoadObject<UObject>(nullptr, LightFontPath);
    ClickSound = LoadObject<USoundBase>(nullptr, ClickSoundPath);

    UCanvasPanel* Root = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("Root"));
    WidgetTree->RootWidget = Root;

    // ----- 배경(화면을 꽉 채우고 넘치는 부분은 잘린다) -----
    if (UTexture2D* BgTex = LoadObject<UTexture2D>(nullptr, BackgroundPath))
    {
        UScaleBox* BgScale = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("BackgroundScale"));
        BgScale->SetStretch(EStretch::ScaleToFill);
        UImage* Bg = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Background"));
        Bg->SetBrushFromTexture(BgTex, true);
        BgScale->SetContent(Bg);
        BackgroundWidget = BgScale;
        if (UCanvasPanelSlot* S = Root->AddChildToCanvas(BgScale))
        {
            S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
            S->SetOffsets(FMargin(0.f));
        }
    }

    // ----- 오프닝 영상(이번 실행에서 처음일 때만). 배경 위, 카드 아래 -----
    UTexture2D* LogoTex = LoadObject<UTexture2D>(nullptr, LogoPath);
    const UGameInstance* GI = GetGameInstance();
    const bool bWantIntro = !IsRunningDedicatedServer()
        && GI && GIntroShownFor.Get() != GI
        && !FParse::Param(FCommandLine::Get(), TEXT("NoIntro"))
        && FPaths::FileExists(GetIntroVideoPath());
    if (bWantIntro)
    {
        UOverlay* Layer = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("IntroLayer"));
        IntroLayer = Layer;
        if (UCanvasPanelSlot* S = Root->AddChildToCanvas(Layer))
        {
            S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
            S->SetOffsets(FMargin(0.f));
        }

        // 영상 첫 장면이 뜨기 전에는 검게
        UBorder* Black = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("IntroBlack"));
        Black->SetBrushColor(FLinearColor::Black);
        if (UOverlaySlot* S = Layer->AddChildToOverlay(Black))
        {
            S->SetHorizontalAlignment(HAlign_Fill);
            S->SetVerticalAlignment(VAlign_Fill);
        }

        // 영상과 하트 로고를 같은 1280x720 판에 올려 화면을 꽉 채우게 키운다(로고가 화면 비율과 상관없이 하트에 붙는다)
        UScaleBox* VideoScale = WidgetTree->ConstructWidget<UScaleBox>(UScaleBox::StaticClass(), TEXT("IntroScale"));
        VideoScale->SetStretch(EStretch::ScaleToFill);
        if (UOverlaySlot* S = Layer->AddChildToOverlay(VideoScale))
        {
            S->SetHorizontalAlignment(HAlign_Fill);
            S->SetVerticalAlignment(VAlign_Fill);
        }
        USizeBox* Frame = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("IntroFrame"));
        Frame->SetWidthOverride(IntroVideoSize.X);
        Frame->SetHeightOverride(IntroVideoSize.Y);
        VideoScale->SetContent(Frame);
        UOverlay* FrameOverlay = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("IntroFrameOverlay"));
        Frame->SetContent(FrameOverlay);

        IntroVideoImage = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("IntroVideo"));
        if (UOverlaySlot* S = FrameOverlay->AddChildToOverlay(IntroVideoImage))
        {
            S->SetHorizontalAlignment(HAlign_Fill);
            S->SetVerticalAlignment(VAlign_Fill);
        }

        if (LogoTex)
        {
            UCanvasPanel* LogoCanvas = WidgetTree->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("IntroLogoCanvas"));
            LogoCanvas->SetVisibility(ESlateVisibility::HitTestInvisible);
            if (UOverlaySlot* S = FrameOverlay->AddChildToOverlay(LogoCanvas))
            {
                S->SetHorizontalAlignment(HAlign_Fill);
                S->SetVerticalAlignment(VAlign_Fill);
            }
            USizeBox* HeartLogoSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("IntroLogoSize"));
            HeartLogoSize->SetWidthOverride(IntroLogoWidth);
            HeartLogoSize->SetHeightOverride(IntroLogoWidth * LogoTex->GetSizeY() / FMath::Max(1, LogoTex->GetSizeX()));
            UImage* HeartLogo = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("IntroLogo"));
            HeartLogo->SetBrushFromTexture(LogoTex, false);
            HeartLogoSize->SetContent(HeartLogo);
            HeartLogoSize->SetRenderOpacity(0.f); // 하트가 커질 때 튀어나온다
            IntroLogo = HeartLogoSize;
            if (UCanvasPanelSlot* S = LogoCanvas->AddChildToCanvas(HeartLogoSize))
            {
                S->SetAnchors(FAnchors(0.f, 0.f));
                S->SetAlignment(FVector2D(0.5, 0.5));
                S->SetPosition(IntroHeartCenter);
                S->SetAutoSize(true);
            }
        }
    }

    // ----- 왼쪽 가운데 세로 한 줄: 로고 + 접속 카드 -----
    USizeBox* ColumnSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("ColumnSize"));
    ColumnSize->SetWidthOverride(CardWidth);
    ColumnWidget = ColumnSize;
    if (UCanvasPanelSlot* S = Root->AddChildToCanvas(ColumnSize))
    {
        S->SetAnchors(FAnchors(0.34f, 0.5f));
        S->SetAlignment(FVector2D(0.5, 0.5));
        S->SetAutoSize(true);
    }
    UVerticalBox* Column = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Column"));
    ColumnSize->SetContent(Column);

    if (LogoTex)
    {
        USizeBox* LogoSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("LogoSize"));
        LogoWidget = LogoSize;
        LogoSize->SetWidthOverride(340.f);
        LogoSize->SetHeightOverride(340.f * LogoTex->GetSizeY() / FMath::Max(1, LogoTex->GetSizeX()));
        UImage* Logo = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("Logo"));
        Logo->SetBrushFromTexture(LogoTex, false);
        LogoSize->SetContent(Logo);
        if (UVerticalBoxSlot* S = Column->AddChildToVerticalBox(LogoSize))
        {
            S->SetHorizontalAlignment(HAlign_Center);
            S->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
        }
    }

    // 카드: 바깥 테두리 + 안쪽 + 위쪽 리본(대기실 패널과 같은 모양)
    UOverlay* Card = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Card"));
    CardWidget = Card;
    Column->AddChildToVerticalBox(Card);

    UBorder* Outer = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
    Outer->SetBrush(RoundBox(PanelOuterFill, 26.f, PanelOuterLine, 4.f));
    Outer->SetPadding(FMargin(7.f));
    if (UOverlaySlot* S = Card->AddChildToOverlay(Outer))
    {
        S->SetPadding(FMargin(0.f, 22.f, 0.f, 0.f));
        S->SetHorizontalAlignment(HAlign_Fill);
        S->SetVerticalAlignment(VAlign_Fill);
    }
    UBorder* Inner = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
    Inner->SetBrush(RoundBox(PanelInnerFill, 20.f, PanelInnerLine, 2.f));
    Inner->SetPadding(FMargin(26.f, 36.f, 26.f, 20.f));
    Outer->SetContent(Inner);

    UBorder* Ribbon = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass());
    Ribbon->SetBrush(RoundBox(RibbonFill, 14.f, RibbonLine, 3.f));
    Ribbon->SetPadding(FMargin(34.f, 5.f, 34.f, 7.f));
    if (UOverlaySlot* S = Card->AddChildToOverlay(Ribbon))
    {
        S->SetHorizontalAlignment(HAlign_Center);
        S->SetVerticalAlignment(VAlign_Top);
    }
    UTextBlock* RibbonText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass());
    RibbonText->SetText(FText::FromString(TEXT("게임 접속")));
    RibbonText->SetFont(MakeFont(true, 22, RibbonLine, 2));
    RibbonText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
    Ribbon->SetContent(RibbonText);

    UVerticalBox* Body = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Body"));
    Inner->SetContent(Body);

    auto AddRow = [Body](UWidget* W, float Top)
    {
        if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(W))
        {
            S->SetHorizontalAlignment(HAlign_Fill);
            S->SetPadding(FMargin(0.f, Top, 0.f, 0.f));
        }
    };

    AddRow(MakeLabel(TEXT("닉네임")), 0.f);
    NicknameBox = MakeField(TEXT("NicknameBox"), TEXT("닉네임을 입력하세요"));
    NicknameBox->OnTextCommitted.AddDynamic(this, &UTitleWidget::OnNicknameCommitted);
    AddRow(NicknameBox, 6.f);

    AddRow(MakeLabel(TEXT("방 주소 (IP)")), 16.f);
    AddressBox = MakeField(TEXT("AddressBox"), TEXT("예: 192.168.0.10  (비우면 이 컴퓨터)"));
    AddressBox->OnTextCommitted.AddDynamic(this, &UTitleWidget::OnAddressCommitted);
    AddRow(AddressBox, 6.f);

    UHorizontalBox* Buttons = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Buttons"));
    AddRow(Buttons, 22.f);

    HostButton = MakeButton(TEXT("HostButton"), TEXT("방 만들기"), HostFill, HostHover, HostLine);
    HostButton->OnClicked.AddDynamic(this, &UTitleWidget::OnHostClicked);
    if (UHorizontalBoxSlot* S = Buttons->AddChildToHorizontalBox(HostButton))
    {
        S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        S->SetPadding(FMargin(0.f, 0.f, 7.f, 0.f));
    }
    JoinButton = MakeButton(TEXT("JoinButton"), TEXT("접속하기"), JoinFill, JoinHover, JoinLine);
    JoinButton->OnClicked.AddDynamic(this, &UTitleWidget::OnJoinClicked);
    if (UHorizontalBoxSlot* S = Buttons->AddChildToHorizontalBox(JoinButton))
    {
        S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
        S->SetPadding(FMargin(7.f, 0.f, 0.f, 0.f));
    }

    StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusText"));
    StatusText->SetFont(MakeFont(false, 14));
    StatusText->SetAutoWrapText(true);
    StatusText->SetJustification(ETextJustify::Center);
    AddRow(StatusText, 14.f);
    SetStatus(TEXT("닉네임을 넣고 '접속하기'를 누르면 게임 서버로 들어가요"), false);

    // ----- 방 만들기 안내(눌러서 펼치기) -----
    UButton* HelpButton = WidgetTree->ConstructWidget<UButton>(UButton::StaticClass(), TEXT("HostHelpButton"));
    {
        FButtonStyle Style = HelpButton->GetStyle();
        Style.SetNormal(RoundBox(FLinearColor::Transparent, 10.f));
        Style.SetHovered(RoundBox(Hex(244, 228, 198, 160), 10.f));
        Style.SetPressed(RoundBox(Hex(244, 228, 198, 220), 10.f));
        Style.SetNormalPadding(FMargin(8.f, 3.f));
        Style.SetPressedPadding(FMargin(8.f, 4.f, 8.f, 2.f));
        HelpButton->SetStyle(Style);
    }
    HostHelpToggleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("HostHelpToggleText"));
    HostHelpToggleText->SetFont(MakeFont(true, 13));
    HostHelpToggleText->SetColorAndOpacity(FSlateColor(HostLine));
    HostHelpToggleText->SetJustification(ETextJustify::Center);
    HelpButton->SetContent(HostHelpToggleText);
    HelpButton->OnClicked.AddDynamic(this, &UTitleWidget::OnHostHelpClicked);
    if (UVerticalBoxSlot* S = Body->AddChildToVerticalBox(HelpButton))
    {
        S->SetHorizontalAlignment(HAlign_Center);
        S->SetPadding(FMargin(0.f, 4.f, 0.f, 0.f));
    }

    HostHelpBox = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("HostHelpBox"));
    HostHelpBox->SetBrush(RoundBox(TrackFill, 12.f, TrackLine, 1.5f));
    HostHelpBox->SetPadding(FMargin(14.f, 10.f));
    UTextBlock* HelpText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("HostHelpText"));
    HelpText->SetFont(MakeFont(false, 13));
    HelpText->SetColorAndOpacity(FSlateColor(LabelColor));
    HelpText->SetAutoWrapText(true);
    HelpText->SetText(FText::FromString(
        TEXT("'방 만들기'를 누르면 내 컴퓨터가 서버가 돼요. 친구들은 주소 칸에 내 IP를 넣고 '접속하기'를 눌러요.\n")
        TEXT("\n")
        TEXT("· 처음 열 때 Windows 방화벽 창이 뜨면 '허용'을 눌러 주세요\n")
        TEXT("· 같은 와이파이 친구: 내 IP는 PowerShell에서 ipconfig 를 치면 나오는 IPv4 주소예요 (예: 192.168.0.10)\n")
        TEXT("· 다른 곳 친구: 공유기에서 UDP 7777 포트 포워딩을 하고 내 공인 IP를 알려 주세요 (ZeroTier, Tailscale 같은 가상 LAN을 쓰면 포트 설정 없이 돼요)\n")
        TEXT("· 내가 게임을 끄면 방이 닫혀요")));
    HostHelpBox->SetContent(HelpText);
    AddRow(HostHelpBox, 6.f);
    SetHostHelpOpen(false);

    // ----- 오른쪽 아래: 게임 종료 -----
    UButton* QuitButton = MakeButton(TEXT("QuitButton"), TEXT("게임 종료"), QuitFill, QuitHover, QuitLine);
    QuitButton->OnClicked.AddDynamic(this, &UTitleWidget::OnQuitClicked);
    USizeBox* QuitSize = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("QuitSize"));
    QuitSize->SetWidthOverride(170.f);
    QuitSize->SetContent(QuitButton);
    QuitWidget = QuitSize;
    if (UCanvasPanelSlot* S = Root->AddChildToCanvas(QuitSize))
    {
        S->SetAnchors(FAnchors(1.f, 1.f));
        S->SetAlignment(FVector2D(1.0, 1.0));
        S->SetPosition(FVector2D(-40.f, -36.f));
        S->SetAutoSize(true);
    }

    // ----- 왼쪽 아래: 게임 버전(DefaultGame.ini의 ProjectVersion). 서버와 버전이 달라 접속이 안 될 때 비교용. -----
    {
        FString Version;
        if (GConfig)
        {
            GConfig->GetString(TEXT("/Script/EngineSettings.GeneralProjectSettings"), TEXT("ProjectVersion"), Version, GGameIni);
        }
        if (!Version.IsEmpty())
        {
            UTextBlock* VersionText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("VersionText"));
            VersionText->SetText(FText::FromString(FString::Printf(TEXT("v%s"), *Version)));
            VersionText->SetFont(MakeFont(true, 16, FLinearColor(0.f, 0.f, 0.f, 0.75f), 2));
            VersionText->SetColorAndOpacity(FSlateColor(FLinearColor(1.f, 1.f, 1.f, 0.9f)));
            VersionWidget = VersionText;
            if (UCanvasPanelSlot* S = Root->AddChildToCanvas(VersionText))
            {
                S->SetAnchors(FAnchors(0.f, 1.f));
                S->SetAlignment(FVector2D(0.0, 1.0));
                S->SetPosition(FVector2D(28.f, -24.f));
                S->SetAutoSize(true);
            }
        }
    }

    // 지난번에 쓴 닉네임 / 주소 채우기(같은 실행 중에는 로컬 플레이어에 기억된 닉네임이 우선)
    FString SavedNick;
    FString SavedAddress;
    if (GConfig)
    {
        GConfig->GetString(ConfigSection, NicknameKey, SavedNick, GGameUserSettingsIni);
        GConfig->GetString(ConfigSection, AddressKey, SavedAddress, GGameUserSettingsIni);
    }
    if (const ULocalPlayer* LP = GetOwningLocalPlayer())
    {
        if (const UNicknameLocalSubsystem* NickSub = LP->GetSubsystem<UNicknameLocalSubsystem>())
        {
            if (!NickSub->GetNickname().IsEmpty())
            {
                SavedNick = NickSub->GetNickname();
            }
        }
    }
    NicknameBox->SetText(FText::FromString(SavedNick.Left(MaxNicknameLen)));
    // 처음 실행이라 지난 주소가 없으면 전용 서버 주소를 채워 둔다(DefaultGame.ini의 [Hide.Title] DefaultServerAddress)
    if (SavedAddress.IsEmpty() && GConfig)
    {
        GConfig->GetString(TEXT("Hide.Title"), TEXT("DefaultServerAddress"), SavedAddress, GGameIni);
    }
    AddressBox->SetText(FText::FromString(SavedAddress));
}

UWidget* UTitleWidget::GetInitialFocusWidget() const
{
    // 오프닝 중에는 이 위젯이 키를 받아 건너뛰기를 한다(숨은 글 상자로 글자가 들어가지 않게)
    if (IsIntroPlaying())
    {
        return const_cast<UTitleWidget*>(this);
    }
    if (NicknameBox && NicknameBox->GetText().IsEmpty())
    {
        return NicknameBox;
    }
    return AddressBox ? static_cast<UWidget*>(AddressBox) : static_cast<UWidget*>(NicknameBox);
}

void UTitleWidget::SetStatus(const FString& Text, bool bError)
{
    if (StatusText)
    {
        StatusText->SetText(FText::FromString(Text));
        StatusText->SetColorAndOpacity(FSlateColor(bError ? ErrorColor : SubLabelColor));
    }
}

bool UTitleWidget::CommitNickname()
{
    FString Nick;
    for (const TCHAR Ch : (NicknameBox ? NicknameBox->GetText().ToString() : FString()))
    {
        if (!FChar::IsControl(Ch))
        {
            Nick.AppendChar(Ch);
        }
    }
    Nick.TrimStartAndEndInline();

    if (Nick.IsEmpty())
    {
        SetStatus(TEXT("닉네임을 먼저 입력해 주세요"), true);
        if (NicknameBox)
        {
            NicknameBox->SetKeyboardFocus();
        }
        return false;
    }
    if (Nick.Len() > MaxNicknameLen)
    {
        SetStatus(FString::Printf(TEXT("닉네임은 %d글자까지 쓸 수 있어요"), MaxNicknameLen), true);
        return false;
    }

    if (const ULocalPlayer* LP = GetOwningLocalPlayer())
    {
        if (UNicknameLocalSubsystem* NickSub = LP->GetSubsystem<UNicknameLocalSubsystem>())
        {
            NickSub->SetNickname(Nick);
        }
    }
    if (GConfig)
    {
        GConfig->SetString(ConfigSection, NicknameKey, *Nick, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
    return true;
}

void UTitleWidget::OnHostClicked()
{
    if (bLeaving || !CommitNickname())
    {
        return;
    }

    bLeaving = true;
    SetStatus(TEXT("방을 만드는 중…"), false);
    if (HostButton) HostButton->SetIsEnabled(false);
    if (JoinButton) JoinButton->SetIsEnabled(false);

    // 이 컴퓨터가 서버가 되어 대기실을 연다(다른 사람은 이 컴퓨터 IP로 접속)
    UGameplayStatics::OpenLevel(this, FName(WaitRoomMapPath), true, TEXT("listen"));
}

void UTitleWidget::OnJoinClicked()
{
    // 접속 중에는 이 버튼이 "취소"
    if (bConnecting)
    {
        CancelConnect();
        return;
    }

    if (bLeaving || !CommitNickname())
    {
        return;
    }

    FString Address = AddressBox ? AddressBox->GetText().ToString().TrimStartAndEnd() : FString();
    Address.ReplaceInline(TEXT(" "), TEXT(""));
    if (Address.IsEmpty())
    {
        Address = TEXT("127.0.0.1");
    }

    if (GConfig)
    {
        GConfig->SetString(ConfigSection, AddressKey, *Address, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }

    APlayerController* PC = GetOwningPlayer();
    if (!PC)
    {
        return;
    }

    bConnecting = true;
    SetStatus(FString::Printf(TEXT("%s 에 접속하는 중…"), *Address), false);
    if (HostButton) HostButton->SetIsEnabled(false);
    SetJoinButtonLabel(TEXT("취소"));

    // 접속에 실패하면 엔진이 기본 맵(이 화면)으로 돌려보내고, 이유는 팝업으로 알려 준다
    PC->ClientTravel(Address, TRAVEL_Absolute);
}

void UTitleWidget::CancelConnect()
{
    // 취소로 끊기는 것이니 "서버와 연결할 수 없어요" 팝업은 띄우지 않는다
    if (UGameInstance* GI = GetGameInstance())
    {
        if (UConnectionNoticeSubsystem* Notice = GI->GetSubsystem<UConnectionNoticeSubsystem>())
        {
            Notice->SuppressFailuresForCancel();
        }
    }

    // 아직 접속을 시작하기 전(다음 틱에 시작)이면 예약된 주소를 지우고, 이미 시작했으면 접속 시도를 멈춘다
    if (GEngine && GetWorld())
    {
        if (FWorldContext* Context = GEngine->GetWorldContextFromWorld(GetWorld()))
        {
            Context->TravelURL.Empty();
        }
        GEngine->CancelPending(GetWorld());
    }

    bConnecting = false;
    if (HostButton) HostButton->SetIsEnabled(true);
    SetJoinButtonLabel(TEXT("접속하기"));
    SetStatus(TEXT("접속을 취소했어요"), false);
}

void UTitleWidget::SetJoinButtonLabel(const FString& Label)
{
    if (UTextBlock* Text = JoinButton ? Cast<UTextBlock>(JoinButton->GetContent()) : nullptr)
    {
        Text->SetText(FText::FromString(Label));
    }
}

void UTitleWidget::OnNicknameCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
    // 닉네임에서 Enter → 주소 칸으로
    if (CommitMethod == ETextCommit::OnEnter && AddressBox)
    {
        AddressBox->SetKeyboardFocus();
    }
}

void UTitleWidget::OnAddressCommitted(const FText& Text, ETextCommit::Type CommitMethod)
{
    // 주소에서 Enter → 접속하기
    if (CommitMethod == ETextCommit::OnEnter && !bConnecting)
    {
        OnJoinClicked();
    }
}

void UTitleWidget::SetHostHelpOpen(bool bOpen)
{
    bHostHelpOpen = bOpen;
    if (HostHelpBox)
    {
        HostHelpBox->SetVisibility(bOpen ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
    }
    // 안내를 펼치면 카드가 길어지므로 로고를 잠시 숨겨 화면 밖으로 넘치지 않게
    if (LogoWidget)
    {
        LogoWidget->SetVisibility(bOpen ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    }
    if (HostHelpToggleText)
    {
        HostHelpToggleText->SetText(FText::FromString(bOpen
            ? TEXT("방 만들기 안내 접기")
            : TEXT("'방 만들기'는 내 컴퓨터가 서버가 돼요 · 여는 방법 보기")));
    }
}

void UTitleWidget::OnHostHelpClicked()
{
    SetHostHelpOpen(!bHostHelpOpen);
}

void UTitleWidget::OnQuitClicked()
{
    // 접속 중이어도 그냥 끈다(이동 중이면 엔진이 정리한다)
    APlayerController* PC = GetOwningPlayer();
    UKismetSystemLibrary::QuitGame(this, PC, EQuitPreference::Quit, false);
}

// ===================== 오프닝 영상 / 등장 연출 =====================

void UTitleWidget::NativeConstruct()
{
    Super::NativeConstruct();

    // 연출 도중 화면에서 내려갔다가 다시 붙었으면(영상은 이미 닫힘) UI를 바로 보인다
    if (IntroPhase != ETitleIntroPhase::None && !IntroPlayer)
    {
        FinishIntro();
        return;
    }

    if (IntroPhase == ETitleIntroPhase::None && IntroLayer)
    {
        // 열든 못 열든 이번 실행에서는 다시 틀지 않는다
        GIntroShownFor = GetGameInstance();
        if (!TryStartIntro())
        {
            ReleaseMedia();
            IntroLayer->SetVisibility(ESlateVisibility::Collapsed);
        }
    }
}

void UTitleWidget::NativeDestruct()
{
    // 맵 이동 등으로 내려가면 영상만 닫는다(다시 붙으면 NativeConstruct에서 UI를 바로 보인다)
    ReleaseMedia();
    Super::NativeDestruct();
}

bool UTitleWidget::TryStartIntro()
{
    if (IsRunningDedicatedServer() || !IntroLayer || !IntroVideoImage)
    {
        return false;
    }

    IntroSource = NewObject<UFileMediaSource>(this);
    IntroSource->SetFilePath(GetIntroVideoPath());

    IntroPlayer = NewObject<UMediaPlayer>(this);
    IntroPlayer->PlayOnOpen = true;
    IntroPlayer->SetLooping(false);
    IntroPlayer->OnEndReached.AddDynamic(this, &UTitleWidget::OnIntroMediaEnd);
    IntroPlayer->OnMediaOpenFailed.AddDynamic(this, &UTitleWidget::OnIntroMediaFailed);

    IntroTexture = NewObject<UMediaTexture>(this);
    IntroTexture->AutoClear = true;
    IntroTexture->ClearColor = FLinearColor::Black;
    IntroTexture->SetMediaPlayer(IntroPlayer);
    IntroTexture->UpdateResource();

    FSlateBrush VideoBrush;
    VideoBrush.SetResourceObject(IntroTexture);
    VideoBrush.ImageSize = IntroVideoSize;
    VideoBrush.DrawAs = ESlateBrushDrawType::Image;
    IntroVideoImage->SetBrush(VideoBrush);

    // 영상 소리: 미디어 플레이어는 소리를 직접 내지 않아 사운드 컴포넌트가 받아서 낸다(UI 소리라 위치 없음)
    if (APlayerController* PC = GetOwningPlayer())
    {
        IntroSound = NewObject<UMediaSoundComponent>(PC);
        IntroSound->bIsUISound = true;
        IntroSound->SetMediaPlayer(IntroPlayer);
        IntroSound->RegisterComponent();
        IntroSound->Activate(false);
    }

    if (!IntroPlayer->OpenSource(IntroSource))
    {
        return false;
    }

    IntroPhase = ETitleIntroPhase::Video;
    IntroWallTime = 0.f;
    IntroLogoAge = -1.f;
    RevealTime = 0.f;
    bIntroMediaEnded = false;
    bIntroMediaFailed = false;
    bLogoFlyReady = false;

    // 영상 동안 원래 UI는 자리만 잡아 두고(로고가 날아갈 자리를 재야 한다) 보이지도, 눌리지도 않게
    SetIntroUIOpacity(0.f, 0.f, 0.f);
    if (ColumnWidget) ColumnWidget->SetVisibility(ESlateVisibility::HitTestInvisible);
    if (CardWidget) CardWidget->SetVisibility(ESlateVisibility::Hidden);
    if (QuitWidget) QuitWidget->SetVisibility(ESlateVisibility::Hidden);

    // 클릭 / 아무 키로 건너뛰기
    SetIsFocusable(true);
    return true;
}

void UTitleWidget::SetIntroUIOpacity(float LogoAlpha, float CardAlpha, float CornerAlpha)
{
    if (LogoWidget) LogoWidget->SetRenderOpacity(LogoAlpha);
    if (CardWidget) CardWidget->SetRenderOpacity(CardAlpha);
    if (QuitWidget) QuitWidget->SetRenderOpacity(CornerAlpha);
    if (VersionWidget) VersionWidget->SetRenderOpacity(CornerAlpha);
}

void UTitleWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);

    if (IntroPhase == ETitleIntroPhase::Video)
    {
        UpdateVideoPhase(InDeltaTime);
    }
    else if (IntroPhase == ETitleIntroPhase::Reveal)
    {
        UpdateReveal(InDeltaTime);
    }
}

void UTitleWidget::UpdateVideoPhase(float DeltaTime)
{
    IntroWallTime += DeltaTime;
    // 실제 영상 시각에 맞춘다(첫 장면이 늦게 떠도 하트와 로고가 어긋나지 않게)
    const float VideoTime = IntroPlayer ? static_cast<float>(IntroPlayer->GetTime().GetTotalSeconds()) : 0.f;

    // 영상을 못 열었거나 끝내 움직이지 않으면 연출 없이 UI를 보인다
    if (bIntroMediaFailed || (VideoTime <= 0.f && !bIntroMediaEnded && IntroWallTime > IntroStartTimeout))
    {
        FinishIntro();
        return;
    }

    if (IntroLogoAge < 0.f && VideoTime >= IntroLogoAppearTime)
    {
        IntroLogoAge = 0.f;
    }
    if (IntroLogoAge >= 0.f && IntroLogo)
    {
        IntroLogoAge += DeltaTime;
        const float T = IntroLogoAge / IntroLogoPopSeconds;
        IntroLogo->SetRenderOpacity(FMath::Clamp(T * 2.5f, 0.f, 1.f));
        IntroLogo->SetRenderScale(FVector2D(FMath::Lerp(0.3f, 1.f, EaseOutBack(T))));
    }

    if (VideoTime >= IntroRevealTime || bIntroMediaEnded || IntroWallTime > IntroMaxSeconds)
    {
        BeginReveal();
    }
}

void UTitleWidget::BeginReveal()
{
    IntroPhase = ETitleIntroPhase::Reveal;
    RevealTime = 0.f;
    bLogoFlyReady = false;

    // 하트 위 로고를 원래 로고 자리로 날린다: 지금 두 로고의 화면 위치/크기 차이에서 출발
    if (IntroLogo && LogoWidget && IntroLogoAge >= 0.f && LogoWidget->GetVisibility() != ESlateVisibility::Collapsed)
    {
        const FGeometry& FromGeo = IntroLogo->GetCachedGeometry();
        const FGeometry& ToGeo = LogoWidget->GetCachedGeometry();
        if (FromGeo.GetLocalSize().X > 0.f && ToGeo.GetLocalSize().X > 0.f)
        {
            float FromScale = 1.f;
            float ToScale = 1.f;
            const FVector2D From = LayoutCenter(FromGeo, FromScale);
            const FVector2D To = LayoutCenter(ToGeo, ToScale);
            if (ToScale > KINDA_SMALL_NUMBER)
            {
                LogoFlyOffset = (From - To) / ToScale;
                LogoFlyScale = (FromGeo.GetLocalSize().X * FromScale) / (ToGeo.GetLocalSize().X * ToScale);
                bLogoFlyReady = true;
            }
        }
    }

    if (bLogoFlyReady)
    {
        IntroLogo->SetRenderOpacity(0.f);
        LogoWidget->SetRenderOpacity(1.f);
        LogoWidget->SetRenderTransform(FWidgetTransform(LogoFlyOffset, FVector2D(LogoFlyScale), FVector2D::ZeroVector, 0.f));
    }

    UpdateReveal(0.f);
}

void UTitleWidget::UpdateReveal(float DeltaTime)
{
    RevealTime += DeltaTime;
    const float R = RevealTime;

    // 영상이 걷히며 뒤의 타이틀 배경이 드러난다
    if (IntroLayer)
    {
        IntroLayer->SetRenderOpacity(1.f - FMath::Clamp(R / RevealVideoFade, 0.f, 1.f));
    }

    // 로고: 하트 자리에서 제자리로(하트 로고가 없었으면 그냥 나타난다)
    if (LogoWidget)
    {
        if (bLogoFlyReady)
        {
            const float A = EaseOutCubic(R / RevealLogoFly);
            LogoWidget->SetRenderTransform(FWidgetTransform(LogoFlyOffset * (1.f - A), FVector2D(FMath::Lerp(LogoFlyScale, 1.f, A)), FVector2D::ZeroVector, 0.f));
        }
        else
        {
            LogoWidget->SetRenderOpacity(FMath::Clamp(R / 0.4f, 0.f, 1.f));
        }
    }

    // 접속 카드: 아래에서 떠오르며
    if (CardWidget)
    {
        const float C = FMath::Clamp((R - RevealCardDelay) / RevealCardSeconds, 0.f, 1.f);
        CardWidget->SetVisibility(C > 0.f ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);
        CardWidget->SetRenderOpacity(FMath::Clamp(C * RevealOutlinedFadeScale, 0.f, 1.f));
        CardWidget->SetRenderTransform(FWidgetTransform(FVector2D(0.f, RevealCardRise * (1.f - EaseOutCubic(C))),
            FVector2D(FMath::Lerp(0.9f, 1.f, EaseOutBack(C))), FVector2D::ZeroVector, 0.f));
    }

    // 구석(게임 종료 / 버전)
    const float K = FMath::Clamp((R - RevealCornerDelay) / RevealCornerSeconds, 0.f, 1.f);
    if (QuitWidget)
    {
        QuitWidget->SetVisibility(K > 0.f ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
        QuitWidget->SetRenderOpacity(FMath::Clamp(K * RevealOutlinedFadeScale, 0.f, 1.f));
    }
    if (VersionWidget) VersionWidget->SetRenderOpacity(K);

    if (R >= RevealTotal)
    {
        FinishIntro();
    }
}

void UTitleWidget::FinishIntro()
{
    if (IntroPhase == ETitleIntroPhase::None)
    {
        return;
    }
    IntroPhase = ETitleIntroPhase::None;
    ReleaseMedia();

    if (IntroLayer)
    {
        IntroLayer->SetVisibility(ESlateVisibility::Collapsed);
    }
    if (LogoWidget)
    {
        LogoWidget->SetRenderTransform(FWidgetTransform());
    }
    if (CardWidget)
    {
        CardWidget->SetRenderTransform(FWidgetTransform());
    }
    SetIntroUIOpacity(1.f, 1.f, 1.f);
    if (ColumnWidget) ColumnWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    if (CardWidget) CardWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    if (QuitWidget) QuitWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    SetHostHelpOpen(bHostHelpOpen);

    SetIsFocusable(false);
    if (UWidget* Focus = GetInitialFocusWidget())
    {
        Focus->SetKeyboardFocus();
    }

    OnIntroFinished.Broadcast();
}

void UTitleWidget::ReleaseMedia()
{
    if (IntroPlayer)
    {
        IntroPlayer->OnEndReached.RemoveAll(this);
        IntroPlayer->OnMediaOpenFailed.RemoveAll(this);
        IntroPlayer->Close();
    }
    if (IntroTexture)
    {
        IntroTexture->SetMediaPlayer(nullptr);
    }
    if (IntroVideoImage)
    {
        IntroVideoImage->SetBrush(FSlateBrush());
    }
    if (IsValid(IntroSound))
    {
        IntroSound->SetMediaPlayer(nullptr);
        IntroSound->DestroyComponent();
    }
    IntroSound = nullptr;
    IntroTexture = nullptr;
    IntroPlayer = nullptr;
    IntroSource = nullptr;
}

void UTitleWidget::OnIntroMediaEnd()
{
    bIntroMediaEnded = true;
}

void UTitleWidget::OnIntroMediaFailed(FString FailedUrl)
{
    // 플레이어 이벤트 안에서 바로 닫지 않고 다음 틱에 정리한다
    UE_LOG(LogTemp, Warning, TEXT("Opening movie failed to open: %s"), *FailedUrl);
    bIntroMediaFailed = true;
}

FReply UTitleWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (IsIntroPlaying())
    {
        FinishIntro();
        return FReply::Handled();
    }
    return Super::NativeOnMouseButtonDown(InGeometry, InMouseEvent);
}

FReply UTitleWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
    if (IsIntroPlaying())
    {
        FinishIntro();
        return FReply::Handled();
    }
    return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}
