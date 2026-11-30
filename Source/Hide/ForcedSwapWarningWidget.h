#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "ForcedSwapWarningWidget.generated.h"

class UBorder;
class UTextBlock;
class UWidget;

// 강제 교체 경고 카드(위쪽 시간 바 바로 아래).
// - 1페이즈 끝나기 조금 전: 물체에 숨어 있는 러너에게 "곧 강제 교체" 예고
// - 강제 교체 단계: 옮겨야 하는 러너에게는 빨간 경고 + 남은 시간, 나머지 사람에게는 무슨 일인지 설명
// 왜 바꿔야 하는지(한 물체에만 계속 숨어 있지 않게)도 함께 보여 준다.
// 매 틱 GameState 단계와 내 캐릭터를 읽어서 스스로 켜고 끈다.
UCLASS()
class HIDE_API UForcedSwapWarningWidget : public UUserWidget
{
    GENERATED_BODY()

public:
    // 서버가 알려 준 "지금 숨은 물체를 옮겨야 함" 여부(강제 교체 단계에서만 의미 있음)
    void SetMustMove(bool bInMustMove) { bMustMove = bInMustMove; }

    // 카드를 이 위젯(시간 바) 바로 아래에 띄운다
    void SetTopAnchor(UWidget* InAnchor) { TopAnchor = InAnchor; }

    // 경고 카드(다른 알림을 이 아래로 내릴 때 쓴다. 숨어 있으면 Collapsed)
    UWidget* GetCardWidget() const;

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;
    virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;

private:
    enum class EMode : uint8
    {
        Hidden,
        PreWarn,     // 1페이즈 끝나기 직전, 물체에 숨은 러너
        MustMove,    // 강제 교체 중, 옮겨야 하는 러너
        RunnerSafe,  // 강제 교체 중, 이미 괜찮은 러너
        Seeker,      // 강제 교체 중, 술래
        Observer,    // 강제 교체 중, 유령 등 그 밖의 사람
    };

    void BuildTree();
    EMode ResolveMode(int32& OutSeconds) const;
    void ApplyMode(EMode NewMode);
    void UpdateTop(const FGeometry& MyGeometry);

    UPROPERTY(Transient)
    TObjectPtr<UBorder> Card;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> TitleText;

    UPROPERTY(Transient)
    TObjectPtr<UTextBlock> ReasonText;

    UPROPERTY(Transient)
    TObjectPtr<UObject> BoldFont;

    UPROPERTY(Transient)
    TObjectPtr<UObject> LightFont;

    TWeakObjectPtr<UWidget> TopAnchor;
    float AppliedTop = -1.f;

    EMode Mode = EMode::Hidden;
    int32 LastSeconds = -1;
    bool bMustMove = false;
    float PulseTime = 0.f;
};
