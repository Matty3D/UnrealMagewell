#include "MagewellMediaSource.h"
#include "MagewellVideo.h"
#include "MagewellSignal.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"

static bool GetMode(const UMagewellMediaSource& Source, MagewellVideo::Mode& Mode)
{
    if (Source.Input != EMagewellMediaInput::SDI && Source.Input != EMagewellMediaInput::ColourBars) return false;
    const FString Serial = Source.DeviceSerial.TrimStartAndEnd();
    if (Source.Input == EMagewellMediaInput::SDI && !Serial.IsEmpty() && !MagewellVideo::validSerial(*Serial)) return false;
    FIntPoint Size;
    switch (Source.Resolution)
    {
    case EMagewellResolution::NTSC: Size = {720, 480}; break;
    case EMagewellResolution::PAL: Size = {720, 576}; break;
    case EMagewellResolution::HD: Size = {1280, 720}; break;
    case EMagewellResolution::FullHD: Size = {1920, 1080}; break;
    case EMagewellResolution::DCI2K: Size = {2048, 1080}; break;
    case EMagewellResolution::QHD: Size = {2560, 1440}; break;
    case EMagewellResolution::UHD: Size = {3840, 2160}; break;
    case EMagewellResolution::DCI4K: Size = {4096, 2160}; break;
    case EMagewellResolution::Custom: Size = {Source.CustomWidth, Source.CustomHeight}; break;
    default: return false;
    }
    Mode = {Size.X, Size.Y, Source.FrameRate.Numerator, Source.FrameRate.Denominator};
    return Mode.valid();
}

FString UMagewellMediaSource::GetUrl() const
{
    MagewellVideo::Mode Mode;
    if (!GetMode(*this, Mode)) return FString();
    FString Url = bFallbackToColourBars ? TEXT("magewell://sdi") : TEXT("magewell://sdi-only");
    if (Input == EMagewellMediaInput::ColourBars) Url = TEXT("magewell://bars");
    // Resolve locally each time the plate opens. Multi-User sends the plate action,
    // so the operator and target can use the same asset with different local inputs.
    const FString Required = RequiredNodeId.TrimStartAndEnd();
    if (!Required.IsEmpty())
    {
        FString Local;
        FParse::Value(FCommandLine::Get(), TEXT("dc_node="), Local);
        if (!Required.Equals(Local, ESearchCase::IgnoreCase))
        {
            Url = bFallbackToColourBars ? TEXT("magewell://bars-node") : TEXT("magewell://idle");
        }
    }
    if (Mode.width != 1920 || Mode.height != 1080 || !Mode.legacyRate())
        Url.Appendf(TEXT("?mode=%dx%d@%d/%d"), Mode.width, Mode.height, Mode.numerator, Mode.denominator);
    if (Url.StartsWith(TEXT("magewell://sdi")))
    {
        const FString Serial = DeviceSerial.TrimStartAndEnd();
        if (bDetectOnOpen) Url += Url.Contains(TEXT("?")) ? TEXT("&auto=1") : TEXT("?auto=1");
        if (!Serial.IsEmpty())
        {
            Url += Url.Contains(TEXT("?")) ? TEXT("&serial=") : TEXT("?serial=");
            Url += Serial;
        }
    }
    return Url;
}

bool UMagewellMediaSource::Validate() const
{
    MagewellVideo::Mode Mode;
    return GetMode(*this, Mode);
}

FName UMagewellMediaSource::GetDesiredPlayerName() const
{
    return TEXT("MagewellDirect");
}
