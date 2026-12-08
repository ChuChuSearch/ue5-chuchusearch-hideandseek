#include "GhostCharacter.h"
#include "GhostPlacementPreview.h"
#include "MyPlayerController.h"
#include "MyGameState.h"
#include "MyCharacter.h"
#include "PropBase.h"
#include "WaitRoomGameMode.h"

#include "Camera/CameraComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Kismet/GameplayStatics.h"
#include "Net/UnrealNetwork.h"

AGhostCharacter::AGhostCharacter()
{
    PrimaryActorTick.bCanEverTick = true;
    bReplicates = true;
    SetReplicateMovement(true);

    GetCharacterMovement()->SetMovementMode(MOVE_Flying);
    GetCharacterMovement()->GravityScale = 0.f;

    GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GetCapsuleComponent()->SetCollisionResponseToAllChannels(ECR_Ignore);

    bAlwaysRelevant = false;
    NetUpdateFrequency = 33.f;
    MinNetUpdateFrequency = 15.f;

    // 로우폴리 천 유령. 바닥이 캡슐 아래쪽, 앞이 +X(캐릭터 앞)인 메시다.
    GhostBody = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("GhostBody"));
    GhostBody->SetupAttachment(GetCapsuleComponent());
    GhostBody->SetCollisionEnabled(ECollisionEnabled::NoCollision);
    GhostBody->SetGenerateOverlapEvents(false);
    GhostBody->SetCanEverAffectNavigation(false);
    GhostBody->SetOwnerNoSee(true);
    GhostBody->SetCastShadow(false);
    // 맵의 카툰 효과(Material_CelShading)는 커스텀 뎁스를 쓰는 물체(게임 물체들)와 아닌 것을 다르게 칠한다.
    // 물체들처럼 커스텀 뎁스를 켜야 밝은 색 그대로 보인다(끄면 거의 까맣게 나온다). 스텐실 0이라 외곽선은 없다.
    GhostBody->SetRenderCustomDepth(true);
    GhostBody->SetCustomDepthStencilValue(0);
    GhostBody->SetRelativeLocation(FVector(0.f, 0.f, -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight() + BodyHoverHeight));
    // 생성자(엔진 시작 중 CDO 생성)에서 에셋을 불러오면 패키징한 클라이언트가 시작하자마자 죽어서 경로만 정해 둔다
    GhostBodyMesh = TSoftObjectPtr<UStaticMesh>(FSoftObjectPath(TEXT("/Game/Game/Characters/Ghost/SM_Ghost_Cloth.SM_Ghost_Cloth")));

    // 기본 마네킹은 쓰지 않는다
    GetMesh()->SetVisibility(false);
    GetMesh()->SetComponentTickEnabled(false);
    GetMesh()->VisibilityBasedAnimTickOption = EVisibilityBasedAnimTickOption::OnlyTickPoseWhenRendered;
}

void AGhostCharacter::BeginPlay()
{
    Super::BeginPlay();

    GetCharacterMovement()->SetMovementMode(MOVE_Flying);

    // 천 유령 메시는 화면이 있는 쪽에서만 불러온다(전용 서버는 그릴 일이 없다)
    if (GhostBody && !GhostBody->GetStaticMesh() && GetNetMode() != NM_DedicatedServer)
    {
        if (UStaticMesh* BodyMesh = GhostBodyMesh.LoadSynchronous())
        {
            GhostBody->SetStaticMesh(BodyMesh);
        }
    }

    // 블루프린트가 마네킹을 켜 두었어도 천 유령이 있으면 마네킹은 숨긴다
    if (GhostBody && GhostBody->GetStaticMesh())
    {
        GetMesh()->SetVisibility(false);
        GetMesh()->SetComponentTickEnabled(false);
    }

    // 여러 유령이 똑같이 둥실거리지 않게 시작 박자를 흩는다
    BobTime = FMath::FRandRange(0.f, 6.28f);

    RefreshLocalGhostVisibility();
}

void AGhostCharacter::Tick(float DeltaSeconds)
{
    Super::Tick(DeltaSeconds);

    RefreshLocalGhostVisibility();
    UpdateGhostBodyMotion(DeltaSeconds);

    if (IsLocallyControlled() && bPlacementMode)
    {
        UpdatePlacementRotation(DeltaSeconds);
        UpdatePlacementPreview();
    }
}

void AGhostCharacter::UpdateGhostBodyMotion(float DeltaSeconds)
{
    // 보이는 모습만 바꾸는 것이라 서버(전용)나 내 화면(1인칭이라 내 몸은 안 보임)에서는 하지 않는다
    if (!GhostBody || GetNetMode() == NM_DedicatedServer || IsLocallyControlled() || !GhostBody->IsVisible())
    {
        return;
    }

    BobTime += DeltaSeconds * BobSpeed;
    if (BobTime > 1000.f)
    {
        BobTime -= 2.f * PI * 100.f;
    }

    // 나는 방향으로 살짝 기울고, 멈추면 천천히 바로 선다
    const FVector Velocity = GetVelocity();
    const float ForwardSpeed = FVector::DotProduct(Velocity, GetActorForwardVector());
    const float MaxSpeed = FMath::Max(1.f, GetCharacterMovement()->GetMaxSpeed());
    const float TargetLean = FMath::Clamp(ForwardSpeed / MaxSpeed, -1.f, 1.f) * MoveLeanDegrees;
    CurrentLean = FMath::FInterpTo(CurrentLean, TargetLean, DeltaSeconds, 6.f);

    const float BaseZ = -GetCapsuleComponent()->GetUnscaledCapsuleHalfHeight() + BodyHoverHeight;
    const float Bob = FMath::Sin(BobTime) * BobHeight;
    const float Sway = FMath::Sin(BobTime * 0.5f) * 3.f;
    GhostBody->SetRelativeLocationAndRotation(
        FVector(0.f, 0.f, BaseZ + Bob),
        FRotator(-CurrentLean, 0.f, Sway));
}

void AGhostCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    DOREPLIFETIME(AGhostCharacter, bPlacementMode);
    DOREPLIFETIME(AGhostCharacter, PlacedCount);
    DOREPLIFETIME(AGhostCharacter, PlacementCooldownSeconds);
    DOREPLIFETIME(AGhostCharacter, LastPlacementServerWorldTime);
}

bool AGhostCharacter::IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const
{
    const APlayerController* ViewerPC = Cast<APlayerController>(RealViewer);
    if (!ViewerPC)
    {
        return false;
    }

    const APawn* ViewerPawn = ViewerPC->GetPawn();
    if (!ViewerPawn)
    {
        return false;
    }

    // 고스트인 플레이어에게만 고스트를 보여줌
    return ViewerPawn->IsA(AGhostCharacter::StaticClass());
}

void AGhostCharacter::TogglePlacementMode()
{
    if (!IsLocallyControlled()) return;

    bPlacementMode = !bPlacementMode;
    ApplyPlacementModeInput(bPlacementMode);

    if (!bPlacementMode)
    {
        DestroyPreview();
        SelectedRespawnIndex = INDEX_NONE;
        SelectedPropClass = nullptr;
        SelectedPreviewMesh = nullptr;
        SelectedPreviewScale = FVector::OneVector;
        return;
    }

    RebuildPreviewFromSelection();
}

void AGhostCharacter::CancelPlacementMode()
{
    if (!IsLocallyControlled())
    {
        return;
    }

    bPlacementMode = false;
    ApplyPlacementModeInput(false);
    ClearPlacementSelection();
}

void AGhostCharacter::ApplyPlacementModeInput(bool bEnable)
{
    AMyPlayerController* PC = Cast<AMyPlayerController>(GetController());
    if (!PC) return;

    PC->bShowMouseCursor = bEnable;
    PC->bEnableClickEvents = bEnable;
    PC->bEnableMouseOverEvents = bEnable;

    if (bEnable)
    {
        FInputModeGameAndUI Mode;
        Mode.SetHideCursorDuringCapture(false);
        Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        PC->SetInputMode(Mode);
    }
    else
    {
        if (PC->IsGhostUIOpen())
        {
            FInputModeGameAndUI Mode;
            Mode.SetHideCursorDuringCapture(false);
            Mode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
            PC->SetInputMode(Mode);
            PC->bShowMouseCursor = true;
            PC->bEnableClickEvents = true;
            PC->bEnableMouseOverEvents = true;
        }
        else
        {
            FInputModeGameOnly Mode;
            PC->SetInputMode(Mode);
            PC->bShowMouseCursor = false;
        }
    }
}

void AGhostCharacter::SetSelectedRespawnIndex(int32 InIndex)
{
    SelectedRespawnIndex = InIndex;

    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS || !GS->IsValidRespawnIndex(SelectedRespawnIndex))
    {
        SelectedRespawnIndex = INDEX_NONE;
        SelectedPropClass = nullptr;
        SelectedPreviewMesh = nullptr;
        SelectedPreviewScale = FVector::OneVector;
        DestroyPreview();
        return;
    }

    const FRespawnPropInfo& Info = GS->GetRespawnList()[SelectedRespawnIndex];
    SelectedPropClass = Info.PropClass;

    SelectedPreviewMesh = nullptr;
    SelectedPreviewScale = Info.Transform.GetScale3D();

    if (SelectedPropClass)
    {
        if (const APropBase* DefaultProp = Cast<APropBase>(SelectedPropClass->GetDefaultObject()))
        {
            if (DefaultProp->GetStaticMesh())
            {
                SelectedPreviewMesh = DefaultProp->GetStaticMesh()->GetStaticMesh();
            }
        }
    }

    RebuildPreviewFromSelection();
}

void AGhostCharacter::RebuildPreviewFromSelection()
{
    if (!IsLocallyControlled()) return;

    if (!bPlacementMode || !SelectedPropClass || !SelectedPreviewMesh)
    {
        DestroyPreview();
        return;
    }

    if (!PlacementPreviewActor && PlacementPreviewClass)
    {
        FActorSpawnParameters Params;
        Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
        PlacementPreviewActor = GetWorld()->SpawnActor<AGhostPlacementPreview>(
            PlacementPreviewClass,
            FVector::ZeroVector,
            FRotator::ZeroRotator,
            Params
        );
    }

    if (PlacementPreviewActor)
    {
        PlacementPreviewActor->SetPreviewMesh(SelectedPreviewMesh, SelectedPreviewScale);
        PlacementPreviewActor->SetActorHiddenInGame(false);
    }
}

void AGhostCharacter::DestroyPreview()
{
    if (PlacementPreviewActor)
    {
        PlacementPreviewActor->Destroy();
        PlacementPreviewActor = nullptr;
    }
}

bool AGhostCharacter::GetPlacementHit(FHitResult& OutHit) const
{
    const APlayerController* PC = Cast<APlayerController>(GetController());
    if (!PC) return false;

    return PC->GetHitResultUnderCursorByChannel(
        UEngineTypes::ConvertToTraceType(ECC_Visibility),
        true,
        OutHit
    );
}

bool AGhostCharacter::IsNearAnyLivePlayer(const FVector& Location, float Radius) const
{
    TArray<AActor*> Found;
    UGameplayStatics::GetAllActorsOfClass(GetWorld(), AMyCharacter::StaticClass(), Found);

    const float RadiusSq = Radius * Radius;
    for (AActor* Actor : Found)
    {
        const AMyCharacter* Char = Cast<AMyCharacter>(Actor);
        if (!Char) continue;
        if (Char->IsEliminated()) continue;

        if (FVector::DistSquared(Char->GetActorLocation(), Location) <= RadiusSq)
        {
            return true;
        }
    }

    return false;
}

bool AGhostCharacter::IsPlacementValid_Local(const FVector& Location, const FRotator& Rotation) const
{
    if (!SelectedPropClass || !SelectedPreviewMesh) return false;

    return IsPlacementSpotClear(SelectedPreviewMesh, SelectedPreviewScale, Location, Rotation);
}

bool AGhostCharacter::IsPlacementSpotClear(const UStaticMesh* PropMesh, const FVector& Scale, const FVector& Location, const FRotator& Rotation) const
{
    if (!PropMesh || !GetWorld()) return false;

    if (IsNearAnyLivePlayer(Location, PlayerBlockRadius))
    {
        return false;
    }

    FVector Extent = PropMesh->GetBounds().BoxExtent * Scale.GetAbs();
    Extent *= 0.95f;

    FCollisionShape Shape = FCollisionShape::MakeBox(Extent);

    FCollisionQueryParams Params(SCENE_QUERY_STAT(GhostPlacementOverlap), false);
    Params.AddIgnoredActor(this);

    const bool bOverlapStatic = GetWorld()->OverlapBlockingTestByChannel(
        Location,
        Rotation.Quaternion(),
        ECC_WorldStatic,
        Shape,
        Params
    );

    const bool bOverlapDynamic = GetWorld()->OverlapBlockingTestByChannel(
        Location,
        Rotation.Quaternion(),
        ECC_WorldDynamic,
        Shape,
        Params
    );

    if (bOverlapStatic || bOverlapDynamic)
    {
        return false;
    }

    return true;
}

void AGhostCharacter::UpdatePlacementRotation(float DeltaSeconds)
{
    const APlayerController* PC = Cast<APlayerController>(GetController());
    if (!PC)
    {
        return;
    }

    float Direction = 0.f;
    if (PC->IsInputKeyDown(EKeys::Q))
    {
        Direction -= 1.f;
    }
    if (PC->IsInputKeyDown(EKeys::E))
    {
        Direction += 1.f;
    }

    if (FMath::IsNearlyZero(Direction))
    {
        return;
    }

    PlacementYaw = FRotator::ClampAxis(PlacementYaw + Direction * PlacementRotationSpeedDegrees * DeltaSeconds);
}

void AGhostCharacter::UpdatePlacementPreview()
{
    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;

    if (!GS || SelectedRespawnIndex == INDEX_NONE || !GS->IsValidRespawnIndex(SelectedRespawnIndex))
    {
        ClearPlacementSelection();
        return;
    }

    // 다른 유령이 놓아 목록이 다시 섞이면 고른 칸의 물체가 바뀐다 → 선택을 풀어 다시 고르게 한다
    if (GS->GetRespawnList()[SelectedRespawnIndex].PropClass != SelectedPropClass)
    {
        ClearPlacementSelection();
        return;
    }

    if (!PlacementPreviewActor || !SelectedPropClass || !SelectedPreviewMesh)
    {
        return;
    }

    FHitResult Hit;
    if (!GetPlacementHit(Hit))
    {
        PlacementPreviewActor->SetActorHiddenInGame(true);
        return;
    }

    if (Hit.ImpactNormal.Z < 0.75f)
    {
        PlacementPreviewActor->SetActorHiddenInGame(true);
        return;
    }

    FVector PlaceLocation = Hit.Location;
    FRotator PlaceRotation = FRotator(0.f, PlacementYaw, 0.f);

    if (PreviewGridSnap > 0.f)
    {
        PlaceLocation.X = FMath::GridSnap(PlaceLocation.X, PreviewGridSnap);
        PlaceLocation.Y = FMath::GridSnap(PlaceLocation.Y, PreviewGridSnap);
    }

    const FVector BoxExtent = SelectedPreviewMesh->GetBounds().BoxExtent * SelectedPreviewScale.GetAbs();
    PlaceLocation.Z += BoxExtent.Z + GroundSnapOffset;

    const bool bValid = IsPlacementValid_Local(PlaceLocation, PlaceRotation);

    PlacementPreviewActor->SetActorHiddenInGame(false);
    PlacementPreviewActor->SetPreviewTransform(PlaceLocation, PlaceRotation);
    PlacementPreviewActor->SetPlacementValid(bValid);
}

float AGhostCharacter::GetPlacementCooldownRemaining() const
{
    const UWorld* World = GetWorld();
    if (!World) return 0.f;

    const AGameStateBase* GS = World->GetGameState();
    const float Now = GS ? GS->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
    const float Elapsed = Now - LastPlacementServerWorldTime;
    return FMath::Max(0.f, PlacementCooldownSeconds - Elapsed);
}

void AGhostCharacter::StartLocalCooldownPrediction()
{
    const UWorld* World = GetWorld();
    if (!World)
    {
        return;
    }

    const AGameStateBase* GS = World->GetGameState();
    LastPlacementServerWorldTime = GS ? GS->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
}

void AGhostCharacter::TryConfirmPlacement()
{
    if (!IsLocallyControlled()) return;
    if (!bPlacementMode) return;
    if (SelectedRespawnIndex == INDEX_NONE) return;
    if (GetPlacementCooldownRemaining() > 0.f) return;

    FHitResult Hit;
    if (!GetPlacementHit(Hit)) return;
    if (Hit.ImpactNormal.Z < 0.75f) return;

    FVector PlaceLocation = Hit.Location;
    FRotator PlaceRotation(0.f, PlacementYaw, 0.f);

    if (PreviewGridSnap > 0.f)
    {
        PlaceLocation.X = FMath::GridSnap(PlaceLocation.X, PreviewGridSnap);
        PlaceLocation.Y = FMath::GridSnap(PlaceLocation.Y, PreviewGridSnap);
    }

    if (SelectedPreviewMesh)
    {
        const FVector BoxExtent = SelectedPreviewMesh->GetBounds().BoxExtent * SelectedPreviewScale.GetAbs();
        PlaceLocation.Z += BoxExtent.Z + GroundSnapOffset;
    }

    if (!IsPlacementValid_Local(PlaceLocation, PlaceRotation))
    {
        return;
    }

    ServerRequestPlaceRespawnProp(SelectedRespawnIndex, SelectedPropClass, PlaceLocation, PlaceRotation);

    // 원격 클라이언트만 쿨타임을 미리 돌린다(방장은 위 호출이 서버에서 바로 처리돼 값이 이미 맞다).
    // 서버가 거부하면 ClientPlacementRejected에서 되돌린다.
    if (!HasAuthority())
    {
        PredictedPlacementPrevTime = LastPlacementServerWorldTime;
        StartLocalCooldownPrediction();
    }

    // 배치 시도 후 즉시 프리뷰 제거 + 선택 해제
    ClearPlacementSelection();
    bPlacementMode = false;
    ApplyPlacementModeInput(false);
}

void AGhostCharacter::ServerRequestPlaceRespawnProp_Implementation(int32 RespawnIndex, TSubclassOf<AActor> ExpectedPropClass, FVector_NetQuantize Location, FRotator Rotation)
{
    if (!HasAuthority()) return;

    if (!PlaceRespawnProp_Server(RespawnIndex, ExpectedPropClass, Location, Rotation))
    {
        // 놓지 못했으면 클라이언트가 미리 돌린 쿨타임을 되돌린다
        ClientPlacementRejected();
    }
}

bool AGhostCharacter::PlaceRespawnProp_Server(int32 RespawnIndex, TSubclassOf<AActor> ExpectedPropClass, const FVector& Location, const FRotator& Rotation)
{

    if (PlacementCooldownSeconds > 0.f)
    {
        const float Now = GetWorld()->GetTimeSeconds();
        if (Now - LastPlacementServerWorldTime < PlacementCooldownSeconds)
        {
            return false;
        }
    }

    if (MaxPlacedObjects > 0 && PlacedCount >= MaxPlacedObjects)
    {
        return false;
    }

    AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS || !GS->IsValidRespawnIndex(RespawnIndex))
    {
        return false;
    }

    // 그 사이 다른 유령이 놓아 목록이 다시 섞였으면, 고른 물체와 다른 물체가 놓이지 않게 거부한다
    if (GS->GetRespawnList()[RespawnIndex].PropClass != ExpectedPropClass)
    {
        return false;
    }

    if (GS->GetGamePhase() == EGamePhase::Ended)
    {
        return false;
    }

    // 클라이언트 값 검증: 비정상 좌표 거부, 회전은 Yaw만 허용
    if (Location.ContainsNaN() || Rotation.ContainsNaN())
    {
        return false;
    }

    const FRotator SafeRotation(0.f, FRotator::ClampAxis(Rotation.Yaw), 0.f);

    // 고스트 위치에서 너무 먼 곳(맵 밖 등)에는 배치 불가
    if (MaxPlacementDistance > 0.f
        && FVector::DistSquared(GetActorLocation(), Location) > FMath::Square(MaxPlacementDistance))
    {
        return false;
    }

    // 벽/오브젝트 겹침 + 근처 플레이어 검사를 서버에서도 동일하게 수행
    {
        const FRespawnPropInfo& Candidate = GS->GetRespawnList()[RespawnIndex];
        const UStaticMesh* CandidateMesh = nullptr;
        if (Candidate.PropClass)
        {
            if (const APropBase* DefaultProp = Cast<APropBase>(Candidate.PropClass->GetDefaultObject()))
            {
                if (DefaultProp->GetStaticMesh())
                {
                    CandidateMesh = DefaultProp->GetStaticMesh()->GetStaticMesh();
                }
            }
        }

        if (CandidateMesh)
        {
            if (!IsPlacementSpotClear(CandidateMesh, Candidate.Transform.GetScale3D(), Location, SafeRotation))
            {
                return false;
            }
        }
        else if (IsNearAnyLivePlayer(Location, PlayerBlockRadius))
        {
            return false;
        }
    }

    // 바닥 위인지 서버도 다시 체크. 후보를 꺼내기 전에 검사해야 실패해도 후보가 사라지지 않는다.
    // 놓을 위치는 물체 높이의 절반만큼 바닥 위라서, 큰 물체도 바닥에 닿도록 넉넉히 아래까지 본다.
    FHitResult GroundHit;
    const FVector TraceStart = Location + FVector(0.f, 0.f, 100.f);
    const FVector TraceEnd = Location - FVector(0.f, 0.f, 1000.f);

    FCollisionQueryParams TraceParams(SCENE_QUERY_STAT(GhostPlacementGroundTrace), false);
    TraceParams.AddIgnoredActor(this);

    const bool bGroundHit = GetWorld()->LineTraceSingleByChannel(
        GroundHit,
        TraceStart,
        TraceEnd,
        ECC_Visibility,
        TraceParams
    );

    if (!bGroundHit || GroundHit.ImpactNormal.Z < 0.75f)
    {
        return false;
    }

    FRespawnPropInfo Info;
    if (!GS->ConsumeRespawnEntry(RespawnIndex, Info))
    {
        return false;
    }

    if (!Info.PropClass)
    {
        return false;
    }

    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.Instigator = this;
    Params.SpawnCollisionHandlingOverride =
        ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButDontSpawnIfColliding;

    FTransform SpawnTransform(SafeRotation, Location, FVector::OneVector);

    AActor* Spawned = GetWorld()->SpawnActor<AActor>(
        Info.PropClass,
        SpawnTransform,
        Params
    );

    if (!Spawned)
    {
        GS->RestoreRespawnEntry(Info);
        return false;
    }

    if (APropBase* SpawnedProp = Cast<APropBase>(Spawned))
    {
        if (UStaticMeshComponent* MeshComp = SpawnedProp->GetStaticMesh())
        {
            MeshComp->SetWorldScale3D(Info.Transform.GetScale3D());
        }

        SpawnedProp->SetReplicates(true);
        SpawnedProp->SetReplicateMovement(true);

        // 술래가 이 물체를 쏘면 놓은 유령이 속임수 점수를 받는다
        SpawnedProp->SetPlacedByGhost_Server(GetPlayerState());

        // 로비 유령 체험: 놓은 물체가 너무 쌓이지 않게 대기실이 개수를 관리한다
        if (AWaitRoomGameMode* LobbyGM = GetWorld()->GetAuthGameMode<AWaitRoomGameMode>())
        {
            LobbyGM->NotifyLobbyGhostPlacedProp(SpawnedProp);
        }
    }
    else
    {
        Spawned->SetActorScale3D(Info.Transform.GetScale3D());
    }

    ++PlacedCount;
    LastPlacementServerWorldTime = GetWorld()->GetTimeSeconds();
    ForceNetUpdate();

    if (PlaceSound)
    {
        if (APlayerController* PC = Cast<APlayerController>(GetController()))
        {
            PC->ClientPlaySound(PlaceSound, PlaceSoundVolume);
        }
    }

    return true;
}


void AGhostCharacter::ClientPlacementRejected_Implementation()
{
    // 리슨 서버 방장은 미리 돌리지 않으므로 되돌릴 것도 없다
    if (!HasAuthority())
    {
        LastPlacementServerWorldTime = PredictedPlacementPrevTime;
    }
}

void AGhostCharacter::TryRefreshRespawnList()
{
    if (!IsLocallyControlled())
    {
        return;
    }

    if (GetPlacementCooldownRemaining() > 0.f)
    {
        return;
    }

    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS || !GS->CanRefreshVisibleRespawnList())
    {
        return;
    }

    ServerRequestRefreshRespawnList();
    StartLocalCooldownPrediction();
    CancelPlacementMode();
}

void AGhostCharacter::ServerRequestRefreshRespawnList_Implementation()
{
    if (!HasAuthority())
    {
        return;
    }

    const float Now = GetWorld()->GetTimeSeconds();
    if (PlacementCooldownSeconds > 0.f && Now - LastPlacementServerWorldTime < PlacementCooldownSeconds)
    {
        return;
    }

    AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS || !GS->RequestRefreshVisibleRespawnList())
    {
        return;
    }

    LastPlacementServerWorldTime = Now;
    ForceNetUpdate();
}

void AGhostCharacter::RefreshLocalGhostVisibility()
{
    if (GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    APlayerController* PC = GetWorld() ? GetWorld()->GetFirstPlayerController() : nullptr;
    if (!PC) return;

    APawn* LocalPawn = PC->GetPawn();
    const bool bLocalIsGhost = LocalPawn && LocalPawn->IsA(AGhostCharacter::StaticClass());

    // 유령은 유령인 사람 화면에만 보인다. 내 화면 기준이라 매 틱 다시 본다
    // (방장이 나중에 유령이 되면 먼저 생긴 다른 유령도 보여야 한다).
    // 액터 숨김(bHidden)은 서버에서 바꾸면 모두에게 복제되므로 쓰지 않고, 복제되지 않는 몸 컴포넌트만 켜고 끈다.
    if (GhostBody && GhostBody->IsVisible() != bLocalIsGhost)
    {
        GhostBody->SetVisibility(bLocalIsGhost);
    }
}   

void AGhostCharacter::ClearPlacementSelection()
{
    SelectedRespawnIndex = INDEX_NONE;
    SelectedPropClass = nullptr;
    SelectedPreviewMesh = nullptr;
    SelectedPreviewScale = FVector::OneVector;
    PlacementYaw = 0.f;

    DestroyPreview();
}
