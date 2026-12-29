#pragma once

#include "CoreMinimal.h"
#include "Misc/FrameRate.h"
#include "MediaSource.h"
#include "MagewellMediaSource.generated.h"

class UMediaPlayer;

UENUM(BlueprintType)
enum class EMagewellSignalState : uint8
{
    Inactive, Searching, NoDevice, MultipleDevices, StatusUnavailable, NoSignal, Unsupported, Locking, Locked
};

/** Current hardware readout. USB mode is populated only after DirectShow connects. */
USTRUCT(BlueprintType)
struct MAGEWELLDIRECT_API FMagewellCaptureStatus
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    EMagewellSignalState SignalState = EMagewellSignalState::Inactive;
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    FString DeviceSerial;
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    FIntPoint InputSize = FIntPoint::ZeroValue;
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    FFrameRate InputRate = FFrameRate(0,1);
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    bool bInterlaced = false;
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    bool bSegmentedFrame = false;
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    FIntPoint UsbSize = FIntPoint::ZeroValue;
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    FFrameRate UsbRate = FFrameRate(0,1);
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    FString PixelFormat;
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    bool bUsingFallback = false;
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    bool bReopenToMatch = false;
    UPROPERTY(BlueprintReadOnly, Category="Magewell")
    FString Summary;
};

UENUM(BlueprintType)
enum class EMagewellMediaInput : uint8
{
    SDI UMETA(DisplayName="Magewell SDI (Native DirectShow)"),
    ColourBars UMETA(DisplayName="Colour Bars (Internal)")
};

UENUM(BlueprintType)
enum class EMagewellResolution : uint8
{
    NTSC UMETA(DisplayName="720 × 480"),
    PAL UMETA(DisplayName="720 × 576"),
    HD UMETA(DisplayName="1280 × 720"),
    FullHD UMETA(DisplayName="1920 × 1080"),
    DCI2K UMETA(DisplayName="2048 × 1080"),
    QHD UMETA(DisplayName="2560 × 1440"),
    UHD UMETA(DisplayName="3840 × 2160"),
    DCI4K UMETA(DisplayName="4096 × 2160"),
    Custom
};

/** A progressive video source for Unreal Media Player and Media Plate. */
UCLASS(BlueprintType, meta=(DisplayName="Magewell Media Source"))
class MAGEWELLDIRECT_API UMagewellMediaSource final : public UMediaSource
{
    GENERATED_BODY()
public:
    /** Close and reopen the player after changing source settings. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell")
    EMagewellMediaInput Input = EMagewellMediaInput::SDI;

    /** Match the locked progressive SDI input once on Open. Reopen to adopt a new input mode.
        Resolution and Frame Rate below set the bars format if detection fails. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell", meta=(EditCondition="Input == EMagewellMediaInput::SDI"))
    bool bDetectOnOpen = false;

    /** Optional hardware serial number. Leave empty for a single connected device. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell", meta=(EditCondition="Input == EMagewellMediaInput::SDI"))
    FString DeviceSerial;

    /** Read the player's current local signal state without opening a device. */
    UFUNCTION(BlueprintPure, Category="Magewell", meta=(DisplayName="Get Magewell Capture Status"))
    static FMagewellCaptureStatus GetCaptureStatus(UMediaPlayer* Player);

    /** Requested USB output size. The device must support this size and frame rate together. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell")
    EMagewellResolution Resolution = EMagewellResolution::FullHD;

    /** Use even dimensions. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell", meta=(EditCondition="Resolution == EMagewellResolution::Custom", EditConditionHides, ClampMin="2", ClampMax="4096"))
    int32 CustomWidth = 1920;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell", meta=(EditCondition="Resolution == EMagewellResolution::Custom", EditConditionHides, ClampMin="2", ClampMax="2160"))
    int32 CustomHeight = 1080;

    /** Requested output rate from 1 to 240 fps. Use 60000/1001 for 59.94. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Magewell")
    FFrameRate FrameRate = FFrameRate(24000, 1001);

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
