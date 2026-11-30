#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "RuleTipWidget.generated.h"

class UBorder;
class UTextBlock;

// 게임 중 규칙 안내 카드(화면 왼쪽 위쪽). 규칙을 처음 만나는 순간에 한 장씩 잠깐 보여 준다.
// - bOnceEver: 게임을 켜 둔 동안 한 번만(판이 바뀌어도 다시 안 뜬다). 전체 규칙은 F1 규칙서에 있다.
// - 아니면 이번 판에서 한 번만(새 판이 시작되면 ResetForNewGame으로 다시 보일 수 있다).
// 여러 장이 한꺼번에 오면 줄을 세워 차례로 보여 준다.
UCLASS()
class HIDE_API URuleTipWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    // Key: 안내 이름(중복 방지/기록용). Body: 줄마다 "\n"으로 직접 나눈 짧은 문장들.
    void ShowTip(FName Key, const FString& Title, const FString& Body, bool bOnceEver);

    // 이번 판에서 이 안내를 이미 띄웠는지(줄 서 있는 것 포함)
    bool WasQueued(FName Key) const { return QueuedKeys.Contains(Key); }

    // 새 판: 판마다 한 번 보여 주는 안내를 다시 보일 수 있게 하고 남은 줄을 비운다
    void ResetForNewGame();

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
    struct FTip
    {
        FString Title;
        FString Body;
    };

    void BuildTree();
    void ShowNext();

    UPROPERTY(Transient)
    TObjectPtr<UBorder> Card;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> TitleText;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> BodyText;

    UPROPERTY(Transient)
    TObjectPtr<UObject> BoldFont;

    UPROPERTY(Transient)
    TObjectPtr<UObject> LightFont;

    TArray<FTip> Queue;
    TSet<FName> QueuedKeys;

    // 지금 보이는 카드의 남은 시간 / 처음 떠오른 뒤 지난 시간
    float ShowRemain = 0.f;
    float ShowElapsed = 0.f;
    float AppliedTop = -1.f;
};
