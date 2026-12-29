// Windows SDK test. No camera, level, or system-wide filter registration.
#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <dshow.h>
#include <dvdmedia.h>
#include <cassert>
#include <vector>
#include "../Plugin/MagewellDirect/Source/MagewellDirect/Private/MagewellGraph.h"

namespace MwCapture {
static void writeLog(const char* message) { puts(message); }
}

using namespace MwCapture;
using namespace MagewellVideo;

struct TestOutput final : FrameSink {
    explicit TestOutput(int bytes) : pixels(bytes) {}
    std::vector<uint8_t> pixels;
    int frames=0, dropped=0;
    void skippedSample() override { ++dropped; }
    void deliver(Image image, const uint8_t* data, size_t length) override {
        if (MwColor::convert(image,data,length,pixels.data(),pixels.size())) ++frames;
        else skippedSample();
    }
};

static void testSamples(Mode mode, int64_t interval, int64_t mismatch, int padding=0) {
    const int Width=mode.width, Height=mode.height, Pitch=mode.pitch()+padding;
    const int Bytes=Pitch*Height;
    assert(mode.matches(interval) && !mode.matches(mismatch));
    assert(mode.inRange(interval,interval)==interval && !mode.inRange(mismatch,mismatch));
    TestOutput target(mode.bytes());
    Com<Receiver> filter;
    filter.p = new Receiver(target,mode);
    Com<IMemAllocator> allocator;
    assert(filter->GetAllocator(allocator.put()) == S_OK);
    ALLOCATOR_PROPERTIES request{1,Bytes,1,0}, actual{};
    assert(allocator->SetProperties(&request,&actual)==S_OK && actual.cbBuffer>=Bytes);
    assert(allocator->Commit()==S_OK);
    Com<IMediaSample> sample;
    assert(allocator->GetBuffer(sample.put(),nullptr,nullptr,0)==S_OK);
    BYTE* src=nullptr;
    assert(sample->GetPointer(&src)==S_OK);
    assert(filter->Receive(sample.p)==VFW_E_WRONG_STATE);
    assert(filter->Run(0)==S_OK);
    VIDEOINFOHEADER2 header{};
    auto& bm=header.bmiHeader;
    bm.biSize=sizeof(bm);
    bm.biWidth=Width;
    bm.biHeight=Height;
    AM_MEDIA_TYPE mt{};
    mt.majortype=MEDIATYPE_Video;
    mt.subtype=MEDIASUBTYPE_NV12;
    mt.formattype=FORMAT_VideoInfo2;
    mt.pbFormat=reinterpret_cast<BYTE*>(&header);
    mt.cbFormat=sizeof(header);
    header.AvgTimePerFrame=mismatch;
    assert(filter->QueryAccept(&mt)==S_FALSE);
    assert(filter->ReceiveConnection(filter.p,&mt)==VFW_E_TYPE_NOT_ACCEPTED);
    header.AvgTimePerFrame=interval;
    assert(filter->QueryAccept(&mt)==S_OK);
    bm.biWidth+=2;
    assert(filter->QueryAccept(&mt)==S_FALSE);
    bm.biWidth-=2;
    bm.biSizeImage=Width*Height*3/2-1;
    assert(filter->QueryAccept(&mt)==S_FALSE);
    bm.biSizeImage=0;
    header.dwInterlaceFlags=AMINTERLACE_IsInterlaced;
    assert(filter->QueryAccept(&mt)==S_FALSE);
    header.dwInterlaceFlags=0;
    assert(filter->ReceiveConnection(filter.p,&mt)==S_OK);
    assert(filter->Disconnect()==S_OK);
    for (const auto subtype : {MEDIASUBTYPE_NV12, MEDIASUBTYPE_YUY2, MEDIASUBTYPE_RGB32}) {
        mt.subtype=subtype;
        const bool nv=subtype==MEDIASUBTYPE_NV12;
        const bool rgb=subtype==MEDIASUBTYPE_RGB32;
        const int stride=(nv ? Width : rgb ? Width*4 : Width*2)+padding;
        bm.biSizeImage=stride*(nv ? Height*3/2 : Height);
        assert(filter->QueryAccept(&mt)==S_OK);
        memset(src,128,bm.biSizeImage);
        if(rgb) {
            src[(Height-1)*Pitch]=0;
            src[(Height-1)*Pitch+1]=0;
            src[(Height-1)*Pitch+2]=255;
        } else {
            src[0]=Height<=576 ? 81 : 63;
            src[nv ? stride*Height : 1]=Height<=576 ? 90 : 102;
            src[nv ? stride*Height+1 : 3]=240;
        }
        assert(sample->SetMediaType(&mt)==S_OK);
        assert(sample->SetActualDataLength(bm.biSizeImage)==S_OK);
        assert(filter->Receive(sample.p)==S_OK);
        assert(target.pixels[0]<=1 && target.pixels[1]<=1 && target.pixels[2]>=254 && target.pixels[3]==255);
        assert(sample->SetActualDataLength(bm.biSizeImage-1)==S_OK);
        assert(filter->Receive(sample.p)==S_OK);
    }
    assert(target.frames==3 && target.dropped==3);
    bm.biHeight=-Height;
    src[0]=7;
    assert(sample->SetMediaType(&mt)==S_OK && sample->SetActualDataLength(Bytes)==S_OK);
    assert(filter->Receive(sample.p)==S_OK && target.pixels[0]==7);
    header.AvgTimePerFrame=mismatch;
    assert(sample->SetMediaType(&mt)==S_OK && filter->Receive(sample.p)==VFW_E_TYPE_NOT_ACCEPTED);
    header.AvgTimePerFrame=interval;
    bm.biWidth+=2;
    assert(sample->SetMediaType(&mt)==S_OK && filter->Receive(sample.p)==VFW_E_TYPE_NOT_ACCEPTED);
    assert(sample->SetMediaType(nullptr)==S_OK && filter->Receive(sample.p)==S_OK);
    assert(target.frames==4 && target.dropped==4);
    filter->BeginFlush();
    assert(filter->Receive(sample.p)==S_FALSE);
    filter->EndFlush();
    filter->detach();
    assert(filter->Receive(sample.p)==S_FALSE);
    filter->Stop();
    sample.reset();
    allocator->Decommit();
}

int main() {
    assert(SUCCEEDED(CoInitializeEx(nullptr,COINIT_MULTITHREADED)));
    testSamples({},417014,416667);
    testSamples({},417083,416667);
    testSamples({1920,1080,24,1},416667,417083);
    testSamples({720,576,25,1},400000,417014,32);
    testSamples({720,480,30000,1001},333667,333333);
    testSamples({4096,2160,30,1},333333,333667,64);
    testSamples({1280,720,50,1},200000,166667);
    testSamples({3840,2160,60000,1001},166833,166667,32);
    testSamples({1920,1080,60,1},166667,166833);
    CoUninitialize();
    puts("PASS: DirectShow IMediaSample delivery, NV12/YUY2/RGB32, rate, interlace, truncation, flush and detach.");
}
