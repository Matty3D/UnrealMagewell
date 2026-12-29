#pragma once
#include <stdint.h>

// Shared by the portable tests, DirectShow worker and Media Framework player.
namespace MagewellVideo
{
inline bool validSize(int width, int height)
{
    return width >= 2 && width <= 4096 && height >= 2 && height <= 2160 &&
        !(width & 1) && !(height & 1);
}

struct Mode
{
    int width = 1920, height = 1080;
    int numerator = 24000, denominator = 1001;

    bool valid() const
    {
        return validSize(width, height) && denominator > 0 &&
            numerator >= denominator && numerator <= 240LL * denominator;
    }
    int pitch() const { return width * 4; }
    int bytes() const { return pitch() * height; }
    double fps() const { return double(numerator) / denominator; }
    int64_t interval() const { return (10000000LL * denominator + numerator / 2) / numerator; }
    bool legacyRate() const { return numerator * 1001LL == denominator * 24000LL; }
    bool matches(int64_t ticks) const
    {
        // Allow 100 ns rounding and the Magewell 23.98 representation only.
        const int64_t target = interval();
        return (ticks >= target - 1 && ticks <= target + 1) || (legacyRate() && ticks == 417014);
    }
    int64_t inRange(int64_t shortest, int64_t longest) const
    {
        if (shortest <= 0 || shortest > longest) return 0;
        const int64_t target = interval();
        const int64_t nearest = target < shortest ? shortest : target > longest ? longest : target;
        if (matches(nearest)) return nearest;
        return legacyRate() && shortest <= 417014 && longest >= 417014 ? 417014 : 0;
    }
};

// Parse ASCII digits directly in TCHAR or char without locale or sign coercion.
template<typename Char>
bool parseMode(const Char* text, Mode& result)
{
    auto number = [&text](int& value)
    {
        value = 0;
        while (*text >= '0' && *text <= '9')
        {
            const int digit = *text++ - '0';
            if (value > (INT32_MAX - digit) / 10) return false;
            value = value * 10 + digit;
        }
        return value > 0;
    };
    Mode parsed;
    if (!text || !number(parsed.width) || *text++ != 'x' || !number(parsed.height) ||
        *text++ != '@' || !number(parsed.numerator) || *text++ != '/' ||
        !number(parsed.denominator) || *text || !parsed.valid()) return false;
    result = parsed;
    return true;
}
}
