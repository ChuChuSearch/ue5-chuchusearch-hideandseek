#include "WaitRoomGameMode.h"

#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerState.h"
#include "MyPlayerController.h"
#include "TimerManager.h"
#include "MyGameMode.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/GameInstance.h"
#include "GameFramework/Pawn.h"
#include "MyCharacter.h"
#include "GhostCharacter.h"
#include "MyGameState.h"
#include "PropBase.h"
#include "PropIconSet.h"

AWaitRoomGameMode::AWaitRoomGameMode()
{
    PlayerStateClass = AMyPlayerState::StaticClass();
    DefaultPawnClass = nullptr;
    bUseSeamlessTravel = true;
}

void AWaitRoomGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
    Super::InitGame(MapName, Options, ErrorMessage);
    InitializeLobbySettingsDefaults();
}

void AWaitRoomGameMode::PreLogin(const FString& Options, const FString& Address, const FUniqueNetIdRepl& UniqueId, FString& ErrorMessage)
{
    Super::PreLogin(Options, Address, UniqueId, ErrorMessage);
    if (!ErrorMessage.IsEmpty())
    {
        return;
    }

    const int32 MaxPlayers = GetMaxLobbyPlayers();
    if (MaxPlayers > 0 && GetNumPlayers() >= MaxPlayers)
    {
        ErrorMessage = TEXT("Server full");
        UE_LOG(LogTemp, Log, TEXT("Rejected lobby login from %s: lobby full (%d/%d)."), *Address, GetNumPlayers(), MaxPlayers);
    }
}

void AWaitRoomGameMode::PostLogin(APlayerController* NewPlayer)
{
    Super::PostLogin(NewPlayer);

    RegisterLobbyJoinOrder(NewPlayer ? NewPlayer->GetPlayerState<AMyPlayerState>() : nullptr);
    EnsureHost();

    // 참가자 목록("N/최대")과 게임 설정 창에 보여 줄 지금 설정을 알려 준다
    SendLobbyGameSettings(NewPlayer);
}

// ===== 방장 게임 설정 =====

ULobbySettingsSubsystem* AWaitRoomGameMode::GetSettingsSubsystem() const
{
    const UGameInstance* GI = GetGameInstance();
    return GI ? GI->GetSubsystem<ULobbySettingsSubsystem>() : nullptr;
}

void AWaitRoomGameMode::InitializeLobbySettingsDefaults()
{
    ULobbySettingsSubsystem* Sub = GetSettingsSubsystem();
    if (!Sub || Sub->IsInitialized())
    {
        return;
    }

    FLobbyGameSettings Defaults;
    Defaults.MaxPlayers = MaxLobbyPlayers;

    // 게임 맵에서 쓸 게임 모드(…?game=…_C)의 블루프린트 기본값에서 단계 시간을 읽는다
    if (UClass* GameClass = LoadGameModeClassFromTravelURL())
    {
        GameClass->GetDefaultObject<AMyGameMode>()->FillPhaseSettings(Defaults);
    }

    Sub->InitializeDefaults(Defaults);
}

UClass* AWaitRoomGameMode::LoadGameModeClassFromTravelURL() const
{
    const FString URL = BuildGameTravelURL();
    int32 OptionStart = INDEX_NONE;
    if (!URL.FindChar(TEXT('?'), OptionStart))
    {
        return nullptr;
    }

    const FString GameClassPath = UGameplayStatics::ParseOption(URL.Mid(OptionStart), TEXT("game"));
    return GameClassPath.IsEmpty() ? nullptr : LoadClass<AMyGameMode>(nullptr, *GameClassPath);
}

UClass* AWaitRoomGameMode::GetDefaultPawnClassForController_Implementation(AController* InController)
{
    if (LobbyPawnClass)
    {
        return LobbyPawnClass;
    }

    // 게임 맵과 같은 캐릭터로 로비 맵을 돌아다닌다(처음 한 번 찾아서 기억)
    if (!DefaultPawnClass)
    {
        if (UClass* GameClass = LoadGameModeClassFromTravelURL())
        {
            DefaultPawnClass = GameClass->GetDefaultObject<AMyGameMode>()->GetPlayerCharacterClass();
        }
    }

    return DefaultPawnClass;
}

void AWaitRoomGameMode::DestroyLobbyPawns()
{
    if (!GetWorld())
    {
        return;
    }

    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        APlayerController* PC = It->Get();
        APawn* Pawn = PC ? PC->GetPawn() : nullptr;
        if (Pawn)
        {
            PC->UnPossess();
            Pawn->Destroy();
        }
    }
}

// ===== 로비 연습 =====

void AWaitRoomGameMode::BeginPlay()
{
    Super::BeginPlay();

    // 경기를 마치고 돌아온 경우: 원래 방장이 다시 들어오면 방장을 돌려준다. 30초 안에 안 오면 지금 방장으로 굳힌다.
    if (const ULobbySettingsSubsystem* Sub = GetSettingsSubsystem())
    {
        PendingReturningHostId = Sub->RememberedHostId;
    }
    if (!PendingReturningHostId.IsEmpty())
    {
        GetWorldTimerManager().SetTimer(TH_ReturningHostWait, FTimerDelegate::CreateWeakLambda(this, [this]()
        {
            PendingReturningHostId.Reset();
            SaveCurrentHostId();
        }), 30.f, false);
    }

    // 유령 구멍 체험용 물체 후보를 미리 채우고, 놓아서 줄어들면 다시 채운다
    TopUpLobbyGhostPool();
    GetWorldTimerManager().SetTimer(TH_LobbyGhostPool, this, &AWaitRoomGameMode::TopUpLobbyGhostPool, 2.f, true);

    // 로비가 한동안 비어 있으면 게임 설정을 처음 값으로 되돌리고 유령이 놓은 물체를 치운다(다음 그룹이 깨끗한 상태로 시작)
    GetWorldTimerManager().SetTimer(TH_EmptyLobbyCheck, this, &AWaitRoomGameMode::CheckEmptyLobby, EmptyLobbyCheckInterval, true);
}

void AWaitRoomGameMode::CheckEmptyLobby()
{
    const int32 Players = GameState ? GameState->PlayerArray.Num() : 0;
    if (Players > 0)
    {
        EmptyLobbySeconds = 0.f;
        bSettingsResetWhileEmpty = false;
        return;
    }

    // 게임이 끝나 로비로 돌아올 때는 잠깐 아무도 없다가 다시 들어오므로, 바로 되돌리지 않고 조금 기다린다
    EmptyLobbySeconds += EmptyLobbyCheckInterval;
    if (bSettingsResetWhileEmpty || EmptyLobbySeconds < EmptyLobbyResetSeconds)
    {
        return;
    }
    bSettingsResetWhileEmpty = true;

    // 유령 체험으로 놓인 물체도 치운다(맵에 원래 있던 물체는 그대로)
    int32 Cleared = 0;
    for (const TWeakObjectPtr<AActor>& Placed : LobbyGhostPlacedProps)
    {
        if (AActor* Prop = Placed.Get())
        {
            Prop->Destroy();
            ++Cleared;
        }
    }
    LobbyGhostPlacedProps.Reset();
    if (Cleared > 0)
    {
        UE_LOG(LogTemp, Log, TEXT("Lobby empty: cleared %d ghost-placed props"), Cleared);
    }

    ULobbySettingsSubsystem* Sub = GetSettingsSubsystem();
    if (!Sub)
    {
        return;
    }
    const FLobbyGameSettings Defaults = FLobbySettingRules::Sanitize(Sub->GetDefaults());
    if (!(Defaults == Sub->GetSettings()))
    {
        Sub->SetSettings(Defaults);
        BroadcastLobbyGameSettings();
        UE_LOG(LogTemp, Log, TEXT("Lobby empty for %.0fs: game settings reset to defaults"), EmptyLobbySeconds);
    }
}

void AWaitRoomGameMode::TopUpLobbyGhostPool()
{
    AMyGameState* GS = GetGameState<AMyGameState>();
    if (!GS)
    {
        return;
    }

    if (!bLobbyGhostClassesLoaded)
    {
        bLobbyGhostClassesLoaded = true;
        // 사진(아이콘)이 있는 게임 물체만 쓴다. 사진 목록은 PropIconCommandlet이 만든 DA_PropIcons.
        if (const UPropIconSet* Icons = LoadObject<UPropIconSet>(nullptr, TEXT("/Game/Game/Data/DA_PropIcons.DA_PropIcons")))
        {
            for (const auto& Pair : Icons->Icons)
            {
                const FString Name = Pair.Key.GetAssetName();
                if (!Pair.Value || !Name.StartsWith(TEXT("BP_Prop_")) || Name.Contains(TEXT("Template")))
                {
                    continue;
                }
                if (UClass* Cls = Pair.Key.LoadSynchronous())
                {
                    LobbyGhostPropClasses.Add(Cls);
                }
            }
        }
        UE_LOG(LogTemp, Log, TEXT("Lobby ghost pool: %d prop classes"), LobbyGhostPropClasses.Num());
    }

    if (LobbyGhostPropClasses.Num() == 0)
    {
        return;
    }

    int32 Guard = 0;
    while (GS->GetServerRespawnCount() < LobbyGhostPoolSize && Guard++ < LobbyGhostPoolSize)
    {
        UClass* Cls = LobbyGhostPropClasses[FMath::RandRange(0, LobbyGhostPropClasses.Num() - 1)];
        GS->AddRespawnCandidate_Server(Cls, FTransform(FRotator::ZeroRotator, FVector::ZeroVector, FVector(LobbyGhostPropScale)));
    }
}

void AWaitRoomGameMode::NotifyLobbyGhostPlacedProp(AActor* Prop)
{
    if (!Prop)
    {
        return;
    }
    LobbyGhostPlacedProps.RemoveAll([](const TWeakObjectPtr<AActor>& P) { return !P.IsValid(); });
    LobbyGhostPlacedProps.Add(Prop);
    while (LobbyGhostPlacedProps.Num() > MaxLobbyGhostPlacedProps)
    {
        if (AActor* Oldest = LobbyGhostPlacedProps[0].Get())
        {
            Oldest->Destroy();
        }
        LobbyGhostPlacedProps.RemoveAt(0);
    }
}

void AWaitRoomGameMode::SetPlayerDefaults(APawn* PlayerPawn)
{
    Super::SetPlayerDefaults(PlayerPawn);
    ApplyPracticeRole(PlayerPawn);
}

void AWaitRoomGameMode::ApplyPracticeRole(APawn* Pawn)
{
    AMyCharacter* MC = Cast<AMyCharacter>(Pawn);
    const AMyPlayerState* PS = MC ? MC->GetPlayerState<AMyPlayerState>() : nullptr;
    if (!MC || !PS)
    {
        return;
    }

    const bool bSeeker = PS->GetPreference() == ERolePreference::SeekerWish;
    if (MC->IsSeeker() != bSeeker)
    {
        MC->SetIsSeeker_Server(bSeeker);
    }
}

void AWaitRoomGameMode::ScheduleLobbyPropRespawn(APropBase* DestroyedProp)
{
    if (!IsValid(DestroyedProp) || !GetWorld())
    {
        return;
    }

    // 유령 체험으로 놓은 물체는 원래 로비 물체가 아니므로 다시 만들지 않는다(목록에서만 뺀다)
    const int32 Removed = LobbyGhostPlacedProps.RemoveAll([DestroyedProp](const TWeakObjectPtr<AActor>& P) { return P.Get() == DestroyedProp; });
    if (Removed > 0)
    {
        return;
    }

    // 크기는 액터 또는 메시에 들어 있을 수 있으니 둘 다 기억해 둔다
    FVector MeshScale = FVector::ZeroVector;
    if (const UStaticMeshComponent* MeshComp = DestroyedProp->GetStaticMesh())
    {
        MeshScale = MeshComp->GetRelativeScale3D();
    }

    FTimerHandle Handle;
    GetWorldTimerManager().SetTimer(Handle,
        FTimerDelegate::CreateUObject(this, &AWaitRoomGameMode::TryRespawnLobbyProp,
            TSubclassOf<AActor>(DestroyedProp->GetClass()), DestroyedProp->GetActorTransform(), MeshScale),
        LobbyPropRespawnSeconds, false);
}

void AWaitRoomGameMode::TryRespawnLobbyProp(TSubclassOf<AActor> PropClass, FTransform Transform, FVector MeshScale)
{
    UWorld* World = GetWorld();
    if (!World || !PropClass)
    {
        return;
    }

    // 그 자리에 누가 서 있으면 끼이지 않게 조금 뒤 다시
    for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
    {
        const APawn* Pawn = It->Get() ? It->Get()->GetPawn() : nullptr;
        if (Pawn && FVector::Dist2D(Pawn->GetActorLocation(), Transform.GetLocation()) < 200.f)
        {
            FTimerHandle Handle;
            GetWorldTimerManager().SetTimer(Handle,
                FTimerDelegate::CreateUObject(this, &AWaitRoomGameMode::TryRespawnLobbyProp, PropClass, Transform, MeshScale),
                2.f, false);
            return;
        }
    }

    FActorSpawnParameters Params;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
    AActor* Spawned = World->SpawnActor<AActor>(PropClass, Transform, Params);   // 크기 포함 그대로
    if (APropBase* SpawnedProp = Cast<APropBase>(Spawned))
    {
        if (UStaticMeshComponent* MeshComp = SpawnedProp->GetStaticMesh())
        {
            if (!MeshScale.IsNearlyZero())
            {
                MeshComp->SetRelativeScale3D(MeshScale);
            }
        }
    }
}

void AWaitRoomGameMode::ToggleLobbyGhost(APlayerController* PC, const AActor* Hole)
{
    UWorld* World = GetWorld();
    APawn* OldPawn = PC ? PC->GetPawn() : nullptr;
    if (!World || !OldPawn || !Hole)
    {
        return;
    }

    AMyPlayerController* MPC = Cast<AMyPlayerController>(PC);
    const FVector HoleLoc = Hole->GetActorLocation();

    FActorSpawnParameters Params;
    Params.Owner = PC;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

    if (Cast<AGhostCharacter>(OldPawn))
    {
        // 유령 → 사람: 구멍 옆에 캐릭터를 새로 만든다
        UClass* CharClass = GetDefaultPawnClassForController(PC);
        if (!CharClass)
        {
            return;
        }
        const FVector Loc = HoleLoc + Hole->GetActorForwardVector() * 250.f + FVector(0.f, 0.f, 120.f);
        APawn* NewPawn = World->SpawnActor<APawn>(CharClass, Loc, FRotator(0.f, OldPawn->GetActorRotation().Yaw, 0.f), Params);
        if (!NewPawn)
        {
            return;
        }
        PC->Possess(NewPawn);
        OldPawn->Destroy();
        ApplyPracticeRole(NewPawn);
        if (MPC)
        {
            MPC->ClientEndLobbyGhost();
        }
        return;
    }

    AMyCharacter* MC = Cast<AMyCharacter>(OldPawn);
    if (!MC)
    {
        return;
    }

    // 사람 → 유령: 게임에서 쓰는 유령 캐릭터(BP_MyGameMode 설정)를 구멍 위에 만든다
    UClass* GhostClass = nullptr;
    if (UClass* GameModeClass = LoadGameModeClassFromTravelURL())
    {
        if (const AMyGameMode* GameModeCDO = Cast<AMyGameMode>(GameModeClass->GetDefaultObject()))
        {
            GhostClass = GameModeCDO->GetGhostCharacterClass();
        }
    }
    if (!GhostClass)
    {
        UE_LOG(LogTemp, Warning, TEXT("ToggleLobbyGhost: ghost class not found"));
        return;
    }

    if (MC->IsPossessing())
    {
        MC->ForceReleasePossessedProp_Server();
    }

    APawn* Ghost = World->SpawnActor<APawn>(GhostClass, HoleLoc + FVector(0.f, 0.f, 250.f), FRotator(0.f, MC->GetActorRotation().Yaw, 0.f), Params);
    if (!Ghost)
    {
        return;
    }
    PC->Possess(Ghost);
    MC->Destroy();
    if (MPC)
    {
        MPC->ClientFinalizeGhostTransition();
    }
}

FLobbyGameSettings AWaitRoomGameMode::GetLobbyGameSettings() const
{
    if (const ULobbySettingsSubsystem* Sub = GetSettingsSubsystem())
    {
        return Sub->GetSettings();
    }

    FLobbyGameSettings Fallback;
    Fallback.MaxPlayers = MaxLobbyPlayers;
    return Fallback;
}

int32 AWaitRoomGameMode::GetMaxLobbyPlayers() const
{
    return GetLobbyGameSettings().MaxPlayers;
}

void AWaitRoomGameMode::SendLobbyGameSettings(APlayerController* PC) const
{
    if (AMyPlayerController* MPC = Cast<AMyPlayerController>(PC))
    {
        MPC->ClientSetLobbyGameSettings(GetLobbyGameSettings());
    }
}

void AWaitRoomGameMode::BroadcastLobbyGameSettings()
{
    if (!GetWorld())
    {
        return;
    }

    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        SendLobbyGameSettings(It->Get());
    }
}

void AWaitRoomGameMode::HandleSetLobbyGameSettings(APlayerController* RequestPC, const FLobbyGameSettings& NewSettings, bool bResetToDefaults)
{
    ULobbySettingsSubsystem* Sub = GetSettingsSubsystem();
    const AMyPlayerState* RequestPS = RequestPC ? RequestPC->GetPlayerState<AMyPlayerState>() : nullptr;
    if (!HasAuthority() || !Sub || !RequestPS || !RequestPS->IsHost())
    {
        return;
    }

    FLobbyGameSettings Wanted = FLobbySettingRules::Sanitize(bResetToDefaults ? Sub->GetDefaults() : NewSettings);

    // 지금 들어와 있는 사람보다 최대 인원을 줄일 수는 없다
    const int32 CurrentPlayers = GameState ? GameState->PlayerArray.Num() : 0;
    if (Wanted.MaxPlayers < CurrentPlayers)
    {
        Wanted.MaxPlayers = FLobbySettingRules::SnapToOption(ELobbySettingField::MaxPlayers, CurrentPlayers);
        if (Wanted.MaxPlayers < CurrentPlayers)
        {
            Wanted.MaxPlayers = Sub->GetSettings().MaxPlayers;
        }
    }

    if (Wanted == Sub->GetSettings())
    {
        // 바뀐 게 없어도(예: 인원 때문에 막힘) 화면을 맞추도록 다시 보낸다
        SendLobbyGameSettings(RequestPC);
        return;
    }

    Sub->SetSettings(Wanted);
    BroadcastLobbyGameSettings();

    // 조건이 바뀌었으니 준비를 모두 푼다
    if (GameState)
    {
        for (APlayerState* PS : GameState->PlayerArray)
        {
            if (AMyPlayerState* MPS = Cast<AMyPlayerState>(PS))
            {
                MPS->ResetReady_Server();
            }
        }
    }

    // 연달아 바꾸는 동안에는 미루다가 마지막에 한 번만 알린다
    GetWorldTimerManager().SetTimer(TH_SettingsChangedNotice, this, &AWaitRoomGameMode::AnnounceSettingsChanged, 1.5f, false);
}

void AWaitRoomGameMode::AnnounceSettingsChanged()
{
    const FLobbyGameSettings S = GetLobbyGameSettings();
    BroadcastLobbyChat(FString(), FString::Printf(TEXT("방장이 게임 설정을 바꿨어요 (최대 %d명 · 전체 %s) 준비를 다시 해 주세요"),
        S.MaxPlayers, *FLobbySettingRules::FormatTime(S.GetTotalSeconds())), true);
}

void AWaitRoomGameMode::Logout(AController* Exiting)
{
    const AMyPlayerState* ExitingPlayerState = Exiting
        ? Exiting->GetPlayerState<AMyPlayerState>()
        : nullptr;

    const bool bWasHost = ExitingPlayerState && ExitingPlayerState->IsHost();
    const FString ExitingName = ExitingPlayerState ? ExitingPlayerState->GetNickname() : FString();

    LastChatTime.Remove(Cast<APlayerController>(Exiting));

    Super::Logout(Exiting);

    EnsureHost(ExitingPlayerState);

    if (!ExitingName.IsEmpty())
    {
        BroadcastLobbyChat(FString(), FString::Printf(TEXT("%s님이 나갔어요"), *ExitingName), true);
    }

    // 방장이 나가서 다른 사람이 방장이 됐으면 알려 준다
    if (bWasHost && GameState)
    {
        for (APlayerState* PS : GameState->PlayerArray)
        {
            const AMyPlayerState* MPS = Cast<AMyPlayerState>(PS);
            if (MPS && MPS != ExitingPlayerState && MPS->IsHost() && !MPS->GetNickname().IsEmpty())
            {
                BroadcastLobbyChat(FString(), FString::Printf(TEXT("%s님이 새 방장이 됐어요"), *MPS->GetNickname()), true);
                break;
            }
        }
    }
}

void AWaitRoomGameMode::NotifyNicknameSet(AMyPlayerState* PS)
{
    if (!HasAuthority() || !PS || AnnouncedPlayers.Contains(PS))
    {
        return;
    }

    FTimerHandle& Handle = JoinAnnounceTimers.FindOrAdd(PS);
    FTimerDelegate Delegate = FTimerDelegate::CreateUObject(this, &AWaitRoomGameMode::AnnounceJoin, TWeakObjectPtr<AMyPlayerState>(PS));
    GetWorldTimerManager().SetTimer(Handle, Delegate, 1.5f, false);
}

void AWaitRoomGameMode::AnnounceJoin(TWeakObjectPtr<AMyPlayerState> PS)
{
    JoinAnnounceTimers.Remove(PS);
    if (!PS.IsValid() || AnnouncedPlayers.Contains(PS) || PS->GetNickname().IsEmpty())
    {
        return;
    }

    AnnouncedPlayers.Add(PS);
    BroadcastLobbyChat(FString(), FString::Printf(TEXT("%s님이 들어왔어요"), *PS->GetNickname()), true);
}

void AWaitRoomGameMode::HandleLobbyChat(APlayerController* SenderPC, const FString& RawMessage)
{
    if (!HasAuthority() || !SenderPC)
    {
        return;
    }

    // 도배 방지
    const double Now = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;
    if (const double* Last = LastChatTime.Find(SenderPC))
    {
        if (Now - *Last < ChatMinIntervalSeconds)
        {
            return;
        }
    }

    // 제어 문자(개행 등) 제거, 앞뒤 공백 정리, 길이 제한
    FString Message;
    Message.Reserve(RawMessage.Len());
    for (const TCHAR Ch : RawMessage)
    {
        if (!FChar::IsControl(Ch))
        {
            Message.AppendChar(Ch);
        }
    }
    Message.TrimStartAndEndInline();
    Message = Message.Left(MaxChatLength);
    if (Message.IsEmpty())
    {
        return;
    }

    LastChatTime.Add(SenderPC, Now);

    const AMyPlayerState* PS = SenderPC->GetPlayerState<AMyPlayerState>();
    FString SenderName = PS ? PS->GetNickname() : FString();
    if (SenderName.IsEmpty())
    {
        SenderName = TEXT("이름 없음");
    }

    BroadcastLobbyChat(SenderName, Message, false);
}

void AWaitRoomGameMode::BroadcastLobbyChat(const FString& SenderName, const FString& Message, bool bSystem)
{
    if (!HasAuthority() || !GetWorld())
    {
        return;
    }

    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        if (AMyPlayerController* PC = Cast<AMyPlayerController>(It->Get()))
        {
            PC->ClientReceiveLobbyChat(SenderName, Message, bSystem);
        }
    }
}

void AWaitRoomGameMode::HandleSeamlessTravelPlayer(AController*& C)
{
    Super::HandleSeamlessTravelPlayer(C);

    if (AMyPlayerController* PC = Cast<AMyPlayerController>(C))
    {
        RegisterLobbyJoinOrder(PC->GetPlayerState<AMyPlayerState>());
        PC->ClientEnterWaitRoomUI();
        SendLobbyGameSettings(PC);
    }

    EnsureHost();
}

void AWaitRoomGameMode::RegisterLobbyJoinOrder(AMyPlayerState* PlayerState)
{
    if (!HasAuthority() || !PlayerState)
    {
        return;
    }

    if (PlayerState->GetLobbyJoinOrder() <= 0)
    {
        PlayerState->SetLobbyJoinOrder_Server(NextLobbyJoinOrder++);
        return;
    }

    NextLobbyJoinOrder = FMath::Max(NextLobbyJoinOrder, PlayerState->GetLobbyJoinOrder() + 1);
}

void AWaitRoomGameMode::EnsureHost(const AMyPlayerState* ExcludedPlayerState)
{
    if (!HasAuthority() || !GameState) return;

    AMyPlayerState* CurrentHost = nullptr;
    TArray<AMyPlayerState*> AllPS;
    AllPS.Reserve(GameState->PlayerArray.Num());

    for (APlayerState* PS : GameState->PlayerArray)
    {
        AMyPlayerState* MPS = Cast<AMyPlayerState>(PS);
        if (!MPS || MPS == ExcludedPlayerState) continue;

        AllPS.Add(MPS);
        if (MPS->IsHost())
        {
            CurrentHost = MPS;
        }
    }

    if (AllPS.Num() == 0) return;

    // 원래 방장이 돌아왔으면 그 사람에게 방장을 준다(먼저 들어온 사람이 임시로 맡고 있었어도)
    if (!PendingReturningHostId.IsEmpty())
    {
        for (AMyPlayerState* MPS : AllPS)
        {
            if (MPS->GetUniqueId().IsValid() && MPS->GetUniqueId().ToString() == PendingReturningHostId)
            {
                CurrentHost = MPS;
                PendingReturningHostId.Reset();
                GetWorldTimerManager().ClearTimer(TH_ReturningHostWait);
                break;
            }
        }
    }

    AllPS.Sort([](const AMyPlayerState& A, const AMyPlayerState& B)
    {
        const int32 AOrder = A.GetLobbyJoinOrder() > 0 ? A.GetLobbyJoinOrder() : MAX_int32;
        const int32 BOrder = B.GetLobbyJoinOrder() > 0 ? B.GetLobbyJoinOrder() : MAX_int32;
        return AOrder < BOrder;
    });

    if (!CurrentHost)
    {
        CurrentHost = AllPS[0];
    }

    for (AMyPlayerState* MPS : AllPS)
    {
        MPS->SetHost_Server(MPS == CurrentHost);
    }

    SaveCurrentHostId();
}

void AWaitRoomGameMode::SaveCurrentHostId()
{
    // 원래 방장을 기다리는 동안에는 임시 방장으로 덮어쓰지 않는다
    if (!PendingReturningHostId.IsEmpty() || !GameState)
    {
        return;
    }

    ULobbySettingsSubsystem* Sub = GetSettingsSubsystem();
    if (!Sub)
    {
        return;
    }

    for (APlayerState* PS : GameState->PlayerArray)
    {
        const AMyPlayerState* MPS = Cast<AMyPlayerState>(PS);
        if (MPS && MPS->IsHost() && MPS->GetUniqueId().IsValid())
        {
            Sub->RememberedHostId = MPS->GetUniqueId().ToString();
            return;
        }
    }
}

bool AWaitRoomGameMode::PickSeekers(int32 Count, TArray<AMyPlayerState*>& OutSeekers) const
{
    OutSeekers.Reset();
    if (!GameState || Count <= 0) return false;

    // 술래 지망 → 상관없음 → 러너 지망 순으로, 같은 무리 안에서는 무작위로 채운다
    TArray<AMyPlayerState*> SeekerWish;
    TArray<AMyPlayerState*> Any;
    TArray<AMyPlayerState*> Others;

    for (APlayerState* PS : GameState->PlayerArray)
    {
        AMyPlayerState* MPS = Cast<AMyPlayerState>(PS);
        if (!MPS) continue;

        switch (MPS->GetPreference())
        {
        case ERolePreference::SeekerWish: SeekerWish.Add(MPS); break;
        case ERolePreference::Any:        Any.Add(MPS);        break;
        default:                          Others.Add(MPS);     break;
        }
    }

    auto TakeRandom = [&OutSeekers, Count](TArray<AMyPlayerState*>& Pool)
    {
        while (OutSeekers.Num() < Count && Pool.Num() > 0)
        {
            const int32 Idx = FMath::RandRange(0, Pool.Num() - 1);
            OutSeekers.Add(Pool[Idx]);
            Pool.RemoveAtSwap(Idx);
        }
    };

    TakeRandom(SeekerWish);
    TakeRandom(Any);
    TakeRandom(Others);

    return OutSeekers.Num() > 0;
}

FString AWaitRoomGameMode::BuildGameTravelURL() const
{
    if (!GameMapTravelURL.IsEmpty())
    {
        return GameMapTravelURL;
    }

    if (!GameMapAsset.IsNull())
    {
        // "/Game/Game/Levels/GameMap"
        return GameMapAsset.ToSoftObjectPath().GetLongPackageName();
    }

    return TEXT("/Game/Game/Levels/GameMap");
}

void AWaitRoomGameMode::StartGame(APlayerController* RequestPC)
{
    TryStartGame(RequestPC);
}

bool AWaitRoomGameMode::CheckStartConditions(APlayerController* RequestPC, FString* OutFailReason) const
{
    auto Fail = [OutFailReason](const TCHAR* Reason)
    {
        if (OutFailReason)
        {
            *OutFailReason = Reason;
        }
        return false;
    };

    if (!HasAuthority() || !IsValid(RequestPC) || !GameState) return false;

    AMyPlayerState* RequestPS = RequestPC->GetPlayerState<AMyPlayerState>();
    if (!RequestPS || !RequestPS->IsHost()) return Fail(TEXT("게임은 방장만 시작할 수 있어요"));

    const int32 PlayerCount = GameState->PlayerArray.Num();
    if (PlayerCount < 2)
    {
        return Fail(TEXT("2명 이상 모여야 시작할 수 있어요"));
    }

    const int32 MaxPlayers = GetMaxLobbyPlayers();
    if (MaxPlayers > 0 && PlayerCount > MaxPlayers) return false;

    // 방장을 뺀 모두가 준비해야 시작할 수 있다
    for (APlayerState* PS : GameState->PlayerArray)
    {
        const AMyPlayerState* MPS = Cast<AMyPlayerState>(PS);
        if (MPS && !MPS->IsHost() && !MPS->IsReady())
        {
            return Fail(TEXT("아직 출발 발판에 안 올라온 사람이 있어요"));
        }
    }

    return true;
}

bool AWaitRoomGameMode::TryStartGame(APlayerController* RequestPC, FString* OutFailReason)
{
    if (!CheckStartConditions(RequestPC, OutFailReason))
    {
        return false;
    }

    const int32 SeekerCount = FLobbySettingRules::ResolveSeekerCount(GetLobbyGameSettings(), GameState->PlayerArray.Num());
    TArray<AMyPlayerState*> SeekerPSs;
    if (!PickSeekers(SeekerCount, SeekerPSs)) return false;

    for (APlayerState* PS : GameState->PlayerArray)
    {
        AMyPlayerState* MPS = Cast<AMyPlayerState>(PS);
        if (!MPS) continue;

        const EFinalRole NewFinalRole = SeekerPSs.Contains(MPS)
            ? EFinalRole::Seeker
            : EFinalRole::Runner;

        MPS->SetFinalRole_Server(NewFinalRole);
    }

    const FString TravelURL = BuildGameTravelURL();
    if (!GetWorld()->ServerTravel(TravelURL, false))
    {
        // 이동 예약이 실패하면 방금 정한 역할을 되돌린다(로비에 최종 역할이 남지 않게)
        for (APlayerState* PS : GameState->PlayerArray)
        {
            if (AMyPlayerState* MPS = Cast<AMyPlayerState>(PS))
            {
                MPS->SetFinalRole_Server(EFinalRole::None);
            }
        }
        return false;
    }

    // 이동은 다음 틱부터 시작된다. 로비 캐릭터가 게임 맵으로 따라가지 않도록 지금 치운다
    // (게임 맵에서는 역할에 맞춰 새로 만든다).
    DestroyLobbyPawns();
    return true;
}

// ===== 탈출구 연습 =====

void AWaitRoomGameMode::RollPracticeEscapeCode()
{
    TArray<int32> Digits = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9 };
    PracticeEscapeCode.Reset();
    for (int32 i = 0; i < 3; ++i)
    {
        const int32 Pick = FMath::RandRange(0, Digits.Num() - 1);
        PracticeEscapeCode.Add(Digits[Pick]);
        Digits.RemoveAt(Pick);
    }
}

bool AWaitRoomGameMode::CheckPracticeEscapeCode(const TArray<int32>& InputCode, int32& OutCorrectCount, bool& bOutSuccess)
{
    OutCorrectCount = 0;
    bOutSuccess = false;

    // 게임과 같은 규칙: 서로 다른 숫자 3개
    if (InputCode.Num() != 3)
    {
        return false;
    }
    TSet<int32> Unique;
    for (const int32 Digit : InputCode)
    {
        if (Digit < 0 || Digit > 9 || Unique.Contains(Digit))
        {
            return false;
        }
        Unique.Add(Digit);
    }

    if (PracticeEscapeCode.Num() != 3)
    {
        RollPracticeEscapeCode();
    }

    for (int32 i = 0; i < 3; ++i)
    {
        if (InputCode[i] == PracticeEscapeCode[i])
        {
            ++OutCorrectCount;
        }
    }

    bOutSuccess = OutCorrectCount == 3;
    if (bOutSuccess)
    {
        // 연습이라 아무 일도 없다. 다음 연습을 위해 비밀번호만 바꾼다.
        RollPracticeEscapeCode();
    }
    return true;
}
