#include "Modules/ModuleManager.h"
#include "MagewellSource.h"
#include "MagewellVideo.h"
#include "MagewellSignal.h"
#include "MediaPlayer.h"
#include "MediaPlayerFacade.h"
#include "Misc/ScopeLock.h"
#include "IMediaCache.h"
#include "IMediaControls.h"
#include "IMediaEventSink.h"
#include "IMediaModule.h"
#include "IMediaPlayer.h"
#include "IMediaPlayerFactory.h"
#include "IMediaTextureSample.h"
#include "IMediaTracks.h"
#include "IMediaView.h"
#include "MediaObjectPool.h"
#include "MediaSamples.h"
#include <atomic>

DEFINE_LOG_CATEGORY_STATIC(LogMagewellMedia, Log, All);

namespace MagewellMedia
{
const FGuid PlayerId(0x269a3f86, 0x9bfd4983, 0x840bde60, 0x99e19b1f);
bool ParseUrl(const FString& Url, FString& Route, MagewellVideo::Mode& Mode, FMagewellOptions& Options)
{
    Mode = {};
    Options = {};
    FString Query;
    if (Url.Split(TEXT("?"), &Route, &Query))
    {
        TArray<FString> Parts;
        Query.ParseIntoArray(Parts,TEXT("&"),false);
        bool bHasMode = false;
        if (Query.IsEmpty() || Parts.Num() > 3) return false;
        for (FString& Part : Parts)
        {
            if (!bHasMode && Part.RemoveFromStart(TEXT("mode="), ESearchCase::CaseSensitive))
            {
                if (!MagewellVideo::parseMode(*Part, Mode)) return false;
                bHasMode = true;
            }
            else if (!Options.bDetect && Part.Equals(TEXT("auto=1"), ESearchCase::CaseSensitive))
                Options.bDetect = true;
            else if (Options.Serial.IsEmpty() && Part.RemoveFromStart(TEXT("serial="), ESearchCase::CaseSensitive)
                && MagewellVideo::validSerial(*Part)) Options.Serial = Part;
            else return false;
        }
        if ((Options.bDetect || !Options.Serial.IsEmpty()) &&
            Route != TEXT("magewell://sdi") && Route != TEXT("magewell://sdi-only")) return false;
    }
    else Route = Url;
    return Route == TEXT("magewell://sdi") || Route == TEXT("magewell://sdi-only") ||
        Route == TEXT("magewell://bars") || Route == TEXT("magewell://bars-node") || Route == TEXT("magewell://idle");
}

// The pool returns a buffer for reuse only after the Media Texture has released it.
class FSample final : public IMediaTextureSample, public IMediaPoolable
{
public:
    MagewellVideo::Mode Mode;
    TArray<uint8> Pixels;
    FTimespan Time = FTimespan::Zero();

    const void* GetBuffer() override { return Pixels.GetData(); }
    FIntPoint GetDim() const override { return FIntPoint(Mode.width, Mode.height); }
    FIntPoint GetOutputDim() const override { return GetDim(); }
    FTimespan GetDuration() const override { return FTimespan(Mode.interval()); }
    EMediaTextureSampleFormat GetFormat() const override { return EMediaTextureSampleFormat::CharBGRA; }
    uint32 GetStride() const override { return Mode.pitch(); }
    FRHITexture* GetTexture() const override { return nullptr; }
    FMediaTimeStamp GetTime() const override { return FMediaTimeStamp(Time); }
    bool IsCacheable() const override { return false; }
    bool IsOutputSrgb() const override { return true; }
};

class FPlayer final : public IMediaPlayer, private IMediaControls, private IMediaTracks
{
public:
    explicit FPlayer(IMediaEventSink& InSink) : Sink(InSink) {}

    bool Open(const FString& InUrl, const IMediaOptions*) override
    {
        Close();
        FMagewellOptions Options;
        if (!ParseUrl(InUrl, Route, Mode, Options) || IsRunningDedicatedServer()) return false;
        Url = InUrl;
        if (Route != TEXT("magewell://idle"))
        {
            Pool = MakeUnique<TMediaObjectPool<FSample>>(4u);
            Source = FMagewellSource::Start(Mode, Route == TEXT("magewell://bars") || Route == TEXT("magewell://bars-node"), Options);
            if (!Source)
            {
                Pool.Reset();
                Url.Reset();
                return false;
            }
        }
        Started = FPlatformTime::Seconds();
        LastInput = Started;
        bFallback = Route == TEXT("magewell://bars-node");
        if (bFallback) UE_LOG(LogMagewellMedia, Log, TEXT("Colour bars on non-target machine. No camera opened."));
        Frames = 0;
        TimeTicks = 0;
        bSelected = true;
        if (Options.bDetect)
        {
            State = EMediaState::Preparing;
            return true;
        }
        FinishOpen();
        return true;
    }

    void FinishOpen()
    {
        State = EMediaState::Paused;
        UE_LOG(LogMagewellMedia, Log, TEXT("Opened %s. %s. %s"), *Url, *GetInfo(),
            Source ? TEXT("Waiting for first sample.") : TEXT("Node does not match. No device opened."));
        Sink.ReceiveMediaEvent(EMediaEvent::TracksChanged);
        Sink.ReceiveMediaEvent(EMediaEvent::MediaOpened);
    }

    void TickInput(FTimespan, FTimespan) override
    {
        if (!Source || (Route != TEXT("magewell://sdi") && Route != TEXT("magewell://sdi-only"))) return;
        const auto ViewState = Source->Snapshot();
        {
            FScopeLock Lock(&StatusGuard);
            Status = ViewState.Status;
        }
        if (State == EMediaState::Preparing && ViewState.bReady)
        {
            // No samples or track events before this session's mode has been chosen.
            Mode = ViewState.Format;
            FinishOpen();
        }
    }

    FMagewellCaptureStatus ReadStatus() const
    {
        FScopeLock Lock(&StatusGuard);
        auto Result = Status;
        Result.bUsingFallback = bFallback.load();
        const FString StateName = StaticEnum<EMagewellSignalState>()->GetNameStringByValue(int64(Result.SignalState));
        auto Describe = [](FIntPoint Size, FFrameRate Rate, const TCHAR* Scan) -> FString
        {
            if (Size.X <= 0 || Size.Y <= 0 || Rate.Numerator <= 0) return TEXT("—");
            return FString::Printf(TEXT("%d×%d%s %.3f"),Size.X,Size.Y,Scan,Rate.AsDecimal());
        };
        Result.Summary = FString::Printf(TEXT("%s  |  %s  |  SDI %s  |  USB %s %s%s%s"),
            Result.DeviceSerial.IsEmpty() ? TEXT("Magewell") : *Result.DeviceSerial, *StateName,
            *Describe(Result.InputSize,Result.InputRate,Result.bSegmentedFrame ? TEXT("PsF") :
                Result.bInterlaced ? TEXT("i") : TEXT("p")),
            *Describe(Result.UsbSize,Result.UsbRate,TEXT("p")), *Result.PixelFormat,
            Result.bUsingFallback ? TEXT("  |  Fallback bars") : TEXT(""),
            Result.bReopenToMatch ? TEXT("  |  Reopen with a locked progressive input") : TEXT(""));
        return Result;
    }

    bool Open(const TSharedRef<FArchive, ESPMode::ThreadSafe>&, const FString&, const IMediaOptions*) override
    {
        return false;
    }

    void Close() override
    {
        if (State == EMediaState::Closed) return;
        State = EMediaState::Closed;
        Bars.Reset();
        bFallback = false;
        Source.Reset();
        {
            FScopeLock Lock(&StatusGuard);
            Status = {};
        }
        Samples.FlushSamples();
        Pool.Reset();
        UE_LOG(LogMagewellMedia, Log, TEXT("Closed %s after %lld samples."), *Url, Frames.load());
        Url.Reset();
        bSelected = false;
        TimeTicks = 0;
        Sink.ReceiveMediaEvent(EMediaEvent::TracksChanged);
        Sink.ReceiveMediaEvent(EMediaEvent::MediaClosed);
    }

    void TickFetch(FTimespan, FTimespan) override
    {
        // Pause holds the picture. The worker continues replacing its single pending
        // frame, so resume goes straight to live video without a catch-up queue.
        if (!Source || !bSelected || State != EMediaState::Playing) return;
        TSharedPtr<FSample> Sample = Pool->AcquireShared(false);
        uint64 CaptureTime = 0;
        if (!Sample) return;
        Sample->Mode = Mode;
        if (Sample->Pixels.Num() != Mode.bytes()) Sample->Pixels.SetNumUninitialized(Mode.bytes());
        const double Now = FPlatformTime::Seconds();
        if (Source->Read(Sample->Pixels, CaptureTime))
        {
            LastInput = Now;
            if (Bars)
            {
                Bars.Reset();
                bFallback = false;
                UE_LOG(LogMagewellMedia, Log, TEXT("Live capture samples resumed. Stopped fallback bars."));
            }
        }
        else
        {
            if (Route != TEXT("magewell://sdi") || Now - LastInput < 1.0) return;
            if (!Bars)
            {
                Bars = FMagewellSource::Start(Mode, true);
                bFallback = true;
                UE_LOG(LogMagewellMedia, Log, TEXT("No camera samples for one second. Showing fallback colour bars while capture retries."));
            }
            if (!Bars || !Bars->Read(Sample->Pixels, CaptureTime)) return;
        }
        Sample->Time = FTimespan::FromSeconds(Now - Started);
        TimeTicks = Sample->Time.GetTicks();
        Samples.AddVideo(Sample.ToSharedRef());
        if (++Frames == 1)
            UE_LOG(LogMagewellMedia, Log, TEXT("First %dx%d BGRA sample from %s."), Mode.width, Mode.height, *Url);
    }

    IMediaCache& GetCache() override { return Cache; }
    IMediaControls& GetControls() override { return *this; }
    IMediaSamples& GetSamples() override { return Samples; }
    IMediaTracks& GetTracks() override { return *this; }
    IMediaView& GetView() override { return View; }
    FGuid GetPlayerPluginGUID() const override { return PlayerId; }
    FString GetUrl() const override { return Url; }
    FString GetInfo() const override
    {
        return FString::Printf(TEXT("Magewell Direct | %dx%dp %d/%d fps | BGRA8 | video only"),
            Mode.width, Mode.height, Mode.numerator, Mode.denominator);
    }
    FString GetStats() const override
    {
        return FString::Printf(TEXT("%s | Video samples submitted: %lld"), *ReadStatus().Summary, Frames.load());
    }

private:
    bool CanControl(EMediaControl Control) const override
    {
        return (Control == EMediaControl::Pause && State == EMediaState::Playing) ||
               (Control == EMediaControl::Resume && State == EMediaState::Paused);
    }
    FTimespan GetDuration() const override { return State == EMediaState::Closed ? FTimespan::Zero() : FTimespan::MaxValue(); }
    float GetRate() const override { return State == EMediaState::Playing ? 1.0f : 0.0f; }
    EMediaState GetState() const override { return State.load(); }
    EMediaStatus GetStatus() const override { return EMediaStatus::None; }
    TRangeSet<float> GetSupportedRates(EMediaRateThinning) const override
    {
        TRangeSet<float> Rates;
        Rates.Add(TRange<float>(0.0f));
        Rates.Add(TRange<float>(1.0f));
        return Rates;
    }
    FTimespan GetTime() const override { return FTimespan(TimeTicks.load()); }
    bool IsLooping() const override { return false; }
    bool Seek(const FTimespan&) override { return false; }
    bool SetLooping(bool bLoop) override { return !bLoop; }
    bool SetRate(float Rate) override
    {
        if (State == EMediaState::Closed || State == EMediaState::Preparing || (Rate != 0.0f && Rate != 1.0f)) return false;
        if (Rate == GetRate()) return true;
        State = Rate == 1.0f ? EMediaState::Playing : EMediaState::Paused;
        Sink.ReceiveMediaEvent(Rate == 1.0f ? EMediaEvent::PlaybackResumed : EMediaEvent::PlaybackSuspended);
        return true;
    }

    bool IsVideo(EMediaTrackType Type, int32 Index) const
    {
        return Type == EMediaTrackType::Video && Index == 0 && State != EMediaState::Closed && State != EMediaState::Preparing;
    }
    bool GetAudioTrackFormat(int32, int32, FMediaAudioTrackFormat&) const override { return false; }
    int32 GetNumTracks(EMediaTrackType Type) const override { return IsVideo(Type, 0) ? 1 : 0; }
    int32 GetNumTrackFormats(EMediaTrackType Type, int32 Index) const override { return IsVideo(Type, Index) ? 1 : 0; }
    int32 GetSelectedTrack(EMediaTrackType Type) const override { return IsVideo(Type, 0) && bSelected ? 0 : INDEX_NONE; }
    FText GetTrackDisplayName(EMediaTrackType Type, int32 Index) const override { return FText::FromString(GetTrackName(Type, Index)); }
    int32 GetTrackFormat(EMediaTrackType Type, int32 Index) const override { return IsVideo(Type, Index) ? 0 : INDEX_NONE; }
    FString GetTrackLanguage(EMediaTrackType, int32) const override { return FString(); }
    FString GetTrackName(EMediaTrackType Type, int32 Index) const override
    {
        return IsVideo(Type, Index) ? TEXT("Magewell Video") : TEXT("");
    }
    bool GetVideoTrackFormat(int32 Index, int32 Format, FMediaVideoTrackFormat& Out) const override
    {
        if (!IsVideo(EMediaTrackType::Video, Index) || Format != 0) return false;
        Out.Dim = FIntPoint(Mode.width, Mode.height);
        Out.FrameRate = float(Mode.fps());
        Out.FrameRates = TRange<float>(Out.FrameRate);
        Out.TypeName = TEXT("BGRA");
        return true;
    }
    bool SelectTrack(EMediaTrackType Type, int32 Index) override
    {
        if (Type != EMediaTrackType::Video) return Index == INDEX_NONE;
        if (Index != INDEX_NONE && !IsVideo(Type, Index)) return false;
        bSelected = Index == 0;
        return true;
    }
    bool SetTrackFormat(EMediaTrackType Type, int32 Index, int32 Format) override
    {
        return IsVideo(Type, Index) && Format == 0;
    }

    IMediaEventSink& Sink;
    IMediaCache Cache;
    IMediaView View;
    FMediaSamples Samples{1, 1};
    mutable FCriticalSection StatusGuard;
    FMagewellCaptureStatus Status;
    TUniquePtr<TMediaObjectPool<FSample>> Pool;
    TUniquePtr<FMagewellSource> Source;
    TUniquePtr<FMagewellSource> Bars;
    FString Url;
    FString Route;
    MagewellVideo::Mode Mode;
    double Started = 0;
    double LastInput = 0;
    std::atomic<bool> bFallback{false};
    std::atomic<EMediaState> State{EMediaState::Closed};
    std::atomic<bool> bSelected{false};
    std::atomic<int64> Frames{0}, TimeTicks{0};
};

class FModule final : public IModuleInterface, public IMediaPlayerFactory
{
public:
    void StartupModule() override
    {
        FModuleManager::LoadModuleChecked<IMediaModule>(TEXT("Media")).RegisterPlayerFactory(*this);
    }
    void ShutdownModule() override
    {
        if (IMediaModule* Media = FModuleManager::GetModulePtr<IMediaModule>(TEXT("Media")))
            Media->UnregisterPlayerFactory(*this);
    }
    bool CanPlayUrl(const FString& Url, const IMediaOptions*, TArray<FText>*, TArray<FText>*) const override
    {
        FString Route;
        MagewellVideo::Mode Mode;
        FMagewellOptions Options;
        return ParseUrl(Url, Route, Mode, Options);
    }
    TSharedPtr<IMediaPlayer, ESPMode::ThreadSafe> CreatePlayer(IMediaEventSink& Sink) override
    {
        return MakeShared<FPlayer, ESPMode::ThreadSafe>(Sink);
    }
    FName GetPlayerName() const override { return TEXT("MagewellDirect"); }
    FText GetDisplayName() const override { return NSLOCTEXT("Magewell", "Player", "Magewell Direct"); }
    FGuid GetPlayerPluginGUID() const override { return PlayerId; }
    const TArray<FString>& GetSupportedPlatforms() const override
    {
        static const TArray<FString> Platforms{TEXT("Windows")};
        return Platforms;
    }
    bool SupportsFeature(EMediaFeature Feature) const override
    {
        return Feature == EMediaFeature::VideoSamples || Feature == EMediaFeature::VideoTracks;
    }
};
}

IMPLEMENT_MODULE(MagewellMedia::FModule, MagewellDirect)

FMagewellCaptureStatus UMagewellMediaSource::GetCaptureStatus(UMediaPlayer* Player)
{
    if (!IsValid(Player)) return {};
    const auto Native = Player->GetPlayerFacade()->GetPlayer();
    if (!Native || Native->GetPlayerPluginGUID() != MagewellMedia::PlayerId) return {};
    return static_cast<MagewellMedia::FPlayer*>(Native.Get())->ReadStatus();
}
