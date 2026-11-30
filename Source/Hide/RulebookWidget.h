#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "RulebookWidget.generated.h"

class UVerticalBox;

// F1 규칙서: 게임 전체 규칙을 한 화면(두 단)에 정리해 보여 준다. 로비와 게임 어디서나 F1로 열고 닫는다.
// 입력을 막지 않는 그림이라 열어 둔 채로도 움직일 수 있다. 화면이 작으면 통째로 줄여서 맞춘다.
UCLASS()
class HIDE_API URulebookWidget : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual TSharedRef<SWidget> RebuildWidget() override;

private:
    void BuildTree();
    void AddSection(UVerticalBox* Column, const FString& Heading, const FLinearColor& Color, const FString& Body);

    FSlateFontInfo MakeFont(bool bBold, int32 Size, int32 Outline) const;

    UPROPERTY(Transient)
    TObjectPtr<UObject> BoldFont;

    UPROPERTY(Transient)
    TObjectPtr<UObject> LightFont;
};
