#pragma once

#include "CoreMinimal.h"
#include "MediaSource.h"
#include "MagewellMediaSource.generated.h"

UENUM(BlueprintType)
enum class EMagewellMediaInput : uint8
{
    SDI UMETA(DisplayName="Magewell SDI (Native DirectShow)"),
    ColourBars UMETA(DisplayName="Colour Bars (Internal)")
};

/** A live 1920x1080p 24000/1001 source for Unreal Media Player and Media Plate. */
UCLASS(BlueprintType, meta=(DisplayName="Magewell Media Source"))
class MAGEWELLDIRECT_API UMagewellMediaSource final : public UMediaSource
{
    GENERATED_BODY()
public:
    /** Close and reopen the player after changing source settings. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell")
    EMagewellMediaInput Input = EMagewellMediaInput::SDI;

    /** Empty captures locally. Otherwise only the process with this -dc_node= may open the device. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell")
    FString RequiredNodeId;

    /** Show bars on other nodes and after one second without usable SDI samples. Capture keeps retrying. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell")
    bool bFallbackToColourBars = true;

    virtual FString GetUrl() const override;
    virtual bool Validate() const override;
    virtual FName GetDesiredPlayerName() const override;
};
