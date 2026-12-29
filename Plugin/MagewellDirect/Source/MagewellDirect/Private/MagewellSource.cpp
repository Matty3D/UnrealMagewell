#include "MagewellSource.h"
#include "MagewellBars.h"
#include "HAL/Event.h"
#include "HAL/PlatformProcess.h"
#include "HAL/PlatformTime.h"
#include "HAL/Runnable.h"
#include "HAL/RunnableThread.h"
#include "Misc/ScopeLock.h"
#include <atomic>

#include "Windows/AllowWindowsPlatformTypes.h"
#include "Windows/AllowWindowsPlatformAtomics.h"
THIRD_PARTY_INCLUDES_START
#include <dshow.h>
#include <dvdmedia.h>
THIRD_PARTY_INCLUDES_END
#include "MagewellGraph.h"
#include "Windows/HideWindowsPlatformAtomics.h"
#include "Windows/HideWindowsPlatformTypes.h"

DEFINE_LOG_CATEGORY_STATIC(LogMagewellCapture, Log, All);

namespace MwCapture
{
static void writeLog(const char* Message)
{
    UE_LOG(LogMagewellCapture, Log, TEXT("%s"), ANSI_TO_TCHAR(Message));
}

class FSource final : public FMagewellSource, public FRunnable, public FrameSink
{
public:
    FSource(Mode InFormat, bool bTest, const FMagewellOptions& InOptions)
        : Format(InFormat), bBars(bTest), Options(InOptions)
    {
        Current.Format = Format;
        Current.bReady = bBars;
        if (!bBars) Current.Status.SignalState = EMagewellSignalState::Searching;
        Quit = FPlatformProcess::GetSynchEventFromPool(true);
        Worker = FRunnableThread::Create(this, TEXT("MagewellCapture"));
        if (!Worker)
        {
            Current.bReady = true;
            UE_LOG(LogMagewellCapture, Error, TEXT("Could not start capture thread."));
        }
    }

    ~FSource() override
    {
        Stop();
        if (Worker)
        {
            Worker->WaitForCompletion();
            delete Worker;
        }
        FPlatformProcess::ReturnSynchEventToPool(Quit);
    }

    void Stop() override { Quit->Trigger(); }

    FMagewellSnapshot Snapshot() const override
    {
        FScopeLock Lock(&StatusGuard);
        return Current;
    }

    bool Read(TArray<uint8>& Destination, uint64& OutTime) override
    {
        if (!Guard.TryLock()) return false;
        const uint64 Now = ::GetTickCount64();
        const bool bFresh = Destination.Num() == Pending.Num() && PendingTime != 0 &&
            Now - PendingTime < 1000 && bUsable.load();
        if (bFresh)
        {
            Swap(Destination, Pending);
            OutTime = PendingTime;
            PendingTime = 0;
        }
        Guard.Unlock();
        return bFresh;
    }

    uint32 Run() override
    {
        if (bBars)
        {
            AllocateBuffers();
            const double Epoch = FPlatformTime::Seconds();
            uint64 NextIndex = 0;
            do
            {
                // Recheck early wakes, skip missed frames and never accumulate rounding error.
                const double Elapsed = FPlatformTime::Seconds() - Epoch;
                const double Remaining = double(NextIndex) * Format.denominator / Format.numerator - Elapsed;
                if (Remaining > 0)
                {
                    if (Quit->Wait(uint32(FMath::CeilToInt(Remaining * 1000.0)))) break;
                    continue;
                }
                const uint64 Index = FMath::Max(NextIndex, uint64(Elapsed * Format.numerator / Format.denominator));
                renderBars(Back.GetData(), Index, Format);
                Publish(::GetTickCount64());
                NextIndex = Index + 1;
                if (Quit->Wait(0u)) break;
            } while (true);
            return 0;
        }

        if (!succeededAt(::CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM initialization"))
        {
            UpdateStatus({}, "", EMagewellSignalState::StatusUnavailable);
            return 1;
        }
        // Graph creation, mode changes, Stop and all releases stay in this COM apartment.
        do
        {
            Capture();
            bUsable.store(false);
            {
                FScopeLock Lock(&StatusGuard);
                Current.Status.UsbSize = FIntPoint::ZeroValue;
                Current.Status.UsbRate = FFrameRate(0,1);
                Current.Status.PixelFormat.Reset();
            }
        } while (!Quit->Wait(3000u));
        ::CoUninitialize();
        return 0;
    }

private:
    void AllocateBuffers()
    {
        FScopeLock Lock(&Guard);
        Back.SetNumUninitialized(Format.bytes());
        Pending.SetNumUninitialized(Format.bytes());
        PendingTime = 0;
    }

    void UpdateStatus(Signal Input, const char* Serial,
        EMagewellSignalState Missing = EMagewellSignalState::StatusUnavailable, const char* Connected = nullptr)
    {
        FMagewellCaptureStatus Status;
        Status.DeviceSerial = ANSI_TO_TCHAR(Serial);
        switch (Input.state)
        {
        case MagewellVideo::Lock::Locked: Status.SignalState = EMagewellSignalState::Locked; break;
        case MagewellVideo::Lock::Locking: Status.SignalState = EMagewellSignalState::Locking; break;
        case MagewellVideo::Lock::None: Status.SignalState = EMagewellSignalState::NoSignal; break;
        case MagewellVideo::Lock::Unsupported: Status.SignalState = EMagewellSignalState::Unsupported; break;
        default: Status.SignalState = Missing; break;
        }
        if (Input.state == MagewellVideo::Lock::Locked)
        {
            Status.InputSize = {Input.width,Input.height};
            Status.bInterlaced = Input.interlaced;
            Status.bSegmentedFrame = Input.segmented;
            Mode Timing;
            if (Input.detect(Timing)) Status.InputRate = FFrameRate(Timing.numerator,Timing.denominator);
            else if (Input.ticks > 0 && Input.ticks <= MAX_int32)
                Status.InputRate = FFrameRate(10000000,int32(Input.ticks));
        }
        Status.bReopenToMatch = Options.bDetect && (!bMatched || !Input.usable(true,Format));
        if (Connected)
        {
            Status.UsbSize = {Format.width,Format.height};
            Status.UsbRate = FFrameRate(Format.numerator,Format.denominator);
            Status.PixelFormat = ANSI_TO_TCHAR(Connected);
        }
        const bool bAllow = Connected && Input.usable(Options.bDetect,Format);
        if (!bAllow && bUsable.exchange(false))
        {
            FScopeLock Lock(&Guard);
            PendingTime = 0;
        }
        if (bAllow) bUsable.store(true);
        FScopeLock Lock(&StatusGuard);
        Current.Format = Format;
        Current.Status = MoveTemp(Status);
        Current.bReady = true;
    }

    void Capture()
    {
        UsbStatus Usb;
        Com<IMoniker> Selected;
        bool bAmbiguous = false;
        if (!findSource(Selected, Usb, TCHAR_TO_ANSI(*Options.Serial), bAmbiguous))
        {
            bProbed = true;
            UpdateStatus({}, "", bAmbiguous ? EMagewellSignalState::MultipleDevices : EMagewellSignalState::NoDevice);
            return;
        }
        Signal Input = Usb.read();
        if (!bProbed)
        {
            bProbed = true;
            if (Options.bDetect)
            {
                bMatched = Input.detect(Format);
                if (bMatched) report("Matched SDI input on Open: %dx%d %d/%d fps.",Format.width,
                    Format.height,Format.numerator,Format.denominator);
                else writeLog("No supported locked progressive SDI signal on Open. Lock the signal and reopen the plate.");
            }
        }
        UpdateStatus(Input,Usb.serial);
        if (Options.bDetect && !bMatched)
        {
            // Show a returning lock, but never choose a new mode without another Open.
            while (*Usb.serial && Input.state != MagewellVideo::Lock::Unknown && !Quit->Wait(250u))
            {
                Input = Usb.read();
                UpdateStatus(Input,Usb.serial);
            }
            return;
        }
        AllocateBuffers();
        for (const Kind PixelKind : { Kind::NV12, Kind::YUY2, Kind::RGB32 })
        {
            if (Quit->Wait(0u)) return;
            Graph Session(Format);
            if (!Session.setup(*this,Selected.p)) return;
            if (!Session.connect(PixelKind))
            {
                report("No usable %s connection for %dx%d at %d/%d fps.", label(PixelKind),
                    Format.width, Format.height, Format.numerator, Format.denominator);
                continue;
            }
            LastSample.store(::GetTickCount64());
            if (!succeededAt(Session.control->Run(), "Run")) continue;
            Input = Usb.read();
            UpdateStatus(Input,Usb.serial,EMagewellSignalState::StatusUnavailable,label(PixelKind));
            uint64 NextPoll = ::GetTickCount64() + 250;
            while (!Quit->Wait(50u))
            {
                if (!Session.eventsOK()) return;
                if (::GetTickCount64() >= NextPoll)
                {
                    Input = Usb.read();
                    UpdateStatus(Input,Usb.serial,EMagewellSignalState::StatusUnavailable,label(PixelKind));
                    NextPoll = ::GetTickCount64() + 250;
                }
                const uint64 Last = LastSample.load();
                if (::GetTickCount64() - Last >= 8000)
                {
                    report("No usable %s frames in eight seconds. Trying next format.", label(PixelKind));
                    break;
                }
            }
            bUsable.store(false);
            UpdateStatus(Input,Usb.serial);
        }
    }

    // DirectShow serializes delivery through Receiver's dataGuard. Convert directly
    // into the next upload buffer, without holding the game-thread exchange lock.
    void deliver(Image Source, const uint8_t* Pixels, size_t Length) override
    {
        const uint64 Now = ::GetTickCount64();
        if (!bUsable.load())
        {
            // The device may keep sending a no-signal graphic. Keep the graph alive
            // but let the player's existing one-second fallback timer expire.
            LastSample.store(Now);
            return;
        }
        if (MwColor::convert(Source, Pixels, Length, Back.GetData(), Back.Num()))
            Publish(Now);
        else
            skippedSample();
    }

    void skippedSample() override
    {
        if (++BadSamples == 1)
            UE_LOG(LogMagewellCapture, Warning, TEXT("Invalid capture sample. Check negotiated stride and length."));
    }

    void Publish(uint64 Time)
    {
        LastSample.store(Time);
        FScopeLock Lock(&Guard);
        if (!bUsable.load()) return;
        Swap(Back, Pending);
        PendingTime = Time;
    }

    Mode Format; // Worker-owned, fixed after the initial probe.
    const bool bBars;
    const FMagewellOptions Options;
    bool bProbed = false, bMatched = false;
    std::atomic<bool> bUsable{true};
    mutable FCriticalSection StatusGuard;
    FMagewellSnapshot Current;
    FCriticalSection Guard;
    TArray<uint8> Back, Pending;
    uint64 PendingTime = 0;
    std::atomic<uint64> LastSample{0};
    uint64 BadSamples = 0;
    FEvent* Quit = nullptr;
    FRunnableThread* Worker = nullptr;
};
}

TUniquePtr<FMagewellSource> FMagewellSource::Start(MagewellVideo::Mode Format, bool bColourBars,
    const FMagewellOptions& Options)
{
    if (!Format.valid()) return nullptr;
    return MakeUnique<MwCapture::FSource>(Format, bColourBars, Options);
}
