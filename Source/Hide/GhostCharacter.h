#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Character.h"
#include "MyGameState.h"
#include "GhostCharacter.generated.h"

class AGhostPlacementPreview;
class AMyPlayerController;
class UStaticMesh;
class USoundBase;
class UInputComponent;

UCLASS()
class HIDE_API AGhostCharacter : public ACharacter
{
    GENERATED_BODY()

public:
    AGhostCharacter();

    virtual void BeginPlay() override;
    virtual void Tick(float DeltaSeconds) override;
    virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;
    virtual bool IsNetRelevantFor(const AActor* RealViewer, const AActor* ViewTarget, const FVector& SrcLocation) const override;

    UFUNCTION(BlueprintCallable)
    bool IsPlacementMode() const { return bPlacementMode; }

    UFUNCTION(BlueprintCallable)
    void TogglePlacementMode();

    UFUNCTION(BlueprintCallable)
    void CancelPlacementMode();

    UFUNCTION(BlueprintCallable)
    void SetSelectedRespawnIndex(int32 InIndex);

    UFUNCTION(BlueprintCallable)
    int32 GetSelectedRespawnIndex() const { return SelectedRespawnIndex; }

    UFUNCTION(BlueprintCallable)
    void TryConfirmPlacement();

    UFUNCTION(BlueprintCallable)
    void TryRefreshRespawnList();

    UFUNCTION(BlueprintCallable)
    float GetPlacementCooldownRemaining() const;

    UFUNCTION(BlueprintCallable)
    float GetPlacementCooldownDuration() const { return PlacementCooldownSeconds; }

    void RefreshLocalGhostVisibility();
    void ClearPlacementSelection();
protected:
    bool GetPlacementHit(FHitResult& OutHit) const;
    void UpdatePlacementPreview();
    void RebuildPreviewFromSelection();
    void DestroyPreview();

    bool IsPlacementValid_Local(const FVector& Location, const FRotator& Rotation) const;
    bool IsPlacementSpotClear(const UStaticMesh* PropMesh, const FVector& Scale, const FVector& Location, const FRotator& Rotation) const;
    bool IsNearAnyLivePlayer(const FVector& Location, float Radius) const;
    void UpdatePlacementRotation(float DeltaSeconds);

    // 고른 물체 종류도 같이 보내서, 그 사이 목록이 섞였으면 서버가 거부한다
    UFUNCTION(Server, Reliable)
    void ServerRequestPlaceRespawnProp(int32 RespawnIndex, TSubclassOf<AActor> ExpectedPropClass, FVector_NetQuantize Location, FRotator Rotation);

    bool PlaceRespawnProp_Server(int32 RespawnIndex, TSubclassOf<AActor> ExpectedPropClass, const FVector& Location, const FRotator& Rotation);

    // 서버가 배치를 거부했을 때 미리 돌린 쿨타임을 되돌린다
    UFUNCTION(Client, Reliable)
    void ClientPlacementRejected();

    // 쿨타임을 미리 돌리기 직전 값(거부되면 이 값으로 되돌림)
    float PredictedPlacementPrevTime = -1000.f;

    UFUNCTION(Server, Reliable)
    void ServerRequestRefreshRespawnList();

    void ApplyPlacementModeInput(bool bEnable);
    void StartLocalCooldownPrediction();

protected:
    // ===== 유령 모습 =====
    // 로우폴리 천 유령(마네킹 대신 보인다). 다른 유령에게만 보이고 내 화면(1인칭)에서는 안 보인다.
    UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "Ghost|Look")
    TObjectPtr<UStaticMeshComponent> GhostBody;

    // 천 유령 메시. 생성자에서 불러오지 않고(패키징한 클라이언트가 시작하자마자 죽었다) BeginPlay에서 불러온다.
    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Look")
    TSoftObjectPtr<UStaticMesh> GhostBodyMesh;

    // 몸이 위아래로 둥실거리는 폭(cm)과 빠르기
    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Look", meta = (ClampMin = "0.0"))
    float BobHeight = 5.f;

    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Look", meta = (ClampMin = "0.0"))
    float BobSpeed = 2.2f;

    // 최고 속도로 날 때 앞으로 기우는 각도
    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Look", meta = (ClampMin = "0.0", ClampMax = "45.0"))
    float MoveLeanDegrees = 14.f;

    // 캡슐 바닥에서 몸을 띄우는 높이
    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Look")
    float BodyHoverHeight = 12.f;

    void UpdateGhostBodyMotion(float DeltaSeconds);
    float BobTime = 0.f;
    float CurrentLean = 0.f;

    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Placement")
    TSubclassOf<AGhostPlacementPreview> PlacementPreviewClass = nullptr;

    // 프롭 배치 성공 시 배치한 유령 본인만 들림(술래에게 위치가 드러나지 않게)
    UPROPERTY(EditDefaultsOnly, Category = "Sound")
    USoundBase* PlaceSound = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Sound", meta = (ClampMin = "0.0"))
    float PlaceSoundVolume = 1.0f;

    UPROPERTY()
    AGhostPlacementPreview* PlacementPreviewActor = nullptr;

    UPROPERTY()
    UStaticMesh* SelectedPreviewMesh = nullptr;

    UPROPERTY()
    FVector SelectedPreviewScale = FVector::OneVector;

    UPROPERTY()
    TSubclassOf<AActor> SelectedPropClass = nullptr;

    UPROPERTY(Replicated)
    bool bPlacementMode = false;

    UPROPERTY(Replicated)
    int32 PlacedCount = 0;

    UPROPERTY()
    int32 SelectedRespawnIndex = INDEX_NONE;

    UPROPERTY()
    float PlacementYaw = 0.f;

    UPROPERTY(EditDefaultsOnly, Replicated, Category = "Ghost|Placement")
    float PlacementCooldownSeconds = 10.0f;

    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Placement")
    int32 MaxPlacedObjects = 0; // 0 이하 = 무제한

    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Placement")
    float PlayerBlockRadius = 150.f;

    // 서버 검증: 고스트 위치로부터 이 거리 밖에는 배치 불가 (0 이하 = 제한 없음)
    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Placement")
    float MaxPlacementDistance = 5000.f;

    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Placement")
    float GroundSnapOffset = 2.f;

    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Placement")
    float PreviewGridSnap = 0.f;

    UPROPERTY(EditDefaultsOnly, Category = "Ghost|Placement")
    float PlacementRotationSpeedDegrees = 120.f;

    UPROPERTY(Replicated)
    float LastPlacementServerWorldTime = -1000.f;
};
