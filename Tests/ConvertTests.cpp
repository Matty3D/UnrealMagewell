// Portable tests: g++ -std=c++17 -O2 Tests/ConvertTests.cpp -o ConvertTests
#include "../Plugin/MagewellDirect/Source/MagewellDirect/Private/MagewellConvert.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <chrono>
#include <cmath>
using namespace MwColor;
int main() {
    const uint8_t nv[]={16,235,0,0,235,16,0,0,128,128,0,0};
    uint8_t dst[16]={};
    Image im{Kind::NV12,2,2,4,false};
    assert(convert(im,nv,sizeof nv,dst,sizeof dst));
    const uint8_t expected[]={0,0,0,255,255,255,255,255,255,255,255,255,0,0,0,255};
    assert(!memcmp(dst,expected,sizeof dst));
    assert(!convert(im,nv,11,dst,sizeof dst));
    assert(!convert(im,nv,12,dst,15));
    assert(!convert({Kind::NV12,2,2,1,false},nv,12,dst,16));
    assert(!convert({Kind::YUY2,2,2,3,false},nv,12,dst,16));
    assert(!convert({Kind::NV12,3,2,4,false},nv,12,dst,16));
    assert(!convert({Kind::NV12,2,1,4,false},nv,12,dst,16));
    assert(!convert(im,nullptr,12,dst,16));
    const uint8_t rgb[]={9,8,7,0,6,5,4,0,3,2,1,0,2,1,0,0};
    assert(convert({Kind::RGB32,2,2,8,true},rgb,16,dst,16));
    assert(dst[0]==3&&dst[3]==255&&dst[8]==9&&dst[15]==255);
    const uint8_t packed[]={63,102,63,240,32,240,32,118};
    assert(convert({Kind::YUY2,2,2,4,false},packed,8,dst,16));
    assert(dst[2]>=254 && dst[0]<=1 && dst[1]<=1 && dst[8]>=254 && dst[10]<=1);
    const uint8_t planar[]={63,63,63,63,102,240};
    assert(convert({Kind::NV12,2,2,2,false},planar,6,dst,16));
    assert(dst[2]>=254 && dst[0]<=1 && dst[1]<=1 && dst[10]>=254);
    int cases=0;
    for(int y=16;y<=235;y+=3) for(int u=16;u<=240;u+=7) for(int v=16;v<=240;v+=7) {
        pair(dst,y,235,u,v);
        const double l=(y-16)*255.0/219.0;
        double b=l+1.8556*(u-128)*255.0/224.0;
        double r=l+1.5748*(v-128)*255.0/224.0;
        double g=(l-0.2126*r-0.0722*b)/0.7152;
        assert(abs(int(dst[0])-clip(int(round(b))))<=1);
        assert(abs(int(dst[1])-clip(int(round(g))))<=1);
        assert(abs(int(dst[2])-clip(int(round(r))))<=1);
        assert(dst[3]==255 && dst[7]==255);
        ++cases;
    }
    std::vector<uint8_t> src(1920*1080*3/2,128), pixels(1920*1080*4);
    auto start=std::chrono::steady_clock::now();
    for(int i=0;i<24;i++){
        src[i]=uint8_t(16+i);
        assert(convert({Kind::NV12,1920,1080,1920,false},src.data(),src.size(),pixels.data(),pixels.size()));
        assert(pixels.back()==255 && pixels[i*4]==(298*i+128)/256);
    }
    printf("PASS: %d colour vectors, NV12, YUY2, RGB32, row padding, bounds, 24 HD frames (%.1f ms total).\n",
        cases,std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count());
}
