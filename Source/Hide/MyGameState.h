#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameStateBase.h"
#include "MyPlayerState.h"
#include "MyGameState.generated.h"

class ACluePickup;
class APropBase;
class APlayerController;

UENUM(BlueprintType)
enum class EGamePhase : uint8
{
    None UMETA(DisplayName = "None"),
    HideTime UMETA(DisplayName = "HideTime"),
    Phase1 UMETA(DisplayName = "Phase1"),
    ForcedSwap UMETA(DisplayName = "ForcedSwap"),
    Phase2 UMETA(DisplayName = "Phase2"),
    FeverTime UMETA(DisplayName = "FeverTime"),
    Ended UMETA(DisplayName = "Ended"),
};

// 게임 전체 타임라인의 한 구간(GameMode의 단계 시간을 그대로 담아 클라이언트에 보낸다)
USTRUCT(BlueprintType)
struct FPhaseTimelineEntry
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly)
    EGamePhase Phase = EGamePhase::None;

    UPROPERTY(BlueprintReadOnly)
    float DurationSeconds = 0.f;
};

USTRUCT(BlueprintType)
struct FRespawnPropInfo
{
    GENERATED_BODY()

public:
    UPROPERTY(BlueprintReadOnly)
    TSubclassOf<AActor> PropClass;

    UPROPERTY(BlueprintReadOnly)
    FTransform Transform;
};

// 게임이 왜 끝났는지(결과 화면에 이유를 보여 준다)
UENUM()
enum class EGameEndReason : uint8
{
    Unknown,
    AllRunnersOut,  // 러너 전멸
    TimeUp,         // 피버 타임까지 버팀
    CodeSolved,     // 탈출구 비밀번호 해제
    TeamLeft,       // 상대 팀이 모두 나감
};

USTRUCT()
struct FReplicatedGameResult
{
    GENERATED_BODY()

    UPROPERTY()
    EFinalRole WinningRole = EFinalRole::None;

    UPROPERTY()
    EGameEndReason Reason = EGameEndReason::Unknown;

    UPROPERTY()
    int32 Serial = 0;
};

UCLASS()
class HIDE_API AMyGameState : public AGameStateBase
{
    GENERATED_BODY()

public:
    AMyGameState();

    virtual void BeginPlay() override;

    UFUNCTION(BlueprintCallable)
    void RegisterDestroyedProp(AActor* DestroyedProp);

    // 로비 유령 체험: 부서진 물체 없이도 놓을 물체 후보를 직접 넣는다(서버)
    void AddRespawnCandidate_Server(TSubclassOf<AActor> PropClass, const FTransform& Transform);
    int32 GetServerRespawnCount() const { return RespawnList.Num(); }

    UFUNCTION(BlueprintCallable)
    const TArray<FRespawnPropInfo>& GetRespawnList() const { return VisibleRespawnList; }

    bool IsValidRespawnIndex(int32 Index) const;
    bool ConsumeRespawnEntry(int32 Index, FRespawnPropInfo& OutInfo);

    void RestoreRespawnEntry(const FRespawnPropInfo& Info);

    UFUNCTION(BlueprintCallable)
    bool RequestRefreshVisibleRespawnList();

    UFUNCTION(BlueprintCallable)
    bool CanRefreshVisibleRespawnList() const;

    UFUNCTION(BlueprintCallable)
    bool DoesPropHaveClue(const FName& PropId) const;

    UFUNCTION(BlueprintCallable)
    bool TrySpawnClueFromDestroyedProp(APropBase* DestroyedProp);

    UFUNCTION(BlueprintCallable)
    bool GetClueNumberByPropId(const FName& PropId, int32& OutClueNumber) const;

    UFUNCTION(BlueprintCallable)
    double GetRunnerCodeInputCooldownRemaining() const;

    UFUNCTION(BlueprintCallable)
    double GetCodeInputCooldownRemaining(EFinalRole FinalRole) const;

    // 비밀번호를 틀렸을 때 기다리는 시간 규칙(안내 문구용)
    // 러너: 단서 수에 따른 시간(0~1개 / 2개 / 3개)과 "틀린 횟수 x 러너 단계" 중 긴 쪽. 술래: "틀린 횟수 x 술래 단계".
    void GetCodePenaltyRules(double& OutRunnerOneClue, double& OutRunnerTwoClues, double& OutRunnerThreeClues,
        double& OutRunnerStep, double& OutSeekerStep) const
    {
        OutRunnerOneClue = RunnerCooldownWithOneClue;
        OutRunnerTwoClues = RunnerCooldownWithTwoClues;
        OutRunnerThreeClues = RunnerCooldownWithThreeClues;
        OutRunnerStep = RunnerFailureCooldownStep;
        OutSeekerStep = SeekerFailureCooldownStep;
    }

    UFUNCTION(BlueprintCallable)
    EGamePhase GetGamePhase() const { return CurrentGamePhase; }

    UFUNCTION(BlueprintCallable)
    double GetPhaseRemainingSeconds() const;

    UFUNCTION(BlueprintCallable)
    bool IsFeverTime() const { return CurrentGamePhase == EGamePhase::FeverTime; }

    void SetGamePhase_Server(EGamePhase NewPhase, double DurationSeconds);

    // 게임 전체 단계 순서와 각 시간(GameMode가 게임 시작 때 채운다). 타임라인 바가 읽는다.
    const TArray<FPhaseTimelineEntry>& GetPhaseTimeline() const { return PhaseTimeline; }
    void SetPhaseTimeline_Server(const TArray<FPhaseTimelineEntry>& InTimeline);

    // 한 팀이 모두 끊겨 재접속을 기다리는 중이면 그 팀(None이면 기다리는 중 아님)과 남은 시간
    EFinalRole GetReconnectWaitRole() const { return ReconnectWaitRole; }
    double GetReconnectWaitRemainingSeconds() const;
    void SetReconnectWait_Server(EFinalRole MissingRole, double DurationSeconds);

    bool SubmitPasswordCode(APlayerController* RequestPC, const TArray<int32>& InputCode, int32& OutCorrectCount, double& OutCooldownRemaining);

    UFUNCTION(BlueprintCallable)
    int32 CountRunnerTeamCollectedClues() const;

    UFUNCTION(BlueprintCallable, Category = "Team Status")
    void GetActiveTeamCounts(int32& OutSeekerCount, int32& OutRunnerCount) const;

    // 서버가 센 살아 있는 술래 / 러너 수(접속이 끊겨 재접속을 기다리는 사람, 멀어서 안 보이는 캐릭터 포함)
    void SetServerTeamCounts_Server(int32 Seekers, int32 Runners);

private:
    UPROPERTY(Replicated)
    int32 ServerSeekerCount = 0;

    UPROPERTY(Replicated)
    int32 ServerRunnerCount = 0;

    UPROPERTY(Replicated)
    bool bHasServerTeamCounts = false;

public:

    // 서버 전용(ClueNumbers는 클라이언트에 복제되지 않음).
    void BuildPositionedClueNumbers(const TArray<int32>& CollectedClueNumbers, TArray<int32>& OutPositionedClues) const;
    int32 GetPasswordCodeLength() const { return PasswordCodeLength; }
    void SetGameResult_Server(EFinalRole WinningRole, EGameEndReason Reason = EGameEndReason::Unknown);

    EGameEndReason GetGameEndReason() const { return GameResult.Reason; }

    // 치트(테스트용, 서버 전용): 단서가 배치된 프롭(아직 남아 있는 것)과 비밀번호 정답(자리 순서)
    void GetClueCheatInfo_Server(TArray<APropBase*>& OutClueProps, TArray<int32>& OutCode) const;

protected:
    // 파괴된 프롭 전체 목록은 서버 전용. 클라이언트에는 VisibleRespawnList와 개수만 보낸다.
    UPROPERTY()
    TArray<FRespawnPropInfo> RespawnList;

    UPROPERTY(Replicated)
    int32 RespawnCandidateCount = 0;

    void UpdateRespawnCandidateCount_Server();

    UPROPERTY(Replicated, BlueprintReadOnly)
    TArray<FRespawnPropInfo> VisibleRespawnList;

    // 서버 내부 인덱스(RespawnList 위치). 클라이언트에는 필요 없음.
    UPROPERTY()
    TArray<int32> VisibleRespawnIndices;

    // 정답 데이터는 서버 전용. 복제하면 클라이언트가 비밀번호를 그대로 읽을 수 있음.
    // 클라이언트 UI는 AMyPlayerState::PositionedClueNumbers(소유자 전용 복제)를 사용.
    UPROPERTY()
    TArray<FName> CluePropIds;

    UPROPERTY()
    TArray<int32> ClueNumbers;

    UPROPERTY(EditDefaultsOnly, Category = "Clue")
    int32 CluePropCount = 3;

    UPROPERTY(EditDefaultsOnly, Category = "Password")
    int32 PasswordCodeLength = 3;

    UPROPERTY(EditDefaultsOnly, Category = "Password")
    double RunnerCooldownWithOneClue = 30.0;

    UPROPERTY(EditDefaultsOnly, Category = "Password")
    double RunnerCooldownWithTwoClues = 20.0;

    UPROPERTY(EditDefaultsOnly, Category = "Password")
    double RunnerCooldownWithThreeClues = 10.0;

    UPROPERTY(EditDefaultsOnly, Category = "Password")
    double RunnerFailureCooldownStep = 10.0;

    UPROPERTY(EditDefaultsOnly, Category = "Password")
    double SeekerFailureCooldownStep = 10.0;

    UPROPERTY(Replicated)
    int32 RunnerCodeFailureCount = 0;

    UPROPERTY(Replicated)
    double RunnerCodeCooldownEndServerTime = 0.0;

    UPROPERTY(Replicated)
    int32 SeekerCodeFailureCount = 0;

    UPROPERTY(Replicated)
    double SeekerCodeCooldownEndServerTime = 0.0;

    UPROPERTY(Replicated, BlueprintReadOnly, Category = "Game Phase")
    EGamePhase CurrentGamePhase = EGamePhase::None;

    UPROPERTY(Replicated, BlueprintReadOnly, Category = "Game Phase")
    double PhaseEndServerTime = 0.0;

    UPROPERTY(Replicated, BlueprintReadOnly, Category = "Game Phase")
    TArray<FPhaseTimelineEntry> PhaseTimeline;

    UPROPERTY(Replicated)
    EFinalRole ReconnectWaitRole = EFinalRole::None;

    UPROPERTY(Replicated)
    double ReconnectWaitEndServerTime = 0.0;

    UPROPERTY(ReplicatedUsing = OnRep_GameResult)
    FReplicatedGameResult GameResult;

    UPROPERTY(EditDefaultsOnly, Category = "Respawn")
    int32 MaxVisibleRespawnProps = 3;

    void SelectRandomClueProps();
    UFUNCTION()
    void OnRep_GameResult();
    double GetRunnerClueBasedCooldown() const;
    double GetServerTimeSeconds() const;
    bool RefreshVisibleRespawnList();
    bool AppendVisibleRespawnEntry(int32 SourceIndex);

    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

    UPROPERTY(EditDefaultsOnly, Category = "Clue")
    TSubclassOf<ACluePickup> CluePickupClass = nullptr;
};

