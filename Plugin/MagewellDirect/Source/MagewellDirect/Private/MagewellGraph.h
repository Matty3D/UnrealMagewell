// Include after the Windows SDK DirectShow headers. COM belongs to the caller.
#pragma once
#include <stdarg.h>
#include <stdio.h>
#include <math.h>
#include "MagewellConvert.h"
#include "MagewellVideo.h"

namespace MwCapture {
static void writeLog(const char* message);
static void report(const char* format, ...) {
    char message[512];
    va_list args;
    va_start(args,format);
    vsnprintf(message,sizeof(message),format,args);
    va_end(args);
    writeLog(message);
}
struct FrameSink {
    virtual void deliver(MwColor::Image image,const uint8_t* src,size_t length)=0;
    virtual void skippedSample()=0;
protected:
    ~FrameSink()=default;
};
using namespace MagewellVideo;
using MwColor::Kind;
using MwColor::Image;
template<class T> struct Com {
    T* p=nullptr;
    Com()=default;
    Com(const Com&)=delete;
    Com& operator=(const Com&)=delete;
    ~Com(){reset();}
    void reset(){ if(p){p->Release();p=nullptr;} }
    T* operator->() const {return p;}
    void** out(){reset();return reinterpret_cast<void**>(&p);}
    T** put(){reset();return &p;}
};
static void freeType(AM_MEDIA_TYPE& mt) {
    if(mt.pbFormat) CoTaskMemFree(mt.pbFormat);
    if(mt.pUnk) mt.pUnk->Release();
    mt={};
}
struct Cap {
    AM_MEDIA_TYPE* mt=nullptr;
    ~Cap(){if(mt){freeType(*mt);CoTaskMemFree(mt);}}
};
static HRESULT copyType(AM_MEDIA_TYPE& dest, const AM_MEDIA_TYPE& src) {
    dest=src;
    dest.pbFormat=static_cast<BYTE*>(CoTaskMemAlloc(src.cbFormat));
    if(!dest.pbFormat){ dest={}; return E_OUTOFMEMORY; }
    memcpy(dest.pbFormat,src.pbFormat,src.cbFormat);
    if(dest.pUnk)dest.pUnk->AddRef();
    return S_OK;
}
static const char* label(Kind k) {return k==Kind::NV12 ? "NV12" : k==Kind::YUY2 ? "YUY2" : "RGB32";}
static bool describe(AM_MEDIA_TYPE mt, Image& info, REFERENCE_TIME*& period) {
    if (mt.majortype!=MEDIATYPE_Video || !mt.pbFormat) return false;
    BITMAPINFOHEADER* bm=nullptr;
    if(mt.formattype==FORMAT_VideoInfo && mt.cbFormat>=sizeof(VIDEOINFOHEADER)) {
        auto* v=reinterpret_cast<VIDEOINFOHEADER*>(mt.pbFormat);
        bm=&v->bmiHeader;period=&v->AvgTimePerFrame;
    } else if(mt.formattype==FORMAT_VideoInfo2 && mt.cbFormat>=sizeof(VIDEOINFOHEADER2)) {
        auto* v=reinterpret_cast<VIDEOINFOHEADER2*>(mt.pbFormat);
        if(v->dwInterlaceFlags & AMINTERLACE_IsInterlaced)return false;
        bm=&v->bmiHeader;period=&v->AvgTimePerFrame;
    } else return false;
    if(bm->biWidth!=Width || (bm->biHeight!=Height && bm->biHeight!=-Height))return false;
    if(mt.subtype==MEDIASUBTYPE_NV12)info={Kind::NV12,Width,Height,Width,false};
    else if(mt.subtype==MEDIASUBTYPE_YUY2)info={Kind::YUY2,Width,Height,Width*2,false};
    else if(mt.subtype==MEDIASUBTYPE_RGB32)info={Kind::RGB32,Width,Height,Width*4,bm->biHeight>0};
    else return false;
    const unsigned rows=info.kind==Kind::NV12 ? Height*3/2 : Height;
    const unsigned pitch=bm->biSizeImage/rows;
    if (pitch*rows==bm->biSizeImage && pitch>unsigned(info.stride) && pitch<=32768)info.stride=int(pitch);
    return true;
}
static bool fractional(REFERENCE_TIME ticks) {
    return ticks>0 && fabs(10000000.0/double(ticks)-24000.0/1001.0)<0.01;
}
// A one-pin renderer permits both VIDEOINFOHEADER and VIDEOINFOHEADER2.
// The source pin and the graph are explicitly connected using its exact type.
class OnePin final : public IEnumPins {
    volatile LONG refs=1;
    IPin* pin;
    bool consumed;
public:
    explicit OnePin(IPin* p,bool c=false):pin(p),consumed(c){p->AddRef();}
    ~OnePin(){pin->Release();}
    STDMETHODIMP QueryInterface(REFIID id,void** v) override {
        if(!v)return E_POINTER;
        *v=nullptr;
        if(id!=IID_IUnknown && id!=IID_IEnumPins)return E_NOINTERFACE;
        *v=static_cast<IEnumPins*>(this);AddRef();return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override {return InterlockedIncrement(&refs);}
    STDMETHODIMP_(ULONG) Release() override {LONG n=InterlockedDecrement(&refs);if(!n)delete this;return n;}
    STDMETHODIMP Next(ULONG n,IPin** pp,ULONG* count) override {
        if(!pp || (!count&&n!=1))return E_POINTER;
        if(count)*count=0;
        if(!n)return S_OK;
        if(consumed)return S_FALSE;
        pin->AddRef();*pp=pin;consumed=true;
        if(count)*count=1;
        return n==1?S_OK:S_FALSE;
    }
    STDMETHODIMP Skip(ULONG n) override {
        if(!n)return S_OK;
        const bool ok=!consumed && n==1;consumed=true;return ok?S_OK:S_FALSE;
    }
    STDMETHODIMP Reset() override {consumed=false;return S_OK;}
    STDMETHODIMP Clone(IEnumPins** pp) override {
        if(!pp)return E_POINTER;
        *pp=new OnePin(pin,consumed);return S_OK;
    }
};
class Receiver final : public IBaseFilter, public IAMFilterMiscFlags, public IPin, public IMemInputPin {
    volatile LONG refs=1, state=State_Stopped, flushing=0;
    IFilterGraph* graph=nullptr; // DirectShow owns the filter.
    wchar_t name[MAX_FILTER_NAME]=L"Magewell receiver";
    Com<IReferenceClock> clock;
    Com<IPin> peer;
    Com<IMemAllocator> allocator;
    AM_MEDIA_TYPE connected{};
    Image image{};
    FrameSink* output;
    SRWLOCK dataGuard=SRWLOCK_INIT;
public:
    explicit Receiver(FrameSink& target) : output(&target) {}
    void detach() {
        AcquireSRWLockExclusive(&dataGuard);
        output=nullptr;
        ReleaseSRWLockExclusive(&dataGuard);
    }
    ~Receiver(){freeType(connected);}
    STDMETHODIMP QueryInterface(REFIID id,void** v) override {
        if(!v)return E_POINTER;
        *v=nullptr;
        if(id==IID_IUnknown || id==IID_IBaseFilter || id==IID_IPersist || id==IID_IMediaFilter)
            *v=static_cast<IBaseFilter*>(this);
        else if(id==IID_IAMFilterMiscFlags)*v=static_cast<IAMFilterMiscFlags*>(this);
        else if(id==IID_IPin)*v=static_cast<IPin*>(this);
        else if(id==IID_IMemInputPin)*v=static_cast<IMemInputPin*>(this);
        else return E_NOINTERFACE;
        AddRef();return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override {return InterlockedIncrement(&refs);}
    STDMETHODIMP_(ULONG) Release() override {LONG n=InterlockedDecrement(&refs);if(!n)delete this;return n;}
    STDMETHODIMP_(ULONG) GetMiscFlags() override{return AM_FILTER_MISC_FLAGS_IS_RENDERER;}
    STDMETHODIMP GetClassID(CLSID* c) override {
        if(!c)return E_POINTER;
        *c={0x49dca046,0x21c1,0x4808,{0x91,0xf1,0x21,0x51,0x56,0xdb,0x0c,0x1f}};return S_OK;
    }
    STDMETHODIMP Stop() override {InterlockedExchange(&state,State_Stopped);return S_OK;}
    STDMETHODIMP Pause() override {InterlockedExchange(&state,State_Paused);return S_OK;}
    STDMETHODIMP Run(REFERENCE_TIME) override {InterlockedExchange(&state,State_Running);return S_OK;}
    STDMETHODIMP GetState(DWORD,FILTER_STATE* s) override {
        if(!s)return E_POINTER;
        *s=static_cast<FILTER_STATE>(InterlockedCompareExchange(&state,0,0));return S_OK;
    }
    STDMETHODIMP SetSyncSource(IReferenceClock* s) override {
        if(s)s->AddRef();
        clock.reset();clock.p=s;return S_OK;
    }
    STDMETHODIMP GetSyncSource(IReferenceClock** s) override {
        if(!s)return E_POINTER;
        if(clock.p)clock->AddRef();
        *s=clock.p;return S_OK;
    }
    STDMETHODIMP EnumPins(IEnumPins** e) override {if(!e)return E_POINTER;*e=new OnePin(this);return S_OK;}
    STDMETHODIMP FindPin(LPCWSTR id,IPin** p) override {
        if(!id||!p)return E_POINTER;
        *p=nullptr;if(wcscmp(id,L"In"))return VFW_E_NOT_FOUND;
        *p=static_cast<IPin*>(this);AddRef();return S_OK;
    }
    STDMETHODIMP QueryFilterInfo(FILTER_INFO* f) override {
        if(!f)return E_POINTER;
        f->pGraph=graph;if(graph)graph->AddRef();lstrcpynW(f->achName,name,MAX_FILTER_NAME);return S_OK;
    }
    STDMETHODIMP JoinFilterGraph(IFilterGraph* g,LPCWSTR n) override {
        graph=g;if(n)lstrcpynW(name,n,MAX_FILTER_NAME);return S_OK;
    }
    STDMETHODIMP QueryVendorInfo(LPWSTR* s) override {if(s)*s=nullptr;return E_NOTIMPL;}
    STDMETHODIMP Connect(IPin*,const AM_MEDIA_TYPE*) override {return E_UNEXPECTED;}
    STDMETHODIMP ReceiveConnection(IPin* p,const AM_MEDIA_TYPE* mt) override {
        if(!p||!mt)return E_POINTER;
        if(peer.p)return VFW_E_ALREADY_CONNECTED;
        REFERENCE_TIME* period=nullptr;
        if(!describe(*mt,image,period)||!fractional(*period))return VFW_E_TYPE_NOT_ACCEPTED;
        HRESULT hr=copyType(connected,*mt);if(FAILED(hr))return hr;
        p->AddRef();peer.p=p;
        report("Connected 1920x1080 %s %.5f fps, interval %lld x 100ns, stride %d",label(image.kind),10000000.0/double(*period),static_cast<long long>(*period),image.stride);
        return S_OK;
    }
    STDMETHODIMP Disconnect() override {
        if(!peer.p)return S_FALSE;
        peer.reset();allocator.reset();freeType(connected);return S_OK;
    }
    STDMETHODIMP ConnectedTo(IPin** p) override {
        if(!p)return E_POINTER;
        *p=peer.p;if(!peer.p)return VFW_E_NOT_CONNECTED;
        peer->AddRef();return S_OK;
    }
    STDMETHODIMP ConnectionMediaType(AM_MEDIA_TYPE* t) override {
        if(!t)return E_POINTER;
        if(!peer.p){*t={};return VFW_E_NOT_CONNECTED;}
        return copyType(*t,connected);
    }
    STDMETHODIMP QueryPinInfo(PIN_INFO* i) override {
        if(!i)return E_POINTER;
        i->pFilter=static_cast<IBaseFilter*>(this);AddRef();i->dir=PINDIR_INPUT;
        lstrcpyW(i->achName,L"In");return S_OK;
    }
    STDMETHODIMP QueryDirection(PIN_DIRECTION* d) override {if(!d)return E_POINTER;*d=PINDIR_INPUT;return S_OK;}
    STDMETHODIMP QueryId(LPWSTR* s) override {
        if(!s)return E_POINTER;
        *s=static_cast<LPWSTR>(CoTaskMemAlloc(sizeof(L"In")));
        if(!*s)return E_OUTOFMEMORY;
        lstrcpyW(*s,L"In");return S_OK;
    }
    STDMETHODIMP QueryAccept(const AM_MEDIA_TYPE* t) override {
        Image info{}; REFERENCE_TIME* period=nullptr;
        return t && describe(*t,info,period) && fractional(*period) ? S_OK:S_FALSE;
    }
    STDMETHODIMP EnumMediaTypes(IEnumMediaTypes** e) override {if(e)*e=nullptr;return E_NOTIMPL;}
    STDMETHODIMP QueryInternalConnections(IPin**,ULONG*) override {return E_NOTIMPL;}
    STDMETHODIMP EndOfStream() override {return S_OK;}
    STDMETHODIMP BeginFlush() override {InterlockedExchange(&flushing,1);return S_OK;}
    STDMETHODIMP EndFlush() override {InterlockedExchange(&flushing,0);return S_OK;}
    STDMETHODIMP NewSegment(REFERENCE_TIME,REFERENCE_TIME,double) override {return S_OK;}
    STDMETHODIMP GetAllocator(IMemAllocator** a) override {
        if(!a)return E_POINTER;
        *a=nullptr;
        if(!allocator.p) {
            HRESULT hr=CoCreateInstance(CLSID_MemoryAllocator,nullptr,CLSCTX_INPROC_SERVER,IID_IMemAllocator,allocator.out());
            if(FAILED(hr))return hr;
        }
        allocator->AddRef();*a=allocator.p;return S_OK;
    }
    STDMETHODIMP NotifyAllocator(IMemAllocator* a,BOOL) override {
        if(!a)return E_POINTER;
        a->AddRef();allocator.reset();allocator.p=a;return S_OK;
    }
    STDMETHODIMP GetAllocatorRequirements(ALLOCATOR_PROPERTIES*) override {return E_NOTIMPL;}
    STDMETHODIMP Receive(IMediaSample* s) override {
        if(!s)return E_POINTER;
        if(InterlockedCompareExchange(&flushing,0,0))return S_FALSE;
        if(InterlockedCompareExchange(&state,0,0)==State_Stopped)return VFW_E_WRONG_STATE;
        if(!TryAcquireSRWLockExclusive(&dataGuard))return S_OK;
        if(!output){ReleaseSRWLockExclusive(&dataGuard);return S_FALSE;}
        Cap changed;
        if(s->GetMediaType(&changed.mt)==S_OK && changed.mt) {
            REFERENCE_TIME* period=nullptr;Image updated{};
            if(!describe(*changed.mt,updated,period)||!fractional(*period)){
                ReleaseSRWLockExclusive(&dataGuard);return VFW_E_TYPE_NOT_ACCEPTED;
            }
            image=updated;
        }
        BYTE* ptr=nullptr;
        const LONG length=s->GetActualDataLength();
        if(length>0 && length<=s->GetSize() && SUCCEEDED(s->GetPointer(&ptr)) && ptr)
            output->deliver(image,ptr,size_t(length));
        else output->skippedSample();
        ReleaseSRWLockExclusive(&dataGuard);
        return S_OK;
    }
    STDMETHODIMP ReceiveMultiple(IMediaSample** s,LONG n,LONG* done) override {
        if(!s||!done)return E_POINTER;
        for(*done=0;*done<n;++*done){HRESULT hr=Receive(s[*done]);if(hr!=S_OK)return hr;}
        return S_OK;
    }
    STDMETHODIMP ReceiveCanBlock() override {return S_OK;}
};

static bool succeededAt(HRESULT hr,const char* stage) {
    if(SUCCEEDED(hr))return true;
    report("%s failed, HRESULT 0x%08lX",stage,static_cast<unsigned long>(hr)); return false;
}
static bool findSource(Com<IBaseFilter>& source) {
    Com<ICreateDevEnum> devs;Com<IEnumMoniker> enumeration;Com<IMoniker> selected;
    if(!succeededAt(CoCreateInstance(CLSID_SystemDeviceEnum,nullptr,CLSCTX_INPROC_SERVER,IID_ICreateDevEnum,devs.out()),"Create device enumerator"))return false;
    if(devs->CreateClassEnumerator(CLSID_VideoInputDeviceCategory,enumeration.put(),0)!=S_OK){
        writeLog("No DirectShow video sources.");return false;
    }
    Com<IMoniker> item;
    while(enumeration->Next(1,item.put(),nullptr)==S_OK) {
        Com<IPropertyBag> bag;
        if(FAILED(item->BindToStorage(nullptr,nullptr,IID_IPropertyBag,bag.out()))) continue;
        VARIANT value;VariantInit(&value);
        bool match=false;
        if(SUCCEEDED(bag->Read(L"DevicePath",&value,nullptr)) && value.vt==VT_BSTR && value.bstrVal) {
            CharLowerBuffW(value.bstrVal,SysStringLen(value.bstrVal));
            match=wcsstr(value.bstrVal,L"vid_2935&pid_0016")!=nullptr;
        }
        VariantClear(&value);
        if(!match)continue;
        if(selected.p){writeLog("Multiple Magewell 2935:0016 devices. Connect just one for this build.");return false;}
        item->AddRef();selected.p=item.p;
    }
    if(!selected.p){writeLog("USB Capture SDI 4K Pro 2935:0016 not detected on this PC.");return false;}
    return succeededAt(selected->BindToObject(nullptr,nullptr,IID_IBaseFilter,source.out()),"Open Magewell");
}

struct Graph {
    Com<IGraphBuilder> graph;
    Com<ICaptureGraphBuilder2> builder;
    Com<IBaseFilter> source;
    Com<IPin> pin;
    Com<IAMStreamConfig> config;
    Com<IMediaControl> control;
    Com<IMediaEvent> events;
    Com<Receiver> sink;
    ~Graph(){
        if(control.p)control->Stop();
        if(sink.p)sink->detach();
        if(graph.p){
            if(pin.p)graph->Disconnect(pin.p);
            if(sink.p){graph->Disconnect(static_cast<IPin*>(sink.p));graph->RemoveFilter(sink.p);}
            if(source.p)graph->RemoveFilter(source.p);
        }
    }
    bool setup(FrameSink& target) {
        if(!findSource(source) ||
           !succeededAt(CoCreateInstance(CLSID_FilterGraph,nullptr,CLSCTX_INPROC_SERVER,IID_IGraphBuilder,graph.out()),"Create graph") ||
           !succeededAt(CoCreateInstance(CLSID_CaptureGraphBuilder2,nullptr,CLSCTX_INPROC_SERVER,IID_ICaptureGraphBuilder2,builder.out()),"Create builder") ||
           !succeededAt(builder->SetFiltergraph(graph.p),"Attach builder") ||
           !succeededAt(graph->AddFilter(source.p,L"Magewell SDI"),"Add source"))return false;
        IUnknown* src=static_cast<IBaseFilter*>(source.p);
        if(FAILED(builder->FindPin(src,PINDIR_OUTPUT,&PIN_CATEGORY_CAPTURE,&MEDIATYPE_Video,TRUE,0,pin.put())) &&
           !succeededAt(builder->FindPin(src,PINDIR_OUTPUT,nullptr,&MEDIATYPE_Video,TRUE,0,pin.put()),"Locate output pin"))return false;
        sink.p=new Receiver(target);
        if(!succeededAt(pin->QueryInterface(IID_IAMStreamConfig,config.out()),"Stream configuration") ||
           !succeededAt(graph->AddFilter(sink.p,L"Magewell receiver"),"Add receiver") ||
           !succeededAt(graph->QueryInterface(IID_IMediaControl,control.out()),"Media control") ||
           !succeededAt(graph->QueryInterface(IID_IMediaEvent,events.out()),"Event queue"))return false;
        return true;
    }
    bool connect(Kind want) {
        int count=0, length=0;
        if(!succeededAt(config->GetNumberOfCapabilities(&count,&length),"Read video capabilities") ||
           count<1 || length<1 || length>65536)return false;
        auto* buffer=static_cast<BYTE*>(CoTaskMemAlloc(length));
        if(!buffer)return false;
        bool ok=false;
        // Prefer the native interval over a new interval within a driver range.
        for(int pass=0;pass<2 && !ok;++pass)for(int i=0;i<count && !ok;++i){
            Cap cap;memset(buffer,0,length);
            if(config->GetStreamCaps(i,&cap.mt,buffer)!=S_OK || !cap.mt)continue;
            Image im{}; REFERENCE_TIME* period=nullptr;
            if(!describe(*cap.mt,im,period)||im.kind!=want)continue;
            const bool native=fractional(*period);
            if(pass==0 && !native)continue;
            if(pass==1) {
                if(native || size_t(length)<sizeof(VIDEO_STREAM_CONFIG_CAPS))continue;
                auto* range=reinterpret_cast<VIDEO_STREAM_CONFIG_CAPS*>(buffer);
                const auto minT=range->MinFrameInterval, maxT=range->MaxFrameInterval;
                if(minT<=417083 && 417083<=maxT)*period=417083;
                else if(minT<=417014 && 417014<=maxT)*period=417014;
                else continue;
            }
            report("Trying DirectShow capability %d: %s 1920x1080 %.5f fps",i,label(want),10000000.0/double(*period));
            if(!succeededAt(config->SetFormat(cap.mt),"SetFormat"))continue;
            Cap selected;
            if(FAILED(config->GetFormat(&selected.mt))||!selected.mt||
               !describe(*selected.mt,im,period)||im.kind!=want||!fractional(*period)){
                writeLog("Driver did not confirm the requested mode.");continue;
            }
            ok=succeededAt(graph->ConnectDirect(pin.p,static_cast<IPin*>(sink.p),selected.mt),"ConnectDirect");
            if(!ok){graph->Disconnect(pin.p);graph->Disconnect(static_cast<IPin*>(sink.p));}
        }
        CoTaskMemFree(buffer);
        return ok;
    }
    bool eventsOK(){
        long code=0;LONG_PTR a=0,b=0;
        while(events->GetEvent(&code,&a,&b,0)==S_OK) {
            bool fail=(code==EC_ERRORABORT || code==EC_STREAM_ERROR_STOPPED || (code==EC_DEVICE_LOST && b==0));
            if(fail)report("Capture stopped. Event 0x%lX, data 0x%llX",code,(unsigned long long)a);
            events->FreeEventParams(code,a,b);
            if(fail)return false;
        }
        return true;
    }
};

} // namespace MwCapture
