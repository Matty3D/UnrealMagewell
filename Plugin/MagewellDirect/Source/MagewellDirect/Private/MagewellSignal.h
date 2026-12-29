#pragma once
#include "MagewellVideo.h"
#include <string.h>
#include <numeric>
#include <initializer_list>

namespace MagewellVideo
{
// Read-only USB feature report layout documented by MWCapture SDK 3.3.1.
// Offsets include the Windows HID report ID. Decode packed integers without
// unaligned loads. Only the serial number and signal timing fields are used.
constexpr uint8_t ChannelReport = 1, SignalReport = 17;
enum class Lock { None, Unsupported, Locking, Locked, Unknown };

struct Signal
{
    Lock state = Lock::Unknown;
    int width = 0, height = 0;
    uint32_t ticks = 0;
    bool interlaced = false, segmented = false;

    bool detect(Mode& out) const
    {
        if (state != Lock::Locked || interlaced || segmented || !validSize(width,height) ||
            ticks < 41666 || ticks > 10000000) return false;
        // Preserve standard rational rates despite the device's 100 ns rounding.
        for (int rate : {24,30,48,60,120,240})
        {
            const Mode fractional{width,height,rate*1000,1001};
            if (fractional.matches(ticks)) { out = fractional; return true; }
        }
        const Mode whole{width,height,int((10000000 + ticks/2)/ticks),1};
        if (whole.valid() && whole.matches(ticks)) { out = whole; return true; }
        const int divisor = std::gcd(10000000,int(ticks));
        const Mode exact{width,height,10000000/divisor,int(ticks)/divisor};
        if (!exact.valid()) return false;
        out = exact;
        return true;
    }
    bool usable(bool automatic, const Mode& selected) const
    {
        // Manual capture still works on devices without the USB status interface.
        if (!automatic) return state == Lock::Unknown || state == Lock::Locked;
        return state == Lock::Locked && !interlaced && !segmented &&
            selected.width == width && selected.height == height && selected.matches(ticks);
    }
};

inline Signal decodeSignal(const uint8_t* data, size_t count)
{
    Signal result;
    if (!data || count < 59 || data[0] != SignalReport) return result;
    auto field = [data](int pos) { uint32_t n; memcpy(&n,data+pos,sizeof(n)); return n; };
    if (field(1) > 3) return result;
    result.state = Lock(field(1));
    if (result.state == Lock::Locked)
    {
        result.width = int(field(13));
        result.height = int(field(17));
        result.interlaced = data[29] != 0;
        result.ticks = field(30);
        result.segmented = data[42] != 0;
    }
    return result;
}

template<class Char> bool validSerial(const Char* text)
{
    if (!text || !*text) return false;
    for (int i=0; text[i]; ++i)
    {
        const auto c = text[i];
        if (i>=16 || !((c>='0' && c<='9') || (c>='A' && c<='Z') ||
            (c>='a' && c<='z') || c=='-' || c=='_')) return false;
    }
    return true;
}

inline bool decodeSerial(const uint8_t* data, size_t count, char (&serial)[17])
{
    serial[0] = 0;
    if (!data || count < 225 || data[0] != ChannelReport) return false;
    memcpy(serial,data+207,16);
    serial[16] = 0;
    if (validSerial(serial)) return true;
    serial[0] = 0;
    return false;
}
}
