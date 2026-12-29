// Portable tests: g++ -std=c++17 -O2 Tests/ConvertTests.cpp -o ConvertTests
#include "../Plugin/MagewellDirect/Source/MagewellDirect/Private/MagewellConvert.h"
#include "../Plugin/MagewellDirect/Source/MagewellDirect/Private/MagewellBars.h"
#include "../Plugin/MagewellDirect/Source/MagewellDirect/Private/MagewellSignal.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
#include <vector>
#include <chrono>
#include <cmath>
using namespace MwColor;
static void testModes() {
    using namespace MagewellVideo;
    Mode mode;
    assert(mode.valid() && mode.width==1920 && mode.height==1080 && mode.pitch()==7680);
    assert(mode.interval()==417083 && mode.matches(417014) && !mode.matches(416667));
    assert(mode.inRange(417014,417014)==417014 && mode.inRange(416667,417083)==417083);
    assert(!mode.inRange(0,500000) && !mode.inRange(500000,400000));
    for(const char* invalid : {"","0x2@1/1","2x3@1/1","4098x2160@60/1","2x2162@1/1","2x2@241/1",
        "2x2@1/2","2x2@0/1","2x2@1/0","2x2@-1/1","2x2@24","2x2@25/1&x","2x2@25/1 ",
        "2x2@2147483648/10000000","2x2@2147483647/1"," 2x2@1/1","2X2@1/1","2x2@1.0/1"})
        assert(!parseMode(invalid,mode));
    assert(parseMode(L"3840x2160@60000/1001",mode) && mode.interval()==166833);
    assert(parseMode("2x2@1/1",mode) && mode.interval()==10000000);
    assert(parseMode("4096x2160@240/1",mode) && mode.bytes()==35389440);
    for(const Mode m : {Mode{2,2}, Mode{720,480}, Mode{1280,720}, Mode{2048,1080}, Mode{2560,1440},
                        Mode{3840,2160}, Mode{4096,2160}}) {
        std::vector<uint8_t> frame(m.bytes()+1,0);
        MwCapture::renderBars(frame.data(),239,m);
        assert(frame[m.bytes()-1]==255 && frame.back()==0 && frame[m.bytes()-2]==255);
        MwCapture::renderBars(frame.data(),240,m);
        assert(frame[m.bytes()-2]==0 && frame[m.bytes()-m.pitch()]==255 && frame.back()==0);
    }
}
static void testStatus() {
    using namespace MagewellVideo;
    uint8_t channel[225]={1};
    memcpy(channel+207,"MW1234",6);
    char serial[17]{};
    assert(decodeSerial(channel,sizeof channel,serial) && !strcmp(serial,"MW1234"));
    assert(!decodeSerial(channel,224,serial) && serial[0]==0);
    assert(!validSerial("a&auto=1") && !validSerial("12345678901234567") && validSerial("A-01_2"));
    uint8_t report[59]={17};
    auto put=[&](int offset,int value){memcpy(report+offset,&value,4);};
    Mode selected;
    assert(!decodeSignal(report,sizeof report).usable(false,selected));
    assert(decodeSignal(report,58).state==Lock::Unknown);
    assert(decodeSignal(nullptr,0).usable(false,selected));
    assert(!decodeSignal(nullptr,0).usable(true,selected));
    put(1,2);
    assert(decodeSignal(report,sizeof report).state==Lock::Locking);
    put(1,3); put(13,3840); put(17,2160);
    for(const Mode rate : {Mode{},Mode{2,2,24,1},Mode{2,2,25,1},Mode{2,2,30000,1001},
        Mode{2,2,30,1},Mode{2,2,50,1},Mode{2,2,60000,1001},Mode{2,2,60,1}}) {
        put(30,int(rate.interval()));
        const auto signal=decodeSignal(report,sizeof report);
        assert(signal.detect(selected) && signal.usable(true,selected));
        assert(selected.numerator==rate.numerator && selected.denominator==rate.denominator);
        assert(selected.width==3840 && selected.height==2160);
    }
    put(30,417014);
    auto input=decodeSignal(report,sizeof report);
    assert(!input.usable(true,selected) && input.usable(false,selected)); // new input, fixed output
    assert(input.detect(selected) && selected.legacyRate());
    report[29]=1;
    assert(!decodeSignal(report,sizeof report).detect(selected));
    report[29]=0; report[42]=1;
    assert(!decodeSignal(report,sizeof report).detect(selected));
    report[42]=0; put(30,0);
    assert(!decodeSignal(report,sizeof report).detect(selected));
    put(30,166833); put(13,4097);
    assert(!decodeSignal(report,sizeof report).detect(selected));
    assert(selected.legacyRate());
    puts("PASS: USB status reports, serial, lock, loss, SDI rate detection and fixed-mode mismatch.");
}
int main() {
    testStatus();
    testModes();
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
    // SD limited-range BT.601 red and blue.
    const uint8_t packed[]={81,90,81,240,41,240,41,110};
    assert(convert({Kind::YUY2,2,2,4,false},packed,8,dst,16));
    assert(dst[2]>=254 && dst[0]<=1 && dst[1]<=1 && dst[8]>=254 && dst[10]<=1);
    const uint8_t planar[]={81,81,81,81,90,240};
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
