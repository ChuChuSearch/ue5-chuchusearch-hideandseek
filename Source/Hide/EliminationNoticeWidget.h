#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "EliminationNoticeWidget.generated.h"

class UVerticalBox;
class UWidget;

// 화면 위쪽에 "○○ 님이 잡혔어요!" 알림을 잠깐 띄웠다가 사라지게 한다(모든 플레이어).
// WBP 없이 C++에서 그린다. 여러 명이 연달아 탈락하면 아래로 쌓인다.
UCLASS()
class HIDE_API UEliminationNoticeWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    void AddNotice(const FString& RunnerName, int32 RemainingRunners);

    // 일반 알림: [강조(노란 이름)][메시지][작은 부가 글] — 연결 끊김/복귀 안내 등
    void AddMessage(const FString& Highlight, const FString& Message, const FString& SubText,
        const FLinearColor& BorderColor, const FLinearColor& SubColor);

    // 알림을 이 위젯들(화면 위 시간 바, 강제 교체 경고 카드) 중 화면에 보이는 것의 가장 아래 끝 밑에 띄운다.
    // 둘 다 없으면 정해진 높이에 띄운다.
    void SetTopAnchors(UWidget* InPrimary, UWidget* InSecondary) { TopAnchors[0] = InPrimary; TopAnchors[1] = InSecondary; }

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
    void BuildTree();
    FSlateFontInfo MakeFont(int32 Size, const FLinearColor& OutlineColor, int32 OutlineSize) const;

    UPROPERTY(Transient)
    TObjectPtr<UVerticalBox> List;

    UPROPERTY(Transient)
    TArray<TObjectPtr<UWidget>> Entries;

    TArray<float> EntryAges;

    TWeakObjectPtr<UWidget> TopAnchors[2];
    float AppliedTop = -1.f;
    void UpdateListTop(const FGeometry& MyGeometry);

    UPROPERTY(Transient)
    TObjectPtr<UObject> BoldFont;
};
