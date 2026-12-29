// Limited-range SDR Y'CbCr -> full-range B'G'R'A, no transfer curve.
#pragma once
#include "MagewellVideo.h"
#include <stdint.h>
#include <stddef.h>
namespace MwColor {
enum class Kind { NV12, YUY2, RGB32 };
struct Image { Kind kind; int width, height, stride; bool bottomUp; };
inline uint8_t clip(int x) { return uint8_t(x < 0 ? 0 : (x > 255 ? 255 : x)); }
inline void pair(uint8_t* out, int y0, int y1, int u, int v, bool sd=false) {
    const int b=(sd ? 516 : 541)*(u-128), r=(sd ? 409 : 459)*(v-128);
    const int g=(sd ? -100 : -55)*(u-128)+(sd ? -208 : -136)*(v-128);
    y0 = 298*(y0-16)+128; y1=298*(y1-16)+128;
    out[0]=clip((y0+b)>>8); out[1]=clip((y0+g)>>8); out[2]=clip((y0+r)>>8); out[3]=255;
    out[4]=clip((y1+b)>>8); out[5]=clip((y1+g)>>8); out[6]=clip((y1+r)>>8); out[7]=255;
}
inline bool convert(Image im, const uint8_t* src, size_t n, uint8_t* dst, size_t dstN) {
    const int w=im.width, h=im.height, step=im.stride;
    const bool sd=h<=576;
    if (!src || !dst || !MagewellVideo::validSize(w,h) ||
        (im.bottomUp && im.kind!=Kind::RGB32) ||
        step>32768 || step < w*(im.kind==Kind::NV12 ? 1 : im.kind==Kind::YUY2 ? 2 : 4) ||
        n < size_t(step)*(im.kind==Kind::NV12 ? h+h/2 : h) || dstN<size_t(w)*h*4) return false;
    for(int y=0;y<h;++y) {
        const auto* row=src+(im.bottomUp ? (h-1-y) : y)*step;
        auto* out=dst+y*w*4;
        if(im.kind==Kind::NV12) {
            const auto* uv=src+(h+y/2)*step;
            for(int x=0;x<w;x+=2) pair(out+x*4,row[x],row[x+1],uv[x],uv[x+1],sd);
        } else if(im.kind==Kind::YUY2) {
            for(int x=0;x<w;x+=2) {
                const auto* p=row+2*x;
                pair(out+4*x,p[0],p[2],p[1],p[3],sd);
            }
        } else {
            for(int x=0;x<w;++x) {
                out[4*x]=row[4*x]; out[4*x+1]=row[4*x+1]; out[4*x+2]=row[4*x+2]; out[4*x+3]=255;
            }
        }
    }
    return true;
}
}
