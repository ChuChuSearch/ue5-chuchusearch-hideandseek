#include "MyCharacter.h"
#include "MyGameState.h"
#include "MyGameMode.h"
#include "WaitRoomGameMode.h"
#include "MyPlayerController.h"
#include "SeekerProjectile.h"
#include "MyPlayerState.h"
#include "Sound/SoundAttenuation.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetSystemLibrary.h"
#include "PropBase.h"
#include "HideCameraShakes.h"

#include "Components/AudioComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "GameFramework/Controller.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/ProjectileMovementComponent.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "EngineUtils.h"

AMyCharacter::AMyCharacter()
{
    PrimaryActorTick.bCanEverTick = false;
    bReplicates = true;

    if (UCharacterMovementComponent* Move = GetCharacterMovement())
    {
        Move->bEnablePhysicsInteraction = false;
    }
}

void AMyCharacter::SetupPlayerInputComponent(UInputComponent* PlayerInputComponent)
{
    Super::SetupPlayerInputComponent(PlayerInputComponent);
}

void AMyCharacter::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    DOREPLIFETIME(AMyCharacter, PossessedProp);
    DOREPLIFETIME(AMyCharacter, bLocked);
    DOREPLIFETIME(AMyCharacter, bForcedPossessLock);
    DOREPLIFETIME(AMyCharacter, bIsSeeker);
    DOREPLIFETIME(AMyCharacter, DestroyStartedServerTime);
    DOREPLIFETIME(AMyCharacter, bIsDestroying);
    DOREPLIFETIME(AMyCharacter, bDestroyOnCooldown);
    DOREPLIFETIME(AMyCharacter, bSeekerAttackOnCooldown);
    DOREPLIFETIME(AMyCharacter, bEliminated);
    DOREPLIFETIME(AMyCharacter, SeekerHitCount);
}

void AMyCharacter::RequestPossessProp(APropBase* Prop)
{
    if (bIsSeeker) return;
    if (!Prop) return;

    if (HasAuthority())
    {
        ServerTryPossess(Prop);
        return;
    }

    ServerTryPossessByPropId(Prop->GetPropId());
}


void AMyCharacter::RequestReleaseProp()
{
    ServerReleaseProp();
}

bool AMyCharacter::CanBeBaseForCharacter(APawn* Pawn) const
{
    if (PossessedProp)
    {
        return false;
    }

    return Super::CanBeBaseForCharacter(Pawn);
}

void AMyCharacter::ForceReleasePossessedProp_Server()
{
    if (!HasAuthority()) return;
    ReleasePossessedPropInternal(true);
}

void AMyCharacter::HandlePossessedPropDestroyed_Server(APropBase* DestroyedProp)
{
    if (!HasAuthority() || !DestroyedProp || PossessedProp != DestroyedProp)
    {
        return;
    }

    DestroyedProp->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);

    PossessedProp = nullptr;
    ApplyPossessionCollision(nullptr);
    bLocked = false;
    bForcedPossessLock = false;

    if (GetWorld())
    {
        GetWorldTimerManager().ClearTimer(TH_ForcedPossessLock);
    }

    DestroyedProp->SetPossessedNet(false);
    DestroyedProp->ReleaseClaim(this);
    DestroyedProp->ForceNetUpdate();

    OnRep_PossessedProp();
    OnRep_Locked();
    ForceNetUpdate();

    if (AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr)
    {
        if (GS->GetGamePhase() == EGamePhase::ForcedSwap)
        {
            if (AMyPlayerController* MPC = Cast<AMyPlayerController>(GetController()))
            {
                MPC->ClientSetForcedSwapWarning(false, 0.0);
            }
        }
    }
}

void AMyCharacter::ToggleLocked()
{
    ServerToggleLocked();
}

void AMyCharacter::RequestRotateLocked(float Dir)
{
    if (FMath::IsNearlyZero(Dir)) return;

    // 로컬 즉시 반영 (본인 화면용). 리슨 서버 방장은 아래 서버 처리가 바로 돌기 때문에 미리 돌리면 두 배로 돈다.
    if (IsLocallyControlled() && !HasAuthority() && PossessedProp && bLocked)
    {
        const float Dt = GetWorld() ? GetWorld()->GetDeltaSeconds() : 0.f;
        const float YawDelta = Dir * LockedRotateDegPerSec * Dt;
        AddActorWorldRotation(FRotator(0.f, YawDelta, 0.f));
    }

    // 서버 권위 반영
    ServerRotateLocked(Dir);
}

void AMyCharacter::RequestResetPropRotation()
{
    if (!PossessedProp) return;

    ServerResetPropRotation();
}

void AMyCharacter::ServerResetPropRotation_Implementation()
{
    if (!PossessedProp || bEliminated) return;
    if (PossessedProp->GetAttachParentActor() != this) return;

    const FRotator Current = PossessedProp->GetActorRotation();
    const FRotator Upright(0.f, Current.Yaw, 0.f);
    if (Upright.Equals(Current, 0.5f)) return;

    // 서버에서만 회전/높이를 바꾸고, 클라에는 기존 부착(Attachment) 복제로 전달된다.
    // 캡슐 크기는 건드리지 않는다(Q/E 회전과 동일하게 빙의 시점 크기 유지).
    PossessedProp->SetActorRotation(Upright, ETeleportType::TeleportPhysics);
    PossessedProp->SetActorLocation(PropWorldLocationForCharacter(PossessedProp));
    PossessedProp->ForceNetUpdate();
}


float AMyCharacter::GetCapsuleHalfHeight() const
{
    const UCapsuleComponent* Cap = GetCapsuleComponent();
    return Cap ? Cap->GetScaledCapsuleHalfHeight() : 0.f;
}

FVector AMyCharacter::PropWorldLocationForCharacter(APropBase* Prop) const
{
    if (!Prop) return GetActorLocation();

    const float CapsuleHalf = GetCapsuleHalfHeight();
    const float PropBottomOffset = Prop->GetBottomOffsetFromActorLocation();

    // 캐릭터 바닥 기준에 프롭 바닥이 맞도록 Z 오프셋 조정
    return GetActorLocation() + FVector(0.f, 0.f, PropBottomOffset - CapsuleHalf);
}

bool AMyCharacter::FindCharacterReleaseLocation(APropBase* Prop, FVector& OutLocation) const
{
    if (!Prop || !GetWorld()) return false;

    const UStaticMeshComponent* PropMesh = Prop->GetStaticMesh();
    const UCapsuleComponent* Capsule = GetCapsuleComponent();
    if (!PropMesh || !Capsule) return false;

    const FVector Forward = GetActorForwardVector();
    const FVector Right = GetActorRightVector();
    const FVector BoundsCenter = PropMesh->Bounds.Origin;
    const FVector PropExtent = PropMesh->Bounds.BoxExtent;
    const FVector ActorScale = GetActorScale3D().GetAbs();
    const float CapsuleRadius = OriginalCapsuleRadius > 0.f
        ? OriginalCapsuleRadius * FMath::Max(ActorScale.X, ActorScale.Y)
        : Capsule->GetScaledCapsuleRadius();

    const TArray<FVector> Directions = {
        Forward,
        (Forward + Right).GetSafeNormal(),
        (Forward - Right).GetSafeNormal(),
        Right,
        -Right,
        -Forward,
        (-Forward + Right).GetSafeNormal(),
        (-Forward - Right).GetSafeNormal()
    };

    for (const float ExtraDistance : { 0.f, 30.f, 60.f, 100.f })
    {
        FVector BestCandidate = FVector::ZeroVector;
        float BestDistanceSquared = MAX_flt;
        bool bFoundCandidate = false;

        for (const FVector& Direction : Directions)
        {
            const float PropRadiusInDirection = FMath::Abs(Direction.X) * PropExtent.X
                + FMath::Abs(Direction.Y) * PropExtent.Y;
            const float ReleaseDistance = PropRadiusInDirection
                + CapsuleRadius
                + ReleaseClearanceMargin
                + ExtraDistance;

            const FVector Candidate(
                BoundsCenter.X + Direction.X * ReleaseDistance,
                BoundsCenter.Y + Direction.Y * ReleaseDistance,
                GetActorLocation().Z);
            const FVector GroundedCandidate = ProjectCharacterReleaseLocationToGround(Prop, Candidate);
            if (IsCharacterReleaseLocationClear(Prop, GroundedCandidate))
            {
                const FVector CandidateDelta = GroundedCandidate - GetActorLocation();
                const float DistanceSquared = FMath::Square(CandidateDelta.X)
                    + FMath::Square(CandidateDelta.Y);
                if (!bFoundCandidate || DistanceSquared < BestDistanceSquared)
                {
                    BestCandidate = GroundedCandidate;
                    BestDistanceSquared = DistanceSquared;
                    bFoundCandidate = true;
                }
            }
        }

        if (bFoundCandidate)
        {
            OutLocation = BestCandidate;
            return true;
        }
    }

    return false;
}

FVector AMyCharacter::ProjectCharacterReleaseLocationToGround(APropBase* Prop, const FVector& Location) const
{
    if (!Prop || !GetWorld())
    {
        return Location;
    }

    const UStaticMeshComponent* PropMesh = Prop->GetStaticMesh();
    const float CapsuleHalf = OriginalCapsuleHalfHeight > 0.f
        ? OriginalCapsuleHalfHeight * GetActorScale3D().GetAbs().Z
        : GetCapsuleHalfHeight();
    const float PropTop = PropMesh
        ? PropMesh->Bounds.Origin.Z + PropMesh->Bounds.BoxExtent.Z
        : GetActorLocation().Z;
    const float TraceStartZ = FMath::Max(GetActorLocation().Z + CapsuleHalf + 100.f, PropTop + 100.f);
    const FVector TraceStart(Location.X, Location.Y, TraceStartZ);
    const FVector TraceEnd(Location.X, Location.Y, TraceStartZ - 3000.f);

    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(PropReleaseGroundTrace), false);
    Params.AddIgnoredActor(this);
    Params.AddIgnoredActor(Prop);

    const bool bHitGround = GetWorld()->LineTraceSingleByChannel(
        Hit,
        TraceStart,
        TraceEnd,
        ECC_Visibility,
        Params
    );

    if (!bHitGround)
    {
        return Location;
    }

    return FVector(Location.X, Location.Y, Hit.ImpactPoint.Z + CapsuleHalf + 2.f);
}

bool AMyCharacter::IsCharacterReleaseLocationClear(APropBase* Prop, const FVector& Location) const
{
    if (!Prop || !GetWorld())
    {
        return false;
    }

    const UStaticMeshComponent* PropMesh = Prop->GetStaticMesh();
    if (!PropMesh)
    {
        return false;
    }

    const UCapsuleComponent* Capsule = GetCapsuleComponent();
    if (!Capsule)
    {
        return false;
    }

    const FVector PropExtent = PropMesh->Bounds.BoxExtent;
    const FVector CharacterDelta = Location - PropMesh->Bounds.Origin;
    const float SeparationX = FMath::Max(FMath::Abs(CharacterDelta.X) - PropExtent.X, 0.f);
    const float SeparationY = FMath::Max(FMath::Abs(CharacterDelta.Y) - PropExtent.Y, 0.f);
    const FVector ActorScale = GetActorScale3D().GetAbs();
    const float CharacterRadius = OriginalCapsuleRadius > 0.f
        ? OriginalCapsuleRadius * FMath::Max(ActorScale.X, ActorScale.Y)
        : Capsule->GetScaledCapsuleRadius();
    const float CharacterHalfHeight = OriginalCapsuleHalfHeight > 0.f
        ? OriginalCapsuleHalfHeight * ActorScale.Z
        : Capsule->GetScaledCapsuleHalfHeight();
    const float RequiredClearance = CharacterRadius + ReleaseClearanceMargin * 0.5f;
    if (FMath::Square(SeparationX) + FMath::Square(SeparationY) < FMath::Square(RequiredClearance))
    {
        return false;
    }

    const FCollisionShape Shape = FCollisionShape::MakeCapsule(
        CharacterRadius * 0.95f,
        CharacterHalfHeight * 0.95f);
    FCollisionQueryParams Params(SCENE_QUERY_STAT(CharacterReleaseOverlap), false);
    Params.AddIgnoredActor(this);
    Params.AddIgnoredActor(Prop);

    FCollisionObjectQueryParams ObjectParams;
    ObjectParams.AddObjectTypesToQuery(ECC_WorldStatic);
    ObjectParams.AddObjectTypesToQuery(ECC_WorldDynamic);
    ObjectParams.AddObjectTypesToQuery(ECC_Pawn);

    return !GetWorld()->OverlapAnyTestByObjectType(
        Location,
        FQuat::Identity,
        ObjectParams,
        Shape,
        Params
    );
}

void AMyCharacter::ServerReleaseProp_Implementation()
{
    const bool bWasPossessing = PossessedProp != nullptr;
    ReleasePossessedPropInternal(false);

    // 실제로 해제됐을 때만(강제 빙의 잠금/빈 자리 없음으로 취소되면 소리 없음)
    if (bWasPossessing && !PossessedProp)
    {
        PlayOwnerSound_Server(ReleaseSound, PossessSoundVolume);
    }
}

void AMyCharacter::ReleasePossessedPropInternal(bool bIgnoreForcedPossessLock)
{
    if (bForcedPossessLock && !bIgnoreForcedPossessLock) return;
    if (!PossessedProp) return;

    APropBase* Old = PossessedProp;
    FVector CharacterReleaseLocation;
    if (!FindCharacterReleaseLocation(Old, CharacterReleaseLocation))
    {
        // 스스로 나올 때는 빈자리가 없으면 취소하지만, 강제 해제(강제 교체·탈락·연결 끊김 정리 등)는
        // 취소되면 물체 안에 그대로 남아 규칙을 피하게 되므로 물체 위로 꺼내서라도 끝낸다.
        if (!bIgnoreForcedPossessLock)
        {
            UE_LOG(LogTemp, Warning, TEXT("Release cancelled: no clear character location around %s"), *GetNameSafe(Old));
            return;
        }

        FVector Origin = Old->GetActorLocation();
        float PropTop = 50.f;
        if (const UStaticMeshComponent* PropMesh = Old->GetStaticMesh())
        {
            Origin = PropMesh->Bounds.Origin;
            PropTop = PropMesh->Bounds.BoxExtent.Z;
        }
        const float HalfHeight = OriginalCapsuleHalfHeight > 0.f
            ? OriginalCapsuleHalfHeight * GetActorScale3D().GetAbs().Z
            : (GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 90.f);
        CharacterReleaseLocation = Origin + FVector(0.f, 0.f, PropTop + HalfHeight + 5.f);
        UE_LOG(LogTemp, Warning, TEXT("Forced release: no clear spot around %s, placing character on top"), *GetNameSafe(Old));
    }

    const FVector PropLocation = Old->GetActorLocation();
    const FRotator PropRotation = Old->GetActorRotation();
    Old->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);

    PossessedProp = nullptr;
    ApplyPossessionCollision(nullptr);
    SetActorLocation(CharacterReleaseLocation, false, nullptr, ETeleportType::TeleportPhysics);
    bLocked = false;
    bForcedPossessLock = false;

    if (GetWorld())
    {
        GetWorldTimerManager().ClearTimer(TH_ForcedPossessLock);
    }

    if (Old)
    {
        Old->FinalizeReleaseTransform(PropLocation, PropRotation);
        Old->MulticastFinalizeReleaseTransform(PropLocation, PropRotation);
        Old->SetPossessedNet(false);
        Old->ReleaseClaim(this);
        // 공중(점프 중 등)에서 해제했으면 바닥까지 떨어뜨린다.
        Old->StartDropToGround_Server();
        Old->ForceNetUpdate();
    }

    OnRep_PossessedProp();
    OnRep_Locked();
    ForceNetUpdate();

    if (AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr)
    {
        if (GS->GetGamePhase() == EGamePhase::ForcedSwap)
        {
            if (AMyPlayerController* MPC = Cast<AMyPlayerController>(GetController()))
            {
                MPC->ClientSetForcedSwapWarning(false, 0.0);
            }
        }
    }
}

void AMyCharacter::BeginPlay()
{
    Super::BeginPlay();

    bInLobbyMap = UGameplayStatics::GetCurrentLevelName(this, true) == TEXT("WaitRoomMap");

    // 숨는 시간 술래 이동 고정(서버 판단이 기준, 조종하는 클라이언트도 같이 맞춘다)
    if (GetWorld())
    {
        GetWorldTimerManager().SetTimer(TH_HideTimeFreeze, this, &AMyCharacter::UpdateHideTimeFreeze, 0.1f, true, 0.f);
    }

    // 발소리(소리를 내는 화면에서만)
    if (GetNetMode() != NM_DedicatedServer && GetWorld())
    {
        for (int32 i = 1; i <= 4; ++i)
        {
            const FString Path = FString::Printf(TEXT("/Game/Game/Sounds/Runner/SFX_Footstep_%02d.SFX_Footstep_%02d"), i, i);
            if (USoundBase* Step = LoadObject<USoundBase>(nullptr, *Path))
            {
                FootstepSounds.Add(Step);
            }
        }
        if (FootstepSounds.Num() > 0)
        {
            GetWorldTimerManager().SetTimer(TH_Footsteps, this, &AMyCharacter::TickFootsteps, 0.05f, true);
        }
    }

    if (const UCapsuleComponent* Capsule = GetCapsuleComponent())
    {
        OriginalCapsuleRadius = Capsule->GetUnscaledCapsuleRadius();
        OriginalCapsuleHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
    }

    if (UCharacterMovementComponent* Move = GetCharacterMovement())
    {
        Move->JumpZVelocity *= FMath::Max(0.1f, JumpStrengthMultiplier);
    }
}

void AMyCharacter::UpdateHideTimeFreeze()
{
    // 다른 사람 화면의 복제 캐릭터는 서버가 보내는 이동을 그대로 따르므로 건드리지 않는다
    if (!HasAuthority() && !IsLocallyControlled())
    {
        return;
    }

    UCharacterMovementComponent* Move = GetCharacterMovement();
    if (!Move)
    {
        return;
    }

    const bool bFreeze = IsWaitingForHideTime();
    if (bFreeze && !bHideTimeFrozen)
    {
        bHideTimeFrozen = true;
        Move->StopMovementImmediately();
        Move->DisableMovement();
    }
    else if (!bFreeze && bHideTimeFrozen)
    {
        bHideTimeFrozen = false;
        // 공중이었다면 다음 이동 갱신에서 알아서 낙하로 바뀐다
        Move->SetMovementMode(MOVE_Walking);
    }
}

void AMyCharacter::TickFootsteps()
{
    constexpr float Interval = 0.05f;
    // 이 속도 아래면 멈춘 것으로 본다
    constexpr float MinSpeed = 60.f;
    // 걷기(느림) ~ 달리기(빠름)에서 한 걸음 거리
    constexpr float StrideSlow = 120.f;
    constexpr float StrideFast = 175.f;

    const UCharacterMovementComponent* Move = GetCharacterMovement();
    const float Speed = GetVelocity().Size2D();
    if (!Move || !Move->IsMovingOnGround() || Speed < MinSpeed || IsPossessing() || bEliminated || IsHidden())
    {
        // 다시 걷기 시작하면 첫 걸음이 바로 나도록 반쯤 채워 둔다
        FootstepDistance = StrideSlow * 0.5f;
        return;
    }

    const float Stride = FMath::GetMappedRangeValueClamped(FVector2D(200.f, 600.f), FVector2D(StrideSlow, StrideFast), Speed);
    FootstepDistance += Speed * Interval;
    if (FootstepDistance < Stride)
    {
        return;
    }
    FootstepDistance = FMath::Fmod(FootstepDistance, Stride);

    if (!FootstepAttenuation)
    {
        FootstepAttenuation = NewObject<USoundAttenuation>(this, TEXT("FootstepAttenuation"));
        FootstepAttenuation->Attenuation.bAttenuate = true;
        FootstepAttenuation->Attenuation.bSpatialize = true;
        FootstepAttenuation->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
        FootstepAttenuation->Attenuation.AttenuationShapeExtents = FVector(500.f, 0.f, 0.f);
        FootstepAttenuation->Attenuation.FalloffDistance = 2500.f;
    }

    // 같은 소리가 연달아 나지 않게
    int32 Index = FMath::RandRange(0, FootstepSounds.Num() - 1);
    if (FootstepSounds.Num() > 1 && Index == LastFootstepIndex)
    {
        Index = (Index + 1) % FootstepSounds.Num();
    }
    LastFootstepIndex = Index;

    // 내 발소리는 남의 발소리보다 조금 작게(계속 들으면 거슬린다), 술래는 살짝 무겁게. 처음 값(0.45/0.8)은 너무 작았다.
    const float Volume = IsLocallyControlled() ? 1.4f : 2.2f;
    const float Pitch = FMath::FRandRange(0.94f, 1.06f) * (bIsSeeker ? 0.9f : 1.f);
    const FVector FootLocation = GetActorLocation() - FVector(0.f, 0.f, GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleHalfHeight() : 0.f);
    UGameplayStatics::PlaySoundAtLocation(this, FootstepSounds[Index], FootLocation, Volume, Pitch, 0.f, FootstepAttenuation);
}

void AMyCharacter::EndForcedPossessLock()
{
    if (!HasAuthority()) return;

    bForcedPossessLock = false;
    ForceNetUpdate();
}

void AMyCharacter::ServerToggleLocked_Implementation()
{
    if (!PossessedProp)
    {
        // 물체 밖에서 누르면 할 일이 없다. 이동 모드를 걷기로 되돌리면 숨는 시간 술래 고정이 풀리므로 건드리지 않는다.
        if (bLocked)
        {
            bLocked = false;
            ForceNetUpdate();
        }
        return;
    }

    bLocked = !bLocked;

    OnRep_Locked();
    ForceNetUpdate();
}

void AMyCharacter::ServerRotateLocked_Implementation(float Dir)
{
    if (!PossessedProp) return;
    if (!bLocked) return;
    if (bEliminated) return;
    if (!FMath::IsFinite(Dir) || FMath::IsNearlyZero(Dir)) return;
    if (!GetWorld()) return;

    // 입력값은 방향만 의미하므로 -1~1로 제한한다.
    Dir = FMath::Clamp(Dir, -1.f, 1.f);

    // 회전량은 서버 기준 경과 시간으로 계산한다.
    // (같은 프레임에 RPC를 여러 번 보내도 회전 속도가 빨라지지 않게 함)
    constexpr double MaxRotateStepSeconds = 0.1;
    const double Now = GetWorld()->GetTimeSeconds();
    const double SinceLast = Now - LastServerRotateTime;
    // 처음 누르거나 한동안 입력이 없었다면 한 프레임 분량만 적용(누르는 순간 튀지 않게).
    const double Elapsed = (LastServerRotateTime < 0.0 || SinceLast > MaxRotateStepSeconds)
        ? FMath::Min<double>(GetWorld()->GetDeltaSeconds(), MaxRotateStepSeconds)
        : FMath::Max(0.0, SinceLast);
    LastServerRotateTime = Now;

    const float YawDelta = Dir * LockedRotateDegPerSec * static_cast<float>(Elapsed);
    if (FMath::IsNearlyZero(YawDelta)) return;

    // 회전은 ReplicatedMovement로 정기 복제되므로 매 호출마다 ForceNetUpdate 하지 않는다(스팸 시 서버 부하 방지).
    AddActorWorldRotation(FRotator(0.f, YawDelta, 0.f));
}

bool AMyCharacter::IsActionBlockedByGamePhase() const
{
    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    if (!GS)
    {
        return false;
    }

    const EGamePhase Phase = GS->GetGamePhase();
    if (Phase == EGamePhase::Ended)
    {
        return true;
    }

    return bIsSeeker && bBlockSeekerActionsDuringHideTime && IsHideTimeOrBeforeStart(Phase);
}

bool AMyCharacter::IsHideTimeOrBeforeStart(EGamePhase Phase) const
{
    // 게임 맵에서는 모두 불러오기를 기다리는 동안(단계 None)도 숨는 시간처럼 술래를 묶어 둔다(대기실 연습은 제외)
    return Phase == EGamePhase::HideTime || (Phase == EGamePhase::None && !bInLobbyMap);
}

bool AMyCharacter::IsWaitingForHideTime() const
{
    if (!bIsSeeker || !bFreezeSeekerDuringHideTime || bEliminated)
    {
        return false;
    }

    const AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr;
    return GS && IsHideTimeOrBeforeStart(GS->GetGamePhase());
}

void AMyCharacter::AddMovementInput(FVector WorldDirection, float ScaleValue, bool bForce)
{
    if (IsWaitingForHideTime())
    {
        return;
    }
    Super::AddMovementInput(WorldDirection, ScaleValue, bForce);
}

void AMyCharacter::Jump()
{
    if (IsWaitingForHideTime())
    {
        return;
    }
    Super::Jump();
}

bool AMyCharacter::IsTeammatePossessedProp(const APropBase* Prop) const
{
    if (!IsValid(Prop) || !Prop->IsPossessedNet())
    {
        return false;
    }

    const AMyCharacter* Possessor = Prop->GetClaimingCharacter();
    if (!IsValid(Possessor) || Possessor == this)
    {
        return false;
    }

    // 같은 편(술래-술래, 러너-러너)이면 팀원
    return Possessor->IsSeeker() == bIsSeeker;
}

bool AMyCharacter::HasLineOfSightToProp(const APropBase* Prop) const
{
    if (!IsValid(Prop) || !GetWorld())
    {
        return false;
    }

    FVector EyeLoc;
    FRotator EyeRot;
    GetActorEyesViewPoint(EyeLoc, EyeRot);

    const UStaticMeshComponent* PropMesh = Prop->GetStaticMesh();
    const FVector Target = PropMesh ? PropMesh->Bounds.Origin : Prop->GetActorLocation();

    FHitResult Hit;
    FCollisionQueryParams Params(SCENE_QUERY_STAT(DestroySkillSightTrace), true);
    Params.AddIgnoredActor(this);
    if (PossessedProp)
    {
        Params.AddIgnoredActor(PossessedProp);
    }

    const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, EyeLoc, Target, ECC_Visibility, Params);

    // 아무것도 안 맞았거나 대상 프롭이 먼저 맞으면 시야 확보.
    return !bHit || Hit.GetActor() == Prop;
}

void AMyCharacter::OnRep_PossessedProp()
{
    ApplyPossessVisuals(PossessedProp != nullptr);
    ApplyPossessionCollision(PossessedProp);
    ApplyMoveIgnoreForProp(PossessedProp);
}

void AMyCharacter::OnRep_Locked()
{
    UCharacterMovementComponent* Move = GetCharacterMovement();
    if (!Move) return;

    if (PossessedProp && bLocked)
    {
        Move->StopMovementImmediately();
        Move->DisableMovement();
    }
    else
    {
        Move->SetMovementMode(EMovementMode::MOVE_Walking);
    }
}

void AMyCharacter::ApplyPossessVisuals(bool bPossessingNow)
{
    if (USkeletalMeshComponent* MeshComp = GetMesh())
    {
        MeshComp->SetHiddenInGame(bPossessingNow, true);
        MeshComp->SetVisibility(!bPossessingNow, true);
    }
}

void AMyCharacter::ApplyMoveIgnoreForProp(APropBase* NewProp)
{
    if (LastPossessedProp && LastPossessedProp != NewProp)
    {
        MoveIgnoreActorRemove(LastPossessedProp);
    }

    if (NewProp)
    {
        MoveIgnoreActorAdd(NewProp);
    }

    LastPossessedProp = NewProp;
}

void AMyCharacter::ApplyPossessionCollision(APropBase* NewProp)
{
    UCapsuleComponent* Capsule = GetCapsuleComponent();
    if (!Capsule)
    {
        return;
    }

    if (OriginalCapsuleRadius <= 0.f || OriginalCapsuleHalfHeight <= 0.f)
    {
        OriginalCapsuleRadius = Capsule->GetUnscaledCapsuleRadius();
        OriginalCapsuleHalfHeight = Capsule->GetUnscaledCapsuleHalfHeight();
    }

    if (!bOriginalCapsuleCollisionSaved)
    {
        OriginalCapsuleCollisionEnabled = Capsule->GetCollisionEnabled();
        OriginalCapsulePawnResponse = Capsule->GetCollisionResponseToChannel(ECC_Pawn);
        OriginalCapsuleVisibilityResponse = Capsule->GetCollisionResponseToChannel(ECC_Visibility);
        OriginalCapsuleCameraResponse = Capsule->GetCollisionResponseToChannel(ECC_Camera);
        bOriginalCapsuleCollisionSaved = true;
    }

    float NewRadius = OriginalCapsuleRadius;
    float NewHalfHeight = OriginalCapsuleHalfHeight;

    if (NewProp)
    {
        if (const UStaticMeshComponent* PropMesh = NewProp->GetStaticMesh())
        {
            const FVector ActorScale = GetActorScale3D().GetAbs();
            const float ScaleX = FMath::Max(static_cast<float>(ActorScale.X), KINDA_SMALL_NUMBER);
            const float ScaleY = FMath::Max(static_cast<float>(ActorScale.Y), KINDA_SMALL_NUMBER);
            const float ScaleZ = FMath::Max(static_cast<float>(ActorScale.Z), KINDA_SMALL_NUMBER);
            const FVector PropExtent = PropMesh->Bounds.BoxExtent * PossessedCollisionBoundsScale;
            const float PropExtentX = static_cast<float>(PropExtent.X);
            const float PropExtentY = static_cast<float>(PropExtent.Y);
            const float PropExtentZ = static_cast<float>(PropExtent.Z);

            NewRadius = FMath::Max(
                OriginalCapsuleRadius,
                FMath::Min(PropExtentX / ScaleX, PropExtentY / ScaleY));
            NewHalfHeight = FMath::Max3(
                OriginalCapsuleHalfHeight,
                PropExtentZ / ScaleZ,
                NewRadius);
        }

        Capsule->SetCollisionEnabled(OriginalCapsuleCollisionEnabled);
        // 다른 플레이어와의 충돌은 캡슐이 맡는다. 캐릭터 이동은 루트 캡슐로만 앞을 검사하므로,
        // 붙은 물체 메시가 대신 막으면 그 메시가 상대 캡슐을 파고들어 상대가 밀려나 버린다.
        Capsule->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
        Capsule->SetCollisionResponseToChannel(ECC_Visibility, ECR_Ignore);
        Capsule->SetCollisionResponseToChannel(ECC_Camera, ECR_Ignore);
    }
    else
    {
        Capsule->SetCollisionEnabled(OriginalCapsuleCollisionEnabled);
        Capsule->SetCollisionResponseToChannel(ECC_Pawn, OriginalCapsulePawnResponse);
        Capsule->SetCollisionResponseToChannel(ECC_Visibility, OriginalCapsuleVisibilityResponse);
        Capsule->SetCollisionResponseToChannel(ECC_Camera, OriginalCapsuleCameraResponse);
    }

    const float OldScaledHalfHeight = Capsule->GetScaledCapsuleHalfHeight();
    Capsule->SetCapsuleSize(NewRadius, NewHalfHeight, true);
    const float HalfHeightDelta = Capsule->GetScaledCapsuleHalfHeight() - OldScaledHalfHeight;

    // 다른 플레이어 화면(시뮬레이티드 프록시)에서는 위치가 서버에서 이미 보정된 값으로 복제되므로
    // 여기서 또 옮기면 두 번 적용돼 해제 후 땅에 박혀 보인다. 서버와 조종하는 본인만 옮긴다.
    if (!FMath::IsNearlyZero(HalfHeightDelta) && GetLocalRole() != ROLE_SimulatedProxy)
    {
        AddActorWorldOffset(
            FVector(0.f, 0.f, HalfHeightDelta),
            false,
            nullptr,
            ETeleportType::TeleportPhysics);
    }

    if (NewProp && NewProp->GetAttachParentActor() == this)
    {
        NewProp->SetActorLocation(PropWorldLocationForCharacter(NewProp));
    }
}


void AMyCharacter::ServerRequestPossess_Implementation()
{
    if (bIsSeeker || bEliminated) return;
    if (!ConsumePossessRequestBudget_Server()) return;

    FVector Start = GetActorLocation();
    FVector End = Start + GetActorForwardVector() * MaxPossessDistance;

    FHitResult Hit;
    FCollisionQueryParams Params;
    Params.AddIgnoredActor(this);

    const bool bHit = GetWorld()->LineTraceSingleByChannel(Hit, Start, End, ECC_Visibility, Params);
    if (!bHit) return;

    APropBase* Prop = Cast<APropBase>(Hit.GetActor());
    if (!Prop) return;

    ServerTryPossess(Prop);
}

void AMyCharacter::ServerTryPossess_Implementation(APropBase* Prop)
{
    // 클라이언트 요청 경로: 시야 검사 포함
    TryPossess_Server(Prop, true);
}

void AMyCharacter::TryPossess_Server(APropBase* Prop, bool bRequireLineOfSight)
{
    if (!HasAuthority()) return;

    // 클라이언트가 RPC를 직접 호출할 수 있으므로 역할/상태를 서버에서 다시 검사한다.
    if (bIsSeeker || bEliminated) return;
    if (!IsValid(Prop)) return;
    if (Prop->IsPossessionBanned()) return;
    if (IsActionBlockedByGamePhase()) return;   // 경기가 끝난 뒤 빙의 금지

    const float Dist = FVector::Dist(GetActorLocation(), Prop->GetActorLocation());
    if (Dist > MaxPossessDistance) return;

    // 벽 너머 프롭 빙의 차단
    if (bRequireLineOfSight && !HasLineOfSightToProp(Prop)) return;

    // 물체를 부수는 중이었으면 그 파괴는 취소한다(부수던 물체에 빙의하면 자기 물체를 부수고 자기가 맞는다)
    if (bIsDestroying)
    {
        ServerCancelDestroyPropSkill_Implementation();
    }

    // 이미 빙의 중이면 먼저 해제(갈아타기: 해제 소리 없이 빙의 소리만)
    if (PossessedProp)
    {
        ReleasePossessedPropInternal(false);
        if (PossessedProp)
        {
            return;
        }
    }

    // Claim(예약)부터
    if (!Prop->TryClaim(this)) return;

    PossessedProp = Prop;
    bLocked = false;

    AttachAndSyncPossess(Prop);

    // 서버(리스닝 서버 포함) 화면 즉시 반영
    OnRep_PossessedProp();
    OnRep_Locked();

    ForceNetUpdate();
    Prop->ForceNetUpdate();

    PlayOwnerSound_Server(PossessSound, PossessSoundVolume);

    if (AMyGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AMyGameMode>() : nullptr)
    {
        GM->RegisterPhase1PossessedProp(Prop);

        if (AMyGameState* GS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr)
        {
            if (GS->GetGamePhase() == EGamePhase::ForcedSwap && GM->IsPhase1PossessedProp(Prop))
            {
                if (AMyPlayerController* MPC = Cast<AMyPlayerController>(GetController()))
                {
                    MPC->ClientSetForcedSwapWarning(true, GS->GetPhaseRemainingSeconds());
                }
            }
        }
    }
}

void AMyCharacter::ServerTryPossessByPropId_Implementation(FName PropId)
{
    if (bIsSeeker || bEliminated || PropId.IsNone() || !GetWorld())
    {
        return;
    }

    // 맵 전체 순회가 들어가므로 요청 빈도를 제한한다.
    if (!ConsumePossessRequestBudget_Server())
    {
        return;
    }

    for (TActorIterator<APropBase> It(GetWorld()); It; ++It)
    {
        APropBase* Prop = *It;
        if (Prop && Prop->GetPropId() == PropId)
        {
            ServerTryPossess(Prop);
            return;
        }
    }
}

bool AMyCharacter::ConsumePossessRequestBudget_Server()
{
    if (!GetWorld())
    {
        return false;
    }

    const double Now = GetWorld()->GetTimeSeconds();
    if (LastServerPossessRequestTime >= 0.0
        && Now - LastServerPossessRequestTime < MinPossessRequestIntervalSeconds)
    {
        return false;
    }

    LastServerPossessRequestTime = Now;
    return true;
}

bool AMyCharacter::ForceReplacePossessedProp_Server(TSubclassOf<APropBase> NewPropClass)
{
    if (!HasAuthority()) return false;
    if (bIsSeeker) return false;
    if (!PossessedProp) return false;
    if (!NewPropClass) return false;
    if (!GetWorld()) return false;

    const FRotator SpawnRot = PossessedProp->GetActorRotation();

    ReleasePossessedPropInternal(true);
    if (PossessedProp)
    {
        return false;
    }

    FActorSpawnParameters Params;
    Params.Owner = GetController();
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AdjustIfPossibleButAlwaysSpawn;

    const FVector SpawnLoc = GetActorLocation();
    APropBase* NewProp = GetWorld()->SpawnActor<APropBase>(NewPropClass, SpawnLoc, SpawnRot, Params);
    if (!NewProp)
    {
        return false;
    }

    // 강제 교체는 서버가 캐릭터 위치에 직접 생성한 프롭이므로 시야 검사 생략
    TryPossess_Server(NewProp, false);
    if (PossessedProp == NewProp && ForcedPossessLockSeconds > 0.0f)
    {
        bForcedPossessLock = true;
        GetWorldTimerManager().SetTimer(
            TH_ForcedPossessLock,
            this,
            &AMyCharacter::EndForcedPossessLock,
            ForcedPossessLockSeconds,
            false
        );
        ForceNetUpdate();
    }

    return PossessedProp == NewProp;
}


void AMyCharacter::AttachAndSyncPossess(APropBase* Prop)
{
    if (!Prop) return;

    Prop->SetPossessedNet(true);
    Prop->AttachToComponent(GetCapsuleComponent(), FAttachmentTransformRules::KeepWorldTransform);
    Prop->SetActorLocation(PropWorldLocationForCharacter(Prop));
}

void AMyCharacter::SetIsSeeker_Server(bool bNewIsSeeker)
{
    if (!HasAuthority())
    {
        return;
    }

    bIsSeeker = bNewIsSeeker;

    if (bIsSeeker)
    {
        if (PossessedProp)
        {
            ReleasePossessedPropInternal(true);
        }
        bLocked = false;
        OnRep_Locked();
    }

    OnRep_IsSeeker();
    ForceNetUpdate();
}

void AMyCharacter::OnRep_IsSeeker()
{
}

void AMyCharacter::RequestDestroyPropSkill(APropBase* Prop)
{
    if (bEliminated) return;
    if (IsPossessing()) return;
    if (!Prop) return;

    ServerStartDestroyPropSkill(Prop);
}   

void AMyCharacter::RequestCancelDestroyPropSkill()
{
    ServerCancelDestroyPropSkill();
}

void AMyCharacter::ServerStartDestroyPropSkill_Implementation(APropBase* Prop)
{
    if (!HasAuthority()) return;
    if (bEliminated) return;
    if (IsPossessing()) return;
    if (!IsValid(Prop)) return;

    if (bIsDestroying) return;
    if (bDestroyOnCooldown) return;
    if (IsActionBlockedByGamePhase()) return;

    // 서버에서 거리 + 시야 검증 (치팅 방지: 벽 너머 프롭 파괴 차단)
    const float Dist = FVector::Dist(GetActorLocation(), Prop->GetActorLocation());
    if (Dist > DestroySkillRange) return;
    if (!HasLineOfSightToProp(Prop)) return;
    if (IsTeammatePossessedProp(Prop)) return;

    bIsDestroying = true;
    DestroyTargetProp = Prop;
    DestroyStartedServerTime = GetWorld() && GetWorld()->GetGameState()
        ? GetWorld()->GetGameState()->GetServerWorldTimeSeconds()
        : GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0;

    bDestroyOnCooldown = true;

    GetWorldTimerManager().SetTimer(TH_DestroyFinish, this, &AMyCharacter::FinishDestroyPropSkill, DestroyTimeSeconds, false);
    GetWorldTimerManager().SetTimer(TH_DestroyCooldown, this, &AMyCharacter::EndDestroyCooldown, DestroyCooldownSeconds, false);

    OnRep_DestroySkillState();
    ForceNetUpdate();
}

void AMyCharacter::ServerCancelDestroyPropSkill_Implementation()
{
    if (!HasAuthority() || !bIsDestroying)
    {
        return;
    }

    GetWorldTimerManager().ClearTimer(TH_DestroyFinish);
    bIsDestroying = false;
    DestroyStartedServerTime = 0.0;
    DestroyTargetProp = nullptr;

    OnRep_DestroySkillState();
    ForceNetUpdate();
}

void AMyCharacter::FinishDestroyPropSkill()
{
    if (!HasAuthority()) return;

    bIsDestroying = false;
    DestroyStartedServerTime = 0.0;

    APropBase* Target = DestroyTargetProp;
    DestroyTargetProp = nullptr;

    if (!IsValid(Target))
    {
        OnRep_DestroySkillState();
        ForceNetUpdate();
        return;
    }

    // 완료 시점 재검증(멀어졌거나, 가려졌거나, 게임이 끝났거나, 그 사이 탈락했으면 실패 처리)
    const float Dist = FVector::Dist(GetActorLocation(), Target->GetActorLocation());
    if (Dist > DestroySkillRange
        || bEliminated
        || IsActionBlockedByGamePhase()
        || !HasLineOfSightToProp(Target)
        || IsTeammatePossessedProp(Target) // 파괴 진행 중에 팀원이 빙의한 경우
        || Target == PossessedProp)         // 파괴 진행 중에 자기가 그 물체에 빙의한 경우(자기 피격 방지)
    {
        OnRep_DestroySkillState();
        ForceNetUpdate();
        return;
    }

    AMyCharacter* PossessingCharacter = Target->IsPossessedNet()
        ? Target->GetClaimingCharacter()
        : nullptr;

    if (IsValid(PossessingCharacter))
    {
        PossessingCharacter->HandlePossessedPropDestroyed_Server(Target);
    }
    else if (bIsSeeker)
    {
        // 유령의 "속임수" 점수는 술래가 속았을 때만(러너가 단서를 찾다 부순 것은 제외)
        Target->AwardDecoyHit_Server();
    }

    // 파괴 기록 저장 (탈락자가 생성할 목록은 GameState RespawnList로 가정)
    // (로비 연습에서는 부서진 물체가 제자리에 다시 생기고, 유령 후보는 대기실이 게임 물체로 따로 채운다)
    const bool bLobbyPractice = GetWorld() && GetWorld()->GetAuthGameMode<AWaitRoomGameMode>();
    if (AMyGameState* GS = (!bLobbyPractice && GetWorld()) ? GetWorld()->GetGameState<AMyGameState>() : nullptr)
    {
        GS->RegisterDestroyedProp(Target);
        GS->TrySpawnClueFromDestroyedProp(Target);
    }

    MulticastPlayDestroyDoneSound(Target->GetActorLocation());

    // 파괴를 끝낸 술래 화면만 살짝 흔들어 손맛을 준다
    if (APlayerController* SeekerPC = Cast<APlayerController>(GetController()))
    {
        SeekerPC->ClientStartCameraShake(USeekerImpactCameraShake::StaticClass());
    }

    // 로비 연습: 부서진 물체는 잠시 뒤 같은 자리에 다시 생긴다
    if (AWaitRoomGameMode* LobbyGM = GetWorld() ? GetWorld()->GetAuthGameMode<AWaitRoomGameMode>() : nullptr)
    {
        LobbyGM->ScheduleLobbyPropRespawn(Target);
    }

    Target->Destroy();

    if (IsValid(PossessingCharacter)
        && !PossessingCharacter->IsSeeker()
        && !PossessingCharacter->IsEliminated())
    {
        PossessingCharacter->ApplySeekerHit_Server(this);
    }

    OnRep_DestroySkillState();
    ForceNetUpdate();
}

void AMyCharacter::EndDestroyCooldown()
{
    if (!HasAuthority()) return;

    bDestroyOnCooldown = false;
    ForceNetUpdate();
}

void AMyCharacter::OnRep_DestroySkillState()
{
    if (AMyPlayerController* PC = Cast<AMyPlayerController>(GetController()))
    {
        if (bIsDestroying)
        {
            PC->ShowDestroyProgressUI(this);
        }
        else
        {
            PC->HideDestroyProgressUI();
        }
    }

    UpdateDestroyProgressSound();
}

void AMyCharacter::UpdateDestroyProgressSound()
{
    if (GetNetMode() == NM_DedicatedServer)
    {
        return;
    }

    if (bIsDestroying)
    {
        if (DestroyProgressSound && !IsValid(DestroyProgressAudio))
        {
            DestroyProgressAudio = UGameplayStatics::SpawnSoundAttached(
                DestroyProgressSound, GetRootComponent(), NAME_None,
                FVector::ZeroVector, EAttachLocation::KeepRelativeOffset, true,
                DestroySoundVolume, 1.0f, 0.0f, DestroySoundAttenuation);
        }
    }
    else if (IsValid(DestroyProgressAudio))
    {
        // 취소/완료 시 바로 끊기면 튀니까 짧게 줄인다
        DestroyProgressAudio->FadeOut(0.1f, 0.0f);
        DestroyProgressAudio = nullptr;
    }
}

void AMyCharacter::MulticastPlayDestroyDoneSound_Implementation(FVector_NetQuantize Location)
{
    if (GetNetMode() == NM_DedicatedServer || !DestroyDoneSound)
    {
        return;
    }

    UGameplayStatics::PlaySoundAtLocation(this, DestroyDoneSound, Location, DestroySoundVolume, 1.0f, 0.0f, DestroySoundAttenuation);
}

bool AMyCharacter::RequestSeekerAttack()
{
    if (bEliminated) return false;
    if (!bIsSeeker) return false;

    // 화면 가운데(조준점)가 가리키는 방향을 이 클라이언트에서 직접 구해 보낸다
    FVector ViewLoc = GetActorLocation();
    FRotator ViewRot = GetControlRotation();
    if (APlayerController* PC = Cast<APlayerController>(Controller))
    {
        PC->GetPlayerViewPoint(ViewLoc, ViewRot);

        int32 ViewX = 0;
        int32 ViewY = 0;
        PC->GetViewportSize(ViewX, ViewY);
        FVector Origin;
        FVector Direction;
        if (ViewX > 0 && ViewY > 0 && PC->DeprojectScreenPositionToWorld(ViewX * 0.5f, ViewY * 0.5f, Origin, Direction))
        {
            ViewLoc = Origin;
            ViewRot = Direction.Rotation();
        }
    }

    const bool bWillFire = !bSeekerAttackOnCooldown;
    ServerSeekerAttack(ViewLoc, ViewRot.Vector());
    return bWillFire;
}

void AMyCharacter::ServerSeekerAttack_Implementation(FVector_NetQuantize10 ClientViewLoc, FVector_NetQuantizeNormal ClientViewDir)
{
    if (!HasAuthority())
    {
        return;
    }

    if (bEliminated)
    {
        return;
    }

    if (!bIsSeeker)
    {
        return;
    }

    if (bSeekerAttackOnCooldown)
    {
        return;
    }

    if (IsActionBlockedByGamePhase())
    {
        UE_LOG(LogTemp, Log, TEXT("Seeker attack blocked by game phase (%s)."), *GetNameSafe(this));
        return;
    }

    if (!SeekerProjectileClass)
    {
        UE_LOG(LogTemp, Warning, TEXT("Seeker attack failed: SeekerProjectileClass is not set on %s."), *GetNameSafe(this));
        return;
    }

    // 클라이언트가 보낸 카메라 정보를 쓴다. 캐릭터에서 너무 먼 값(잘못된 값)이면 서버가 아는 카메라로 대신한다.
    constexpr float MaxClientViewDistance = 2000.f;
    FVector ViewLoc = ClientViewLoc;
    FVector Forward = FVector(ClientViewDir).GetSafeNormal();
    if (Forward.IsNearlyZero() || FVector::DistSquared(ViewLoc, GetActorLocation()) > FMath::Square(MaxClientViewDistance))
    {
        FRotator ViewRot = Controller ? Controller->GetControlRotation() : GetActorRotation();
        ViewLoc = GetActorLocation();
        if (APlayerController* PC = Cast<APlayerController>(Controller))
        {
            PC->GetPlayerViewPoint(ViewLoc, ViewRot);
        }
        Forward = ViewRot.Vector();
    }

    const float CapsuleRadius = GetCapsuleComponent() ? GetCapsuleComponent()->GetScaledCapsuleRadius() : 34.f;
    const FVector SpawnLoc = GetActorLocation() + FVector(0.f, 0.f, 60.f) + Forward * (CapsuleRadius + 8.f);

    FHitResult AimHit;
    FCollisionQueryParams AimParams(SCENE_QUERY_STAT(SeekerAimTrace), true);
    AimParams.AddIgnoredActor(this);

    // 앞서 쏜 투사체가 조준선 위에 있으면 그걸 목표로 잡아 엉뚱한 방향으로 나가므로 무시한다
    for (TActorIterator<ASeekerProjectile> It(GetWorld()); It; ++It)
    {
        AimParams.AddIgnoredActor(*It);
    }

    // A third-person camera can sit behind nearby level geometry. Starting the aim
    // trace in front of the projectile spawn plane prevents that geometry from
    // becoming a target behind the character.
    const float DistanceToSpawnPlane = FVector::DotProduct(SpawnLoc - ViewLoc, Forward);
    const FVector AimTraceStart = ViewLoc + Forward * FMath::Max(DistanceToSpawnPlane + 10.f, 0.f);
    const FVector AimTraceEnd = ViewLoc + Forward * 10000.f;
    // 투사체(WorldDynamic)가 실제로 부딪히는 것과 같은 기준으로 목표를 찾는다.
    // (Visibility 채널은 캐릭터 캡슐 등을 통과해서, 그 뒤 벽을 목표로 잡는 경우가 있었다)
    const bool bAimHit = GetWorld()->LineTraceSingleByChannel(
        AimHit,
        AimTraceStart,
        AimTraceEnd,
        ECC_WorldDynamic,
        AimParams
    );

    // 아무것도 없는 곳(하늘 등)을 조준하면 적당한 거리의 점을 목표로 한다
    constexpr float EmptyAimDistance = 3000.f;
    FVector AimPoint = bAimHit ? AimHit.ImpactPoint : ViewLoc + Forward * EmptyAimDistance;
    if (FVector::DotProduct(AimPoint - SpawnLoc, Forward) <= 1.f)
    {
        AimPoint = SpawnLoc + Forward * EmptyAimDistance;
    }

    const FRotator SpawnRot = (AimPoint - SpawnLoc).Rotation();

    FActorSpawnParameters Params;
    Params.Owner = this;
    Params.Instigator = this;
    Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

    ASeekerProjectile* Proj = GetWorld()->SpawnActor<ASeekerProjectile>(
        SeekerProjectileClass,
        SpawnLoc,
        SpawnRot,
        Params
    );

    // 투사체는 중력을 받아 포물선으로 날아간다. 그대로 쏘면 멀수록 조준점 아래로 떨어지므로,
    // 같은 속도로 조준한 지점에 떨어지도록 살짝 위로 쏜다. (닿을 수 없는 거리면 그냥 똑바로 쏜다)
    if (Proj)
    {
        if (UProjectileMovementComponent* Move = Proj->GetProjectileMovement())
        {
            const float GravityZ = Move->GetGravityZ();
            const float Speed = Move->Velocity.Size();
            FVector TossVelocity;
            UGameplayStatics::FSuggestProjectileVelocityParameters TossParams(this, SpawnLoc, AimPoint, Speed);
            TossParams.OverrideGravityZ = GravityZ;
            TossParams.TraceOption = ESuggestProjVelocityTraceOption::DoNotTrace;
            if (FMath::Abs(GravityZ) > KINDA_SMALL_NUMBER && Speed > KINDA_SMALL_NUMBER &&
                UGameplayStatics::SuggestProjectileVelocity(TossParams, TossVelocity))
            {
                Move->Velocity = TossVelocity;
                Proj->SetActorRotation(TossVelocity.Rotation());
            }
        }
    }

    bSeekerAttackOnCooldown = true;

    if (SeekerAttackCooldownSeconds > 0.f)
    {
        GetWorldTimerManager().SetTimer(
            TH_SeekerAttackCooldown,
            this,
            &AMyCharacter::EndSeekerAttackCooldown,
            SeekerAttackCooldownSeconds,
            false
        );
    }

    ForceNetUpdate();
}

void AMyCharacter::EndSeekerAttackCooldown()
{
    if (!HasAuthority()) return;
    bSeekerAttackOnCooldown = false;
    ForceNetUpdate();
}

void AMyCharacter::SetEliminated_Server(bool bNewEliminated)
{
    if (!HasAuthority()) return;

    bEliminated = bNewEliminated;

    if (bEliminated)
    {
        ApplyEliminatedVisuals();
    }

    ForceNetUpdate();
}

void AMyCharacter::OnRep_Eliminated()
{
    if (!bEliminated) return;

    if (PossessedProp)
    {
        APropBase* OldProp = PossessedProp;
        DetachAndSyncRelease(OldProp);
    }

    bLocked = false;
    bIsDestroying = false;
    DestroyTargetProp = nullptr;

    ApplyEliminatedVisuals();

    if (AMyPlayerController* PC = Cast<AMyPlayerController>(GetController()))
    {
        PC->HideGameRoomUI();
    }
}

void AMyCharacter::ApplySeekerHit_Server(AMyCharacter* Attacker)
{
    if (!HasAuthority()) return;
    if (bEliminated) return;
    if (bIsSeeker) return;

    // 경기가 끝난 뒤 늦게 도착한 투사체·파괴로는 맞지 않는다(결과 화면 위에서 유령이 되는 문제)
    if (const AMyGameState* EndGS = GetWorld() ? GetWorld()->GetGameState<AMyGameState>() : nullptr)
    {
        if (EndGS->GetGamePhase() == EGamePhase::Ended)
        {
            return;
        }
    }
    if (const AMyGameMode* EndGM = GetWorld() ? GetWorld()->GetAuthGameMode<AMyGameMode>() : nullptr)
    {
        if (EndGM->IsGameEnded())
        {
            return;
        }
    }

    // 로비 연습: 맞아도 하트가 줄거나 탈락하지 않고, 맞은 효과만 보여 준다
    if (GetWorld() && GetWorld()->GetAuthGameMode<AWaitRoomGameMode>())
    {
        PlayRunnerHitSounds_Server(false);
        if (AMyPlayerController* VictimPC = Cast<AMyPlayerController>(GetController()))
        {
            VictimPC->ClientPlayHitFlash(false);
        }
        return;
    }

    ++SeekerHitCount;
    OnRep_SeekerHitCount();
    ForceNetUpdate();

    const bool bWillBeEliminated = SeekerHitCount >= MaxSeekerHitsBeforeElimination;

    // 맞힌 술래 점수(탈락시키면 추가 점수)
    if (AMyPlayerState* AttackerPS = Attacker ? Attacker->GetPlayerState<AMyPlayerState>() : nullptr)
    {
        AttackerPS->AddScore_Server(EScoreReason::SeekerHit);
        if (bWillBeEliminated)
        {
            AttackerPS->AddScore_Server(EScoreReason::SeekerEliminate);
        }
    }
    PlayRunnerHitSounds_Server(bWillBeEliminated);

    // 맞은 본인 화면에 빨간 테두리 효과(탈락 처리로 컨트롤러가 바뀌기 전에 보낸다)
    if (AMyPlayerController* VictimPC = Cast<AMyPlayerController>(GetController()))
    {
        VictimPC->ClientPlayHitFlash(bWillBeEliminated);
    }

    if (bWillBeEliminated)
    {
        if (AMyPlayerState* VictimPS = GetPlayerState<AMyPlayerState>())
        {
            VictimPS->MarkEliminated_Server();
        }

        SetEliminated_Server(true);

        if (AMyGameMode* GM = GetWorld() ? GetWorld()->GetAuthGameMode<AMyGameMode>() : nullptr)
        {
            GM->BroadcastEliminationNotice(this);
            GM->HandleRunnerEliminated(this);
        }
    }
}

void AMyCharacter::PlayOwnerSound_Server(USoundBase* Sound, float Volume) const
{
    if (!HasAuthority() || !Sound)
    {
        return;
    }

    if (APlayerController* MyPC = Cast<APlayerController>(GetController()))
    {
        MyPC->ClientPlaySound(Sound, Volume);
    }
}

void AMyCharacter::PlayRunnerHitSounds_Server(bool bEliminatedNow)
{
    if (!HasAuthority() || !GetWorld())
    {
        return;
    }

    // 엔진 기본 Client RPC(ClientPlaySound)로 해당 플레이어 화면에서만 2D 재생
    APlayerController* MyPC = Cast<APlayerController>(GetController());

    if (!bEliminatedNow)
    {
        // 하트가 줄었을 때: 맞은 본인만
        if (MyPC && RunnerHitSound)
        {
            MyPC->ClientPlaySound(RunnerHitSound, RunnerHitSoundVolume);
        }
        return;
    }

    if (!RunnerEliminatedSound)
    {
        return;
    }

    if (!bEliminatedSoundForEveryone)
    {
        if (MyPC)
        {
            MyPC->ClientPlaySound(RunnerEliminatedSound, RunnerEliminatedSoundVolume);
        }
        return;
    }

    // 탈락 알림: 모든 플레이어
    for (FConstPlayerControllerIterator It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
    {
        if (APlayerController* PC = It->Get())
        {
            PC->ClientPlaySound(RunnerEliminatedSound, RunnerEliminatedSoundVolume);
        }
    }
}

void AMyCharacter::OnRep_SeekerHitCount()
{
    if (AMyPlayerController* PC = Cast<AMyPlayerController>(GetController()))
    {
        PC->UpdateGameRoomHearts(SeekerHitCount);
    }
}

void AMyCharacter::DetachAndSyncRelease(APropBase* Prop)
{
    if (!Prop) return;

    const FVector PropLocation = Prop->GetActorLocation();
    const FRotator PropRotation = Prop->GetActorRotation();

    if (HasAuthority())
    {
        FVector CharacterReleaseLocation;
        if (!FindCharacterReleaseLocation(Prop, CharacterReleaseLocation))
        {
            return;
        }

        Prop->DetachFromActor(FDetachmentTransformRules::KeepWorldTransform);
        SetActorLocation(CharacterReleaseLocation, false, nullptr, ETeleportType::TeleportPhysics);
        Prop->FinalizeReleaseTransform(PropLocation, PropRotation);
        Prop->ReleaseClaim(this);
        Prop->MulticastFinalizeReleaseTransform(PropLocation, PropRotation);
        Prop->SetPossessedNet(false);
        Prop->ForceNetUpdate();
    }
    else
    {
        Prop->FinalizeReleaseTransform(PropLocation, PropRotation);
        Prop->SetPossessedState(false);
    }

    if (PossessedProp == Prop)
    {
        PossessedProp = nullptr;
    }

    if (LastPossessedProp == Prop)
    {
        ApplyMoveIgnoreForProp(nullptr);
    }

    ApplyPossessionCollision(nullptr);
    ApplyPossessVisuals(false);
}

void AMyCharacter::ApplyEliminatedVisuals()
{
    if (GetCharacterMovement())
    {
        GetCharacterMovement()->StopMovementImmediately();
        GetCharacterMovement()->DisableMovement();
    }

    SetActorEnableCollision(false);

    if (GetCapsuleComponent())
    {
        GetCapsuleComponent()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        GetCapsuleComponent()->SetHiddenInGame(true, true);
        GetCapsuleComponent()->SetVisibility(false, true);
    }

    if (GetMesh())
    {
        GetMesh()->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        GetMesh()->SetVisibility(false, true);
        GetMesh()->SetHiddenInGame(true, true);
        GetMesh()->SetOwnerNoSee(true);
        GetMesh()->bCastHiddenShadow = false;
    }

    TArray<USceneComponent*> ChildComponents;
    if (GetRootComponent())
    {
        GetRootComponent()->GetChildrenComponents(true, ChildComponents);
    }

    for (USceneComponent* ChildComp : ChildComponents)
    {
        if (!ChildComp) continue;

        ChildComp->SetHiddenInGame(true, true);

        if (UPrimitiveComponent* Prim = Cast<UPrimitiveComponent>(ChildComp))
        {
            Prim->SetVisibility(false, true);
            Prim->SetCollisionEnabled(ECollisionEnabled::NoCollision);
        }
    }

    SetActorHiddenInGame(true);
}


void AMyCharacter::MulticastPlayStallTaunt_Implementation(USoundBase* Sound)
{
    if (GetNetMode() == NM_DedicatedServer || !Sound || !GetWorld())
    {
        return;
    }

    // 멀리서도 들리고 방향을 알 수 있도록 넓게 퍼지는 감쇠 설정을 한 번 만들어 둔다
    static TWeakObjectPtr<USoundAttenuation> SharedAttenuation;
    USoundAttenuation* Attenuation = SharedAttenuation.Get();
    if (!Attenuation)
    {
        Attenuation = NewObject<USoundAttenuation>(GetTransientPackage(), TEXT("StallTauntAttenuation"));
        Attenuation->AddToRoot();
        Attenuation->Attenuation.bAttenuate = true;
        Attenuation->Attenuation.bSpatialize = true;
        Attenuation->Attenuation.AttenuationShape = EAttenuationShape::Sphere;
        Attenuation->Attenuation.AttenuationShapeExtents = FVector(600.f, 0.f, 0.f);
        Attenuation->Attenuation.FalloffDistance = 6000.f;
        SharedAttenuation = Attenuation;
    }

    FVector Location = GetActorLocation();
    if (const APropBase* Hidden = GetPossessedProp())
    {
        FVector Extent;
        Hidden->GetActorBounds(true, Location, Extent);
    }

    // 단계 알림 호루라기와 구분되도록 조금 높게
    UGameplayStatics::PlaySoundAtLocation(this, Sound, Location, 1.f, 1.35f, 0.f, Attenuation);
}
