#pragma once
#include "CoreMinimal.h"
#include "MagewellVideo.h"
#include "MagewellMediaSource.h"

struct FMagewellOptions
{
    bool bDetect = false;
    FString Serial;
};

struct FMagewellSnapshot
{
    MagewellVideo::Mode Format;
    FMagewellCaptureStatus Status;
    bool bReady = false;
};

// Single producer, single game-thread consumer. The player provides a free sample
// for the latest frame. The exchange does not wait for the driver or render thread.
struct FMagewellSource
{
    virtual ~FMagewellSource() = default;
    virtual bool Read(TArray<uint8>& Destination, uint64& OutTime) = 0;
    virtual FMagewellSnapshot Snapshot() const = 0;
    static TUniquePtr<FMagewellSource> Start(MagewellVideo::Mode Format, bool bColourBars,
        const FMagewellOptions& Options = {});
};
