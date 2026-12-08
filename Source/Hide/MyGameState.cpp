#include "MyGameState.h"
#include "Net/UnrealNetwork.h"
#include "Kismet/GameplayStatics.h"
#include "CluePickup.h"
#include "MyGameMode.h"
#include "MyCharacter.h"
#include "MyPlayerController.h"
#include "MyPlayerState.h"
#include "PropBase.h"
#include "Components/StaticMeshComponent.h"

AMyGameState::AMyGameState()
{
    bReplicates = true;
}

void AMyGameState::BeginPlay()
{
    Super::BeginPlay();

    if (HasAuthority())
    {
        SelectRandomClueProps();
    }
}

void AMyGameState::SelectRandomClueProps()
{
    CluePropIds.Empty();
    ClueNumbers.Empty();

    TArray<AActor*> FoundProps;
    UGameplayStatics::GetAllActorsOfClass(GetWorld(), APropBase::StaticClass(), FoundProps);

    TArray<APropBase*> ValidProps;
    for (AActor* Actor : FoundProps)
    {
        if (APropBase* Prop = Cast<APropBase>(Actor))
        {
            if (Prop->ActorHasTag(TEXT("ClueCandidate")))
            {
                Prop->EnsurePropId_Server();
                ValidProps.Add(Prop);
            }
        }
    }

    UE_LOG(
        LogTemp,
        Log,
        TEXT("Clue selection: FoundProps=%d, TaggedCandidates=%d, RequestedCount=%d, CluePickupClass=%s"),
        FoundProps.Num(),
        ValidProps.Num(),
        CluePropCount,
        *GetNameSafe(CluePickupClass.Get()));

    if (ValidProps.Num() <= 0)
    {
        UE_LOG(LogTemp, Warning, TEXT("Clue selection failed: no APropBase actor has the ClueCandidate actor tag."));
        return;
    }

    const int32 PickCount = FMath::Min(CluePropCount, ValidProps.Num());
    TArray<int32> AvailableClueNumbers;
    for (int32 Number = 0; Number <= 9; ++Number)
    {
        AvailableClueNumbers.Add(Number);
    }

    for (int32 i = 0; i < PickCount; ++i)
    {
        const int32 PropRandomIndex = FMath::RandRange(0, ValidProps.Num() - 1);
        APropBase* PickedProp = ValidProps[PropRandomIndex];
        ValidProps.RemoveAt(PropRandomIndex);

        if (PickedProp && AvailableClueNumbers.Num() > 0)
        {
            const int32 NumberRandomIndex = FMath::RandRange(0, AvailableClueNumbers.Num() - 1);
            const int32 PickedClueNumber = AvailableClueNumbers[NumberRandomIndex];
            AvailableClueNumbers.RemoveAt(NumberRandomIndex);

            CluePropIds.Add(PickedProp->GetPropId());
            ClueNumbers.Add(PickedClueNumber);

            UE_LOG(
                LogTemp,
                Log,
                TEXT("Clue assigned: Prop=%s, PropId=%s, ClueNumber=%d"),
                *GetNameSafe(PickedProp),
                *PickedProp->GetPropId().ToString(),
                PickedClueNumber);
        }
    }

    ForceNetUpdate();
}

void AMyGameState::GetClueCheatInfo_Server(TArray<APropBase*>& OutClueProps, TArray<int32>& OutCode) const
{
    OutClueProps.Reset();
    OutCode.Reset();

    if (!HasAuthority())
    {
        return;
    }

    // 정답은 ClueNumbers 순서 그대로(SubmitPasswordCode가 자리별로 비교)
    const int32 CodeLength = FMath::Min(PasswordCodeLength, ClueNumbers.Num());
    for (int32 Index = 0; Index < CodeLength; ++Index)
    {
        OutCode.Add(ClueNumbers[Index]);
    }

    // 이미 부서진 프롭은 월드에 없으므로 빠진다
    TArray<AActor*> FoundProps;
    UGameplayStatics::GetAllActorsOfClass(GetWorld(), APropBase::StaticClass(), FoundProps);
    for (AActor* Actor : FoundProps)
    {
        APropBase* Prop = Cast<APropBase>(Actor);
        if (IsValid(Prop) && CluePropIds.Contains(Prop->GetPropId()))
        {
            OutClueProps.Add(Prop);
        }
    }
}

bool AMyGameState::DoesPropHaveClue(const FName& PropId) const
{
    return CluePropIds.Contains(PropId);
}

void AMyGameState::AddRespawnCandidate_Server(TSubclassOf<AActor> PropClass, const FTransform& Transform)
{
    if (!HasAuthority() || !PropClass) return;

    FRespawnPropInfo Info;
    Info.PropClass = PropClass;
    Info.Transform = Transform;
    RespawnList.Add(Info);
    UpdateRespawnCandidateCount_Server();

    if (VisibleRespawnList.Num() < MaxVisibleRespawnProps)
    {
        AppendVisibleRespawnEntry(RespawnList.Num() - 1);
    }

    ForceNetUpdate();
}

void AMyGameState::RegisterDestroyedProp(AActor* DestroyedProp)
{
    if (!HasAuthority() || !IsValid(DestroyedProp)) return;

    FRespawnPropInfo Info;
    Info.PropClass = DestroyedProp->GetClass();
    Info.Transform = DestroyedProp->GetActorTransform();
    if (const APropBase* DestroyedPropBase = Cast<APropBase>(DestroyedProp))
    {
        if (const UStaticMeshComponent* MeshComp = DestroyedPropBase->GetStaticMesh())
        {
            Info.Transform.SetScale3D(MeshComp->GetComponentScale());
        }
    }

    RespawnList.Add(Info);
    UpdateRespawnCandidateCount_Server();

    if (VisibleRespawnList.Num() < MaxVisibleRespawnProps)
    {
        AppendVisibleRespawnEntry(RespawnList.Num() - 1);
    }

    ForceNetUpdate();

}

bool AMyGameState::IsValidRespawnIndex(int32 Index) const
{
    return VisibleRespawnList.IsValidIndex(Index) && VisibleRespawnList[Index].PropClass != nullptr;
}

bool AMyGameState::ConsumeRespawnEntry(int32 Index, FRespawnPropInfo& OutInfo)
{
    if (!HasAuthority()) return false;
    if (!VisibleRespawnIndices.IsValidIndex(Index)) return false;

    const int32 SourceIndex = VisibleRespawnIndices[Index];
    if (!RespawnList.IsValidIndex(SourceIndex)) return false;
    if (!RespawnList[SourceIndex].PropClass) return false;

    OutInfo = RespawnList[SourceIndex];
    RespawnList.RemoveAt(SourceIndex);
    UpdateRespawnCandidateCount_Server();
    RefreshVisibleRespawnList();
    ForceNetUpdate();
    return true;
}

void AMyGameState::RestoreRespawnEntry(const FRespawnPropInfo& Info)
{
    if (!HasAuthority()) return;
    if (!Info.PropClass) return;

    RespawnList.Add(Info);
    UpdateRespawnCandidateCount_Server();
    RefreshVisibleRespawnList();
    ForceNetUpdate();
}

bool AMyGameState::RequestRefreshVisibleRespawnList()
{
    if (!HasAuthority())
    {
        return false;
    }

    if (!CanRefreshVisibleRespawnList())
    {
        return false;
    }

    const bool bRefreshed = RefreshVisibleRespawnList();
    if (bRefreshed)
    {
        ForceNetUpdate();
    }

    return bRefreshed;
}

bool AMyGameState::CanRefreshVisibleRespawnList() const
{
    // 클라이언트는 RespawnList를 받지 않으므로 서버가 복제해 준 개수를 사용한다.
    if (!HasAuthority())
    {
        return RespawnCandidateCount > MaxVisibleRespawnProps;
    }

    int32 ValidRespawnCount = 0;
    for (const FRespawnPropInfo& Info : RespawnList)
    {
        if (Info.PropClass)
        {
            ++ValidRespawnCount;
        }
    }

    return ValidRespawnCount > MaxVisibleRespawnProps;
}

void AMyGameState::UpdateRespawnCandidateCount_Server()
{
    if (!HasAuthority())
    {
        return;
    }

    int32 ValidRespawnCount = 0;
    for (const FRespawnPropInfo& Info : RespawnList)
    {
        if (Info.PropClass)
        {
            ++ValidRespawnCount;
        }
    }

    RespawnCandidateCount = ValidRespawnCount;
}

void AMyGameState::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);
    DOREPLIFETIME(AMyGameState, RespawnCandidateCount);
    DOREPLIFETIME(AMyGameState, ServerSeekerCount);
    DOREPLIFETIME(AMyGameState, ServerRunnerCount);
    DOREPLIFETIME(AMyGameState, bHasServerTeamCounts);
    DOREPLIFETIME(AMyGameState, VisibleRespawnList);
    DOREPLIFETIME(AMyGameState, RunnerCodeFailureCount);
    DOREPLIFETIME(AMyGameState, RunnerCodeCooldownEndServerTime);
    DOREPLIFETIME(AMyGameState, SeekerCodeFailureCount);
    DOREPLIFETIME(AMyGameState, SeekerCodeCooldownEndServerTime);
    DOREPLIFETIME(AMyGameState, CurrentGamePhase);
    DOREPLIFETIME(AMyGameState, PhaseEndServerTime);
    DOREPLIFETIME(AMyGameState, PhaseTimeline);
    DOREPLIFETIME(AMyGameState, ReconnectWaitRole);
    DOREPLIFETIME(AMyGameState, ReconnectWaitEndServerTime);
    DOREPLIFETIME(AMyGameState, GameResult);
}

void AMyGameState::BuildPositionedClueNumbers(
    const TArray<int32>& CollectedClueNumbers,
    TArray<int32>& OutPositionedClues) const
{
    OutPositionedClues.Init(INDEX_NONE, PasswordCodeLength);

    const int32 CodeLength = FMath::Min(PasswordCodeLength, ClueNumbers.Num());
    for (int32 Index = 0; Index < CodeLength; ++Index)
    {
        if (CollectedClueNumbers.Contains(ClueNumbers[Index]))
        {
            OutPositionedClues[Index] = ClueNumbers[Index];
        }
    }
}

void AMyGameState::SetGameResult_Server(EFinalRole WinningRole, EGameEndReason Reason)
{
    if (!HasAuthority())
    {
        return;
    }

    GameResult.WinningRole = WinningRole;
    GameResult.Reason = Reason;
    ++GameResult.Serial;
    ForceNetUpdate();
}

void AMyGameState::OnRep_GameResult()
{
    if (GameResult.Serial <= 0 || GameResult.WinningRole == EFinalRole::None || !GetWorld())
    {
        return;
    }

    if (AMyPlayerController* PC = Cast<AMyPlayerController>(GetWorld()->GetFirstPlayerController()))
    {
        PC->ShowGameResultLocal(GameResult.WinningRole);
    }
}

bool AMyGameState::AppendVisibleRespawnEntry(int32 SourceIndex)
{
    if (!RespawnList.IsValidIndex(SourceIndex))
    {
        return false;
    }

    if (!RespawnList[SourceIndex].PropClass)
    {
        return false;
    }

    if (VisibleRespawnIndices.Contains(SourceIndex))
    {
        return false;
    }

    VisibleRespawnIndices.Add(SourceIndex);
    VisibleRespawnList.Add(RespawnList[SourceIndex]);
    return true;
}

bool AMyGameState::RefreshVisibleRespawnList()
{
    if (!HasAuthority())
    {
        return false;
    }

    VisibleRespawnList.Empty();
    VisibleRespawnIndices.Empty();

    TArray<int32> CandidateIndices;
    CandidateIndices.Reserve(RespawnList.Num());

    for (int32 Index = 0; Index < RespawnList.Num(); ++Index)
    {
        if (RespawnList[Index].PropClass)
        {
            CandidateIndices.Add(Index);
        }
    }

    if (CandidateIndices.Num() <= 0)
    {
        return false;
    }

    const int32 PickCount = FMath::Min(MaxVisibleRespawnProps, CandidateIndices.Num());

    for (int32 i = 0; i < PickCount; ++i)
    {
        const int32 RandomPick = FMath::RandRange(0, CandidateIndices.Num() - 1);
        const int32 SourceIndex = CandidateIndices[RandomPick];
        CandidateIndices.RemoveAt(RandomPick);

        VisibleRespawnIndices.Add(SourceIndex);
        VisibleRespawnList.Add(RespawnList[SourceIndex]);
    }

    return VisibleRespawnList.Num() > 0;
}

bool AMyGameState::TrySpawnClueFromDestroyedProp(APropBase* DestroyedProp)
{
    if (!HasAuthority()) return false;
    if (!IsValid(DestroyedProp)) return false;
    if (!CluePickupClass)
    {
        UE_LOG(LogTemp, Error, TEXT("Clue spawn failed: CluePickupClass is not configured on %s."), *GetNameSafe(this));
        return false;
    }

    DestroyedProp->EnsurePropId_Server();
    const FName PropId = DestroyedProp->GetPropId();

    int32 ClueNumber = INDEX_NONE;
    if (!GetClueNumberByPropId(PropId, ClueNumber))
    {
        UE_LOG(
            LogTemp,
            Log,
            TEXT("Destroyed prop has no clue: Prop=%s, PropId=%s"),
            *GetNameSafe(DestroyedProp),
            *PropId.ToString());
        return false;
    }

    const FVector SpawnLoc = DestroyedProp->GetActorLocation() + FVector(0.f, 0.f, 80.f);
    const FRotator SpawnRot = FRotator::ZeroRotator;

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

    ACluePickup* Clue = GetWorld()->SpawnActor<ACluePickup>(
        CluePickupClass,
        SpawnLoc,
        SpawnRot,
        Params
    );

    if (!Clue)
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("Clue spawn failed: SourceProp=%s, PropId=%s, ClueNumber=%d"),
            *GetNameSafe(DestroyedProp),
            *PropId.ToString(),
            ClueNumber);
        return false;
    }

    Clue->SetClueNumber(ClueNumber);

    UE_LOG(
        LogTemp,
        Log,
        TEXT("Clue spawned: SourceProp=%s, PropId=%s, ClueNumber=%d"),
        *GetNameSafe(DestroyedProp),
        *PropId.ToString(),
        ClueNumber);

    return true;
}

bool AMyGameState::GetClueNumberByPropId(const FName& PropId, int32& OutClueNumber) const
{
    const int32 FoundIndex = CluePropIds.IndexOfByKey(PropId);
    if (FoundIndex == INDEX_NONE)
    {
        return false;
    }

    if (!ClueNumbers.IsValidIndex(FoundIndex))
    {
        return false;
    }

    OutClueNumber = ClueNumbers[FoundIndex];
    return true;
}

double AMyGameState::GetServerTimeSeconds() const
{
    return GetServerWorldTimeSeconds();
}

double AMyGameState::GetRunnerCodeInputCooldownRemaining() const
{
    return GetCodeInputCooldownRemaining(EFinalRole::Runner);
}

double AMyGameState::GetCodeInputCooldownRemaining(EFinalRole FinalRole) const
{
    if (FinalRole == EFinalRole::Runner)
    {
        return FMath::Max(0.0, RunnerCodeCooldownEndServerTime - GetServerTimeSeconds());
    }

    if (FinalRole == EFinalRole::Seeker)
    {
        return FMath::Max(0.0, SeekerCodeCooldownEndServerTime - GetServerTimeSeconds());
    }

    return 0.0;
}

double AMyGameState::GetPhaseRemainingSeconds() const
{
    return FMath::Max(0.0, PhaseEndServerTime - GetServerTimeSeconds());
}

void AMyGameState::SetGamePhase_Server(EGamePhase NewPhase, double DurationSeconds)
{
    if (!HasAuthority())
    {
        return;
    }

    CurrentGamePhase = NewPhase;
    PhaseEndServerTime = DurationSeconds > 0.0 ? GetServerTimeSeconds() + DurationSeconds : 0.0;
    ForceNetUpdate();
}

double AMyGameState::GetReconnectWaitRemainingSeconds() const
{
    if (ReconnectWaitRole == EFinalRole::None)
    {
        return 0.0;
    }
    return FMath::Max(0.0, ReconnectWaitEndServerTime - GetServerTimeSeconds());
}

void AMyGameState::SetReconnectWait_Server(EFinalRole MissingRole, double DurationSeconds)
{
    if (!HasAuthority())
    {
        return;
    }

    ReconnectWaitRole = MissingRole;
    ReconnectWaitEndServerTime = MissingRole != EFinalRole::None ? GetServerTimeSeconds() + DurationSeconds : 0.0;
    ForceNetUpdate();
}

void AMyGameState::SetPhaseTimeline_Server(const TArray<FPhaseTimelineEntry>& InTimeline)
{
    if (!HasAuthority())
    {
        return;
    }

    PhaseTimeline = InTimeline;
    ForceNetUpdate();
}

int32 AMyGameState::CountRunnerTeamCollectedClues() const
{
    TSet<int32> UniqueClues;

    for (APlayerState* PS : PlayerArray)
    {
        const AMyPlayerState* MPS = Cast<AMyPlayerState>(PS);
        if (!MPS || MPS->GetFinalRole() != EFinalRole::Runner)
        {
            continue;
        }

        for (const int32 ClueNumber : MPS->GetCollectedClueNumbers())
        {
            UniqueClues.Add(ClueNumber);
        }
    }

    return UniqueClues.Num();
}

void AMyGameState::GetActiveTeamCounts(int32& OutSeekerCount, int32& OutRunnerCount) const
{
    OutSeekerCount = 0;
    OutRunnerCount = 0;

    // 게임 맵에서는 서버가 센 값을 쓴다(클라이언트는 끊긴 사람·멀리 있는 캐릭터를 못 세서 서버 판정과 달라진다)
    if (bHasServerTeamCounts)
    {
        OutSeekerCount = ServerSeekerCount;
        OutRunnerCount = ServerRunnerCount;
        return;
    }

    for (APlayerState* PS : PlayerArray)
    {
        const AMyPlayerState* MPS = Cast<AMyPlayerState>(PS);
        if (!MPS)
        {
            continue;
        }

        const AMyCharacter* Character = Cast<AMyCharacter>(MPS->GetPawn());
        if (!Character || Character->IsEliminated())
        {
            continue;
        }

        if (MPS->GetFinalRole() == EFinalRole::Seeker)
        {
            ++OutSeekerCount;
        }
        else if (MPS->GetFinalRole() == EFinalRole::Runner)
        {
            ++OutRunnerCount;
        }
    }
}

void AMyGameState::SetServerTeamCounts_Server(int32 Seekers, int32 Runners)
{
    if (!HasAuthority())
    {
        return;
    }

    if (bHasServerTeamCounts && ServerSeekerCount == Seekers && ServerRunnerCount == Runners)
    {
        return;
    }

    ServerSeekerCount = Seekers;
    ServerRunnerCount = Runners;
    bHasServerTeamCounts = true;
    ForceNetUpdate();
}

double AMyGameState::GetRunnerClueBasedCooldown() const
{
    const int32 ClueCount = CountRunnerTeamCollectedClues();
    if (ClueCount >= 3)
    {
        return RunnerCooldownWithThreeClues;
    }

    if (ClueCount == 2)
    {
        return RunnerCooldownWithTwoClues;
    }

    return RunnerCooldownWithOneClue;
}

bool AMyGameState::SubmitPasswordCode(APlayerController* RequestPC, const TArray<int32>& InputCode, int32& OutCorrectCount, double& OutCooldownRemaining)
{
    OutCorrectCount = 0;
    OutCooldownRemaining = 0.0;

    if (!HasAuthority() || !RequestPC)
    {
        return false;
    }

    const AMyPlayerState* RequestPS = RequestPC->GetPlayerState<AMyPlayerState>();
    if (!RequestPS)
    {
        return false;
    }

    const EFinalRole RequestRole = RequestPS->GetFinalRole();
    if (RequestRole != EFinalRole::Runner && RequestRole != EFinalRole::Seeker)
    {
        return false;
    }

    OutCooldownRemaining = GetCodeInputCooldownRemaining(RequestRole);
    if (OutCooldownRemaining > 0.0)
    {
        return false;
    }

    TSet<int32> UniqueInputDigits;
    for (const int32 Digit : InputCode)
    {
        if (Digit < 0 || Digit > 9 || UniqueInputDigits.Contains(Digit))
        {
            return false;
        }

        UniqueInputDigits.Add(Digit);
    }

    if (InputCode.Num() != PasswordCodeLength)
    {
        return false;
    }

    const int32 CompareLength = FMath::Min3(PasswordCodeLength, InputCode.Num(), ClueNumbers.Num());
    for (int32 Index = 0; Index < CompareLength; ++Index)
    {
        if (InputCode[Index] == ClueNumbers[Index])
        {
            ++OutCorrectCount;
        }
    }

    const bool bSuccess = InputCode.Num() == PasswordCodeLength
        && ClueNumbers.Num() >= PasswordCodeLength
        && OutCorrectCount == PasswordCodeLength;

    if (bSuccess)
    {
        UE_LOG(LogTemp, Log, TEXT("Password victory: role=%d, correct=%d"), static_cast<int32>(RequestRole), OutCorrectCount);

        if (AMyPlayerState* SolverPS = RequestPC->GetPlayerState<AMyPlayerState>())
        {
            SolverPS->AddScore_Server(EScoreReason::PasswordSolved);
        }

        if (AMyGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AMyGameMode>() : nullptr)
        {
            GM->HandleCodeVictory(RequestRole);
        }

        return true;
    }

    if (RequestRole == EFinalRole::Runner)
    {
        ++RunnerCodeFailureCount;
        const double FailureCooldown = RunnerCodeFailureCount * RunnerFailureCooldownStep;
        const double Cooldown = FMath::Max(GetRunnerClueBasedCooldown(), FailureCooldown);
        RunnerCodeCooldownEndServerTime = GetServerTimeSeconds() + Cooldown;
        OutCooldownRemaining = Cooldown;
        ForceNetUpdate();
    }
    else if (RequestRole == EFinalRole::Seeker)
    {
        ++SeekerCodeFailureCount;
        const double Cooldown = SeekerCodeFailureCount * SeekerFailureCooldownStep;
        SeekerCodeCooldownEndServerTime = GetServerTimeSeconds() + Cooldown;
        OutCooldownRemaining = Cooldown;
        ForceNetUpdate();
    }

    return false;
}

