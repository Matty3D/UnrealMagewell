#pragma once
#include <string.h>
#include "MagewellVideo.h"

namespace MwCapture {
inline void renderBars(uint8_t* first, uint64_t index, const MagewellVideo::Mode& mode) {
    const int Width=mode.width, Height=mode.height, Pitch=mode.pitch();
    static const uint32_t colors[]={0xffeeeeee,0xffeeee00,0xff00eeee,0xff00ee00,
                                    0xffee00ee,0xffee0000,0xff0000ee,0xff121212};
    const int marker=(Width+239)/240;
    const int xpos=int(index%240)*Width/240;
    for(int x=0;x<Width;++x)memcpy(first+4*x,&colors[(x*8)/Width],4);
    for(int y=1;y<Height;++y)memcpy(first+y*Pitch,first,Pitch);
    for(int y=Height-(Height*96+1079)/1080;y<Height;++y){
        memset(first+y*Pitch,0,Pitch);
        for(int x=0;x<Width;++x)first[y*Pitch+x*4+3]=255;
        memset(first+y*Pitch+xpos*4,255,marker*4);
    }
}
}
