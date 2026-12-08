#pragma once

#include "CoreMinimal.h"
#include "InputActionValue.h"
#include "GameFramework/PlayerController.h"
#include "Blueprint/UserWidget.h"
#include "MyPlayerState.h"
#include "MyGameState.h"
#include "LobbyGameSettings.h"
#include "MyPlayerController.generated.h"

class UInputMappingContext;
class UInputAction;
class AMyCharacter;
class APropBase;
class AGhostCharacter;
class AMyPlayerState;
class AMyGameState;
class APasswordDoor;
class UDestroyProgressWidget;
class USoundBase;
class UAudioComponent;
class USoundClass;
class USoundMix;
class USettingsWidget;
class UHitFlashWidget;
class UEliminationNoticeWidget;
class UControlsGuideWidget;
class UReturnCountdownWidget;
class UCrosshairWidget;
class UScoreboardWidget;
class UResultScoreWidget;
class ULobbyPanelWidget;
class UTitleWidget;
class ULobbyHudWidget;
class ALobbyDevice;
class ULobbySettingsWidget;
class UStaticMesh;
class UStaticMeshComponent;
class UMaterialInterface;

enum class EVolumeChannel : uint8
{
    Master,
    Music,
    SFX
};

UCLASS()
class HIDE_API AMyPlayerController : public APlayerController
{
    GENERATED_BODY()

public:
    AMyPlayerController();

    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void PlayerTick(float DeltaTime) override;
    virtual void SetupInputComponent() override;

    // ===== 볼륨 설정 (로컬 전용, GameUserSettings.ini에 저장) =====
    float GetVolumeSetting(EVolumeChannel Channel) const;
    void SetVolumeSetting(EVolumeChannel Channel, float Value);
    void ToggleSettingsMenu();
    void CloseSettingsMenu();

    // ===== 마우스 설정 (로컬 전용, GameUserSettings.ini에 저장) =====
    // 시점 회전 입력은 블루프린트에서 AddControllerYaw/PitchInput으로 들어오므로 여기서 배율과 반전을 건다.
    // 관전 카메라도 같은 값을 쓴다.
    static constexpr float MinMouseSensitivity = 0.1f;
    static constexpr float MaxMouseSensitivity = 3.0f;
    float GetMouseSensitivity() const { return MouseSensitivity; }
    void SetMouseSensitivity(float Value);
    bool IsInvertMouseY() const { return bInvertMouseY; }
    void SetInvertMouseY(bool bInvert);

    virtual void AddYawInput(float Val) override;
    virtual void AddPitchInput(float Val) override;

    // 설정 창의 "게임 나가기": 지금 방(대기실/게임)에서 나가 접속 화면으로 돌아간다.
    // 방장(리슨 서버)이 나가면 방이 닫히고 다른 플레이어는 "방장과의 연결이 끊어졌어요" 안내를 본다.
    void LeaveToConnectScreen();

    // 누르고 있던 공격 입력(길게 누르기 포함)을 취소한다. 설정 창을 열고 닫을 때 사용.
    void CancelAttackInput();

    // ===== 대기실 채팅 =====
    void SendLobbyChat(const FString& Message);

    UFUNCTION(Server, Reliable)
    void ServerSendLobbyChat(const FString& Message);

    UFUNCTION(Client, Reliable)
    void ClientReceiveLobbyChat(const FString& SenderName, const FString& Message, bool bSystem);

    // ===== 방장 게임 설정 =====
    // 서버가 지금 설정을 알려 준다(접속할 때, 바뀔 때)
    UFUNCTION(Client, Reliable)
    void ClientSetLobbyGameSettings(const FLobbyGameSettings& InSettings);

    // 방장이 설정을 바꾼다(bResetToDefaults면 블루프린트 기본값으로). 서버에서 방장인지 다시 확인한다.
    UFUNCTION(Server, Reliable)
    void ServerSetLobbyGameSettings(const FLobbyGameSettings& InSettings, bool bResetToDefaults);

    bool HasLobbyGameSettings() const { return bHasLobbyGameSettings; }
    const FLobbyGameSettings& GetLobbyGameSettings() const { return LobbyGameSettings; }

    // 참가자 목록 "N/최대" 표시용. 아직 모르면 0.
    int32 GetLobbyMaxPlayers() const { return bHasLobbyGameSettings ? LobbyGameSettings.MaxPlayers : 0; }

    void ToggleLobbySettingsWindow();

    // 역할 지망 바꾸기(대기실 역할 선택 버튼에서)
    void RequestSetPreference(ERolePreference InPreference);

    // ===== 대기실 로비 맵 장치 =====
    // 지금 E를 누르면 상호작용할 장치(가장 가까운 것)
    ALobbyDevice* GetLobbyFocusDevice() const { return LobbyFocusDevice.Get(); }

    // 지금 숨을 수 있는 물체를 보고 있는지(로비 첫 안내용)
    bool IsHoveringPossessableProp() const { return GetHoveredProp() != nullptr; }

    // 채팅 입력 칸이 닫혔다(보냈거나 Esc)
    void OnLobbyChatClosed();

    UFUNCTION(Server, Reliable)
    void ServerLobbyInteract(ALobbyDevice* Device);

    // 로비 유령 구멍에서 사람으로 돌아왔다(유령 화면 정리)
    UFUNCTION(Client, Reliable)
    void ClientEndLobbyGhost();

    UFUNCTION(Client, Reliable)
    void ClientCloseWaitRoomUI();

    UPROPERTY(EditDefaultsOnly, Category = "Input")
    UInputAction* IA_Attack = nullptr;

    UFUNCTION(BlueprintCallable)
    void UI_SelectGhostRespawnIndex(int32 InIndex);

    UFUNCTION(BlueprintCallable)
    void UpdateGameRoomHearts(int32 InHitCount);

    UFUNCTION(BlueprintCallable)
    void UpdateGameRoomClues(const TArray<int32>& InPositionedClueNumbers);

    UFUNCTION(BlueprintCallable)
    void UpdateGhostUI();

    UFUNCTION(BlueprintCallable)
    void UI_SubmitPasswordCode(const TArray<int32>& InputCode);

    UFUNCTION(BlueprintCallable)
    void UI_ClosePasswordInput();

    UFUNCTION(BlueprintCallable)
    bool IsGhostUIOpen() const { return GhostUIWidgetInstance != nullptr; }
    
    UFUNCTION(BlueprintCallable)
    void HideGameRoomUI();

    void ShowDestroyProgressUI(AMyCharacter* SourceCharacter);
    void HideDestroyProgressUI();

    virtual void OnRep_Pawn() override;

    // 경기 중 접속이 끊기면 캐릭터를 파괴하지 않고 남겨 재접속 시 이어서 조종하게 한다.
    virtual void PawnLeavingGame() override;

    UFUNCTION(Client, Reliable)
    void ClientFinalizeGhostTransition();

    // 재접속 직후 게임 UI(하트/단서)를 현재 상태로 다시 그린다.
    UFUNCTION(Client, Reliable)
    void ClientRestoreAfterReconnect(int32 SeekerHitCount);

    UFUNCTION(Client, Reliable)
    void ClientSetForcedSwapWarning(bool bShowWarning, double RemainingSeconds);

    // 맞았을 때 화면 가장자리 빨간 효과(맞은 본인만). 탈락이면 더 진하고 길게.
    UFUNCTION(Client, Unreliable)
    void ClientPlayHitFlash(bool bEliminated);

    // 러너 탈락 알림(모든 플레이어 화면 위쪽)
    UFUNCTION(Client, Reliable)
    void ClientShowEliminationNotice(const FString& RunnerName, int32 RemainingRunners);

    // 다른 플레이어의 연결 끊김/복귀/탈락 처리 안내(모든 플레이어 화면 위쪽)
    UFUNCTION(Client, Reliable)
    void ClientShowConnectionNotice(const FString& PlayerName, EConnectionNoticeKind Kind, const FString& SubText);

    class UEliminationNoticeWidget* EnsureNoticeWidget();

    UFUNCTION(Client, Reliable)
    void ClientShowGameResult(EFinalRole WinningRole);

    // 같은 팀 점수(서버가 0.5초마다 보냄). 상대 팀 점수는 게임이 끝날 때까지 받지 않는다.
    UFUNCTION(Client, Unreliable)
    void ClientReceiveTeamScores(const TArray<FTeamScoreEntry>& Entries);

    // 점수판에 보여도 되는 점수. 모르는(가려진) 점수면 false.
    bool GetVisibleScoreStats(const AMyPlayerState* PS, FHideScoreStats& OutStats) const;

    void ShowGameResultLocal(EFinalRole WinningRole);

    // 결과 화면의 "바로 대기실로" 버튼(방장 전용). 서버에서 방장인지 다시 확인한다.
    void RequestReturnToWaitRoomNow();

    UFUNCTION(Server, Reliable)
    void ServerRequestReturnToWaitRoom();

    UFUNCTION(Client, Reliable)
    void ClientEnterWaitRoomUI();

    UFUNCTION(BlueprintImplementableEvent, Category = "Game Result")
    void OnGameResultReceived(EFinalRole WinningRole, bool bWon);
protected:
    UPROPERTY(EditDefaultsOnly, Category = "Input")
    UInputMappingContext* IMC_Default = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Input")
    UInputAction* IA_Possess = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Input")
    UInputAction* IA_Lock = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Input")
    UInputAction* IA_GhostPlacementRefresh = nullptr;

    APropBase* GetAimPropUnderCrosshair() const;
    bool GetScreenRayHit(FHitResult& OutHit, bool bPreferCursor) const;

private:
    void OnPossessPressed(const FInputActionValue& Value);
    void OnLockPressed(const FInputActionValue& Value);
    void OnGhostPlacementRefreshPressed(const FInputActionValue& Value);

    void UpdateHovered();
    void ApplyOutline(AActor* NewHovered);
    void ClearOutline(AActor* ActorToClear);

    AMyCharacter* GetMyCharacter() const;
    APropBase* GetHoveredProp() const;
    APasswordDoor* GetHoveredPasswordDoor() const;
    bool TryOpenPasswordInput();
    void UpdatePasswordInputState();
    void BroadcastPasswordCooldownUpdated(double CooldownRemaining);

    UFUNCTION(Server, Reliable)
    void ServerSubmitPasswordCode(const TArray<int32>& InputCode);

    bool CanSubmitPasswordCode_Server(const AMyGameState* GS) const;

    // 서버측 문 거리 검사에 더하는 여유 거리(네트워크 지연 보정).
    UPROPERTY(EditDefaultsOnly, Category = "Password")
    float PasswordSubmitDistanceTolerance = 100.f;

    UFUNCTION(Client, Reliable)
    void ClientReceivePasswordAttemptResult(int32 CorrectCount, bool bSuccess, double CooldownRemaining);

    UPROPERTY()
    AActor* HoveredActor = nullptr;

    UPROPERTY()
    AActor* OutlinedActor = nullptr;

    // 대기실 채팅(왼쪽 아래) + Tab 참가자 목록
    UPROPERTY(Transient)
    ULobbyPanelWidget* LobbyPanelWidget = nullptr;

    FLobbyGameSettings LobbyGameSettings;
    bool bHasLobbyGameSettings = false;

    // 대기실 "게임 설정" 창
    UPROPERTY(Transient)
    ULobbySettingsWidget* LobbySettingsWidget = nullptr;

    void ShowWaitRoomUI();

    // ===== 처음 화면(ConnectMap): 닉네임 + 접속 주소 =====
    void ShowTitleUI();
    void FocusTitleUI();
    // 타이틀 오프닝 영상이 끝나면(건너뛰어도) 배경음을 틀고 입력 칸에 포커스
    void OnTitleIntroFinished();

    UPROPERTY(Transient)
    TObjectPtr<UTitleWidget> TitleWidget = nullptr;

    FTimerHandle TH_TitleFocus;

    // ===== 대기실 로비 맵 =====
    // 대기실(로비 맵)에서는 캐릭터로 돌아다닌다. 준비 / 역할 지망 / 게임 설정은 맵의 장치(E)로,
    // 참가자 목록은 Tab을 누르고 있는 동안, 채팅은 Enter로 입력한다.
    bool IsInWaitRoomMap() const;
    void OpenLobbyChat();
    void RefreshLobbyInputMode();
    void ApplyLobbyMenuInput();
    void OnEnterPressed();
    void OnLobbyInteractPressed();
    ALobbyDevice* FindLobbyFocusDevice() const;

    // 로비 연습: 술래면 조준점을 띄운다
    void UpdateLobbyPractice();

    // 채팅 입력 중(이동 / 시점 막음)
    bool bLobbyMenuOpen = false;

    TWeakObjectPtr<ALobbyDevice> LobbyFocusDevice;

    UPROPERTY(Transient)
    TObjectPtr<ULobbyHudWidget> LobbyHudWidget = nullptr;

    void CloseWaitRoomUI();
    void OnAttackPressed(const FInputActionValue& Value);
    void OnAttackReleased(const FInputActionValue& Value);
    void HandleAttackHoldTriggered();

    UPROPERTY(EditDefaultsOnly, Category = "Input")
    float AttackHoldThreshold = 0.25f; // 이 시간 이상 누르면 "오브젝트 파괴"로 판정

    FTimerHandle TH_AttackHold;
    bool bHoldTriggered = false;

    UPROPERTY()
    APropBase* AttackHoldTarget = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "UI")
    TSubclassOf<UUserWidget> WBP_GameRoom = nullptr;

    UPROPERTY()
    UUserWidget* GameRoomWidgetInstance = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "UI")
    TSubclassOf<UDestroyProgressWidget> WBP_DestroyProgress = nullptr;

    UPROPERTY()
    UDestroyProgressWidget* DestroyProgressWidgetInstance = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "UI")
    TSubclassOf<UUserWidget> WBP_PasswordInput = nullptr;

    UPROPERTY()
    UUserWidget* PasswordInputWidgetInstance = nullptr;

    UPROPERTY()
    APasswordDoor* ActivePasswordDoor = nullptr;

    void ShowGameRoomUI();
    void CloseGameRoomUI();
    void UpdateGameRoomTeamStatus();
    void UpdateGameTimeWidgets();
    void ShowPasswordInputUI();
    void ClosePasswordInputUI();

    // 지금 떠 있는 화면에 맞는 입력 모드 / 커서로 되돌린다.
    // 우선순위: 설정 창(스스로 관리) > 결과 화면 > 로비 > 비밀번호 창 > 관전 > 유령 > 일반 플레이
    void RestoreInputModeForState();
    void RefreshGameRoomCluesFromPlayerState();

    float TeamStatusRefreshElapsed = 0.f;

    UPROPERTY(EditDefaultsOnly, Category = "UI")
    float TeamStatusRefreshInterval = 0.25f;

    AGhostCharacter* GetGhostCharacter() const;

    UPROPERTY(EditDefaultsOnly, Category = "UI")
    TSubclassOf<UUserWidget> WBP_GhostUI = nullptr;

    UPROPERTY()
    UUserWidget* GhostUIWidgetInstance = nullptr;

    // 유령일 때 하트 옆에 보이는 천 유령 얼굴(Textures/IngameUI/Ghost_Profile)
    UPROPERTY(Transient)
    TObjectPtr<class UTexture2D> GhostProfileTexture;
    void ShowGhostUI();

    // 유령 UI 보정: 하트 옆 얼굴을 유령 얼굴로, 로비 유령 체험에서는 위쪽 시간 / 인원 표시를 숨긴다.
    // 블루프린트(UpdateTeamStatus 등)가 역할 얼굴과 표시를 되돌리므로 그 호출 직후마다 다시 맞춘다.
    void ApplyGhostUIOverrides();

    // 접속이 끊길 때 남겨 둔 캐릭터(엔진은 Logout 전에 조종을 풀기 때문에 따로 기억한다)
    TWeakObjectPtr<APawn> PawnKeptOnDisconnect;

public:
    APawn* GetPawnKeptOnDisconnect() const { return PawnKeptOnDisconnect.Get(); }

private:

    TWeakObjectPtr<AMyGameState> LastGameResultSource;

    // 결과 화면 위에 띄우는 대기실 복귀 카운트다운 + 방장 버튼
    UPROPERTY(Transient)
    UReturnCountdownWidget* ReturnCountdownWidget = nullptr;

    // 결과 화면 오른쪽 "이번 판 결과" 카드(MVP, 팀별 순위, 칭호)
    UPROPERTY(Transient)
    UResultScoreWidget* ResultScoreWidget = nullptr;

    // 화면 중앙 조준점(게임 화면 UI와 같이 띄우고 닫는다)
    UPROPERTY(Transient)
    UCrosshairWidget* CrosshairWidget = nullptr;

    // 한 팀이 모두 끊겼을 때 재접속 카운트다운 띠
    UPROPERTY(Transient)
    class UReconnectWaitWidget* ReconnectWaitWidget = nullptr;

    // 숨는 시간 동안 술래 화면을 가리는 막
    UPROPERTY(Transient)
    class USeekerBlindWidget* SeekerBlindWidget = nullptr;

    // 강제 교체 예고/경고 카드(시간 바 아래)
    UPROPERTY(Transient)
    class UForcedSwapWarningWidget* ForcedSwapWarningWidget = nullptr;

    // 탈출구(비밀번호) 근처에서 뜨는 규칙·입력 안내
    UPROPERTY(Transient)
    class UEscapeGuideWidget* EscapeGuideWidget = nullptr;

    // 게임 중 규칙을 처음 만나는 순간에 띄우는 안내 카드(화면 왼쪽 위쪽)
    UPROPERTY(Transient)
    class URuleTipWidget* RuleTipWidget = nullptr;

    // 역할·단계·상태를 보고 지금 알려 줄 규칙 안내를 고른다
    void UpdateRuleTips();
    TWeakObjectPtr<class AMyGameState> LastTipGameState;
    float RuleTipCheckElapsed = 0.f;

    // 매 틱 반복하던 일 줄이기
    mutable TWeakObjectPtr<UWorld> CachedMapCheckWorld;
    mutable bool bCachedInWaitRoomMap = false;
    bool bWarnedMissingPasswordCooldownFn = false;
    bool bTriedLoadGhostProfile = false;
    TWeakObjectPtr<UUserWidget> LobbyHiddenGhostWidgetsOwner;
    TArray<TWeakObjectPtr<class UWidget>> LobbyHiddenGhostWidgets;

    // 탈출구 안내를 만들어 화면에 둔다(bPractice: 로비 연습용 문구)
    void EnsureEscapeGuide(bool bPractice);

    // 위쪽 시간 바(프레임 + 팀 이름 + 시간 + 타임라인 바를 담은 Overlay). 알림을 이 아래에 띄운다.
    UWidget* GetTopTimeBarWidget() const;

    // ===== 페이즈 소리 / 배경음 (각 클라 로컬에서만 재생) =====
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Music")
    USoundBase* WaitRoomMusic = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Music")
    USoundBase* HideTimeMusic = nullptr;

    // 1페이즈~2페이즈(강제 교체 포함) 동안 이어서 재생
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Music")
    USoundBase* PhaseMusic = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Music")
    USoundBase* FeverMusic = nullptr;

    // 카운트다운 3·2·1 삑(숨는 시간 끝, 로비 출발과 같은 소리)
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Phase")
    TSoftObjectPtr<USoundBase> CountdownBeepSound = TSoftObjectPtr<USoundBase>(FSoftObjectPath(TEXT("/Game/Game/Sounds/Phase/SFX_Countdown_Beep.SFX_Countdown_Beep")));

    // 숨는 시간이 끝나기 이 초 전부터 1초마다 삑
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Phase", meta = (ClampMin = "0"))
    int32 HideTimeCountdownSeconds = 3;

    // 게임 중 배경음(숨는 시간/페이즈/피버) 음량. 0.25일 때는 로비(최종 2.0)의 1/8이라 효과음에 묻혀 거의 안 들렸다.
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Music", meta = (ClampMin = "0.0"))
    float MusicVolume = 1.0f;

    // 대기실 배경음 배율(MusicVolume에 곱함). 로비 최종 음량 2.0은 그대로.
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Music", meta = (ClampMin = "0.0"))
    float WaitRoomMusicVolumeScale = 2.0f;

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Music", meta = (ClampMin = "0.0"))
    float MusicFadeSeconds = 1.0f;

    // 술래가 풀려날 때(1페이즈), 2페이즈, 피버 시작 시
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Phase")
    USoundBase* PhaseStartSound = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Phase")
    USoundBase* ForcedSwapSound = nullptr;

    // 피버 동안 배경음 위에 겹쳐 반복 재생(선택)
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Phase")
    USoundBase* FeverLoopSound = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Phase", meta = (ClampMin = "0.0"))
    float FeverLoopVolume = 0.4f;

    // 경기 종료 직전 마지막 N초 동안 1초마다
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Phase")
    USoundBase* LastSecondsTickSound = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Phase", meta = (ClampMin = "0"))
    int32 LastSecondsTickCount = 10;

    // 비밀번호 제출 결과(제출한 본인만 들림)
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Password")
    USoundBase* PasswordCorrectSound = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Password")
    USoundBase* PasswordWrongSound = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Result")
    USoundBase* WinSound = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Result")
    USoundBase* LoseSound = nullptr;

    // 배경음 자체는 UMusicSubsystem이 맡는다(맵이 바뀌어도 이어지게)
    UPROPERTY()
    UAudioComponent* FeverLoopComponent = nullptr;

    TWeakObjectPtr<AMyGameState> LastSoundGameState;
    EGamePhase LastSoundPhase = EGamePhase::None;
    int32 LastTickSecond = -1;

    void UpdatePhaseSounds();
    void HandlePhaseChangedLocal(EGamePhase OldPhase, EGamePhase NewPhase);
    void PlayMusic(USoundBase* Music);
    void StopMusic();
    void StopFeverLoop();
    void PlayUISound(USoundBase* Sound, float Volume = 1.f);

    // ===== 볼륨 설정 =====
    // 사운드 웨이브에 지정된 Sound Class(배경음/효과음)별로 볼륨을 덮어쓴다
    UPROPERTY(EditDefaultsOnly, Category = "Sound|Volume")
    TSoftObjectPtr<USoundClass> MusicSoundClass = TSoftObjectPtr<USoundClass>(FSoftObjectPath(TEXT("/Game/Game/Sounds/Classes/SC_Music.SC_Music")));

    UPROPERTY(EditDefaultsOnly, Category = "Sound|Volume")
    TSoftObjectPtr<USoundClass> SFXSoundClass = TSoftObjectPtr<USoundClass>(FSoftObjectPath(TEXT("/Game/Game/Sounds/Classes/SC_SFX.SC_SFX")));

    UPROPERTY(Transient)
    USoundMix* VolumeMix = nullptr;

    UPROPERTY(Transient)
    USettingsWidget* SettingsWidget = nullptr;

    float VolumeMaster = 1.f;
    float VolumeMusic = 1.f;
    float VolumeSFX = 1.f;
    float MouseSensitivity = 1.f;
    bool bInvertMouseY = false;
    bool bSettingsPrevShowCursor = false;

    void LoadVolumeSettings();
    void SaveVolumeSettings() const;
    void ApplyVolumeSettings();

    UPROPERTY(Transient)
    UHitFlashWidget* HitFlashWidget = nullptr;

    UPROPERTY(Transient)
    UEliminationNoticeWidget* EliminationNoticeWidget = nullptr;

    // ===== 대기실 닉네임: 처음 화면에서 정한 닉네임을 서버에 보낸다 =====
    void SendPendingNickname();

    FTimerHandle TH_NicknameSend;
    FString PendingNickname;
    FString LastSentNickname;

    // ===== 역할별 조작법 안내(게임 맵에서만, H로 열고 닫기) =====
    UPROPERTY(Transient)
    UControlsGuideWidget* ControlsGuideWidget = nullptr;

    void UpdateControlsGuide();
    void ToggleControlsGuide();

    // G: 탈출구 안내 접기/펴기(탈출구 근처에서만)
    void ToggleEscapeGuide();

    // F1: 전체 규칙서 열기/닫기(로비·게임 어디서나)
    void ToggleRulebook();

    UPROPERTY(Transient)
    class URulebookWidget* RulebookWidget = nullptr;

    // ===== 점수판(게임 맵에서 Tab을 누르고 있는 동안) =====
    UPROPERTY(Transient)
    UScoreboardWidget* ScoreboardWidget = nullptr;

    void ShowScoreboard();
    void HideScoreboard();

    // WBP_GameRoom 위쪽 프레임 아래 빈 홈에 게임 전체 타임라인 바를 끼워 넣는다
    void AttachTimelineBar();

    // 유령 물체 버튼(왼쪽 아래 세 칸)에 물체 사진 넣기
    void ApplyGhostSlotIcons(const TArray<TSubclassOf<AActor>>& PropClasses);

    // 물체 → 사진 목록(PropIconCommandlet이 만든 DA_PropIcons). 참조해 두면 패키징할 때 사진도 들어간다.
    UPROPERTY()
    class UPropIconSet* PropIcons = nullptr;

    // ===== 유령 관전(로컬 전용) =====
    // V로 켜고 끈다. 살아 있는 플레이어(술래 + 숨는 사람) 주위를 마우스로 돌아보는 카메라.
    void ToggleSpectate();
    void StartSpectate();
    void StopSpectate();
    void SpectateNext();
    void SpectatePrev();
    void CycleSpectateTarget(int32 Direction);
    void UpdateSpectate(float DeltaTime);
    void GatherSpectateTargets(TArray<AMyCharacter*>& OutTargets) const;
    FVector GetSpectatePivot(const AMyCharacter* Target) const;
    void RefreshSpectateHud();

    bool bSpectating = false;
    TWeakObjectPtr<AMyCharacter> SpectateTarget;
    float SpectateYaw = 0.f;
    float SpectatePitch = -15.f;
    FVector SpectatePivot = FVector::ZeroVector;
    float SpectateHudRefreshElapsed = 0.f;

    UPROPERTY(Transient)
    class ACameraActor* SpectateCamera = nullptr;

    UPROPERTY(Transient)
    class USpectateHudWidget* SpectateHud = nullptr;

    TMap<TWeakObjectPtr<const APlayerState>, FHideScoreStats> TeamScoreCache;

    // ===== 치트(테스트용, Shipping 빌드에서는 동작 안 함) =====
    // Ctrl+Shift+C: 단서가 배치된 프롭 테두리 강조 + 비밀번호 정답 표시 (다시 누르면 끔)
    void ToggleClueCheat();

    UFUNCTION(Server, Reliable)
    void ServerRequestClueCheat();

    UFUNCTION(Client, Reliable)
    void ClientReceiveClueCheat(const TArray<APropBase*>& ClueProps, const TArray<int32>& Code);

    void UpdateClueCheat();
    void ClearClueCheatOutlines();

    void DestroyClueCheatBeams();

    // 치트 강조에 쓸 커스텀 뎁스 스텐실 값. M_OutlineRGB_PP: 1 초록, 2 파랑, 3 빨강, 5 금색(치트 전용)
    // 4는 BP_MyCharacter 메시가 쓰고 있어서 피한다.
    UPROPERTY(EditDefaultsOnly, Category = "Cheat")
    int32 ClueCheatStencil = 5;

    // 신호기 빛기둥: 단서 프롭 위치에서 하늘로 뻗는 기둥. 치트를 쓴 플레이어 화면에만 만든다(복제 안 함).
    UPROPERTY(EditDefaultsOnly, Category = "Cheat")
    TObjectPtr<UStaticMesh> ClueBeaconMesh = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Cheat")
    TObjectPtr<UMaterialInterface> ClueBeaconMaterial = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Cheat")
    float ClueBeaconHeight = 20000.f;

    UPROPERTY(EditDefaultsOnly, Category = "Cheat")
    float ClueBeaconWidth = 60.f;

    bool bClueCheatOn = false;
    TArray<TWeakObjectPtr<APropBase>> ClueCheatProps;
    TArray<int32> ClueCheatCode;

    // ClueCheatProps와 같은 순서
    UPROPERTY(Transient)
    TArray<TObjectPtr<UStaticMeshComponent>> ClueCheatBeams;
};


