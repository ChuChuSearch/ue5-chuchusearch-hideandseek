#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "SeekerBlindWidget.generated.h"

class UBorder;
class UTextBlock;

// 숨는 시간(HideTime) 동안 술래 화면을 검게 가리는 막.
// "눈 감고 기다리는 중 · 숨는 사람들이 숨고 있어요 · 0:23 뒤 출발"
// 내 캐릭터가 술래이고 숨는 시간일 때만 보이고, 나머지 때는 숨는다(매 틱 GameState를 읽는다).
UCLASS()
class HIDE_API USeekerBlindWidget : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
    void BuildTree();
    void SetShown(bool bShow);

    UPROPERTY(Transient)
    TObjectPtr<UBorder> Curtain;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> TitleText;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> DetailText;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> CountText;

    UPROPERTY(Transient)
    TObjectPtr<UObject> BoldFont;

    int32 LastShownSeconds = -1;
    bool bShown = false;
};
