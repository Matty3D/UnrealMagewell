#pragma once
#include "CoreMinimal.h"
#include "MagewellVideo.h"

// Single producer, single game-thread consumer. The player provides a free sample
// for the latest frame. The exchange does not wait for the driver or render thread.
struct FMagewellSource
{
    virtual ~FMagewellSource() = default;
    virtual bool Read(TArray<uint8>& Destination, uint64& OutTime) = 0;
    static TUniquePtr<FMagewellSource> Start(MagewellVideo::Mode Format, bool bColourBars);
};
