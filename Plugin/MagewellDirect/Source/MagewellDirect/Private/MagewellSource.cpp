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
    FSource(Mode InFormat, bool bTest) : Format(InFormat), bBars(bTest)
    {
        Back.SetNumUninitialized(Format.bytes());
        Pending.SetNumUninitialized(Format.bytes());
        Quit = FPlatformProcess::GetSynchEventFromPool(true);
        Worker = FRunnableThread::Create(this, TEXT("MagewellCapture"));
        if (!Worker)
        {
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

    bool Read(TArray<uint8>& Destination, uint64& OutTime) override
    {
        if (Destination.Num() != Format.bytes() || !Guard.TryLock()) return false;
        const uint64 Now = ::GetTickCount64();
        const bool bFresh = PendingTime != 0 && Now - PendingTime < 1000;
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

        if (!succeededAt(::CoInitializeEx(nullptr, COINIT_MULTITHREADED), "COM initialization")) return 1;
        // Graph creation, mode changes, Stop and all releases stay in this COM apartment.
        do
        {
            Capture();
        } while (!Quit->Wait(3000u));
        ::CoUninitialize();
        return 0;
    }

private:
    void Capture()
    {
        for (const Kind PixelKind : { Kind::NV12, Kind::YUY2, Kind::RGB32 })
        {
            if (Quit->Wait(0u)) return;
            Graph Session(Format);
            if (!Session.setup(*this)) return;
            if (!Session.connect(PixelKind))
            {
                report("No usable %s connection for %dx%d at %d/%d fps.", label(PixelKind),
                    Format.width, Format.height, Format.numerator, Format.denominator);
                continue;
            }
            LastSample.store(::GetTickCount64());
            if (!succeededAt(Session.control->Run(), "Run")) continue;
            while (!Quit->Wait(50u))
            {
                if (!Session.eventsOK()) return;
                const uint64 Last = LastSample.load();
                if (::GetTickCount64() - Last >= 8000)
                {
                    report("No usable %s frames in eight seconds. Trying next format.", label(PixelKind));
                    break;
                }
            }
        }
    }

    // DirectShow serializes delivery through Receiver's dataGuard. Convert directly
    // into the next upload buffer, without holding the game-thread exchange lock.
    void deliver(Image Source, const uint8_t* Pixels, size_t Length) override
    {
        const uint64 Now = ::GetTickCount64();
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
        Swap(Back, Pending);
        PendingTime = Time;
    }

    const Mode Format;
    const bool bBars;
    FCriticalSection Guard;
    TArray<uint8> Back, Pending;
    uint64 PendingTime = 0;
    std::atomic<uint64> LastSample{0};
    uint64 BadSamples = 0;
    FEvent* Quit = nullptr;
    FRunnableThread* Worker = nullptr;
};
}

TUniquePtr<FMagewellSource> FMagewellSource::Start(MagewellVideo::Mode Format, bool bColourBars)
{
    if (!Format.valid()) return nullptr;
    return MakeUnique<MwCapture::FSource>(Format, bColourBars);
}
