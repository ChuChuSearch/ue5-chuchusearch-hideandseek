#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "EscapeGuideWidget.generated.h"

class UBorder;
class UTextBlock;
class APasswordDoor;

// 탈출구(비밀번호) 안내 카드. 내 캐릭터가 탈출구 가까이 가면 화면 오른쪽 가운데에 뜬다.
// 단서 → 비밀번호 → 탈출 규칙과 입력 방법을 역할(러너/술래)에 맞게 알려 준다.
// 매 틱 내 캐릭터와 탈출구 거리를 보고 스스로 켜고 끈다.
UCLASS()
class HIDE_API UEscapeGuideWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    // 로비 연습용: 맞혀도 아무 일도 없다는 안내를 보여 준다
    void SetPracticeMode(bool bInPractice);

    // 비밀번호를 넣은 결과(맞은 개수, 성공, 다시 입력까지 남은 시간)를 카드에 보여 준다
    void ShowAttemptResult(int32 CorrectCount, bool bSuccess, double CooldownSeconds, int32 CodeLength);

    // G: 안내를 한 줄로 접기 / 다시 펴기. 고른 상태는 다음 실행에도 기억한다.
    void ToggleCollapsed();

    // 지금 화면에 카드가 떠 있는지(탈출구 근처)
    bool IsShowing() const { return State != EState::Hidden; }

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
    enum class EState : uint8
    {
        Hidden,
        RunnerFar,      // 러너, 탈출구 근처(아직 입력 거리 밖)
        RunnerNear,     // 러너, 바로 입력 가능
        RunnerHiding,   // 러너, 물체에 숨은 채(나와야 입력 가능)
        SeekerFar,
        SeekerNear,
    };

    void BuildTree();
    EState ResolveState();
    void ApplyState(EState NewState);

    UPROPERTY(Transient)
    TObjectPtr<UBorder> Card;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> ActionText;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> RulesText;

    // 오른쪽 위 "[G] 안내 접기/펴기"
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> ToggleText;

    UPROPERTY(Transient)
    TObjectPtr<class USizeBox> WidthBox;

    bool bCollapsed = false;
    void ApplyCollapsed();

    // 마지막 입력 결과 + 다시 입력까지 남은 시간
    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> ResultText;

    FString ResultHead;
    bool bResultSuccess = false;
    bool bHasResult = false;
    double CooldownEndTime = 0.0;
    int32 LastCooldownShown = -1;
    void RefreshResultText();
    FString BuildRules(bool bSeeker) const;

    UPROPERTY(Transient)
    TObjectPtr<UObject> BoldFont;

    UPROPERTY(Transient)
    TObjectPtr<UObject> LightFont;

    TArray<TWeakObjectPtr<APasswordDoor>> Doors;
    float DoorRefreshTimer = 0.f;

    EState State = EState::Hidden;
    bool bPracticeMode = false;
};
