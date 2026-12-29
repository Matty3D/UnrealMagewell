#pragma once
// Include inside the Windows platform header scope.
#include <cfgmgr32.h>
#pragma push_macro("INITGUID")
#pragma push_macro("DEFINE_DEVPROPKEY")
#ifndef INITGUID
#define INITGUID
#endif
#include <devpkey.h>
#pragma pop_macro("DEFINE_DEVPROPKEY")
#pragma pop_macro("INITGUID")
#include <hidsdi.h>
#include <vector>
#include <string>
#include "MagewellSignal.h"

namespace MwCapture
{
// A capture filter and its HID interface belong to the same physical USB
// container. Never associate them using enumeration order or friendly names.
inline bool containerFor(std::wstring path, GUID& id)
{
    const auto suffix = path.find(L"}\\");
    DEVPROPTYPE type = 0;
    wchar_t instance[MAX_DEVICE_ID_LEN]{};
    ULONG size = sizeof(instance);
    auto getInstance = [&]()
    {
        size = sizeof(instance);
        return CM_Get_Device_Interface_PropertyW(path.c_str(), &DEVPKEY_Device_InstanceId,
            &type, reinterpret_cast<PBYTE>(instance), &size, 0) == CR_SUCCESS &&
            type == DEVPROP_TYPE_STRING;
    };
    if (!getInstance())
    {
        // Some DirectShow monikers append a capture pin reference to the link.
        if (suffix == std::wstring::npos) return false;
        path.resize(suffix+1);
        if (!getInstance()) return false;
    }
    DEVINST node = 0;
    if (CM_Locate_DevNodeW(&node,instance,CM_LOCATE_DEVNODE_NORMAL) != CR_SUCCESS) return false;
    size = sizeof(id);
    return CM_Get_DevNode_PropertyW(node, &DEVPKEY_Device_ContainerId, &type,
        reinterpret_cast<PBYTE>(&id), &size, 0) == CR_SUCCESS &&
        type == DEVPROP_TYPE_GUID && id != GUID_NULL;
}

class UsbStatus
{
    HANDLE device = INVALID_HANDLE_VALUE;
    std::vector<uint8_t> buffer;

    bool readReport(uint8_t id)
    {
        if (device == INVALID_HANDLE_VALUE || buffer.empty()) return false;
        memset(buffer.data(), 0, buffer.size());
        buffer[0] = id;
        return HidD_GetFeature(device,buffer.data(),ULONG(buffer.size())) && buffer[0] == id;
    }
public:
    char serial[17]{};
    UsbStatus() = default;
    UsbStatus(const UsbStatus&) = delete;
    UsbStatus& operator=(const UsbStatus&) = delete;
    ~UsbStatus() { close(); }
    void close()
    {
        if (device != INVALID_HANDLE_VALUE) CloseHandle(device);
        device = INVALID_HANDLE_VALUE;
        serial[0] = 0;
    }

    bool open(const wchar_t* videoPath)
    {
        close();
        GUID container{}, hidClass{};
        if (!containerFor(videoPath,container)) return false;
        HidD_GetHidGuid(&hidClass);
        ULONG length = 0;
        if (CM_Get_Device_Interface_List_SizeW(&length,&hidClass,nullptr,
            CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || length < 2) return false;
        std::vector<wchar_t> paths(length);
        if (CM_Get_Device_Interface_ListW(&hidClass,nullptr,paths.data(),length,
            CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) return false;
        for (auto* path=paths.data(); *path; path+=wcslen(path)+1)
        {
            const auto pathLength = wcslen(path);
            CharLowerBuffW(path,DWORD(pathLength));
            if (!wcsstr(path,L"vid_2935&pid_0016")) continue;
            GUID candidate{};
            if (!containerFor(path,candidate) || candidate != container) continue;
            // No write access, no feature settings or firmware changes.
            device = CreateFileW(path,0,FILE_SHARE_READ|FILE_SHARE_WRITE,nullptr,
                OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
            if (device == INVALID_HANDLE_VALUE) continue;
            PHIDP_PREPARSED_DATA data = nullptr;
            HIDP_CAPS caps{};
            if (HidD_GetPreparsedData(device,&data))
            {
                const bool ok = HidP_GetCaps(data,&caps) == HIDP_STATUS_SUCCESS;
                HidD_FreePreparsedData(data);
                if (ok && caps.FeatureReportByteLength >= 225)
                {
                    buffer.resize(caps.FeatureReportByteLength);
                    if (readReport(MagewellVideo::ChannelReport) &&
                        MagewellVideo::decodeSerial(buffer.data(),buffer.size(),serial)) return true;
                }
            }
            close();
        }
        return false;
    }
    MagewellVideo::Signal read()
    {
        if (!readReport(MagewellVideo::SignalReport)) return {};
        return MagewellVideo::decodeSignal(buffer.data(),buffer.size());
    }
};
}
