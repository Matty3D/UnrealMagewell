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
    std::vector<uint8_t> pixels = std::vector<uint8_t>(Bytes);
    int frames=0, dropped=0;
    void skippedSample() override { ++dropped; }
    void deliver(Image image, const uint8_t* data, size_t length) override {
        if (MwColor::convert(image,data,length,pixels.data(),pixels.size())) ++frames;
        else skippedSample();
    }
};

static void testSamples() {
    TestOutput target;
    Com<Receiver> filter;
    filter.p = new Receiver(target);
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
    header.AvgTimePerFrame=416667;
    assert(filter->QueryAccept(&mt)==S_FALSE);
    header.AvgTimePerFrame=417014;
    assert(filter->QueryAccept(&mt)==S_OK);
    header.dwInterlaceFlags=AMINTERLACE_IsInterlaced;
    assert(filter->QueryAccept(&mt)==S_FALSE);
    header.dwInterlaceFlags=0;
    header.AvgTimePerFrame=417083;
    for (const auto subtype : {MEDIASUBTYPE_NV12, MEDIASUBTYPE_YUY2, MEDIASUBTYPE_RGB32}) {
        mt.subtype=subtype;
        const bool nv=subtype==MEDIASUBTYPE_NV12;
        const bool rgb=subtype==MEDIASUBTYPE_RGB32;
        bm.biSizeImage=nv ? Width*Height*3/2 : rgb ? Bytes : Width*Height*2;
        memset(src,128,bm.biSizeImage);
        if(rgb) {
            src[(Height-1)*Pitch]=0;
            src[(Height-1)*Pitch+1]=0;
            src[(Height-1)*Pitch+2]=255;
        } else {
            src[0]=63;
            src[nv ? Width*Height : 1]=102;
            src[nv ? Width*Height+1 : 3]=240;
        }
        assert(sample->SetMediaType(&mt)==S_OK);
        assert(sample->SetActualDataLength(bm.biSizeImage)==S_OK);
        assert(filter->Receive(sample.p)==S_OK);
        assert(target.pixels[0]<=1 && target.pixels[1]<=1 && target.pixels[2]>=254 && target.pixels[3]==255);
        assert(sample->SetActualDataLength(bm.biSizeImage-1)==S_OK);
        assert(filter->Receive(sample.p)==S_OK);
    }
    assert(target.frames==3 && target.dropped==3);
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
    testSamples();
    CoUninitialize();
    puts("PASS: DirectShow IMediaSample delivery, NV12/YUY2/RGB32, rate, interlace, truncation, flush and detach.");
}
