#include "MyPlayerController.h"

#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "InputCoreTypes.h"

#include "GhostCharacter.h"
#include "DestroyProgressWidget.h"
#include "MyCharacter.h"
#include "MyGameMode.h"
#include "MyGameState.h"
#include "MyPlayerState.h"
#include "PasswordDoor.h"
#include "PropBase.h"
#include "WaitRoomGameMode.h"

#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Kismet/GameplayStatics.h"
#include "Components/AudioComponent.h"
#include "Sound/SoundBase.h"
#include "Components/PrimitiveComponent.h"
#include "TimerManager.h"
#include "SettingsWidget.h"
#include "GameFramework/GameUserSettings.h"
#include "HitFlashWidget.h"
#include "EliminationNoticeWidget.h"
#include "HideCameraShakes.h"
#include "ControlsGuideWidget.h"
#include "ReturnCountdownWidget.h"
#include "CrosshairWidget.h"
#include "ScoreboardWidget.h"
#include "GameTimelineBar.h"
#include "ResultScoreWidget.h"
#include "LobbyPanelWidget.h"
#include "LobbySettingsWidget.h"
#include "ReconnectWaitWidget.h"
#include "SeekerBlindWidget.h"
#include "ForcedSwapWarningWidget.h"
#include "EscapeGuideWidget.h"
#include "RuleTipWidget.h"
#include "RulebookWidget.h"
#include "SpectateHudWidget.h"
#include "PropIconSet.h"
#include "Components/SizeBox.h"
#include "Engine/Texture2D.h"
#include "Camera/CameraActor.h"
#include "EngineUtils.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Engine/Texture2D.h"
#include "NicknameLocalSubsystem.h"
#include "Components/EditableTextBox.h"
#include "Sound/SoundClass.h"
#include "Sound/SoundMix.h"
#include "Misc/ConfigCacheIni.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/NavigationConfig.h"
#include "Blueprint/WidgetTree.h"
#include "TitleWidget.h"
#include "MusicSubsystem.h"
#include "LobbyDevices.h"
#include "LobbyHudWidget.h"
#include "UObject/ConstructorHelpers.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"

namespace
{
    // 게임 화면 위쪽(남은 시간 / 단계 / 팀 인원) 글자를 메이플스토리체로 맞춘다. 크기·외곽선은 블루프린트 설정 그대로.
    void ApplyMaplestoryTopFont(UUserWidget* Widget)
    {
        if (!Widget)
        {
            return;
        }

        UObject* BoldFont = LoadObject<UObject>(nullptr, TEXT("/Game/Game/Fonts/Maplestory_Bold_Font.Maplestory_Bold_Font"));
        if (!BoldFont)
        {
            return;
        }

        for (const TCHAR* Name : { TEXT("TimerText"), TEXT("PhaseText"), TEXT("RedTeam_Text"), TEXT("BlueTeam_Text"),
                                   TEXT("SeekerCount"), TEXT("RunnerCount") })
        {
            if (UTextBlock* Text = Cast<UTextBlock>(Widget->GetWidgetFromName(Name)))
            {
                FSlateFontInfo Font = Text->GetFont();
                if (Font.FontObject != BoldFont)
                {
                    Font.FontObject = BoldFont;
                    Font.TypefaceFontName = NAME_None;
                    Text->SetFont(Font);
                }
            }
        }
    }
}

AMyPlayerController::AMyPlayerController()
{
    bShowMouseCursor = true;
    bEnableClickEvents = true;
    bEnableMouseOverEvents = true;

    // 치트 신호기 빛기둥(패키징 시 같이 포함되도록 여기서 직접 참조)
    static ConstructorHelpers::FObjectFinder<UStaticMesh> BeaconMeshFinder(TEXT("/Engine/BasicShapes/Cylinder.Cylinder"));
    if (BeaconMeshFinder.Succeeded())
    {
        ClueBeaconMesh = BeaconMeshFinder.Object;
    }

    static ConstructorHelpers::FObjectFinder<UMaterialInterface> BeaconMaterialFinder(TEXT("/Game/Game/Materials/M_CheatBeacon.M_CheatBeacon"));
    if (BeaconMaterialFinder.Succeeded())
    {
        ClueBeaconMaterial = BeaconMaterialFinder.Object;
    }

    // 유령 물체 버튼에 쓸 물체 사진 목록
    static ConstructorHelpers::FObjectFinder<UPropIconSet> PropIconsFinder(TEXT("/Game/Game/Data/DA_PropIcons.DA_PropIcons"));
    if (PropIconsFinder.Succeeded())
    {
        PropIcons = PropIconsFinder.Object;
    }
}

void AMyPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    DestroyClueCheatBeams();
    Super::EndPlay(EndPlayReason);
}

void AMyPlayerController::BeginPlay()
{
    Super::BeginPlay();

    if (IsLocalController())
    {
        LoadVolumeSettings();
        ApplyVolumeSettings();
    }

    ULocalPlayer* LP = GetLocalPlayer();
    if (LP)
    {
        UEnhancedInputLocalPlayerSubsystem* Subsystem = LP->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
        if (Subsystem && IMC_Default)
        {
            Subsystem->AddMappingContext(IMC_Default, 0);
        }
    }

    const FString LevelName = UGameplayStatics::GetCurrentLevelName(this, true);

    if (LevelName == TEXT("WaitRoomMap"))
    {
        ShowWaitRoomUI();
        CloseGameRoomUI();
        PlayMusic(WaitRoomMusic);
    }
    else if (LevelName == TEXT("GameMap"))
    {
        CloseWaitRoomUI();
        ShowGameRoomUI();
    }
    else if (LevelName == TEXT("ConnectMap"))
    {
        CloseGameRoomUI();
        ShowTitleUI();
        // 처음 화면도 로비와 같은 배경음(같은 음량 배율). 오프닝 영상이 나오는 중이면 영상 소리와 겹치지 않게 끝난 뒤에.
        if (TitleWidget && TitleWidget->IsIntroPlaying())
        {
            TitleWidget->OnIntroFinished.AddUObject(this, &AMyPlayerController::OnTitleIntroFinished);
        }
        else
        {
            PlayMusic(WaitRoomMusic);
        }
    }
    else
    {
        CloseWaitRoomUI();
        CloseGameRoomUI();
    }
}

void AMyPlayerController::SetupInputComponent()
{
    Super::SetupInputComponent();

    UEnhancedInputComponent* EIC = Cast<UEnhancedInputComponent>(InputComponent);
    if (EIC)
    {
        if (IA_Possess)
        {
            EIC->BindAction(IA_Possess, ETriggerEvent::Started, this, &AMyPlayerController::OnPossessPressed);
        }

        if (IA_Lock)
        {
            EIC->BindAction(IA_Lock, ETriggerEvent::Started, this, &AMyPlayerController::OnLockPressed);
        }

        if (IA_Attack)
        {
            EIC->BindAction(IA_Attack, ETriggerEvent::Started, this, &AMyPlayerController::OnAttackPressed);
            EIC->BindAction(IA_Attack, ETriggerEvent::Completed, this, &AMyPlayerController::OnAttackReleased);
            EIC->BindAction(IA_Attack, ETriggerEvent::Canceled, this, &AMyPlayerController::OnAttackReleased);
        }

        if (IA_GhostPlacementRefresh)
        {
            EIC->BindAction(IA_GhostPlacementRefresh, ETriggerEvent::Started, this, &AMyPlayerController::OnGhostPlacementRefreshPressed);
        }
    }

    // Tab은 대기실 메뉴 / 점수판 키로 쓴다. 버튼을 누른 뒤 Tab이 UI 포커스 이동에 먹히지 않게 Tab 이동을 끈다.
    if (IsLocalController() && FSlateApplication::IsInitialized())
    {
        TSharedRef<FNavigationConfig> NavConfig = MakeShared<FNavigationConfig>();
        NavConfig->bTabNavigation = false;
        FSlateApplication::Get().SetNavigationConfig(NavConfig);
    }

    // 볼륨 설정 창. 에디터 PIE에서는 ESC가 플레이 종료라서 F10도 같이 쓴다.
    if (InputComponent)
    {
        InputComponent->BindKey(EKeys::Escape, IE_Pressed, this, &AMyPlayerController::ToggleSettingsMenu);
        InputComponent->BindKey(EKeys::F10, IE_Pressed, this, &AMyPlayerController::ToggleSettingsMenu);
        InputComponent->BindKey(EKeys::H, IE_Pressed, this, &AMyPlayerController::ToggleControlsGuide);
        InputComponent->BindKey(EKeys::G, IE_Pressed, this, &AMyPlayerController::ToggleEscapeGuide);
        InputComponent->BindKey(EKeys::F1, IE_Pressed, this, &AMyPlayerController::ToggleRulebook);
        InputComponent->BindKey(EKeys::Tab, IE_Pressed, this, &AMyPlayerController::ShowScoreboard);
        InputComponent->BindKey(EKeys::Tab, IE_Released, this, &AMyPlayerController::HideScoreboard);
        InputComponent->BindKey(EKeys::Enter, IE_Pressed, this, &AMyPlayerController::OnEnterPressed);
        InputComponent->BindKey(EKeys::E, IE_Pressed, this, &AMyPlayerController::OnLobbyInteractPressed);

        // 유령 관전: V 켜기/끄기, ← → 대상 바꾸기(좌/우클릭은 OnAttackPressed / PlayerTick에서)
        InputComponent->BindKey(EKeys::V, IE_Pressed, this, &AMyPlayerController::ToggleSpectate);
        InputComponent->BindKey(EKeys::Right, IE_Pressed, this, &AMyPlayerController::SpectateNext);
        InputComponent->BindKey(EKeys::Left, IE_Pressed, this, &AMyPlayerController::SpectatePrev);

#if !UE_BUILD_SHIPPING
        // 치트: Ctrl+Shift+C 단서 위치/비밀번호 보기
        InputComponent->BindKey(FInputChord(EKeys::C, true, true, false, false), IE_Pressed, this, &AMyPlayerController::ToggleClueCheat);
#endif
    }
}

namespace
{
    const TCHAR* VolumeConfigSection = TEXT("/Script/Hide.VolumeSettings");
}

float AMyPlayerController::GetVolumeSetting(EVolumeChannel Channel) const
{
    switch (Channel)
    {
    case EVolumeChannel::Music: return VolumeMusic;
    case EVolumeChannel::SFX: return VolumeSFX;
    default: return VolumeMaster;
    }
}

void AMyPlayerController::SetVolumeSetting(EVolumeChannel Channel, float Value)
{
    Value = FMath::Clamp(Value, 0.f, 1.f);
    switch (Channel)
    {
    case EVolumeChannel::Music: VolumeMusic = Value; break;
    case EVolumeChannel::SFX: VolumeSFX = Value; break;
    default: VolumeMaster = Value; break;
    }
    ApplyVolumeSettings();
}

void AMyPlayerController::LoadVolumeSettings()
{
    if (!GConfig)
    {
        return;
    }

    GConfig->GetFloat(VolumeConfigSection, TEXT("Master"), VolumeMaster, GGameUserSettingsIni);
    GConfig->GetFloat(VolumeConfigSection, TEXT("Music"), VolumeMusic, GGameUserSettingsIni);
    GConfig->GetFloat(VolumeConfigSection, TEXT("SFX"), VolumeSFX, GGameUserSettingsIni);
    VolumeMaster = FMath::Clamp(VolumeMaster, 0.f, 1.f);
    VolumeMusic = FMath::Clamp(VolumeMusic, 0.f, 1.f);
    VolumeSFX = FMath::Clamp(VolumeSFX, 0.f, 1.f);

    GConfig->GetFloat(VolumeConfigSection, TEXT("MouseSensitivity"), MouseSensitivity, GGameUserSettingsIni);
    GConfig->GetBool(VolumeConfigSection, TEXT("InvertMouseY"), bInvertMouseY, GGameUserSettingsIni);
    MouseSensitivity = FMath::Clamp(MouseSensitivity, MinMouseSensitivity, MaxMouseSensitivity);
}

void AMyPlayerController::SetMouseSensitivity(float Value)
{
    MouseSensitivity = FMath::Clamp(Value, MinMouseSensitivity, MaxMouseSensitivity);
}

void AMyPlayerController::SetInvertMouseY(bool bInvert)
{
    bInvertMouseY = bInvert;
}

void AMyPlayerController::AddYawInput(float Val)
{
    Super::AddYawInput(Val * MouseSensitivity);
}

void AMyPlayerController::AddPitchInput(float Val)
{
    Super::AddPitchInput(Val * MouseSensitivity * (bInvertMouseY ? -1.f : 1.f));
}

void AMyPlayerController::SaveVolumeSettings() const
{
    if (!GConfig)
    {
        return;
    }

    GConfig->SetFloat(VolumeConfigSection, TEXT("Master"), VolumeMaster, GGameUserSettingsIni);
    GConfig->SetFloat(VolumeConfigSection, TEXT("Music"), VolumeMusic, GGameUserSettingsIni);
    GConfig->SetFloat(VolumeConfigSection, TEXT("SFX"), VolumeSFX, GGameUserSettingsIni);
    GConfig->SetFloat(VolumeConfigSection, TEXT("MouseSensitivity"), MouseSensitivity, GGameUserSettingsIni);
    GConfig->SetBool(VolumeConfigSection, TEXT("InvertMouseY"), bInvertMouseY, GGameUserSettingsIni);
    GConfig->Flush(false, GGameUserSettingsIni);
}

void AMyPlayerController::ApplyVolumeSettings()
{
    if (!IsLocalController() || GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    if (!VolumeMix)
    {
        VolumeMix = NewObject<USoundMix>(this, TEXT("VolumeMix"));
        UGameplayStatics::PushSoundMixModifier(this, VolumeMix);
    }

    // 전체 볼륨은 두 클래스에 곱해서 적용
    if (USoundClass* MusicClass = MusicSoundClass.LoadSynchronous())
    {
        UGameplayStatics::SetSoundMixClassOverride(this, VolumeMix, MusicClass, VolumeMaster * VolumeMusic, 1.f, 0.f, true);
    }
    if (USoundClass* SFXClass = SFXSoundClass.LoadSynchronous())
    {
        UGameplayStatics::SetSoundMixClassOverride(this, VolumeMix, SFXClass, VolumeMaster * VolumeSFX, 1.f, 0.f, true);
    }
}

void AMyPlayerController::ClientPlayHitFlash_Implementation(bool bEliminated)
{
    if (!IsLocalController())
    {
        return;
    }

    if (!HitFlashWidget)
    {
        HitFlashWidget = CreateWidget<UHitFlashWidget>(this, UHitFlashWidget::StaticClass());
    }
    if (!HitFlashWidget)
    {
        return;
    }

    if (!HitFlashWidget->IsInViewport())
    {
        // 게임 UI 위, 설정 창(1000) 아래
        HitFlashWidget->AddToViewport(900);
    }

    HitFlashWidget->Play(bEliminated ? 1.0f : 0.8f, bEliminated ? 1.4f : 0.7f);

    // 맞은 본인 카메라만 흔든다
    if (PlayerCameraManager)
    {
        PlayerCameraManager->StartCameraShake(bEliminated
            ? UEliminatedCameraShake::StaticClass()
            : UHitCameraShake::StaticClass());
    }
}

UEliminationNoticeWidget* AMyPlayerController::EnsureNoticeWidget()
{
    if (!IsLocalController())
    {
        return nullptr;
    }

    if (!EliminationNoticeWidget)
    {
        EliminationNoticeWidget = CreateWidget<UEliminationNoticeWidget>(this, UEliminationNoticeWidget::StaticClass());
    }
    if (EliminationNoticeWidget && !EliminationNoticeWidget->IsInViewport())
    {
        // 피격 효과(900) 아래, 게임 UI 위
        EliminationNoticeWidget->AddToViewport(850);
    }
    if (EliminationNoticeWidget)
    {
        // 위쪽 시간 바 바로 아래에 띄운다(강제 교체 경고는 오른쪽에 따로 뜬다)
        EliminationNoticeWidget->SetTopAnchors(GetTopTimeBarWidget(), nullptr);
    }
    return EliminationNoticeWidget;
}

void AMyPlayerController::EnsureEscapeGuide(bool bPractice)
{
    if (!IsLocalController())
    {
        return;
    }

    if (!EscapeGuideWidget)
    {
        EscapeGuideWidget = CreateWidget<UEscapeGuideWidget>(this, UEscapeGuideWidget::StaticClass());
    }
    if (EscapeGuideWidget)
    {
        EscapeGuideWidget->SetPracticeMode(bPractice);
        if (!EscapeGuideWidget->IsInViewport())
        {
            EscapeGuideWidget->AddToViewport(20);
        }
    }
}

UWidget* AMyPlayerController::GetTopTimeBarWidget() const
{
    const UWidget* Frame = GameRoomWidgetInstance ? GameRoomWidgetInstance->GetWidgetFromName(TEXT("TimeBar")) : nullptr;
    return Frame ? Frame->GetParent() : nullptr;
}

void AMyPlayerController::ClientShowEliminationNotice_Implementation(const FString& RunnerName, int32 RemainingRunners)
{
    if (UEliminationNoticeWidget* Notice = EnsureNoticeWidget())
    {
        Notice->AddNotice(RunnerName, RemainingRunners);
    }
}

void AMyPlayerController::ClientShowConnectionNotice_Implementation(const FString& PlayerName, EConnectionNoticeKind Kind, const FString& SubText)
{
    UEliminationNoticeWidget* Notice = EnsureNoticeWidget();
    if (!Notice)
    {
        return;
    }

    auto Hex = [](uint8 R, uint8 G, uint8 B) { return FLinearColor::FromSRGBColor(FColor(R, G, B)); };
    const FString Name = PlayerName.IsEmpty() ? TEXT("플레이어") : PlayerName;

    switch (Kind)
    {
    case EConnectionNoticeKind::Disconnected:
        Notice->AddMessage(Name, TEXT(" 님의 연결이 끊겼어요"), SubText, Hex(120, 190, 255), Hex(170, 210, 255));
        break;
    case EConnectionNoticeKind::Reconnected:
        Notice->AddMessage(Name, TEXT(" 님이 다시 들어왔어요"), SubText, Hex(110, 210, 140), Hex(170, 235, 190));
        break;
    case EConnectionNoticeKind::Left:
        Notice->AddMessage(Name, TEXT(" 님이 게임을 나갔어요"), SubText, Hex(200, 190, 180), Hex(220, 210, 200));
        break;
    case EConnectionNoticeKind::DroppedOut:
        Notice->AddMessage(Name, TEXT(" 님이 돌아오지 않아 탈락했어요"), SubText, Hex(255, 128, 128), Hex(255, 160, 160));
        break;
    default:
        break;
    }
}

void AMyPlayerController::UpdateControlsGuide()
{
    if (!IsLocalController() || !GetWorld())
    {
        return;
    }

    // 게임 맵에서 게임이 진행 중일 때만 보여준다(대기실/결과 화면 제외)
    EGuideRole GuideRole = EGuideRole::None;
    const bool bGameMap = GetWorld()->GetMapName().Contains(TEXT("GameMap"));
    const AMyGameState* GS = GetWorld()->GetGameState<AMyGameState>();
    const bool bEnded = GS && GS->GetGamePhase() == EGamePhase::Ended;

    if (IsInWaitRoomMap())
    {
        // 로비 맵: 연습 역할에 맞는 조작법. 러너를 지망했으면 러너 조작법(+로비 조작)을 보여 준다.
        const AMyPlayerState* LobbyPS = GetPlayerState<AMyPlayerState>();
        const bool bRunnerWish = LobbyPS && LobbyPS->GetPreference() == ERolePreference::RunnerWish;
        if (GetGhostCharacter())
        {
            GuideRole = EGuideRole::Ghost;
        }
        else if (const AMyCharacter* LobbyMC = GetMyCharacter())
        {
            GuideRole = LobbyMC->IsSeeker() ? EGuideRole::Seeker
                : (bRunnerWish ? EGuideRole::LobbyRunner : EGuideRole::Lobby);
        }
    }
    else if (bGameMap && !bEnded)
    {
        if (GetGhostCharacter())
        {
            GuideRole = EGuideRole::Ghost;
        }
        else if (const AMyCharacter* MC = GetMyCharacter())
        {
            GuideRole = MC->IsSeeker() ? EGuideRole::Seeker : EGuideRole::Runner;
        }
    }

    if (GuideRole == EGuideRole::None && !ControlsGuideWidget)
    {
        return;
    }

    if (!ControlsGuideWidget)
    {
        ControlsGuideWidget = CreateWidget<UControlsGuideWidget>(this, UControlsGuideWidget::StaticClass());
        if (!ControlsGuideWidget)
        {
            return;
        }
    }

    if (!ControlsGuideWidget->IsInViewport())
    {
        // 탈락 알림(850)/피격 효과(900)/설정 창(1000) 아래
        ControlsGuideWidget->AddToViewport(800);

        // 대기실 메뉴가 열려 있으면 메뉴를 가리지 않게 숨겨 둔다
        if (bLobbyMenuOpen)
        {
            ControlsGuideWidget->SetVisibility(ESlateVisibility::Collapsed);
        }
    }

    ControlsGuideWidget->SetRole(GuideRole);
}

void AMyPlayerController::ToggleEscapeGuide()
{
    // 탈출구 근처라서 카드가 떠 있을 때만 접고 편다
    if (EscapeGuideWidget && EscapeGuideWidget->IsShowing())
    {
        EscapeGuideWidget->ToggleCollapsed();
    }
}

void AMyPlayerController::ToggleControlsGuide()
{
    if (ControlsGuideWidget)
    {
        ControlsGuideWidget->ToggleExpanded();
    }
}

void AMyPlayerController::ShowScoreboard()
{
    if (!IsLocalController() || SettingsWidget)
    {
        return;
    }

    // 대기실(로비 맵)에서 Tab은 누르고 있는 동안 참가자 목록
    if (IsInWaitRoomMap())
    {
        if (LobbyPanelWidget)
        {
            LobbyPanelWidget->SetPlayersVisible(true);
        }
        return;
    }

    // 게임 맵(게임 진행 중이거나 끝난 뒤)에서만
    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS || GS->GetGamePhase() == EGamePhase::None)
    {
        return;
    }

    if (!ScoreboardWidget)
    {
        ScoreboardWidget = CreateWidget<UScoreboardWidget>(this, UScoreboardWidget::StaticClass());
        if (!ScoreboardWidget)
        {
            return;
        }
    }

    if (!ScoreboardWidget->IsInViewport())
    {
        // 결과 화면(1000)보다 위, 설정 창(1000)과 같은 층
        ScoreboardWidget->AddToViewport(1002);
    }
    ScoreboardWidget->RefreshNow();
}

void AMyPlayerController::ClientReceiveTeamScores_Implementation(const TArray<FTeamScoreEntry>& Entries)
{
    TeamScoreCache.Reset();
    for (const FTeamScoreEntry& Entry : Entries)
    {
        if (Entry.Player)
        {
            TeamScoreCache.Add(Entry.Player.Get(), Entry.Stats);
        }
    }
}

bool AMyPlayerController::GetVisibleScoreStats(const AMyPlayerState* PS, FHideScoreStats& OutStats) const
{
    if (!PS)
    {
        return false;
    }

    // 게임이 끝나면 모두 공개
    if (PS->AreScoresRevealed())
    {
        OutStats = PS->GetRevealedScoreStats();
        return true;
    }

    // 내 점수는 나에게만 복제된다
    if (PS == PlayerState)
    {
        OutStats = PS->GetScoreStats();
        return true;
    }

    // 팀원 점수는 서버가 보내 준 것
    if (const FHideScoreStats* Cached = TeamScoreCache.Find(PS))
    {
        OutStats = *Cached;
        return true;
    }

    return false;
}

void AMyPlayerController::HideScoreboard()
{
    if (LobbyPanelWidget)
    {
        LobbyPanelWidget->SetPlayersVisible(false);
    }
    if (ScoreboardWidget && ScoreboardWidget->IsInViewport())
    {
        ScoreboardWidget->RemoveFromParent();
    }
}

void AMyPlayerController::ToggleSettingsMenu()
{
    if (SettingsWidget)
    {
        CloseSettingsMenu();
        return;
    }

    // 로비 게임 설정 창이 열려 있으면 ESC는 그 창부터 닫는다
    if (LobbySettingsWidget && IsInWaitRoomMap())
    {
        ToggleLobbySettingsWindow();
        return;
    }

    if (!IsLocalController())
    {
        return;
    }

    // 설정 창이 열리면 Tab을 뗀 입력이 안 들어오므로 점수판을 먼저 닫는다
    HideScoreboard();

    // 설정 창은 모든 키를 받아 F1이 안 들어가므로 규칙서도 닫아 둔다
    if (RulebookWidget && RulebookWidget->IsInViewport())
    {
        RulebookWidget->RemoveFromParent();
    }

    SettingsWidget = CreateWidget<USettingsWidget>(this, USettingsWidget::StaticClass());
    if (!SettingsWidget)
    {
        return;
    }

    SettingsWidget->InitFromController(this);
    SettingsWidget->AddToViewport(1000);

    bSettingsPrevShowCursor = bShowMouseCursor;
    bShowMouseCursor = true;

    // 설정 창을 만지는 동안 게임 입력(클릭 공격, 이동 등)이 들어가지 않게 UI 전용 입력으로 바꾼다.
    // 누르고 있던 공격(길게 누르기)도 취소한다.
    CancelAttackInput();
    FlushPressedKeys();

    FInputModeUIOnly Mode;
    Mode.SetWidgetToFocus(SettingsWidget->TakeWidget());
    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Mode);
}

void AMyPlayerController::CancelAttackInput()
{
    GetWorldTimerManager().ClearTimer(TH_AttackHold);

    if (bHoldTriggered)
    {
        if (AMyCharacter* MC = GetMyCharacter())
        {
            MC->RequestCancelDestroyPropSkill();
        }
        HideDestroyProgressUI();
    }

    bHoldTriggered = false;
    AttackHoldTarget = nullptr;
}

void AMyPlayerController::LeaveToConnectScreen()
{
    if (!IsLocalController())
    {
        return;
    }

    // 설정 저장과 창 정리는 평소 닫을 때와 같은 경로로
    CloseSettingsMenu();
    // 로비 배경음은 처음 화면에서도 같은 곡이라 끊지 않고 이어 간다(게임 음악이면 멈춘다)
    const UMusicSubsystem* MusicSub = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMusicSubsystem>() : nullptr;
    if (!MusicSub || MusicSub->GetCurrentMusic() != WaitRoomMusic)
    {
        StopMusic();
    }

    // 접속 화면 맵을 열면 서버와의 연결이 끊기고(방장이면 방이 닫힌다) 새 맵의 UI가 뜬다
    UGameplayStatics::OpenLevel(this, FName(TEXT("ConnectMap")));
}

void AMyPlayerController::CloseSettingsMenu()
{
    if (!SettingsWidget)
    {
        return;
    }

    // 유지를 누르지 않은 그래픽 변경은 되돌린다
    SettingsWidget->HandleClosing();
    SettingsWidget->RemoveFromParent();
    SettingsWidget = nullptr;
    SaveVolumeSettings();

    // 설정 창에서 마우스를 떼는 순간이 게임 클릭으로 이어지지 않게
    CancelAttackInput();
    FlushPressedKeys();

    // 그래픽 설정(렌더링 배율 슬라이더는 드래그 중 저장하지 않으므로 여기서 저장)
    if (UGameUserSettings* GameSettings = GEngine ? GEngine->GetGameUserSettings() : nullptr)
    {
        GameSettings->SaveSettings();
    }

    // 열기 전 상태로 되돌린다(게임 중이면 커서 숨기고 게임 입력만)
    bShowMouseCursor = bSettingsPrevShowCursor;
    if (!bSettingsPrevShowCursor)
    {
        SetInputMode(FInputModeGameOnly());
    }
    else
    {
        FInputModeGameAndUI Mode;
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        Mode.SetHideCursorDuringCapture(false);
        SetInputMode(Mode);
    }

    // 열려 있는 사이 상태가 바뀌었을 수 있으므로(탈락해서 유령이 됨, 경기 끝 등) 지금 화면에 맞춰 다시 정한다
    RestoreInputModeForState();
}

void AMyPlayerController::PlayerTick(float DeltaTime)
{
    Super::PlayerTick(DeltaTime);

    // 대기실 메뉴가 열려 있는 동안 캐릭터 이동 / 시점 막기를 유지한다
    if (bLobbyMenuOpen || LobbySettingsWidget)
    {
        ApplyLobbyMenuInput();
    }

    // 대기실: 지금 E로 상호작용할 장치, 연습 역할 화면
    if (IsInWaitRoomMap())
    {
        LobbyFocusDevice = FindLobbyFocusDevice();
        UpdateLobbyPractice();
    }
    else
    {
        LobbyFocusDevice = nullptr;
    }

    UpdateHovered();
    UpdateGhostUI();
    UpdatePasswordInputState();

    TeamStatusRefreshElapsed += DeltaTime;
    if (TeamStatusRefreshElapsed >= TeamStatusRefreshInterval)
    {
        TeamStatusRefreshElapsed = 0.f;
        UpdateGameRoomTeamStatus();
        UpdateGameTimeWidgets();
    }

    UpdatePhaseSounds();
    // 안내 카드 조건은 0.2초마다만 확인한다(매 틱 문자열을 만들지 않게)
    RuleTipCheckElapsed += DeltaTime;
    if (RuleTipCheckElapsed >= 0.2f)
    {
        RuleTipCheckElapsed = 0.f;
        UpdateRuleTips();
    }
    UpdateControlsGuide();
    UpdateClueCheat();

    if (bSpectating)
    {
        UpdateSpectate(DeltaTime);
        if (bSpectating && WasInputKeyJustPressed(EKeys::RightMouseButton))
        {
            SpectatePrev();
        }
        return;
    }

    if (AGhostCharacter* Ghost = GetGhostCharacter())
    {
        if (WasInputKeyJustPressed(EKeys::RightMouseButton) && Ghost->IsPlacementMode())
        {
            Ghost->CancelPlacementMode();
        }
    }

    if (WasInputKeyJustPressed(EKeys::RightMouseButton) && TryOpenPasswordInput())
    {
        return;
    }

    AMyCharacter* MC = GetMyCharacter();
    if (!MC) return;

    if (bHoldTriggered && IsValid(AttackHoldTarget))
    {
        APropBase* CurrentAimProp = GetAimPropUnderCrosshair();
        if (CurrentAimProp != AttackHoldTarget)
        {
            MC->RequestCancelDestroyPropSkill();
            AttackHoldTarget = nullptr;
            HideDestroyProgressUI();
        }
    }

    if (!MC->IsPossessing()) return;
    if (!MC->IsLocked()) return;

    float Dir = 0.f;
    if (IsInputKeyDown(EKeys::Q)) Dir -= 1.f;
    if (IsInputKeyDown(EKeys::E)) Dir += 1.f;
    if (FMath::IsNearlyZero(Dir)) return;

    MC->RequestRotateLocked(Dir);
}

void AMyPlayerController::OnPossessPressed(const FInputActionValue& Value)
{
    if (bLobbyMenuOpen)
    {
        return;
    }

    if (TryOpenPasswordInput())
    {
        return;
    }

    AMyCharacter* MC = GetMyCharacter();
    if (!MC) return;

    if (MC->IsPossessing())
    {
        MC->RequestReleaseProp();
        return;
    }

    APropBase* Prop = GetHoveredProp();
    if (!Prop) return;

    MC->RequestPossessProp(Prop);
}

void AMyPlayerController::OnLockPressed(const FInputActionValue& Value)
{
    AMyCharacter* MC = GetMyCharacter();
    if (!MC) return;

    MC->ToggleLocked();
}

void AMyPlayerController::UpdateHovered()
{
    AMyCharacter* MC = GetMyCharacter();

    if (MC && MC->IsSeeker())
    {
        if (OutlinedActor)
        {
            ClearOutline(OutlinedActor);
            OutlinedActor = nullptr;
        }

        // 술래는 물체를 고르지 않지만, 탈출구는 바라봐야 비밀번호를 입력할 수 있다
        FHitResult SeekerHit;
        const bool bSeekerHit = GetScreenRayHit(SeekerHit, bShowMouseCursor);
        HoveredActor = bSeekerHit ? Cast<APasswordDoor>(SeekerHit.GetActor()) : nullptr;
        return;
    }

    if (MC && MC->IsPossessing())
    {
        if (OutlinedActor)
        {
            ClearOutline(OutlinedActor);
            OutlinedActor = nullptr;
        }

        HoveredActor = nullptr;
        return;
    }

    FHitResult Hit;
    const bool bHit = GetScreenRayHit(Hit, bShowMouseCursor);

    AActor* NewHoveredActor = bHit ? Hit.GetActor() : nullptr;
    HoveredActor = NewHoveredActor;

    ApplyOutline(NewHoveredActor);
}

void AMyPlayerController::ApplyOutline(AActor* NewHovered)
{
    AMyCharacter* MC = GetMyCharacter();
    APawn* P = GetPawn();

    if (!MC || !P || MC->IsSeeker())
    {
        if (OutlinedActor)
        {
            ClearOutline(OutlinedActor);
            OutlinedActor = nullptr;
        }
        return;
    }

    if (!NewHovered)
    {
        if (OutlinedActor)
        {
            ClearOutline(OutlinedActor);
            OutlinedActor = nullptr;
        }
        return;
    }

    APropBase* Prop = Cast<APropBase>(NewHovered);
    if (!Prop)
    {
        if (OutlinedActor)
        {
            ClearOutline(OutlinedActor);
            OutlinedActor = nullptr;
        }
        return;
    }

    UPrimitiveComponent* Prim = Prop->GetStaticMesh();
    if (!Prim)
    {
        if (OutlinedActor)
        {
            ClearOutline(OutlinedActor);
            OutlinedActor = nullptr;
        }
        return;
    }

    int32 Stencil = 1;

    if (Prop->IsPossessionBanned())
    {
        Stencil = 3;
    }
    else if (Prop->IsPossessedNet())
    {
        Stencil = 3;
    }
    else
    {
        const float Dist = FVector::Dist(P->GetActorLocation(), Prop->GetActorLocation());

        if (Dist <= MC->MaxPossessDistance)
        {
            Stencil = 2;
        }
    }

    if (OutlinedActor && OutlinedActor != NewHovered)
    {
        ClearOutline(OutlinedActor);
        OutlinedActor = nullptr;
    }

    Prim->SetRenderCustomDepth(true);
    Prim->SetCustomDepthStencilValue(Stencil);

    OutlinedActor = NewHovered;
}

void AMyPlayerController::ClearOutline(AActor* ActorToClear)
{
    if (!ActorToClear) return;

    APropBase* Prop = Cast<APropBase>(ActorToClear);
    if (!Prop) return;

    if (UPrimitiveComponent* Prim = Prop->GetStaticMesh())
    {
        Prim->SetRenderCustomDepth(true);
        Prim->SetCustomDepthStencilValue(0);
    }
}

// ===== 치트: 단서 위치 / 비밀번호 보기 =====
// 단서 데이터는 서버에만 있으므로 서버에 요청해서 받아온다. Shipping 빌드에서는 아무 것도 하지 않는다.

void AMyPlayerController::ToggleClueCheat()
{
#if !UE_BUILD_SHIPPING
    if (bClueCheatOn)
    {
        bClueCheatOn = false;
        ClearClueCheatOutlines();
        DestroyClueCheatBeams();
        ClueCheatProps.Reset();
        ClueCheatCode.Reset();
        if (GEngine)
        {
            GEngine->AddOnScreenDebugMessage(-1, 2.f, FColor::Silver, TEXT("[치트] 단서 보기 끔"));
        }
        return;
    }

    ServerRequestClueCheat();
#endif
}

void AMyPlayerController::ServerRequestClueCheat_Implementation()
{
#if !UE_BUILD_SHIPPING
    // 에디터(PIE) 테스트나 리슨 서버 방장 본인만. 서버를 Development로 패키징해도 원격 클라이언트는 비밀번호를 받을 수 없다.
    const bool bPIE = GetWorld() && GetWorld()->WorldType == EWorldType::PIE;
    if (!bPIE && !IsLocalController())
    {
        return;
    }

    AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS)
    {
        return;
    }

    TArray<APropBase*> ClueProps;
    TArray<int32> Code;
    GS->GetClueCheatInfo_Server(ClueProps, Code);

    UE_LOG(LogTemp, Warning, TEXT("[Cheat] %s requested clue info: %d props, code length %d"),
        *GetNameSafe(PlayerState), ClueProps.Num(), Code.Num());

    ClientReceiveClueCheat(ClueProps, Code);
#endif
}

void AMyPlayerController::ClientReceiveClueCheat_Implementation(const TArray<APropBase*>& ClueProps, const TArray<int32>& Code)
{
#if !UE_BUILD_SHIPPING
    ClearClueCheatOutlines();
    DestroyClueCheatBeams();

    ClueCheatProps.Reset();
    for (APropBase* Prop : ClueProps)
    {
        if (!Prop)
        {
            continue;
        }

        ClueCheatProps.Add(Prop);

        // 이 플레이어 화면에만 존재하는 빛기둥(복제되지 않는 로컬 컴포넌트).
        // PlayerController는 항상 숨김 액터라 그 컴포넌트는 그려지지 않으므로 프롭 액터에 붙여 만든다.
        UStaticMeshComponent* Beam = nullptr;
        if (ClueBeaconMesh && ClueBeaconMaterial)
        {
            Beam = NewObject<UStaticMeshComponent>(Prop, NAME_None, RF_Transient);
            Beam->SetStaticMesh(ClueBeaconMesh);
            Beam->SetMaterial(0, ClueBeaconMaterial);
            Beam->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            Beam->SetCastShadow(false);
            Beam->SetUsingAbsoluteLocation(true);
            Beam->SetUsingAbsoluteRotation(true);
            Beam->SetUsingAbsoluteScale(true);
            // 기본 원기둥은 지름 100, 높이 100, 중심이 가운데
            Beam->SetWorldScale3D(FVector(ClueBeaconWidth / 100.f, ClueBeaconWidth / 100.f, ClueBeaconHeight / 100.f));
            Beam->RegisterComponent();
        }
        ClueCheatBeams.Add(Beam);
    }
    ClueCheatCode = Code;
    bClueCheatOn = true;

    UpdateClueCheat();
#endif
}

void AMyPlayerController::UpdateClueCheat()
{
#if !UE_BUILD_SHIPPING
    if (!bClueCheatOn || !IsLocalController())
    {
        return;
    }

    // 마우스 올림 테두리가 지울 수 있으므로 매 프레임 다시 칠한다
    int32 Remaining = 0;
    for (int32 Index = 0; Index < ClueCheatProps.Num(); ++Index)
    {
        APropBase* Prop = ClueCheatProps[Index].Get();
        UPrimitiveComponent* Prim = Prop ? Prop->GetStaticMesh() : nullptr;
        UStaticMeshComponent* Beam = ClueCheatBeams.IsValidIndex(Index) ? ClueCheatBeams[Index].Get() : nullptr;

        if (!Prim)
        {
            // 프롭이 부서졌으면 빛기둥도 치운다(프롭과 함께 이미 사라졌을 수도 있음)
            if (IsValid(Beam))
            {
                Beam->DestroyComponent();
            }
            if (ClueCheatBeams.IsValidIndex(Index))
            {
                ClueCheatBeams[Index] = nullptr;
            }
            continue;
        }

        ++Remaining;
        Prim->SetRenderCustomDepth(true);
        Prim->SetCustomDepthStencilValue(ClueCheatStencil);

        // 프롭이 움직일 수 있으니 매 프레임 위치를 맞춘다(기둥 아래쪽 끝 = 프롭 중심)
        if (Beam)
        {
            const FVector Base = Prim->Bounds.Origin;
            Beam->SetWorldLocation(Base + FVector(0.f, 0.f, ClueBeaconHeight * 0.5f));
        }
    }

    if (GEngine)
    {
        FString CodeText;
        for (const int32 Number : ClueCheatCode)
        {
            CodeText += FString::Printf(TEXT("%d "), Number);
        }
        if (CodeText.IsEmpty())
        {
            CodeText = TEXT("(없음)");
        }

        // 같은 키로 매 프레임 덮어써서 켜져 있는 동안 계속 보이게 한다
        const uint64 MessageKey = 0x434C5545; // "CLUE"
        GEngine->AddOnScreenDebugMessage(MessageKey, 0.5f, FColor::Yellow,
            FString::Printf(TEXT("[치트] 비밀번호: %s | 남은 단서 프롭: %d개 (Ctrl+Shift+C로 끄기)"), *CodeText.TrimEnd(), Remaining));
    }
#endif
}

void AMyPlayerController::DestroyClueCheatBeams()
{
    for (UStaticMeshComponent* Beam : ClueCheatBeams)
    {
        if (IsValid(Beam))
        {
            Beam->DestroyComponent();
        }
    }
    ClueCheatBeams.Reset();
}

void AMyPlayerController::ClearClueCheatOutlines()
{
    for (const TWeakObjectPtr<APropBase>& PropPtr : ClueCheatProps)
    {
        APropBase* Prop = PropPtr.Get();
        if (!Prop || Prop == OutlinedActor)
        {
            continue;
        }

        ClearOutline(Prop);
    }
}

AMyCharacter* AMyPlayerController::GetMyCharacter() const
{
    return Cast<AMyCharacter>(GetPawn());
}

APropBase* AMyPlayerController::GetHoveredProp() const
{
    return Cast<APropBase>(HoveredActor);
}

APasswordDoor* AMyPlayerController::GetHoveredPasswordDoor() const
{
    return Cast<APasswordDoor>(HoveredActor);
}

bool AMyPlayerController::TryOpenPasswordInput()
{
    AMyCharacter* MC = GetMyCharacter();
    if (!MC || MC->IsPossessing())
    {
        return false;
    }

    APasswordDoor* Door = GetHoveredPasswordDoor();
    if (!Door)
    {
        FHitResult Hit;
        if (GetHitResultUnderCursor(ECC_Visibility, true, Hit))
        {
            Door = Cast<APasswordDoor>(Hit.GetActor());
            if (!Door && Hit.GetActor())
            {
                UE_LOG(LogTemp, Verbose, TEXT("Password input cursor hit non-door actor: %s"), *Hit.GetActor()->GetName());
            }
        }
    }

    if (!Door)
    {
        FHitResult Hit;
        if (GetScreenRayHit(Hit, false))
        {
            Door = Cast<APasswordDoor>(Hit.GetActor());
            if (!Door && Hit.GetActor())
            {
                UE_LOG(LogTemp, Verbose, TEXT("Password input center hit non-door actor: %s"), *Hit.GetActor()->GetName());
            }
        }
    }

    if (!Door)
    {
        TArray<AActor*> PasswordDoors;
        UGameplayStatics::GetAllActorsOfClass(GetWorld(), APasswordDoor::StaticClass(), PasswordDoors);

        float BestDistanceSq = TNumericLimits<float>::Max();
        for (AActor* Actor : PasswordDoors)
        {
            APasswordDoor* Candidate = Cast<APasswordDoor>(Actor);
            if (!Candidate || !Candidate->CanInteractFrom(MC))
            {
                continue;
            }

            const float DistanceSq = FVector::DistSquared(Candidate->GetActorLocation(), MC->GetActorLocation());
            if (DistanceSq < BestDistanceSq)
            {
                BestDistanceSq = DistanceSq;
                Door = Candidate;
            }
        }
    }

    if (!Door || !Door->CanInteractFrom(MC))
    {
        UE_LOG(LogTemp, Verbose, TEXT("Password input failed: no interactable PasswordDoor found."));
        return false;
    }

    ActivePasswordDoor = Door;
    ShowPasswordInputUI();
    return true;
}

void AMyPlayerController::UpdatePasswordInputState()
{
    if (!IsLocalController() || !PasswordInputWidgetInstance)
    {
        return;
    }

    const AMyCharacter* MC = GetMyCharacter();
    if (!MC || !IsValid(ActivePasswordDoor) || !ActivePasswordDoor->CanInteractFrom(MC))
    {
        ClosePasswordInputUI();
        return;
    }

    double CooldownRemaining = 0.0;
    const AMyPlayerState* MyPS = GetPlayerState<AMyPlayerState>();
    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (MyPS && GS)
    {
        CooldownRemaining = GS->GetCodeInputCooldownRemaining(MyPS->GetFinalRole());
    }

    BroadcastPasswordCooldownUpdated(CooldownRemaining);
}

void AMyPlayerController::BroadcastPasswordCooldownUpdated(double CooldownRemaining)
{
    if (!IsLocalController() || !PasswordInputWidgetInstance)
    {
        return;
    }

    static const FName FuncName(TEXT("OnPasswordCooldownUpdated"));
    if (UFunction* Fn = PasswordInputWidgetInstance->FindFunction(FuncName))
    {
        struct FPasswordCooldownUpdatedParams
        {
            double CooldownRemaining;
        };

        FPasswordCooldownUpdatedParams Params;
        Params.CooldownRemaining = CooldownRemaining;

        PasswordInputWidgetInstance->ProcessEvent(Fn, &Params);
    }
    else if (!bWarnedMissingPasswordCooldownFn)
    {
        // 매 틱 불리므로 한 번만 알린다
        bWarnedMissingPasswordCooldownFn = true;
        UE_LOG(LogTemp, Warning, TEXT("Password widget has no OnPasswordCooldownUpdated event/function."));
        if (GEngine)
        {
            GEngine->AddOnScreenDebugMessage(
                INDEX_NONE,
                2.0f,
                FColor::Red,
                TEXT("WBP_PasswordInput: OnPasswordCooldownUpdated not found")
            );
        }
    }
}

void AMyPlayerController::ShowWaitRoomUI()
{
    if (!IsLocalController()) return;
    if (LobbyHudWidget) return;

    // 대기실은 로비 맵: 예전 대기실 화면(WBP_WaitRoom)은 쓰지 않는다.
    // 준비 / 역할 지망 / 게임 설정은 맵의 장치로, 닉네임은 처음 화면에서 정한다.

    // 닉네임 보내기. 처음 화면을 거치지 않고 들어온 경우(에디터에서 바로 실행 등)에는 임시 이름을 붙인다.
    // (게임을 마치고 돌아온 경우에도 서버의 PlayerState가 새로 만들어지므로 다시 보낸다)
    UNicknameLocalSubsystem* NickSub = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UNicknameLocalSubsystem>() : nullptr;
    FString Nickname = NickSub ? NickSub->GetNickname() : FString();
    if (Nickname.IsEmpty())
    {
        Nickname = FString::Printf(TEXT("플레이어%03d"), FMath::RandRange(1, 999));
        if (NickSub)
        {
            NickSub->SetNickname(Nickname);
        }
    }
    PendingNickname = Nickname;
    LastSentNickname.Empty();
    GetWorldTimerManager().SetTimer(TH_NicknameSend, this, &AMyPlayerController::SendPendingNickname, 0.5f, false);

    // 왼쪽 아래 채팅 + Tab 참가자 목록
    if (!LobbyPanelWidget)
    {
        LobbyPanelWidget = CreateWidget<ULobbyPanelWidget>(this, ULobbyPanelWidget::StaticClass());
    }
    if (LobbyPanelWidget && !LobbyPanelWidget->IsInViewport())
    {
        LobbyPanelWidget->AddToViewport(10);
    }

    // 장치 표지판 / 이름표 / E 안내
    LobbyHudWidget = CreateWidget<ULobbyHudWidget>(this, ULobbyHudWidget::StaticClass());
    if (LobbyHudWidget)
    {
        LobbyHudWidget->AddToViewport(4);
    }

    // 로비 연습용 탈출구 안내
    EnsureEscapeGuide(true);

    bLobbyMenuOpen = false;
    RefreshLobbyInputMode();
}

void AMyPlayerController::ShowTitleUI()
{
    if (!IsLocalController())
    {
        return;
    }

    if (!TitleWidget)
    {
        TitleWidget = CreateWidget<UTitleWidget>(this, UTitleWidget::StaticClass());
    }
    if (TitleWidget && !TitleWidget->IsInViewport())
    {
        TitleWidget->AddToViewport(5);
    }

    FocusTitleUI();
    // 화면이 처음 그려진 뒤 한 번 더(맵을 막 연 프레임에는 키보드 포커스가 안 잡힐 때가 있다)
    GetWorldTimerManager().SetTimer(TH_TitleFocus, this, &AMyPlayerController::FocusTitleUI, 0.2f, false);
}

void AMyPlayerController::OnTitleIntroFinished()
{
    PlayMusic(WaitRoomMusic);
    FocusTitleUI();
}

void AMyPlayerController::FocusTitleUI()
{
    if (!TitleWidget)
    {
        return;
    }

    FInputModeUIOnly Mode;
    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Mode);
    SetShowMouseCursor(true);

    // 글 상자는 입력 모드의 포커스 대상으로 넘기면 감싼 위젯이 잡혀 경고가 난다. 직접 키보드 포커스를 준다.
    if (UWidget* Focus = TitleWidget->GetInitialFocusWidget())
    {
        Focus->SetKeyboardFocus();
    }
}

bool AMyPlayerController::IsInWaitRoomMap() const
{
    // 한 틱에 여러 번 불리므로 맵(월드)이 바뀔 때만 이름을 다시 확인한다
    if (CachedMapCheckWorld.Get() != GetWorld())
    {
        CachedMapCheckWorld = GetWorld();
        bCachedInWaitRoomMap = UGameplayStatics::GetCurrentLevelName(this, true) == TEXT("WaitRoomMap");
    }
    return bCachedInWaitRoomMap;
}

void AMyPlayerController::OpenLobbyChat()
{
    // 비밀번호 창(탈출구 연습)이 열려 있으면 Enter는 그 창의 입력이므로 채팅을 열지 않는다
    if (!IsLocalController() || !LobbyPanelWidget || bLobbyMenuOpen || SettingsWidget || PasswordInputWidgetInstance)
    {
        return;
    }

    bLobbyMenuOpen = true;
    // 채팅을 여는 순간 누르고 있던 이동 키가 남지 않게
    FlushPressedKeys();
    LobbyPanelWidget->OpenChatInput();
    RefreshLobbyInputMode();
}

void AMyPlayerController::OnLobbyChatClosed()
{
    if (!bLobbyMenuOpen)
    {
        return;
    }
    bLobbyMenuOpen = false;
    FlushPressedKeys();
    RefreshLobbyInputMode();
}

void AMyPlayerController::RefreshLobbyInputMode()
{
    if (!IsLocalController() || SettingsWidget)
    {
        // 설정 창이 닫힐 때 다시 맞춘다
        return;
    }

    if (bLobbyMenuOpen && LobbyPanelWidget && LobbyPanelWidget->GetChatInput())
    {
        // 채팅 입력: 글 상자에 키보드를 주고, Tab / ESC 같은 남는 키는 컨트롤러까지 오게 게임+UI
        FInputModeGameAndUI Mode;
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        Mode.SetHideCursorDuringCapture(false);
        Mode.SetWidgetToFocus(LobbyPanelWidget->GetChatInput()->TakeWidget());
        SetInputMode(Mode);
        bShowMouseCursor = false;
    }
    else if (LobbySettingsWidget)
    {
        // 게임 설정 창: 마우스로 만진다
        FInputModeGameAndUI Mode;
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        Mode.SetHideCursorDuringCapture(false);
        SetInputMode(Mode);
        bShowMouseCursor = true;
    }
    else if (PasswordInputWidgetInstance)
    {
        // 탈출구 연습 비밀번호 창: 숫자 버튼을 마우스로 누른다
        FInputModeGameAndUI Mode;
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        Mode.SetHideCursorDuringCapture(false);
        Mode.SetWidgetToFocus(PasswordInputWidgetInstance->TakeWidget());
        SetInputMode(Mode);
        bShowMouseCursor = true;
    }
    else if (GhostUIWidgetInstance)
    {
        // 유령 체험: 물체 아이콘을 마우스로 고른다(게임에서 유령이 될 때와 같은 입력)
        FInputModeGameAndUI Mode;
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        Mode.SetHideCursorDuringCapture(false);
        SetInputMode(Mode);
        bShowMouseCursor = true;
    }
    else
    {
        // 그냥 돌아다니는 중. 글 상자에 남은 키보드 포커스를 게임 화면으로 돌려준다
        FSlateApplication::Get().SetAllUserFocusToGameViewport();
        SetInputMode(FInputModeGameOnly());
        bShowMouseCursor = false;
    }

    ApplyLobbyMenuInput();
}

void AMyPlayerController::OnEnterPressed()
{
    if (!IsLocalController() || !IsInWaitRoomMap() || SettingsWidget || LobbySettingsWidget)
    {
        return;
    }
    OpenLobbyChat();
}

ALobbyDevice* AMyPlayerController::FindLobbyFocusDevice() const
{
    const APawn* MyPawn = GetPawn();
    UWorld* World = GetWorld();
    if (!MyPawn || !World)
    {
        return nullptr;
    }

    ALobbyDevice* Best = nullptr;
    float BestDist = TNumericLimits<float>::Max();
    for (TActorIterator<ALobbyDevice> It(World); It; ++It)
    {
        ALobbyDevice* Device = *It;
        if (!Device->IsPawnInRange(MyPawn))
        {
            continue;
        }
        FString Text;
        bool bEnabled = true;
        if (!Device->GetPrompt(this, Text, bEnabled))
        {
            continue;
        }
        const float Dist = Device->GetHorizontalDistanceTo(MyPawn);
        if (Dist < BestDist)
        {
            BestDist = Dist;
            Best = Device;
        }
    }
    return Best;
}

void AMyPlayerController::OnLobbyInteractPressed()
{
    if (!IsLocalController() || !IsInWaitRoomMap() || SettingsWidget || bLobbyMenuOpen)
    {
        return;
    }

    // 게시판 창이 열려 있으면 E로 닫는다
    if (LobbySettingsWidget)
    {
        ToggleLobbySettingsWindow();
        return;
    }

    ALobbyDevice* Device = FindLobbyFocusDevice();
    if (Device && Device->InteractLocal(this))
    {
        ServerLobbyInteract(Device);
    }
}

void AMyPlayerController::ServerLobbyInteract_Implementation(ALobbyDevice* Device)
{
    // 대기실에서, 장치 가까이 있을 때만
    if (!Device || !GetWorld() || !GetWorld()->GetAuthGameMode<AWaitRoomGameMode>())
    {
        return;
    }
    if (!Device->IsPawnInRange(GetPawn()))
    {
        return;
    }
    Device->InteractServer(this);
}

void AMyPlayerController::ClientEndLobbyGhost_Implementation()
{
    if (!IsLocalController())
    {
        return;
    }

    if (GhostUIWidgetInstance)
    {
        GhostUIWidgetInstance->RemoveFromParent();
        GhostUIWidgetInstance = nullptr;
    }
    if (APawn* MyPawn = GetPawn())
    {
        SetViewTarget(MyPawn);
    }
    bEnableClickEvents = false;
    bEnableMouseOverEvents = false;
    RefreshLobbyInputMode();
}

void AMyPlayerController::UpdateLobbyPractice()
{
    if (!IsLocalController())
    {
        return;
    }

    // 유령 체험 중에는 채팅을 유령 물체 버튼 위로
    if (LobbyPanelWidget)
    {
        LobbyPanelWidget->SetChatRaised(GhostUIWidgetInstance != nullptr);
    }

    // 술래 연습 중일 때만 조준점(게임 맵에서는 게임 화면이 따로 관리한다)
    const AMyCharacter* MC = GetMyCharacter();
    const bool bSeeker = MC && MC->IsSeeker();
    if (bSeeker && !CrosshairWidget)
    {
        CrosshairWidget = CreateWidget<UCrosshairWidget>(this, UCrosshairWidget::StaticClass());
        if (CrosshairWidget)
        {
            CrosshairWidget->AddToViewport(5);
        }
    }
    else if (!bSeeker && CrosshairWidget)
    {
        CrosshairWidget->RemoveFromParent();
        CrosshairWidget = nullptr;
    }
}

void AMyPlayerController::ApplyLobbyMenuInput()
{
    // 이동 / 시점 무시는 횟수로 쌓이므로 상태가 다를 때만 바꾼다
    // (캐릭터를 새로 조종하면 엔진이 무시 상태를 초기화하므로 PlayerTick에서도 맞춘다)
    const bool bBlock = (bLobbyMenuOpen || LobbySettingsWidget) && !SettingsWidget;
    if (bBlock)
    {
        if (!IsMoveInputIgnored())
        {
            SetIgnoreMoveInput(true);
        }
        if (!IsLookInputIgnored())
        {
            SetIgnoreLookInput(true);
        }
    }
    else
    {
        ResetIgnoreMoveInput();
        ResetIgnoreLookInput();
    }
}

void AMyPlayerController::SendPendingNickname()
{
    const FString Nickname = PendingNickname.TrimStartAndEnd();
    if (Nickname.IsEmpty() || Nickname == LastSentNickname)
    {
        return;
    }

    AMyPlayerState* PS = GetPlayerState<AMyPlayerState>();
    if (!PS)
    {
        // 접속 직후라 아직 PlayerState가 안 왔으면 잠시 뒤 다시 시도
        GetWorldTimerManager().SetTimer(TH_NicknameSend, this, &AMyPlayerController::SendPendingNickname, 0.5f, false);
        return;
    }

    PS->ServerSetNickname(Nickname);
    LastSentNickname = Nickname;

    if (UNicknameLocalSubsystem* NickSub = GetLocalPlayer() ? GetLocalPlayer()->GetSubsystem<UNicknameLocalSubsystem>() : nullptr)
    {
        NickSub->SetNickname(Nickname);
    }
}

void AMyPlayerController::ClientCloseWaitRoomUI_Implementation()
{
    CloseWaitRoomUI();
}

void AMyPlayerController::ClientEnterWaitRoomUI_Implementation()
{
    if (!IsLocalController())
    {
        return;
    }

    ClosePasswordInputUI();
    CloseGameRoomUI();

    if (GhostUIWidgetInstance)
    {
        GhostUIWidgetInstance->RemoveFromParent();
        GhostUIWidgetInstance = nullptr;
    }

    ShowWaitRoomUI();

    StopFeverLoop();
    PlayMusic(WaitRoomMusic);
}

void AMyPlayerController::SendLobbyChat(const FString& Message)
{
    const FString Trimmed = Message.TrimStartAndEnd();
    if (!Trimmed.IsEmpty())
    {
        ServerSendLobbyChat(Trimmed.Left(AWaitRoomGameMode::MaxChatLength));
    }
}

void AMyPlayerController::ServerSendLobbyChat_Implementation(const FString& Message)
{
    // 대기실에서만(게임 중에는 대기실 게임 모드가 없어서 무시된다)
    if (AWaitRoomGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWaitRoomGameMode>() : nullptr)
    {
        GM->HandleLobbyChat(this, Message);
    }
}

void AMyPlayerController::ClientSetLobbyGameSettings_Implementation(const FLobbyGameSettings& InSettings)
{
    LobbyGameSettings = InSettings;
    bHasLobbyGameSettings = true;
}

void AMyPlayerController::ServerSetLobbyGameSettings_Implementation(const FLobbyGameSettings& InSettings, bool bResetToDefaults)
{
    if (AWaitRoomGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AWaitRoomGameMode>() : nullptr)
    {
        GM->HandleSetLobbyGameSettings(this, InSettings, bResetToDefaults);
    }
}

void AMyPlayerController::ToggleLobbySettingsWindow()
{
    if (!IsLocalController())
    {
        return;
    }

    if (LobbySettingsWidget)
    {
        LobbySettingsWidget->RemoveFromParent();
        LobbySettingsWidget = nullptr;
        if (IsInWaitRoomMap())
        {
            RefreshLobbyInputMode();
        }
        return;
    }

    LobbySettingsWidget = CreateWidget<ULobbySettingsWidget>(this, ULobbySettingsWidget::StaticClass());
    if (LobbySettingsWidget)
    {
        // 대기실 화면(10) 위, 설정 창(1000) 아래
        LobbySettingsWidget->AddToViewport(500);
    }

    if (IsInWaitRoomMap())
    {
        RefreshLobbyInputMode();
    }
}

void AMyPlayerController::RequestSetPreference(ERolePreference InPreference)
{
    if (AMyPlayerState* PS = GetPlayerState<AMyPlayerState>())
    {
        PS->ServerSetPreference(InPreference);
    }
}

void AMyPlayerController::ClientReceiveLobbyChat_Implementation(const FString& SenderName, const FString& Message, bool bSystem)
{
    if (LobbyPanelWidget)
    {
        LobbyPanelWidget->AddChatLine(SenderName, Message, bSystem);
    }
}

void AMyPlayerController::CloseWaitRoomUI()
{
    if (!IsLocalController()) return;

    if (LobbyHudWidget)
    {
        LobbyHudWidget->RemoveFromParent();
        LobbyHudWidget = nullptr;
    }
    LobbyFocusDevice.Reset();

    // 로비 연습에서 띄운 조준점 / 유령 화면 정리(게임 맵은 게임 화면이 새로 띄운다)
    if (CrosshairWidget)
    {
        CrosshairWidget->RemoveFromParent();
        CrosshairWidget = nullptr;
    }
    if (GhostUIWidgetInstance)
    {
        GhostUIWidgetInstance->RemoveFromParent();
        GhostUIWidgetInstance = nullptr;
    }

    if (LobbyPanelWidget)
    {
        LobbyPanelWidget->RemoveFromParent();
        LobbyPanelWidget = nullptr;
    }

    if (LobbySettingsWidget)
    {
        LobbySettingsWidget->RemoveFromParent();
        LobbySettingsWidget = nullptr;
    }

    // 대기실 메뉴 때문에 막아 둔 이동 / 시점을 풀어 둔다
    if (bLobbyMenuOpen)
    {
        bLobbyMenuOpen = false;
        ResetIgnoreMoveInput();
        ResetIgnoreLookInput();
    }
    if (ControlsGuideWidget)
    {
        ControlsGuideWidget->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    }

    FInputModeGameOnly Mode;
    SetInputMode(Mode);
    bShowMouseCursor = false;
}

void AMyPlayerController::OnAttackPressed(const FInputActionValue& Value)
{
    // 설정 창 / 대기실 메뉴가 열려 있으면 클릭은 UI 조작이다(투사체 발사 금지)
    if (SettingsWidget || bLobbyMenuOpen || LobbySettingsWidget)
    {
        return;
    }

    // 관전 중 좌클릭은 다음 대상
    if (bSpectating)
    {
        SpectateNext();
        return;
    }

    if (AGhostCharacter* Ghost = GetGhostCharacter())
    {
        if (Ghost->IsPlacementMode())
        {
            Ghost->TryConfirmPlacement();
            return;
        }
    }

    bHoldTriggered = false;
    AttackHoldTarget = nullptr;

    if (AMyCharacter* MC = GetMyCharacter())
    {
        if (MC->IsPossessing())
        {
            return;
        }
    }

    if (GetWorld())
    {
        GetWorldTimerManager().SetTimer(
            TH_AttackHold,
            this,
            &AMyPlayerController::HandleAttackHoldTriggered,
            AttackHoldThreshold,
            false
        );
    }
}

void AMyPlayerController::HandleAttackHoldTriggered()
{
    bHoldTriggered = true;

    AMyCharacter* MC = GetMyCharacter();
    if (!MC) return;
    if (MC->IsPossessing()) return;

    APropBase* AimProp = GetAimPropUnderCrosshair();
    AttackHoldTarget = AimProp;
    MC->RequestDestroyPropSkill(AimProp);
}

void AMyPlayerController::OnAttackReleased(const FInputActionValue& Value)
{
    // 누를 때 막았던 경우(설정 창 / 대기실 채팅·게시판)는 뗄 때도 막는다(빈 곳 클릭으로 발사되지 않게)
    if (SettingsWidget || bLobbyMenuOpen || LobbySettingsWidget)
    {
        CancelAttackInput();
        return;
    }

    if (GetWorld())
    {
        GetWorldTimerManager().ClearTimer(TH_AttackHold);
    }

    if (bHoldTriggered)
    {
        if (AMyCharacter* MC = GetMyCharacter())
        {
            MC->RequestCancelDestroyPropSkill();
        }

        AttackHoldTarget = nullptr;
        bHoldTriggered = false;
        HideDestroyProgressUI();
        return;
    }

    AMyCharacter* MC = GetMyCharacter();
    if (!MC) return;
    if (MC->RequestSeekerAttack() && CrosshairWidget)
    {
        CrosshairWidget->NotifyFired();
    }
}

APropBase* AMyPlayerController::GetAimPropUnderCrosshair() const
{
    FHitResult Hit;
    const bool bHit = GetScreenRayHit(Hit, false);
    if (!bHit) return nullptr;

    return Cast<APropBase>(Hit.GetActor());
}

bool AMyPlayerController::GetScreenRayHit(FHitResult& OutHit, bool bPreferCursor) const
{
    if (!GetWorld())
    {
        return false;
    }

    if (bPreferCursor && bShowMouseCursor)
    {
        return GetHitResultUnderCursor(ECC_Visibility, true, OutHit);
    }

    int32 ViewX = 0;
    int32 ViewY = 0;
    GetViewportSize(ViewX, ViewY);
    if (ViewX <= 0 || ViewY <= 0)
    {
        return false;
    }

    FVector WorldOrigin;
    FVector WorldDirection;
    const float ScreenX = ViewX * 0.5f;
    const float ScreenY = ViewY * 0.5f;

    if (!DeprojectScreenPositionToWorld(ScreenX, ScreenY, WorldOrigin, WorldDirection))
    {
        return false;
    }

    const FVector Start = WorldOrigin;
    const FVector End = Start + WorldDirection * 10000.f;

    FCollisionQueryParams Params(SCENE_QUERY_STAT(ScreenRayTrace), true);
    Params.AddIgnoredActor(GetPawn());

    return GetWorld()->LineTraceSingleByChannel(OutHit, Start, End, ECC_Visibility, Params);
}

void AMyPlayerController::ShowGameRoomUI()
{
    if (!IsLocalController()) return;
    if (!WBP_GameRoom) return;
    if (GameRoomWidgetInstance) return;

    GameRoomWidgetInstance = CreateWidget<UUserWidget>(this, WBP_GameRoom);
    if (!GameRoomWidgetInstance) return;

    GameRoomWidgetInstance->AddToViewport();
    ApplyMaplestoryTopFont(GameRoomWidgetInstance);

    // WBP_GameRoom에 있던 예전 조준점 이미지는 숨기고 C++로 그린 조준점을 대신 띄운다
    if (UWidget* OldCrosshair = GameRoomWidgetInstance->GetWidgetFromName(TEXT("Crosshair")))
    {
        OldCrosshair->SetVisibility(ESlateVisibility::Collapsed);
    }
    AttachTimelineBar();

    // 한 팀이 모두 끊겼을 때의 재접속 카운트다운 띠(평소에는 숨어 있다)
    if (!ReconnectWaitWidget)
    {
        ReconnectWaitWidget = CreateWidget<UReconnectWaitWidget>(this, UReconnectWaitWidget::StaticClass());
        if (ReconnectWaitWidget)
        {
            ReconnectWaitWidget->AddToViewport(860);
        }
    }

    // 숨는 시간 동안 술래 화면을 가리는 막(술래가 아니거나 숨는 시간이 아니면 숨어 있다).
    // 게임 화면 UI는 덮고, 조작 안내·설정·점수판은 위에 보이게 한다.
    if (!SeekerBlindWidget)
    {
        SeekerBlindWidget = CreateWidget<USeekerBlindWidget>(this, USeekerBlindWidget::StaticClass());
        if (SeekerBlindWidget)
        {
            SeekerBlindWidget->AddToViewport(780);
        }
    }

    // 강제 교체 예고/경고(1페이즈 끝 무렵 ~ 강제 교체 단계에만 보인다)
    if (!ForcedSwapWarningWidget)
    {
        ForcedSwapWarningWidget = CreateWidget<UForcedSwapWarningWidget>(this, UForcedSwapWarningWidget::StaticClass());
        if (ForcedSwapWarningWidget)
        {
            ForcedSwapWarningWidget->AddToViewport(840);
        }
    }

    // 탈출구 가까이 가면 규칙과 입력 방법을 알려 준다
    EnsureEscapeGuide(false);

    // 규칙을 처음 만날 때 알려 주는 안내 카드
    if (!RuleTipWidget)
    {
        RuleTipWidget = CreateWidget<URuleTipWidget>(this, URuleTipWidget::StaticClass());
    }
    if (RuleTipWidget && !RuleTipWidget->IsInViewport())
    {
        RuleTipWidget->AddToViewport(830);
    }

    if (!CrosshairWidget)
    {
        CrosshairWidget = CreateWidget<UCrosshairWidget>(this, UCrosshairWidget::StaticClass());
        if (CrosshairWidget)
        {
            CrosshairWidget->AddToViewport(5);
        }
    }

    RefreshGameRoomCluesFromPlayerState();
    UpdateGameRoomTeamStatus();
    UpdateGameTimeWidgets();
}

void AMyPlayerController::AttachTimelineBar()
{
    if (!GameRoomWidgetInstance)
    {
        return;
    }

    // WBP_GameRoom 위쪽 프레임: Scale_TimeBar(ScaleBox) > Overlay > TimeBar(프레임 이미지) + 팀 이름 + 가운데 시간.
    // 프레임 이미지 바로 위에 타임라인 바를 넣고, 이미지 안 빈 홈 위치만큼 여백을 줘서 홈에 딱 맞춘다.
    UImage* Frame = Cast<UImage>(GameRoomWidgetInstance->GetWidgetFromName(TEXT("TimeBar")));
    UOverlay* FrameOverlay = Frame ? Cast<UOverlay>(Frame->GetParent()) : nullptr;
    if (!FrameOverlay)
    {
        UE_LOG(LogTemp, Warning, TEXT("Timeline bar: TimeBar image or its Overlay parent not found in WBP_GameRoom."));
        return;
    }

    FVector2D FrameSize = Frame->GetBrush().ImageSize;
    if (const UTexture2D* Tex = Cast<UTexture2D>(Frame->GetBrush().GetResourceObject()))
    {
        if (FrameSize.X <= 1.0 || FrameSize.Y <= 1.0)
        {
            FrameSize = FVector2D(Tex->GetSizeX(), Tex->GetSizeY());
        }
    }
    if (FrameSize.X <= 1.0 || FrameSize.Y <= 1.0)
    {
        return;
    }

    FMargin FramePadding;
    if (const UOverlaySlot* FrameSlot = Cast<UOverlaySlot>(Frame->Slot))
    {
        FramePadding = FrameSlot->GetPadding();
    }

    UGameTimelineBar* Bar = CreateWidget<UGameTimelineBar>(this, UGameTimelineBar::StaticClass());
    if (!Bar)
    {
        return;
    }

    // InsertChildAt is editor-only, so to place the bar right above Frame at runtime
    // we pull off the children after Frame, add the bar, then re-add them with their slot settings.
    struct FSavedOverlayChild
    {
        UWidget* Widget = nullptr;
        FMargin Padding;
        TEnumAsByte<EHorizontalAlignment> HAlign = HAlign_Fill;
        TEnumAsByte<EVerticalAlignment> VAlign = VAlign_Fill;
    };
    TArray<FSavedOverlayChild> LaterChildren;
    const int32 FrameIndex = FrameOverlay->GetChildIndex(Frame);
    while (FrameOverlay->GetChildrenCount() > FrameIndex + 1)
    {
        UWidget* Child = FrameOverlay->GetChildAt(FrameIndex + 1);
        FSavedOverlayChild Saved;
        Saved.Widget = Child;
        if (const UOverlaySlot* ChildSlot = Cast<UOverlaySlot>(Child->Slot))
        {
            Saved.Padding = ChildSlot->GetPadding();
            Saved.HAlign = ChildSlot->GetHorizontalAlignment();
            Saved.VAlign = ChildSlot->GetVerticalAlignment();
        }
        LaterChildren.Add(Saved);
        FrameOverlay->RemoveChildAt(FrameIndex + 1);
    }

    UOverlaySlot* BarSlot = FrameOverlay->AddChildToOverlay(Bar);

    for (const FSavedOverlayChild& Saved : LaterChildren)
    {
        if (UOverlaySlot* ReSlot = FrameOverlay->AddChildToOverlay(Saved.Widget))
        {
            ReSlot->SetPadding(Saved.Padding);
            ReSlot->SetHorizontalAlignment(Saved.HAlign);
            ReSlot->SetVerticalAlignment(Saved.VAlign);
        }
    }

    if (BarSlot)
    {
        BarSlot->SetHorizontalAlignment(HAlign_Fill);
        BarSlot->SetVerticalAlignment(VAlign_Fill);
        BarSlot->SetPadding(FMargin(
            FramePadding.Left + FrameSize.X * UGameTimelineBar::GrooveLeft,
            FramePadding.Top + FrameSize.Y * UGameTimelineBar::GrooveTop,
            FramePadding.Right + FrameSize.X * (1.f - UGameTimelineBar::GrooveRight),
            FramePadding.Bottom + FrameSize.Y * (1.f - UGameTimelineBar::GrooveBottom)));
    }
}

void AMyPlayerController::CloseGameRoomUI()
{
    if (!IsLocalController()) return;

    HideDestroyProgressUI();

    if (GameRoomWidgetInstance)
    {
        GameRoomWidgetInstance->RemoveFromParent();
        GameRoomWidgetInstance = nullptr;
    }

    if (CrosshairWidget)
    {
        CrosshairWidget->RemoveFromParent();
        CrosshairWidget = nullptr;
    }

    if (ReconnectWaitWidget)
    {
        ReconnectWaitWidget->RemoveFromParent();
        ReconnectWaitWidget = nullptr;
    }

    if (SeekerBlindWidget)
    {
        SeekerBlindWidget->RemoveFromParent();
        SeekerBlindWidget = nullptr;
    }

    if (ForcedSwapWarningWidget)
    {
        ForcedSwapWarningWidget->RemoveFromParent();
        ForcedSwapWarningWidget = nullptr;
    }

    // 탈출구 안내(EscapeGuideWidget)는 치우지 않는다: 로비에 들어올 때도 이 함수가 불리고,
    // 카드는 탈출구 근처가 아니면 스스로 숨는다.
}

void AMyPlayerController::ShowDestroyProgressUI(AMyCharacter* SourceCharacter)
{
    if (!IsLocalController() || !WBP_DestroyProgress || !IsValid(SourceCharacter))
    {
        return;
    }

    if (!DestroyProgressWidgetInstance)
    {
        DestroyProgressWidgetInstance = CreateWidget<UDestroyProgressWidget>(this, WBP_DestroyProgress);
        if (!DestroyProgressWidgetInstance)
        {
            return;
        }

        DestroyProgressWidgetInstance->AddToViewport(50);
    }

    DestroyProgressWidgetInstance->BeginDestroyProgress(SourceCharacter);
}

void AMyPlayerController::HideDestroyProgressUI()
{
    if (!IsLocalController())
    {
        return;
    }

    if (DestroyProgressWidgetInstance)
    {
        DestroyProgressWidgetInstance->EndDestroyProgress();
        DestroyProgressWidgetInstance->RemoveFromParent();
        DestroyProgressWidgetInstance = nullptr;
    }
}

void AMyPlayerController::UpdateGameRoomTeamStatus()
{
    if (!IsLocalController() || (!GameRoomWidgetInstance && !GhostUIWidgetInstance))
    {
        return;
    }

    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    const AMyPlayerState* PS = GetPlayerState<AMyPlayerState>();
    if (!GS || !PS)
    {
        return;
    }

    int32 SeekerCount = 0;
    int32 RunnerCount = 0;
    GS->GetActiveTeamCounts(SeekerCount, RunnerCount);

    struct FUpdateTeamStatusParams
    {
        int32 SeekerCount;
        int32 RunnerCount;
        EFinalRole LocalRole;
    };

    static const FName FuncName(TEXT("UpdateTeamStatus"));
    const auto UpdateWidget = [&](UUserWidget* Widget)
    {
        if (!Widget)
        {
            return;
        }

        if (UFunction* Fn = Widget->FindFunction(FuncName))
        {
            FUpdateTeamStatusParams Params;
            Params.SeekerCount = SeekerCount;
            Params.RunnerCount = RunnerCount;
            Params.LocalRole = PS->GetFinalRole();

            Widget->ProcessEvent(Fn, &Params);
        }
    };

    UpdateWidget(GameRoomWidgetInstance);
    UpdateWidget(GhostUIWidgetInstance);

    // 블루프린트가 방금 되돌린 유령 얼굴 / 로비 표시를 바로 다시 맞춘다(안 하면 얼굴이 깜빡인다)
    ApplyGhostUIOverrides();
}

void AMyPlayerController::UpdateGameTimeWidgets()
{
    if (!IsLocalController())
    {
        return;
    }

    static const FName FuncName(TEXT("UpdateGameTimeUI"));
    const auto UpdateWidget = [&](UUserWidget* Widget)
    {
        if (!Widget)
        {
            return;
        }

        if (UFunction* Fn = Widget->FindFunction(FuncName))
        {
            if (Fn->ParmsSize == 0)
            {
                Widget->ProcessEvent(Fn, nullptr);
            }
            else
            {
                UE_LOG(LogTemp, Warning, TEXT("%s.UpdateGameTimeUI must have no input parameters."), *Widget->GetName());
            }
        }
    };

    UpdateWidget(GameRoomWidgetInstance);
    UpdateWidget(GhostUIWidgetInstance);

    // 블루프린트가 방금 되돌린 유령 얼굴 / 로비 표시를 바로 다시 맞춘다(안 하면 얼굴이 깜빡인다)
    ApplyGhostUIOverrides();
}

void AMyPlayerController::ShowPasswordInputUI()
{
    if (!IsLocalController()) return;
    if (!WBP_PasswordInput) return;

    if (!PasswordInputWidgetInstance)
    {
        PasswordInputWidgetInstance = CreateWidget<UUserWidget>(this, WBP_PasswordInput);
        if (!PasswordInputWidgetInstance) return;

        // 탈출구 안내 카드(20)·강제 교체 카드 등 게임 안내보다 위에 띄운다
        PasswordInputWidgetInstance->AddToViewport(870);
    }

    FInputModeGameAndUI Mode;
    Mode.SetWidgetToFocus(PasswordInputWidgetInstance->TakeWidget());
    Mode.SetHideCursorDuringCapture(false);
    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Mode);

    bShowMouseCursor = true;
    bEnableClickEvents = true;
    bEnableMouseOverEvents = true;

    static const FName FuncName(TEXT("OnPasswordInputOpened"));
    if (UFunction* Fn = PasswordInputWidgetInstance->FindFunction(FuncName))
    {
        struct FPasswordInputOpenedParams
        {
            TArray<int32> CollectedClueNumbers;
            double CooldownRemaining;
        };

        FPasswordInputOpenedParams Params;
        if (const AMyPlayerState* MyPS = GetPlayerState<AMyPlayerState>())
        {
            Params.CollectedClueNumbers = MyPS->GetCollectedClueNumbers();
        }

        const AMyPlayerState* MyPS = GetPlayerState<AMyPlayerState>();
        const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
        if (MyPS && GS)
        {
            Params.CooldownRemaining = GS->GetCodeInputCooldownRemaining(MyPS->GetFinalRole());
        }

        PasswordInputWidgetInstance->ProcessEvent(Fn, &Params);
    }

    UpdatePasswordInputState();
}

void AMyPlayerController::ClosePasswordInputUI()
{
    if (!IsLocalController()) return;

    if (PasswordInputWidgetInstance)
    {
        PasswordInputWidgetInstance->RemoveFromParent();
        PasswordInputWidgetInstance = nullptr;
    }

    ActivePasswordDoor = nullptr;

    // 무조건 게임 입력으로 바꾸면 유령 화면 / 결과 화면의 커서가 사라지므로 지금 상태에 맞춘다
    RestoreInputModeForState();
}

void AMyPlayerController::RestoreInputModeForState()
{
    if (!IsLocalController())
    {
        return;
    }

    // 설정 창은 닫힐 때 다시 부른다
    if (SettingsWidget)
    {
        return;
    }

    // 결과 화면: "바로 대기실로" 버튼을 누를 수 있게 UI 전용 + 커서
    if (ResultScoreWidget && ResultScoreWidget->IsInViewport())
    {
        FInputModeUIOnly Mode;
        if (ReturnCountdownWidget && ReturnCountdownWidget->IsInViewport())
        {
            Mode.SetWidgetToFocus(ReturnCountdownWidget->TakeWidget());
        }
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(Mode);
        bShowMouseCursor = true;
        return;
    }

    if (IsInWaitRoomMap())
    {
        RefreshLobbyInputMode();
        return;
    }

    const auto GameAndUIWithCursor = [this](UUserWidget* FocusWidget)
    {
        FInputModeGameAndUI Mode;
        if (FocusWidget)
        {
            Mode.SetWidgetToFocus(FocusWidget->TakeWidget());
        }
        Mode.SetHideCursorDuringCapture(false);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(Mode);
        bShowMouseCursor = true;
        bEnableClickEvents = true;
        bEnableMouseOverEvents = true;
    };

    if (PasswordInputWidgetInstance)
    {
        GameAndUIWithCursor(PasswordInputWidgetInstance);
        return;
    }

    if (bSpectating)
    {
        SetInputMode(FInputModeGameOnly());
        bShowMouseCursor = false;
        return;
    }

    if (GetGhostCharacter() && GhostUIWidgetInstance)
    {
        GameAndUIWithCursor(nullptr);
        return;
    }

    // 처음 화면 / 접속 화면처럼 조종할 캐릭터가 없으면 건드리지 않는다(설정 창 닫기에서 이미 되돌림)
    if (!GetPawn())
    {
        return;
    }

    SetInputMode(FInputModeGameOnly());
    bShowMouseCursor = false;
}

AGhostCharacter* AMyPlayerController::GetGhostCharacter() const
{
    return Cast<AGhostCharacter>(GetPawn());
}

void AMyPlayerController::OnGhostPlacementRefreshPressed(const FInputActionValue& Value)
{
    // 같은 R키: 유령이면 리스폰 목록 새로고침, 프롭 빙의 중이면 프롭 각도 초기화
    if (AGhostCharacter* Ghost = GetGhostCharacter())
    {
        Ghost->TryRefreshRespawnList();
        return;
    }

    if (AMyCharacter* MC = GetMyCharacter())
    {
        if (MC->IsPossessing())
        {
            MC->RequestResetPropRotation();
        }
    }
}

void AMyPlayerController::UI_SelectGhostRespawnIndex(int32 InIndex)
{
    if (AGhostCharacter* Ghost = GetGhostCharacter())
    {
        Ghost->SetSelectedRespawnIndex(InIndex);

        if (!Ghost->IsPlacementMode())
        {
            Ghost->TogglePlacementMode();
        }
    }
}

void AMyPlayerController::UpdateGameRoomHearts(int32 InHitCount)
{
    if (!GameRoomWidgetInstance) return;

    static const FName FuncName(TEXT("UpdateHearts"));

    if (UFunction* Fn = GameRoomWidgetInstance->FindFunction(FuncName))
    {
        struct FUpdateHeartsParams
        {
            int32 CurrentHitCount;
        };

        FUpdateHeartsParams Params;
        Params.CurrentHitCount = InHitCount;

        GameRoomWidgetInstance->ProcessEvent(Fn, &Params);
    }
}

void AMyPlayerController::UpdateGameRoomClues(const TArray<int32>& InPositionedClueNumbers)
{
    if (!GameRoomWidgetInstance) return;

    // 자리 배치는 서버가 계산해 PlayerState로 보내준다(클라이언트는 정답 순서를 모름).
    // 아직 수집한 단서가 없으면 빈 칸(INDEX_NONE)으로 채워 위젯이 항상 같은 길이를 받게 한다.
    TArray<int32> PositionedClues = InPositionedClueNumbers;
    if (const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr)
    {
        while (PositionedClues.Num() < GS->GetPasswordCodeLength())
        {
            PositionedClues.Add(INDEX_NONE);
        }
    }

    static const FName FuncName(TEXT("UpdateClues"));

    if (UFunction* Fn = GameRoomWidgetInstance->FindFunction(FuncName))
    {
        struct FUpdateCluesParams
        {
            TArray<int32> CollectedClueNumbers;
        };

        FUpdateCluesParams Params;
        Params.CollectedClueNumbers = PositionedClues;

        GameRoomWidgetInstance->ProcessEvent(Fn, &Params);
    }
}

void AMyPlayerController::UI_SubmitPasswordCode(const TArray<int32>& InputCode)
{
    if (!IsLocalController())
    {
        return;
    }

    ServerSubmitPasswordCode(InputCode);
}

void AMyPlayerController::UI_ClosePasswordInput()
{
    ClosePasswordInputUI();
}

void AMyPlayerController::ServerSubmitPasswordCode_Implementation(const TArray<int32>& InputCode)
{
    if (!HasAuthority())
    {
        return;
    }

    AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS)
    {
        ClientReceivePasswordAttemptResult(0, false, 0.0);
        return;
    }

    if (!CanSubmitPasswordCode_Server(GS))
    {
        UE_LOG(LogTemp, Warning, TEXT("Rejected password submit from %s: not eligible (pawn/phase/distance)."), *GetNameSafe(this));
        ClientReceivePasswordAttemptResult(0, false, 0.0);
        return;
    }

    // 로비 탈출구 연습: 입력과 결과(맞은 개수)만 보여 주고, 맞혀도 아무 일도 일어나지 않는다. 기다리는 시간도 없다.
    if (AWaitRoomGameMode* LobbyGM = GetWorld()->GetAuthGameMode<AWaitRoomGameMode>())
    {
        int32 PracticeCorrect = 0;
        bool bPracticeSuccess = false;
        LobbyGM->CheckPracticeEscapeCode(InputCode, PracticeCorrect, bPracticeSuccess);
        ClientReceivePasswordAttemptResult(PracticeCorrect, bPracticeSuccess, 0.0);
        return;
    }

    int32 CorrectCount = 0;
    double CooldownRemaining = 0.0;
    const bool bSuccess = GS->SubmitPasswordCode(this, InputCode, CorrectCount, CooldownRemaining);
    ClientReceivePasswordAttemptResult(CorrectCount, bSuccess, CooldownRemaining);
}

bool AMyPlayerController::CanSubmitPasswordCode_Server(const AMyGameState* GS) const
{
    if (!HasAuthority() || !GS || !GetWorld())
    {
        return false;
    }

    if (GS->GetGamePhase() == EGamePhase::Ended)
    {
        return false;
    }

    // 승패가 이미 정해져 결과 화면을 기다리는 동안(마지막 러너 탈락 직후 등)에는 받지 않는다.
    // 받으면 점수만 오르고 승리는 처리되지 않는다.
    if (const AMyGameMode* GM = GetWorld()->GetAuthGameMode<AMyGameMode>())
    {
        if (GM->IsResultDecided())
        {
            return false;
        }
    }

    // 유령(AGhostCharacter)이나 탈락자는 제출 불가.
    const AMyCharacter* MC = GetMyCharacter();
    if (!MC || MC->IsEliminated())
    {
        return false;
    }

    // 문 근처인지 서버에서 다시 확인(클라이언트 판정만 믿지 않음). 지연 보정으로 약간의 여유를 둔다.
    TArray<AActor*> PasswordDoors;
    UGameplayStatics::GetAllActorsOfClass(GetWorld(), APasswordDoor::StaticClass(), PasswordDoors);
    for (const AActor* Actor : PasswordDoors)
    {
        const APasswordDoor* Door = Cast<APasswordDoor>(Actor);
        if (Door && Door->CanInteractFrom(MC, PasswordSubmitDistanceTolerance))
        {
            return true;
        }
    }

    return false;
}

void AMyPlayerController::ClientReceivePasswordAttemptResult_Implementation(int32 CorrectCount, bool bSuccess, double CooldownRemaining)
{
    PlayUISound(bSuccess ? PasswordCorrectSound : PasswordWrongSound);

    // 탈출구 안내 카드에 결과와 벌칙(다시 입력까지 남은 시간)을 보여 준다
    if (EscapeGuideWidget)
    {
        const AMyGameState* ResultGS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
        EscapeGuideWidget->ShowAttemptResult(CorrectCount, bSuccess, CooldownRemaining, ResultGS ? ResultGS->GetPasswordCodeLength() : 3);
    }

    if (!PasswordInputWidgetInstance)
    {
        return;
    }

    static const FName FuncName(TEXT("OnPasswordAttemptResult"));
    if (UFunction* Fn = PasswordInputWidgetInstance->FindFunction(FuncName))
    {
        struct FPasswordAttemptResultParams
        {
            int32 CorrectCount;
            bool bSuccess;
            double CooldownRemaining;
        };

        FPasswordAttemptResultParams Params;
        Params.CorrectCount = CorrectCount;
        Params.bSuccess = bSuccess;
        Params.CooldownRemaining = CooldownRemaining;

        PasswordInputWidgetInstance->ProcessEvent(Fn, &Params);
    }

    BroadcastPasswordCooldownUpdated(CooldownRemaining);
}

void AMyPlayerController::HideGameRoomUI()
{
    CloseGameRoomUI();
}

void AMyPlayerController::ShowGhostUI()
{
    if (!IsLocalController()) return;
    if (!WBP_GhostUI) return;

    if (!GhostUIWidgetInstance)
    {
        GhostUIWidgetInstance = CreateWidget<UUserWidget>(this, WBP_GhostUI);
        if (!GhostUIWidgetInstance) return;

        GhostUIWidgetInstance->AddToViewport();
        ApplyMaplestoryTopFont(GhostUIWidgetInstance);
    }

    FInputModeGameAndUI Mode;
    Mode.SetHideCursorDuringCapture(false);
    Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
    SetInputMode(Mode);
    bShowMouseCursor = true;
    bEnableClickEvents = true;
    bEnableMouseOverEvents = true;

    UpdateGhostUI();
    UpdateGameRoomTeamStatus();
    UpdateGameTimeWidgets();
}

void AMyPlayerController::ApplyGhostUIOverrides()
{
    if (!IsLocalController() || !GhostUIWidgetInstance)
    {
        return;
    }

    // 오른쪽 아래 하트 옆 얼굴을 천 유령 얼굴로 바꾼다.
    // 블루프린트 UpdateTeamStatus가 역할(러너/술래) 얼굴로 되돌리므로, 그 호출 뒤에도 여기서 다시 맞춘다.
    if (UImage* Face = Cast<UImage>(GhostUIWidgetInstance->GetWidgetFromName(TEXT("CharacterImage"))))
    {
        if (!GhostProfileTexture && !bTriedLoadGhostProfile)
        {
            // 없을 때 매 틱 다시 찾지 않게 한 번만 시도한다
            bTriedLoadGhostProfile = true;
            GhostProfileTexture = LoadObject<UTexture2D>(nullptr, TEXT("/Game/Game/Textures/IngameUI/Ghost_Profile.Ghost_Profile"));
        }
        if (GhostProfileTexture && Face->GetBrush().GetResourceObject() != GhostProfileTexture)
        {
            Face->SetBrushFromTexture(GhostProfileTexture, false);
        }
    }

    // 로비 유령 체험: 위쪽 남은 시간 바 / 단계 / 팀 인원(점수) 표시는 경기 전용이라 숨긴다.
    if (IsInWaitRoomMap())
    {
        // 숨길 묶음은 위젯이 만들어진 뒤 한 번만 찾아 두고, 이후에는 다시 보이게 됐을 때만 숨긴다
        if (LobbyHiddenGhostWidgetsOwner.Get() == GhostUIWidgetInstance)
        {
            for (const TWeakObjectPtr<UWidget>& Hidden : LobbyHiddenGhostWidgets)
            {
                if (UWidget* W = Hidden.Get())
                {
                    if (W->GetVisibility() != ESlateVisibility::Collapsed)
                    {
                        W->SetVisibility(ESlateVisibility::Collapsed);
                    }
                }
            }
            return;
        }
        LobbyHiddenGhostWidgetsOwner = GhostUIWidgetInstance;
        LobbyHiddenGhostWidgets.Reset();

        UWidget* Root = GhostUIWidgetInstance->GetRootWidget();

        // 숨기면 안 되는 것(하트·얼굴, 물체 버튼, 쿨타임)
        TArray<UWidget*> Keep;
        for (const TCHAR* Name : { TEXT("CharacterImage"), TEXT("Heart1Image"), TEXT("Heart2Image"),
                                   TEXT("Object_0"), TEXT("Object_1"), TEXT("Object_2"), TEXT("CooldownPanel") })
        {
            if (UWidget* W = GhostUIWidgetInstance->GetWidgetFromName(Name))
            {
                Keep.Add(W);
            }
        }
        const auto ContainsKept = [&Keep](const UWidget* Panel)
        {
            for (const UWidget* K : Keep)
            {
                for (const UWidget* P = K; P; P = P->GetParent())
                {
                    if (P == Panel)
                    {
                        return true;
                    }
                }
            }
            return false;
        };

        for (const TCHAR* Name : { TEXT("TimeBar"), TEXT("TimerText"), TEXT("TimeBackgrouind"), TEXT("PhaseText"),
                                   TEXT("RedTeam_Text"), TEXT("BlueTeam_Text"), TEXT("SeekerCount"), TEXT("RunnerCount") })
        {
            UWidget* W = GhostUIWidgetInstance->GetWidgetFromName(Name);
            if (!W)
            {
                continue;
            }

            // 지켜야 할 것을 품지 않는 가장 바깥 묶음까지 올라가서 통째로 숨긴다(배경 패널까지 함께)
            while (UPanelWidget* Parent = W->GetParent())
            {
                if (Parent == Root || ContainsKept(Parent))
                {
                    break;
                }
                W = Parent;
            }

            if (W != Root)
            {
                LobbyHiddenGhostWidgets.AddUnique(W);
                if (W->GetVisibility() != ESlateVisibility::Collapsed)
                {
                    W->SetVisibility(ESlateVisibility::Collapsed);
                }
            }
        }
    }
}

void AMyPlayerController::UpdateGhostUI()
{
    if (!IsLocalController()) return;
    if (!GhostUIWidgetInstance) return;

    AGhostCharacter* Ghost = GetGhostCharacter();
    if (!Ghost) return;

    ApplyGhostUIOverrides();

    TArray<TSubclassOf<AActor>> PropClasses;
    PropClasses.SetNum(3);

    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (GS)
    {
        const TArray<FRespawnPropInfo>& RespawnList = GS->GetRespawnList();
        for (int32 Index = 0; Index < FMath::Min(RespawnList.Num(), PropClasses.Num()); ++Index)
        {
            PropClasses[Index] = RespawnList[Index].PropClass;
        }
    }

    static const FName FuncName(TEXT("UpdateGhostPlacementSlots"));
    if (UFunction* Fn = GhostUIWidgetInstance->FindFunction(FuncName))
    {
        struct FUpdateGhostPlacementSlotsParams
        {
            TArray<TSubclassOf<AActor>> VisiblePropClasses;
            int32 SelectedIndex;
            double CooldownRemaining;
            double CooldownDuration;
        };

        FUpdateGhostPlacementSlotsParams Params;
        Params.VisiblePropClasses = PropClasses;
        Params.SelectedIndex = Ghost->GetSelectedRespawnIndex();
        Params.CooldownRemaining = Ghost->GetPlacementCooldownRemaining();
        Params.CooldownDuration = Ghost->GetPlacementCooldownDuration();

        GhostUIWidgetInstance->ProcessEvent(Fn, &Params);
    }

    ApplyGhostSlotIcons(PropClasses);
}

void AMyPlayerController::ApplyGhostSlotIcons(const TArray<TSubclassOf<AActor>>& PropClasses)
{
    if (!GhostUIWidgetInstance)
    {
        return;
    }

    // WBP_GhostUI 왼쪽 아래 물체 버튼 세 개(Object_0~2)의 그림 칸(ObjectImage_0~2)에 물체 사진을 넣는다.
    // 사진은 PropIconCommandlet으로 미리 찍어 둔 것(DA_PropIcons).
    for (int32 Index = 0; Index < PropClasses.Num(); ++Index)
    {
        UImage* Image = Cast<UImage>(GhostUIWidgetInstance->GetWidgetFromName(*FString::Printf(TEXT("ObjectImage_%d"), Index)));
        if (!Image)
        {
            continue;
        }

        UTexture2D* Icon = (PropIcons && PropClasses[Index]) ? PropIcons->FindIcon(PropClasses[Index]) : nullptr;
        if (Image->GetBrush().GetResourceObject() == Icon && (Icon != nullptr) == Image->IsVisible())
        {
            continue;
        }

        if (!Icon)
        {
            // 빈 칸이면 그림을 숨긴다
            Image->SetVisibility(ESlateVisibility::Hidden);
            continue;
        }

        // 버튼 크기(SizeBox)에 맞춰 여백을 조금 두고 꽉 차게
        float Side = 110.f;
        if (const USizeBox* Box = Cast<USizeBox>(GhostUIWidgetInstance->GetWidgetFromName(*FString::Printf(TEXT("SizeBox_%d"), Index))))
        {
            const float W = Box->GetWidthOverride();
            const float H = Box->GetHeightOverride();
            if (W > 1.f && H > 1.f)
            {
                Side = FMath::Min(W, H) * 0.86f;
            }
        }

        FSlateBrush Brush = Image->GetBrush();
        Brush.SetResourceObject(Icon);
        Brush.DrawAs = ESlateBrushDrawType::Image;
        Brush.ImageSize = FVector2D(Side, Side);
        Brush.TintColor = FSlateColor(FLinearColor::White);
        Image->SetBrush(Brush);
        Image->SetVisibility(ESlateVisibility::HitTestInvisible);
    }
}

void AMyPlayerController::RefreshGameRoomCluesFromPlayerState()
{
    const AMyPlayerState* MyPS = GetPlayerState<AMyPlayerState>();
    if (!MyPS)
    {
        return;
    }

    UpdateGameRoomClues(MyPS->GetPositionedClueNumbers());
}

void AMyPlayerController::OnRep_Pawn()
{
    Super::OnRep_Pawn();

    if (GetPawn() && GetPawn()->IsA(AGhostCharacter::StaticClass()))
    {
        ClientFinalizeGhostTransition();
    }
}

void AMyPlayerController::PawnLeavingGame()
{
    AMyGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AMyGameMode>() : nullptr;
    if (GM && GM->ShouldKeepPawnOnDisconnect() && GetPawn())
    {
        // 기본 동작(캐릭터 파괴) 대신 조종만 해제하고 캐릭터는 월드에 남긴다.
        // 엔진은 이 뒤에 Logout을 부르는데 그때는 이미 GetPawn()이 비어 있으므로 여기서 기억해 둔다.
        PawnKeptOnDisconnect = GetPawn();
        UnPossess();
        return;
    }

    Super::PawnLeavingGame();
}

void AMyPlayerController::ClientRestoreAfterReconnect_Implementation(int32 SeekerHitCount)
{
    if (!IsLocalController())
    {
        return;
    }

    ShowGameRoomUI();
    UpdateGameRoomHearts(SeekerHitCount);
    RefreshGameRoomCluesFromPlayerState();
}

void AMyPlayerController::ClientFinalizeGhostTransition_Implementation()
{
    APawn* CurrentPawn = GetPawn();
    if (!CurrentPawn) return;

    SetViewTarget(CurrentPawn);

    // 러너일 때 열어 둔 비밀번호 창 / 누르고 있던 공격은 정리(남아 있으면 뒤늦게 닫히며 커서를 숨긴다)
    CancelAttackInput();
    if (PasswordInputWidgetInstance)
    {
        PasswordInputWidgetInstance->RemoveFromParent();
        PasswordInputWidgetInstance = nullptr;
        ActivePasswordDoor = nullptr;
    }

    HideGameRoomUI();
    ShowGhostUI();
}

void AMyPlayerController::ClientSetForcedSwapWarning_Implementation(bool bShowWarning, double RemainingSeconds)
{
    if (!IsLocalController())
    {
        return;
    }

    // 경고 카드(C++)에 "지금 물체를 옮겨야 함"을 알려 준다. 카드는 단계에 맞춰 스스로 켜고 끈다.
    if (ForcedSwapWarningWidget)
    {
        ForcedSwapWarningWidget->SetMustMove(bShowWarning);
    }

    if (!GameRoomWidgetInstance)
    {
        return;
    }

    static const FName FuncName(TEXT("SetForcedSwapWarning"));
    if (UFunction* Fn = GameRoomWidgetInstance->FindFunction(FuncName))
    {
        struct FSetForcedSwapWarningParams
        {
            bool bShowWarning;
            double RemainingSeconds;
        };

        FSetForcedSwapWarningParams Params;
        Params.bShowWarning = bShowWarning;
        Params.RemainingSeconds = RemainingSeconds;

        GameRoomWidgetInstance->ProcessEvent(Fn, &Params);
    }
}

void AMyPlayerController::ClientShowGameResult_Implementation(EFinalRole WinningRole)
{
    ShowGameResultLocal(WinningRole);
}

void AMyPlayerController::ShowGameResultLocal(EFinalRole WinningRole)
{
    if (!IsLocalController())
    {
        return;
    }

    // 플레이 종료/맵 이동으로 월드를 정리하는 중이면 결과 화면을 만들지 않는다
    if (!GetWorld() || GetWorld()->bIsTearingDown)
    {
        return;
    }

    AMyGameState* ResultSource = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (ResultScoreWidget && ResultScoreWidget->IsInViewport() && LastGameResultSource.Get() == ResultSource)
    {
        return;
    }

    LastGameResultSource = ResultSource;

    // 관전 중이었으면 끝내고 결과 화면으로
    StopSpectate();

    // 열려 있던 창 / 누르고 있던 공격을 정리한다(결과 화면 뒤에 남아 있다가 닫히면 입력 모드가 깨진다)
    CloseSettingsMenu();
    if (PasswordInputWidgetInstance)
    {
        PasswordInputWidgetInstance->RemoveFromParent();
        PasswordInputWidgetInstance = nullptr;
        ActivePasswordDoor = nullptr;
    }
    if (RulebookWidget && RulebookWidget->IsInViewport())
    {
        RulebookWidget->RemoveFromParent();
    }
    CancelAttackInput();
    FlushPressedKeys();

    const AMyPlayerState* MPS = GetPlayerState<AMyPlayerState>();
    const bool bWon = MPS && MPS->GetFinalRole() == WinningRole;

    StopFeverLoop();
    StopMusic();
    PlayUISound(bWon ? WinSound : LoseSound);

    UE_LOG(LogTemp, Log, TEXT("ClientShowGameResult: WinningRole=%d, bWon=%s"),
        static_cast<int32>(WinningRole),
        bWon ? TEXT("true") : TEXT("false"));

    // 결과 화면 위에 대기실 복귀 카운트다운(+ 방장용 바로 이동 버튼)
    if (!ReturnCountdownWidget)
    {
        ReturnCountdownWidget = CreateWidget<UReturnCountdownWidget>(this, UReturnCountdownWidget::StaticClass());
    }
    if (ReturnCountdownWidget && !ReturnCountdownWidget->IsInViewport())
    {
        ReturnCountdownWidget->AddToViewport(1001);
        bShowMouseCursor = true;
    }

    // 화면 가운데에 이번 판 점수(승패, MVP, 팀별 순위, 칭호). 결과 화면은 UI 전용 입력이라 Tab 점수판이 안 열린다.
    HideScoreboard();
    if (!ResultScoreWidget)
    {
        ResultScoreWidget = CreateWidget<UResultScoreWidget>(this, UResultScoreWidget::StaticClass());
    }
    if (ResultScoreWidget && !ResultScoreWidget->IsInViewport())
    {
        ResultScoreWidget->SetWinningRole(WinningRole);
        ResultScoreWidget->SetLocalWon(bWon);
        ResultScoreWidget->AddToViewport(1000);
    }

    // 마우스로 "바로 대기실로" 버튼을 누를 수 있게
    bShowMouseCursor = true;
    FInputModeUIOnly InputMode;
    if (ReturnCountdownWidget)
    {
        InputMode.SetWidgetToFocus(ReturnCountdownWidget->TakeWidget());
    }
    SetInputMode(InputMode);

    OnGameResultReceived(WinningRole, bWon);
}

void AMyPlayerController::RequestReturnToWaitRoomNow()
{
    ServerRequestReturnToWaitRoom();
}

void AMyPlayerController::ServerRequestReturnToWaitRoom_Implementation()
{
    if (AMyGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AMyGameMode>() : nullptr)
    {
        GM->RequestReturnToWaitRoom(this);
    }
}

// ===== 페이즈 소리 / 배경음 =====
// 모두 로컬 화면용이라 RPC 없이 각 클라가 복제된 GameState의 페이즈를 보고 직접 재생한다.

void AMyPlayerController::UpdatePhaseSounds()
{
    if (!IsLocalController())
    {
        return;
    }

    AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS)
    {
        return;
    }

    // 맵이 바뀌어 GameState가 새로 생기면 처음부터 다시 본다.
    if (LastSoundGameState.Get() != GS)
    {
        LastSoundGameState = GS;
        LastSoundPhase = EGamePhase::None;
        LastTickSecond = -1;
    }

    const EGamePhase Phase = GS->GetGamePhase();
    if (Phase != LastSoundPhase)
    {
        const EGamePhase OldPhase = LastSoundPhase;
        LastSoundPhase = Phase;
        LastTickSecond = -1;
        HandlePhaseChangedLocal(OldPhase, Phase);
    }

    // 숨는 시간 마지막 3·2·1: 술래가 풀려나는 순간을 모두에게 알린다(0이 되면 페이즈 시작 호루라기)
    if (Phase == EGamePhase::HideTime && HideTimeCountdownSeconds > 0)
    {
        const int32 Second = FMath::CeilToInt(static_cast<float>(GS->GetPhaseRemainingSeconds()));
        if (Second > 0 && Second <= HideTimeCountdownSeconds && Second != LastTickSecond)
        {
            LastTickSecond = Second;
            PlayUISound(CountdownBeepSound.LoadSynchronous());
        }
    }

    // 경기 종료 직전(피버 마지막 N초) 1초마다 똑딱
    if (Phase == EGamePhase::FeverTime && LastSecondsTickSound && LastSecondsTickCount > 0)
    {
        const int32 Second = FMath::CeilToInt(static_cast<float>(GS->GetPhaseRemainingSeconds()));
        if (Second > 0 && Second <= LastSecondsTickCount && Second != LastTickSecond)
        {
            LastTickSecond = Second;
            PlayUISound(LastSecondsTickSound);
        }
    }
}

void AMyPlayerController::HandlePhaseChangedLocal(EGamePhase OldPhase, EGamePhase NewPhase)
{
    // 경기 도중 들어온 경우(재접속 등)에는 알림음 없이 배경음만 맞춘다.
    const bool bPlayStinger = OldPhase != EGamePhase::None;

    switch (NewPhase)
    {
    case EGamePhase::HideTime:
        PlayMusic(HideTimeMusic);
        break;

    case EGamePhase::Phase1:
    case EGamePhase::Phase2:
        if (bPlayStinger)
        {
            PlayUISound(PhaseStartSound);
        }
        StopFeverLoop();
        PlayMusic(PhaseMusic);
        break;

    case EGamePhase::ForcedSwap:
        if (bPlayStinger)
        {
            PlayUISound(ForcedSwapSound);
        }
        PlayMusic(PhaseMusic);
        break;

    case EGamePhase::FeverTime:
        if (bPlayStinger)
        {
            PlayUISound(PhaseStartSound);
        }
        PlayMusic(FeverMusic);
        if (FeverLoopSound && !FeverLoopComponent)
        {
            FeverLoopComponent = UGameplayStatics::SpawnSound2D(this, FeverLoopSound, FeverLoopVolume, 1.f, 0.f, nullptr, false, true);
        }
        break;

    case EGamePhase::Ended:
        // 승리/패배 소리는 결과 화면(ShowGameResultLocal)에서 재생
        StopFeverLoop();
        StopMusic();
        break;

    default:
        break;
    }
}

void AMyPlayerController::ToggleRulebook()
{
    if (!IsLocalController())
    {
        return;
    }

    if (RulebookWidget && RulebookWidget->IsInViewport())
    {
        RulebookWidget->RemoveFromParent();
        return;
    }

    if (!RulebookWidget)
    {
        RulebookWidget = CreateWidget<URulebookWidget>(this, URulebookWidget::StaticClass());
    }
    if (RulebookWidget)
    {
        // 다른 게임 화면(비밀번호 창 870 등) 위, 설정 창·결과 화면(1000)보다는 아래
        RulebookWidget->AddToViewport(990);
    }
}

void AMyPlayerController::UpdateRuleTips()
{
    if (!IsLocalController() || IsInWaitRoomMap() || !GetWorld())
    {
        return;
    }

    // 게임 화면을 어떤 경로로 열었든(방장/참가자, 맵 이동 순서와 상관없이) 안내 카드가 화면에 있게 한다
    if (!RuleTipWidget)
    {
        RuleTipWidget = CreateWidget<URuleTipWidget>(this, URuleTipWidget::StaticClass());
    }
    if (!RuleTipWidget)
    {
        return;
    }
    if (!RuleTipWidget->IsInViewport())
    {
        RuleTipWidget->AddToViewport(830);
    }

    AMyGameState* GS = GetWorld()->GetGameState<AMyGameState>();
    if (!GS)
    {
        return;
    }

    // 새 판이면 판마다 한 번씩 보여 주는 안내를 다시 보일 수 있게
    if (LastTipGameState.Get() != GS)
    {
        LastTipGameState = GS;
        RuleTipWidget->ResetForNewGame();
    }

    const EGamePhase Phase = GS->GetGamePhase();
    if (Phase == EGamePhase::None || Phase == EGamePhase::Ended)
    {
        return;
    }

    // 유령
    if (Cast<AGhostCharacter>(GetPawn()))
    {
        RuleTipWidget->ShowTip(TEXT("Ghost"), TEXT("유령이 됐어요"),
            TEXT("살아 있는 사람에게는 내 모습이 안 보여요.\n")
            TEXT("부서진 물체를 가짜로 놓아 술래를 속이세요.\n")
            TEXT("술래가 가짜 물체를 부수면 점수를 얻어요.\n")
            TEXT("놓기·목록 바꾸기는 10초마다 할 수 있어요."), true);
        return;
    }

    const AMyCharacter* Char = Cast<AMyCharacter>(GetPawn());
    if (!Char || Char->IsEliminated())
    {
        return;
    }

    // 단서를 처음 주웠을 때(술래도 주울 수 있다)
    if (const AMyPlayerState* MPS = GetPlayerState<AMyPlayerState>())
    {
        if (MPS->GetCollectedClueCount() > 0)
        {
            RuleTipWidget->ShowTip(TEXT("ClueShared"), TEXT("단서를 주웠어요"),
                TEXT("주운 숫자는 아래 칸의 맞는 자리에 보여요.\n")
                TEXT("단서는 그 자리에 남아서 다른 사람도 주울 수 있어요.\n")
                TEXT("숫자 3개를 순서대로 탈출구에 입력하면 이겨요."), true);
        }
    }

    if (Char->IsSeeker())
    {
        RuleTipWidget->ShowTip(TEXT("SeekerGoal"), TEXT("술래 목표"),
            TEXT("시간 안에 러너를 모두 찾아 탈락시키세요.\n")
            TEXT("러너는 마법에 2번 맞으면 탈락해요.\n")
            TEXT("마법은 맞은 물체를 바로 부숴요. 빈 물체여도 벌칙은 없어요.\n")
            TEXT("단서를 모아 탈출구 비밀번호를 풀어도 이겨요."), true);

        if (Phase == EGamePhase::FeverTime)
        {
            RuleTipWidget->ShowTip(TEXT("FeverSeeker"), TEXT("피버 타임!"),
                TEXT("10초마다 살아 있는 러너 자리에서 호루라기가 울려요.\n")
                TEXT("소리를 따라가 찾으세요!\n")
                TEXT("이번 시간이 끝나면 러너 팀이 이겨요."), true);
        }
        return;
    }

    // ----- 러너 -----
    RuleTipWidget->ShowTip(TEXT("RunnerGoal"), TEXT("러너 목표"),
        TEXT("물체를 부숴 숨겨진 단서 3개를 찾고,\n")
        TEXT("탈출구에서 비밀번호를 풀면 승리!\n")
        TEXT("시간이 끝날 때까지 살아남아도 승리예요.\n")
        TEXT("좌클릭을 꾹 누르면 물체를 부술 수 있어요."), true);

    RuleTipWidget->ShowTip(TEXT("RunnerHearts"), TEXT("하트는 2개"),
        TEXT("술래 마법에 2번 맞으면 유령이 돼요.\n")
        TEXT("물체에 숨어 있다가 맞으면 물체가 부서지고 하트도 줄어요.\n")
        TEXT("사람 모습으로 걸으면 술래에게 발소리가 들려요."), true);

    // 강제 교체는 판마다 미리 알려 준다: 숨는 시간에 처음 숨었을 때, 늦어도 1페이즈가 시작될 때
    if ((Phase == EGamePhase::HideTime && Char->IsPossessing()) || Phase == EGamePhase::Phase1)
    {
        int32 SwapSeconds = 0;
        for (const FPhaseTimelineEntry& Entry : GS->GetPhaseTimeline())
        {
            if (Entry.Phase == EGamePhase::ForcedSwap)
            {
                SwapSeconds = FMath::RoundToInt(Entry.DurationSeconds);
            }
        }
        const FString MoveLine = SwapSeconds > 0
            ? FString::Printf(TEXT("1페이즈가 끝나면 %d초 안에 다른 물체로 옮겨야 해요.\n"), SwapSeconds)
            : FString(TEXT("1페이즈가 끝나면 다른 물체로 옮겨야 해요.\n"));
        RuleTipWidget->ShowTip(TEXT("ForcedSwapAhead"), TEXT("미리 알아 두세요: 강제 교체"),
            FString(TEXT("숨는 시간·1페이즈에 숨은 물체는 2페이즈에 다시 못 써요.\n"))
            + MoveLine
            + TEXT("피버 타임부터는 다시 쓸 수 있어요."), false);
    }

    if (Phase == EGamePhase::FeverTime)
    {
        RuleTipWidget->ShowTip(TEXT("FeverRunner"), TEXT("피버 타임!"),
            TEXT("10초마다 모든 러너 자리에서 호루라기가 울려요.\n")
            TEXT("끝까지 버티면 러너 팀 승리!"), true);
    }
}

void AMyPlayerController::PlayMusic(USoundBase* Music)
{
    if (!IsLocalController())
    {
        return;
    }

    UMusicSubsystem* MusicSub = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMusicSubsystem>() : nullptr;
    if (!MusicSub)
    {
        return;
    }

    // 처음 화면 / 로비 배경음은 맵이 바뀌어도 끊기지 않고 이어진다(같은 곡이면 그대로 둔다)
    const bool bLobbyMusic = Music && Music == WaitRoomMusic;
    const float TrackVolume = MusicVolume * (bLobbyMusic ? WaitRoomMusicVolumeScale : 1.f);
    MusicSub->Play(this, Music, TrackVolume, MusicFadeSeconds, bLobbyMusic);
}

void AMyPlayerController::StopMusic()
{
    if (UMusicSubsystem* MusicSub = GetGameInstance() ? GetGameInstance()->GetSubsystem<UMusicSubsystem>() : nullptr)
    {
        MusicSub->Stop(MusicFadeSeconds);
    }
}

void AMyPlayerController::StopFeverLoop()
{
    if (IsValid(FeverLoopComponent))
    {
        FeverLoopComponent->FadeOut(0.5f, 0.f);
    }
    FeverLoopComponent = nullptr;
}

void AMyPlayerController::PlayUISound(USoundBase* Sound, float Volume)
{
    if (!Sound || !IsLocalController())
    {
        return;
    }

    UGameplayStatics::PlaySound2D(this, Sound, Volume);
}

// ===== 유령 관전 =====

void AMyPlayerController::ToggleSpectate()
{
    if (bSpectating)
    {
        StopSpectate();
    }
    else
    {
        StartSpectate();
    }
}

void AMyPlayerController::SpectateNext()
{
    if (bSpectating)
    {
        CycleSpectateTarget(+1);
    }
}

void AMyPlayerController::SpectatePrev()
{
    if (bSpectating)
    {
        CycleSpectateTarget(-1);
    }
}

void AMyPlayerController::GatherSpectateTargets(TArray<AMyCharacter*>& OutTargets) const
{
    OutTargets.Reset();
    if (!GetWorld())
    {
        return;
    }

    for (TActorIterator<AMyCharacter> It(GetWorld()); It; ++It)
    {
        AMyCharacter* MC = *It;
        if (IsValid(MC) && !MC->IsEliminated() && MC->GetPlayerState())
        {
            OutTargets.Add(MC);
        }
    }

    // 술래 먼저, 그다음 이름 순(누를 때마다 순서가 바뀌지 않게)
    OutTargets.Sort([](const AMyCharacter& A, const AMyCharacter& B)
    {
        if (A.IsSeeker() != B.IsSeeker())
        {
            return A.IsSeeker();
        }
        const AMyPlayerState* PA = A.GetPlayerState<AMyPlayerState>();
        const AMyPlayerState* PB = B.GetPlayerState<AMyPlayerState>();
        return (PA ? PA->GetNickname() : FString()) < (PB ? PB->GetNickname() : FString());
    });
}

FVector AMyPlayerController::GetSpectatePivot(const AMyCharacter* Target) const
{
    if (!Target)
    {
        return FVector::ZeroVector;
    }

    // 물체로 숨어 있으면 그 물체 가운데를 본다
    if (const APropBase* Prop = Target->GetPossessedProp())
    {
        FVector Origin;
        FVector Extent;
        Prop->GetActorBounds(true, Origin, Extent);
        return Origin;
    }

    return Target->GetActorLocation() + FVector(0.f, 0.f, 60.f);
}

void AMyPlayerController::StartSpectate()
{
    if (!IsLocalController() || bSpectating || SettingsWidget)
    {
        return;
    }

    AGhostCharacter* Ghost = GetGhostCharacter();
    if (!Ghost)
    {
        return;
    }

    TArray<AMyCharacter*> Targets;
    GatherSpectateTargets(Targets);
    if (Targets.Num() == 0)
    {
        return;
    }

    // 놓기 중이었으면 취소(관전 중에는 물체를 놓지 않는다)
    if (Ghost->IsPlacementMode())
    {
        Ghost->CancelPlacementMode();
    }

    bSpectating = true;
    SpectateTarget = Targets[0];

    // 유령은 관전하는 동안 움직이지 않는다
    SetIgnoreMoveInput(true);

    SpectateYaw = GetControlRotation().Yaw;
    SpectatePitch = -15.f;
    SpectatePivot = GetSpectatePivot(SpectateTarget.Get());

    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.ObjectFlags |= RF_Transient;
    SpectateCamera = GetWorld()->SpawnActor<ACameraActor>(ACameraActor::StaticClass(), FTransform::Identity, Params);
    if (SpectateCamera)
    {
        SpectateCamera->SetReplicates(false);
        if (UCameraComponent* Cam = SpectateCamera->GetCameraComponent())
        {
            Cam->bConstrainAspectRatio = false;
            Cam->SetFieldOfView(90.f);
        }
        UpdateSpectate(0.f);
        SetViewTargetWithBlend(SpectateCamera, 0.3f);
    }

    // 마우스로 둘러보도록 커서를 숨기고 게임 입력만
    if (GhostUIWidgetInstance)
    {
        GhostUIWidgetInstance->SetVisibility(ESlateVisibility::Hidden);
    }
    bShowMouseCursor = false;
    bEnableClickEvents = false;
    bEnableMouseOverEvents = false;
    SetInputMode(FInputModeGameOnly());

    if (!SpectateHud)
    {
        SpectateHud = CreateWidget<USpectateHudWidget>(this, USpectateHudWidget::StaticClass());
    }
    if (SpectateHud && !SpectateHud->IsInViewport())
    {
        SpectateHud->AddToViewport(820);
    }
    RefreshSpectateHud();
}

void AMyPlayerController::StopSpectate()
{
    if (!bSpectating)
    {
        return;
    }

    bSpectating = false;
    SpectateTarget = nullptr;
    SetIgnoreMoveInput(false);

    if (APawn* MyPawn = GetPawn())
    {
        SetViewTargetWithBlend(MyPawn, 0.25f);
    }

    if (SpectateCamera)
    {
        SpectateCamera->Destroy();
        SpectateCamera = nullptr;
    }

    if (SpectateHud)
    {
        SpectateHud->RemoveFromParent();
    }

    // 유령 화면(커서 + 물체 아이콘)으로 돌아간다
    if (GhostUIWidgetInstance)
    {
        GhostUIWidgetInstance->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    }
    if (GetGhostCharacter())
    {
        FInputModeGameAndUI Mode;
        Mode.SetHideCursorDuringCapture(false);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        SetInputMode(Mode);
        bShowMouseCursor = true;
        bEnableClickEvents = true;
        bEnableMouseOverEvents = true;
    }
}

void AMyPlayerController::CycleSpectateTarget(int32 Direction)
{
    TArray<AMyCharacter*> Targets;
    GatherSpectateTargets(Targets);
    if (Targets.Num() == 0)
    {
        StopSpectate();
        return;
    }

    int32 Index = Targets.IndexOfByKey(SpectateTarget.Get());
    Index = Index == INDEX_NONE ? 0 : (Index + Direction + Targets.Num()) % Targets.Num();
    SpectateTarget = Targets[Index];
    RefreshSpectateHud();
}

void AMyPlayerController::RefreshSpectateHud()
{
    AMyCharacter* Target = SpectateTarget.Get();
    if (!SpectateHud || !Target)
    {
        return;
    }

    TArray<AMyCharacter*> Targets;
    GatherSpectateTargets(Targets);

    const AMyPlayerState* PS = Target->GetPlayerState<AMyPlayerState>();
    FString Name = PS ? PS->GetNickname() : FString();
    if (Name.IsEmpty() && PS)
    {
        Name = PS->GetPlayerName();
    }

    const bool bSeeker = Target->IsSeeker();
    const FString RoleLabel = bSeeker
        ? FString(TEXT("술래"))
        : (Target->IsPossessing() ? FString(TEXT("숨는 사람 · 숨는 중")) : FString(TEXT("숨는 사람")));
    const FLinearColor RoleColor = bSeeker
        ? FLinearColor::FromSRGBColor(FColor(255, 120, 120))
        : FLinearColor::FromSRGBColor(FColor(120, 220, 150));

    SpectateHud->SetTarget(Name, RoleLabel, RoleColor, Targets.IndexOfByKey(Target), Targets.Num());
}

void AMyPlayerController::UpdateSpectate(float DeltaTime)
{
    // 유령이 아니게 되면(게임 끝, 맵 이동 등) 관전을 끈다
    if (!GetGhostCharacter())
    {
        StopSpectate();
        return;
    }

    // 보던 사람이 잡히거나 나가면 다음 사람으로
    AMyCharacter* Target = SpectateTarget.Get();
    if (!IsValid(Target) || Target->IsEliminated())
    {
        CycleSpectateTarget(+1);
        Target = SpectateTarget.Get();
        if (!bSpectating || !Target)
        {
            return;
        }
    }

    // 마우스로 대상 주위를 돈다(설정 창이 열려 있으면 멈춤)
    if (!SettingsWidget)
    {
        float DX = 0.f;
        float DY = 0.f;
        GetInputMouseDelta(DX, DY);
        const float Sens = 2.0f * MouseSensitivity;
        SpectateYaw += DX * Sens;
        SpectatePitch = FMath::Clamp(SpectatePitch + DY * Sens * (bInvertMouseY ? -1.f : 1.f), -70.f, 30.f);
    }

    // 숨는 중 표시가 바뀔 수 있어 0.5초마다 다시 쓴다
    SpectateHudRefreshElapsed += DeltaTime;
    if (SpectateHudRefreshElapsed >= 0.5f)
    {
        SpectateHudRefreshElapsed = 0.f;
        RefreshSpectateHud();
    }

    const FVector WantedPivot = GetSpectatePivot(Target);
    SpectatePivot = DeltaTime > 0.f
        ? FMath::VInterpTo(SpectatePivot, WantedPivot, DeltaTime, 12.f)
        : WantedPivot;

    constexpr float Distance = 420.f;
    const FRotator ViewRot(SpectatePitch, SpectateYaw, 0.f);
    FVector CamLoc = SpectatePivot - ViewRot.Vector() * Distance;

    // 벽에 막히면 카메라를 당긴다
    FCollisionQueryParams Params(SCENE_QUERY_STAT(SpectateCamera), false);
    Params.AddIgnoredActor(Target);
    if (AActor* Prop = Target->GetPossessedProp())
    {
        Params.AddIgnoredActor(Prop);
    }
    Params.AddIgnoredActor(GetPawn());
    FHitResult Hit;
    if (GetWorld()->SweepSingleByChannel(Hit, SpectatePivot, CamLoc, FQuat::Identity, ECC_Camera, FCollisionShape::MakeSphere(12.f), Params))
    {
        CamLoc = Hit.Location;
    }

    if (SpectateCamera)
    {
        SpectateCamera->SetActorLocationAndRotation(CamLoc, ViewRot);
    }
}
