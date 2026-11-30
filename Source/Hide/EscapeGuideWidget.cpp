#include "EscapeGuideWidget.h"

#include "MyCharacter.h"
#include "MyGameState.h"
#include "MyPlayerState.h"
#include "PasswordDoor.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "EngineUtils.h"
#include "Misc/ConfigCacheIni.h"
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

    // 탈출구 표지판(검붉은 판 + 빨간 테두리)과 맞춘 색
    const FLinearColor CardFill = Hex(30, 14, 18, 225);
    const FLinearColor CardLine = Hex(230, 60, 50);
    const FLinearColor TagFill = Hex(210, 44, 40);
    const FLinearColor TagLine = Hex(120, 18, 20);
    const FLinearColor ActionReady = Hex(255, 214, 96);
    const FLinearColor ActionWait = Hex(236, 236, 246, 200);
    const FLinearColor RulesColor = Hex(236, 236, 246);
    const FLinearColor ResultWrong = Hex(255, 150, 140);
    const FLinearColor ResultRight = Hex(140, 236, 150);

    // 탈출구에서 이 거리(cm) 안이면 안내를 띄운다
    constexpr float ShowDistance = 900.f;

    // 탈출구 목록을 다시 찾는 간격(초)
    constexpr float DoorRefreshSeconds = 2.f;

    // 접기 상태 저장 위치(GameUserSettings)
    const TCHAR* ConfigSection = TEXT("Hide.EscapeGuide");
    const TCHAR* CollapsedKey = TEXT("Collapsed");
    const FLinearColor ToggleColor = Hex(236, 236, 246, 170);

    // 화면 오른쪽 끝에서 띄우는 거리
    constexpr float RightOffset = 28.f;

    // 안내 문장은 모두 직접 줄을 나눈다(자동 줄바꿈은 말 중간에서 끊겨 어색하다). 카드 폭은 가장 긴 줄에 맞춰진다.
    const TCHAR* RunnerRulesHead =
        TEXT("· 맵의 물체 3개에 단서(숫자)가 숨어 있어요.\n")
        TEXT("   그 물체가 부서지면 단서가 나와요.\n")
        TEXT("· 단서 3개로 비밀번호를 맞히면 러너 팀 승리!\n")
        TEXT("   (같은 숫자는 두 번 나오지 않아요)\n")
        TEXT("· 틀리면 제자리에 맞은 숫자 개수를 알려 줘요.\n")
        TEXT("· 틀리면 러너 팀 모두 잠시 입력할 수 없어요.");

    const TCHAR* RunnerRules =
        TEXT("· 맵의 물체 3개에 단서(숫자)가 숨어 있어요.\n")
        TEXT("   그 물체가 부서지면 단서가 나와요.\n")
        TEXT("· 단서 3개로 비밀번호를 맞히면 러너 팀 승리!\n")
        TEXT("   (같은 숫자는 두 번 나오지 않아요)\n")
        TEXT("· 틀리면 제자리에 맞은 숫자 개수를 알려 줘요.\n")
        TEXT("· 틀리면 러너 팀 모두 잠시 입력할 수 없어요.\n")
        TEXT("   단서가 많을수록 빨리 다시 할 수 있어요.");

    const TCHAR* SeekerRulesHead =
        TEXT("· 러너들은 단서 3개를 모아 이 탈출구의\n")
        TEXT("   비밀번호를 풀면 승리해요.\n")
        TEXT("· 술래도 비밀번호를 맞히면 승리!\n")
        TEXT("   단서가 든 물체를 부수고 먼저 풀어 보세요.\n")
        TEXT("· 틀리면 제자리에 맞은 숫자 개수를 알려 줘요.\n")
        TEXT("· 틀리면 술래 팀 모두 잠시 입력할 수 없어요.");

    const TCHAR* SeekerRules =
        TEXT("· 러너들은 단서 3개를 모아 이 탈출구의\n")
        TEXT("   비밀번호를 풀면 승리해요.\n")
        TEXT("· 술래도 비밀번호를 맞히면 승리!\n")
        TEXT("   단서가 든 물체를 부수고 먼저 풀어 보세요.\n")
        TEXT("· 틀리면 제자리에 맞은 숫자 개수를 알려 줘요.\n")
        TEXT("· 틀리면 술래 팀 모두 잠시 입력할 수 없어요.\n")
        TEXT("   틀릴수록 오래 기다려야 해요.");

    const TCHAR* PracticeRules =
        TEXT("· 연습용 탈출구예요.\n")
        TEXT("   서로 다른 숫자 3개로 입력을 연습해 보세요.\n")
        TEXT("· 틀리면 제자리에 맞은 숫자 개수를 알려 줘요.\n")
        TEXT("   맞혀도 아무 일도 일어나지 않아요.\n")
        TEXT("· 게임에서는 물체가 부서질 때 나오는\n")
        TEXT("   단서 3개를 모아 비밀번호를 풀면 승리해요.");
}

void UEscapeGuideWidget::SetPracticeMode(bool bInPractice)
{
    if (bPracticeMode != bInPractice)
    {
        bPracticeMode = bInPractice;
        // 문구를 다시 고르게 한다
        State = EState::Hidden;
        if (Card)
        {
            Card->SetVisibility(ESlateVisibility::Collapsed);
        }
    }
}

TSharedRef<SWidget> UEscapeGuideWidget::RebuildWidget()
{
    if (WidgetTree && !WidgetTree->RootWidget)
    {
        BuildTree();
    }

    return Super::RebuildWidget();
}

void UEscapeGuideWidget::BuildTree()
{
    BoldFont = LoadObject<UObject>(nullptr, BoldFontPath);
    LightFont = LoadObject<UObject>(nullptr, LightFontPath);

    auto MakeFont = [this](bool bBold, int32 Size, int32 Outline)
    {
        const UObject* FontObj = bBold ? BoldFont.Get() : LightFont.Get();
        FSlateFontInfo Font = FontObj ? FSlateFontInfo(FontObj, Size) : FCoreStyle::GetDefaultFontStyle(bBold ? "Bold" : "Regular", Size);
        Font.OutlineSettings.OutlineSize = Outline;
        Font.OutlineSettings.OutlineColor = Hex(0, 0, 0, 200);
        return Font;
    };

    UOverlay* Root = WidgetTree->ConstructWidget<UOverlay>(UOverlay::StaticClass(), TEXT("Root"));
    WidgetTree->RootWidget = Root;

    Card = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Card"));
    Card->SetBrush(RoundBox(CardFill, 16.f, CardLine, 3.f));
    Card->SetPadding(FMargin(20.f, 12.f, 20.f, 14.f));
    if (UOverlaySlot* S = Root->AddChildToOverlay(Card))
    {
        // 화면 오른쪽 가운데: 아래 가운데의 장치 안내(E 술래 지망하기, 게임 설정 등)와 겹치지 않게
        S->SetHorizontalAlignment(HAlign_Right);
        S->SetVerticalAlignment(VAlign_Center);
        S->SetPadding(FMargin(0.f, 0.f, RightOffset, 0.f));
    }

    USizeBox* Width = WidgetTree->ConstructWidget<USizeBox>(USizeBox::StaticClass(), TEXT("Width"));
    WidthBox = Width;
    Card->SetContent(Width);

    UVerticalBox* Lines = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("Lines"));
    Width->SetContent(Lines);

    // 윗줄: [탈출구] 꼬리표 + 지금 할 수 있는 행동
    UHorizontalBox* Header = WidgetTree->ConstructWidget<UHorizontalBox>(UHorizontalBox::StaticClass(), TEXT("Header"));
    Lines->AddChildToVerticalBox(Header);

    UBorder* Tag = WidgetTree->ConstructWidget<UBorder>(UBorder::StaticClass(), TEXT("Tag"));
    Tag->SetBrush(RoundBox(TagFill, 10.f, TagLine, 2.f));
    Tag->SetPadding(FMargin(14.f, 3.f, 14.f, 5.f));
    UTextBlock* TagText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("TagText"));
    TagText->SetText(FText::FromString(TEXT("탈출구")));
    TagText->SetFont(MakeFont(true, 20, 2));
    TagText->SetColorAndOpacity(FSlateColor(FLinearColor::White));
    Tag->SetContent(TagText);
    if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(Tag))
    {
        S->SetVerticalAlignment(VAlign_Center);
    }

    ActionText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ActionText"));
    ActionText->SetFont(MakeFont(true, 18, 1));
    if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(ActionText))
    {
        S->SetVerticalAlignment(VAlign_Center);
        S->SetPadding(FMargin(12.f, 0.f, 0.f, 0.f));
        S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
    }

    ToggleText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ToggleText"));
    ToggleText->SetFont(MakeFont(false, 14, 1));
    ToggleText->SetColorAndOpacity(FSlateColor(ToggleColor));
    if (UHorizontalBoxSlot* S = Header->AddChildToHorizontalBox(ToggleText))
    {
        S->SetVerticalAlignment(VAlign_Center);
        S->SetPadding(FMargin(14.f, 0.f, 0.f, 0.f));
    }

    RulesText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("RulesText"));
    RulesText->SetFont(MakeFont(false, 15, 1));
    RulesText->SetColorAndOpacity(FSlateColor(RulesColor));
    RulesText->SetLineHeightPercentage(1.1f);
    if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(RulesText))
    {
        S->SetPadding(FMargin(2.f, 10.f, 0.f, 0.f));
    }

    ResultText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("ResultText"));
    ResultText->SetFont(MakeFont(true, 17, 1));
    ResultText->SetLineHeightPercentage(1.1f);
    ResultText->SetVisibility(ESlateVisibility::Collapsed);
    if (UVerticalBoxSlot* S = Lines->AddChildToVerticalBox(ResultText))
    {
        S->SetPadding(FMargin(2.f, 10.f, 0.f, 0.f));
    }

    // 지난번에 접어 두었으면 접힌 채로 시작
    if (GConfig)
    {
        GConfig->GetBool(ConfigSection, CollapsedKey, bCollapsed, GGameUserSettingsIni);
    }
    ApplyCollapsed();

    // 클릭을 막지 않는다. 평소에는 카드만 숨긴다(위젯 자체를 숨기면 틱이 멈춘다).
    SetVisibility(ESlateVisibility::HitTestInvisible);
    Card->SetVisibility(ESlateVisibility::Collapsed);
    State = EState::Hidden;
}

void UEscapeGuideWidget::ToggleCollapsed()
{
    bCollapsed = !bCollapsed;
    ApplyCollapsed();

    if (GConfig)
    {
        GConfig->SetBool(ConfigSection, CollapsedKey, bCollapsed, GGameUserSettingsIni);
        GConfig->Flush(false, GGameUserSettingsIni);
    }
}

void UEscapeGuideWidget::ApplyCollapsed()
{
    // 접으면 규칙 설명을 숨기고 한 줄(탈출구 + 지금 할 일)만 남긴다. 입력 결과/벌칙 줄은 계속 보인다.
    if (RulesText)
    {
        RulesText->SetVisibility(bCollapsed ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
    }
    if (WidthBox)
    {
        // 줄을 직접 나눠 두었으므로 폭은 늘 내용에 맞춘다
        {
            WidthBox->ClearWidthOverride();
        }
    }
    if (ToggleText)
    {
        ToggleText->SetText(FText::FromString(bCollapsed ? TEXT("[G] 안내 펴기") : TEXT("[G] 안내 접기")));
    }
}

UEscapeGuideWidget::EState UEscapeGuideWidget::ResolveState()
{
    const APlayerController* PC = GetOwningPlayer();
    const AMyCharacter* Char = PC ? Cast<AMyCharacter>(PC->GetPawn()) : nullptr;
    if (!Char || Char->IsEliminated() || Doors.Num() == 0)
    {
        return EState::Hidden;
    }

    // 가장 가까운 탈출구
    const APasswordDoor* Nearest = nullptr;
    float NearestDistSq = FMath::Square(ShowDistance);
    for (const TWeakObjectPtr<APasswordDoor>& DoorPtr : Doors)
    {
        const APasswordDoor* Door = DoorPtr.Get();
        if (!Door)
        {
            continue;
        }
        const float DistSq = FVector::DistSquared(Door->GetActorLocation(), Char->GetActorLocation());
        if (DistSq <= NearestDistSq)
        {
            NearestDistSq = DistSq;
            Nearest = Door;
        }
    }

    if (!Nearest)
    {
        return EState::Hidden;
    }

    const bool bInReach = Nearest->CanInteractFrom(Char);
    if (Char->IsSeeker())
    {
        return bInReach ? EState::SeekerNear : EState::SeekerFar;
    }
    if (Char->GetPossessedProp())
    {
        return EState::RunnerHiding;
    }
    return bInReach ? EState::RunnerNear : EState::RunnerFar;
}

void UEscapeGuideWidget::ApplyState(EState NewState)
{
    State = NewState;
    if (!Card)
    {
        return;
    }

    if (NewState == EState::Hidden)
    {
        Card->SetVisibility(ESlateVisibility::Collapsed);
        return;
    }

    const bool bSeeker = NewState == EState::SeekerFar || NewState == EState::SeekerNear;
    const bool bReady = NewState == EState::RunnerNear || NewState == EState::SeekerNear;

    FString Action;
    switch (NewState)
    {
    case EState::RunnerNear:
    case EState::SeekerNear:
        Action = TEXT("탈출구를 보고 우클릭(F): 비밀번호 입력");
        break;
    case EState::RunnerHiding:
        Action = TEXT("물체에서 나와야 비밀번호를 입력할 수 있어요");
        break;
    default:
        Action = TEXT("더 가까이 가서 탈출구를 바라보세요");
        break;
    }

    ActionText->SetText(FText::FromString(Action));
    ActionText->SetColorAndOpacity(FSlateColor(bReady ? ActionReady : ActionWait));
    RulesText->SetText(FText::FromString(bPracticeMode ? FString(PracticeRules) : BuildRules(bSeeker)));
    Card->SetVisibility(ESlateVisibility::HitTestInvisible);
}

FString UEscapeGuideWidget::BuildRules(bool bSeeker) const
{
    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS)
    {
        return bSeeker ? SeekerRules : RunnerRules;
    }

    double One = 0.0, Two = 0.0, Three = 0.0, RunnerStep = 0.0, SeekerStep = 0.0;
    GS->GetCodePenaltyRules(One, Two, Three, RunnerStep, SeekerStep);

    // 틀렸을 때 벌칙: 팀 전체가 같이 기다린다(GameState에 팀별로 하나)
    if (bSeeker)
    {
        return FString(SeekerRulesHead)
            + FString::Printf(TEXT("\n   틀릴 때마다 %.0f초씩 늘어나요 (1번 %.0f초, 2번 %.0f초 ...)"),
                SeekerStep, SeekerStep, SeekerStep * 2.0);
    }

    return FString(RunnerRulesHead)
        + FString::Printf(TEXT("\n   팀 단서 1개 이하 %.0f초 · 2개 %.0f초 · 3개 %.0f초\n   여러 번 틀리면 틀린 횟수 × %.0f초"),
            One, Two, Three, RunnerStep);
}

void UEscapeGuideWidget::ShowAttemptResult(int32 CorrectCount, bool bSuccess, double CooldownSeconds, int32 CodeLength)
{
    bHasResult = true;
    bResultSuccess = bSuccess;
    if (bSuccess)
    {
        ResultHead = bPracticeMode
            ? FString(TEXT("정답이에요! (연습이라 아무 일도 없어요)\n연습 비밀번호가 새로 바뀌었어요."))
            : FString(TEXT("정답이에요!"));
    }
    else
    {
        ResultHead = FString::Printf(TEXT("틀렸어요! 제자리에 맞은 숫자 %d / %d개"), FMath::Max(0, CorrectCount), FMath::Max(1, CodeLength));
    }

    const UWorld* World = GetWorld();
    CooldownEndTime = (World ? World->GetTimeSeconds() : 0.0) + FMath::Max(0.0, CooldownSeconds);
    LastCooldownShown = -1;
    RefreshResultText();
}

void UEscapeGuideWidget::RefreshResultText()
{
    if (!ResultText)
    {
        return;
    }
    if (!bHasResult)
    {
        ResultText->SetVisibility(ESlateVisibility::Collapsed);
        return;
    }

    const UWorld* World = GetWorld();
    const double Now = World ? World->GetTimeSeconds() : 0.0;

    // 팀 대기 시간이 따로 있으면 그것도 본다(다른 팀원이 틀려도 같이 기다린다)
    double Remaining = FMath::Max(0.0, CooldownEndTime - Now);
    const APlayerController* PC = GetOwningPlayer();
    const AMyPlayerState* MPS = PC ? PC->GetPlayerState<AMyPlayerState>() : nullptr;
    const AMyGameState* GS = World ? World->GetGameState<AMyGameState>() : nullptr;
    if (GS && MPS && !bPracticeMode)
    {
        Remaining = FMath::Max(Remaining, GS->GetCodeInputCooldownRemaining(MPS->GetFinalRole()));
    }

    const int32 Seconds = FMath::CeilToInt(Remaining);
    if (Seconds == LastCooldownShown)
    {
        return;
    }
    LastCooldownShown = Seconds;

    FString Line = ResultHead;
    if (!bResultSuccess)
    {
        Line += Seconds > 0
            ? FString::Printf(TEXT("\n벌칙: %d초 뒤에 다시 입력할 수 있어요."), Seconds)
            : FString(TEXT("\n지금 다시 입력할 수 있어요."));
    }
    ResultText->SetText(FText::FromString(Line));
    ResultText->SetColorAndOpacity(FSlateColor(bResultSuccess ? ResultRight : ResultWrong));
    ResultText->SetVisibility(ESlateVisibility::HitTestInvisible);
}

void UEscapeGuideWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
    Super::NativeTick(MyGeometry, InDeltaTime);

    if (State != EState::Hidden)
    {
        RefreshResultText();
    }

    DoorRefreshTimer -= InDeltaTime;
    if (DoorRefreshTimer <= 0.f)
    {
        DoorRefreshTimer = DoorRefreshSeconds;
        Doors.Reset();
        if (UWorld* World = GetWorld())
        {
            for (TActorIterator<APasswordDoor> It(World); It; ++It)
            {
                Doors.Add(*It);
            }
        }
    }

    const EState NewState = ResolveState();
    if (NewState != State)
    {
        ApplyState(NewState);
    }
}
