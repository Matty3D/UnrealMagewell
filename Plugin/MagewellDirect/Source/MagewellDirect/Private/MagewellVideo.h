#pragma once
#include <stdint.h>

// 1080p BGRA8 output shared by the DirectShow worker and the Media Framework player.
namespace MagewellVideo
{
inline constexpr int Width = 1920;
inline constexpr int Height = 1080;
inline constexpr int Pitch = Width * 4;
inline constexpr int Bytes = Pitch * Height;
}
