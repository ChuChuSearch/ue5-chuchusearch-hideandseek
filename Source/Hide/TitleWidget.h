#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "TitleWidget.generated.h"

class UEditableTextBox;
class UTextBlock;
class UButton;
class USoundBase;
class UImage;
class UMediaPlayer;
class UMediaTexture;
class UFileMediaSource;
class UMediaSoundComponent;

// 타이틀 화면 오프닝 연출 단계
enum class ETitleIntroPhase : uint8
{
    None,   // 연출 없음(UI 사용 가능)
    Video,  // 영상 재생 중(하트에서 로고 등장)
    Reveal  // 영상이 걷히고 로고가 제자리로, 나머지 UI가 차례로 등장
};

// 처음 화면(ConnectMap). 닉네임과 접속할 주소를 넣고 "방 만들기" 또는 "접속하기".
// 닉네임은 로컬 플레이어에 기억해 두었다가 대기실에 들어가면 바로 서버에 보낸다.
// 닉네임과 마지막 주소는 다음 실행 때도 채워지도록 GameUserSettings에 저장한다.
// WBP 없이 C++에서 그린다.
// 게임을 켜고 처음 이 화면이 뜰 때만 오프닝 영상(Content/Movies/StartVideo.mp4)을 먼저 틀고,
// 영상 속 하트 자리에서 타이틀 로고가 튀어나온 뒤 제자리로 날아가며 나머지 UI가 차례로 나타난다.
// 클릭이나 아무 키로 영상을 건너뛸 수 있다. 재접속 등으로 다시 돌아오면 영상 없이 바로 UI가 보인다.
UCLASS()
class HIDE_API UTitleWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    // 입력 포커스를 줄 칸(닉네임이 비어 있으면 닉네임, 아니면 주소)
    // 오프닝 영상 중에는 이 위젯 자체(클릭/키로 건너뛰기를 받는다).
    UWidget* GetInitialFocusWidget() const;

    // 오프닝 영상 / 등장 연출이 진행 중인지
    bool IsIntroPlaying() const { return IntroPhase != ETitleIntroPhase::None; }

    // 연출이 끝나 UI를 쓸 수 있게 되면 한 번 불린다(건너뛰어도 불린다)
    FSimpleMulticastDelegate OnIntroFinished;

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeConstruct() override;
    virtual void NativeDestruct() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
    virtual FReply NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
    virtual FReply NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;

private:
    void BuildTree();
    FSlateFontInfo MakeFont(bool bBold, int32 Size, const FLinearColor& OutlineColor = FLinearColor::Transparent, int32 OutlineSize = 0) const;
    UEditableTextBox* MakeField(const FName Name, const FString& Hint);
    UButton* MakeButton(const FName Name, const FString& Label, const FLinearColor& Fill, const FLinearColor& Hover, const FLinearColor& Line);
    UTextBlock* MakeLabel(const FString& Text);

    // 닉네임을 확인해 로컬에 기억한다. 비어 있으면 안내를 띄우고 false.
    bool CommitNickname();
    void SetStatus(const FString& Text, bool bError);

    // ----- 오프닝 영상 / 등장 연출 -----
    // 이번 실행에서 처음 뜬 타이틀 화면이면 영상을 연다. 못 열면 false.
    bool TryStartIntro();
    void UpdateVideoPhase(float DeltaTime);
    void BeginReveal();
    void UpdateReveal(float DeltaTime);
    // 연출을 바로 끝내고 UI를 모두 제자리에 보인다(건너뛰기, 영상 실패 등)
    void FinishIntro();
    void ReleaseMedia();
    void SetIntroUIOpacity(float LogoAlpha, float CardAlpha, float CornerAlpha);

    UFUNCTION()
    void OnIntroMediaEnd();

    UFUNCTION()
    void OnIntroMediaFailed(FString FailedUrl);

    UFUNCTION()
    void OnHostHelpClicked();

    void SetHostHelpOpen(bool bOpen);

    UFUNCTION()
    void OnHostClicked();

    UFUNCTION()
    void OnJoinClicked();

    // 오른쪽 아래 "게임 종료"
    UFUNCTION()
    void OnQuitClicked();

    // 접속 중 "취소"
    void CancelConnect();
    void SetJoinButtonLabel(const FString& Label);

    UFUNCTION()
    void OnNicknameCommitted(const FText& Text, ETextCommit::Type CommitMethod);

    UFUNCTION()
    void OnAddressCommitted(const FText& Text, ETextCommit::Type CommitMethod);

    UPROPERTY(Transient)
    TObjectPtr<UEditableTextBox> NicknameBox;

    UPROPERTY(Transient)
    TObjectPtr<UEditableTextBox> AddressBox;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> StatusText;

    UPROPERTY(Transient)
    TObjectPtr<UButton> HostButton;

    UPROPERTY(Transient)
    TObjectPtr<UButton> JoinButton;

    UPROPERTY(Transient)
    TObjectPtr<UObject> BoldFont;

    UPROPERTY(Transient)
    TObjectPtr<UObject> LightFont;

    UPROPERTY(Transient)
    TObjectPtr<USoundBase> ClickSound;

    UPROPERTY(Transient)
    TObjectPtr<class UBorder> HostHelpBox;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> HostHelpToggleText;

    UPROPERTY(Transient)
    TObjectPtr<UWidget> LogoWidget;

    // 오프닝 영상
    UPROPERTY(Transient)
    TObjectPtr<UMediaPlayer> IntroPlayer;

    UPROPERTY(Transient)
    TObjectPtr<UMediaTexture> IntroTexture;

    UPROPERTY(Transient)
    TObjectPtr<UFileMediaSource> IntroSource;

    UPROPERTY(Transient)
    TObjectPtr<UMediaSoundComponent> IntroSound;

    // 영상 + 검은 바탕 묶음(배경 바로 위, 카드 아래)
    UPROPERTY(Transient)
    TObjectPtr<UWidget> IntroLayer;

    UPROPERTY(Transient)
    TObjectPtr<UImage> IntroVideoImage;

    // 영상 속 하트 자리에 뜨는 로고(영상과 같은 좌표계라 화면 비율이 달라도 하트에 붙어 있다)
    UPROPERTY(Transient)
    TObjectPtr<UWidget> IntroLogo;

    UPROPERTY(Transient)
    TObjectPtr<UWidget> BackgroundWidget;

    UPROPERTY(Transient)
    TObjectPtr<UWidget> ColumnWidget;

    UPROPERTY(Transient)
    TObjectPtr<UWidget> CardWidget;

    UPROPERTY(Transient)
    TObjectPtr<UWidget> QuitWidget;

    UPROPERTY(Transient)
    TObjectPtr<UWidget> VersionWidget;

    ETitleIntroPhase IntroPhase = ETitleIntroPhase::None;
    float IntroWallTime = 0.f;      // 영상을 연 뒤 흐른 실제 시간(영상이 멈췄을 때 대비)
    float IntroLogoAge = -1.f;      // 하트 로고가 뜬 뒤 흐른 시간(-1이면 아직)
    float RevealTime = 0.f;
    bool bIntroMediaEnded = false;
    bool bIntroMediaFailed = false;
    bool bLogoFlyReady = false;
    FVector2D LogoFlyOffset = FVector2D::ZeroVector;
    float LogoFlyScale = 1.f;

    bool bHostHelpOpen = false;

    bool bLeaving = false;
    bool bConnecting = false;
};
