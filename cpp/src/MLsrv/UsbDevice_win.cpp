// C++ port: UsbDevice on Windows with SetupAPI and WinUSB (replaces LibUsbDotNet.WinUsb of the C# TMLServerWDM).
// Search order: device interface GUID {0d3cb1c9-9cc6-46e2-9210-78e802c65e8e} of the box, then
// GUID_DEVINTERFACE_USB_DEVICE with a path containing "vid_0cd4&pid_0101" (as OpenWinUsb in the C#).
#include "UsbDevice.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <setupapi.h>
#include <winusb.h>

#include <algorithm>
#include <cwctype>
#include <string>
#include <vector>

namespace mlsrv {

namespace {

// {0d3cb1c9-9cc6-46e2-9210-78e802c65e8e}: interface GUID of the box (WinUSB INF).
const GUID BoxInterface = {0x0d3cb1c9, 0x9cc6, 0x46e2, {0x92, 0x10, 0x78, 0xe8, 0x02, 0xc6, 0x5e, 0x8e}};

// GUID_DEVINTERFACE_USB_DEVICE {A5DCBF10-6530-11D2-901F-00C04FB951ED}: with the generic Windows "WinUsb Device" driver
// the box has no interface GUID of its own.
const GUID UsbDeviceInterface = {0xa5dcbf10, 0x6530, 0x11d2, {0x90, 0x1f, 0x00, 0xc0, 0x4f, 0xb9, 0x51, 0xed}};

constexpr UCHAR WriteEndpoint = 0x01;
constexpr UCHAR ReadEndpoint = 0x81;

std::vector<std::wstring> DevicePaths(const GUID& guid)
{
    std::vector<std::wstring> paths;
    const auto set = SetupDiGetClassDevsW(&guid, nullptr, nullptr, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE)
        return paths;
    SP_DEVICE_INTERFACE_DATA data{};
    data.cbSize = sizeof data;
    for (DWORD index = 0; SetupDiEnumDeviceInterfaces(set, nullptr, &guid, index, &data); index++)
    {
        DWORD size = 0;
        SetupDiGetDeviceInterfaceDetailW(set, &data, nullptr, 0, &size, nullptr);
        if (size == 0)
            continue;
        std::vector<BYTE> buffer(size);
        auto detail = reinterpret_cast<SP_DEVICE_INTERFACE_DETAIL_DATA_W*>(buffer.data());
        detail->cbSize = sizeof(SP_DEVICE_INTERFACE_DETAIL_DATA_W);
        if (SetupDiGetDeviceInterfaceDetailW(set, &data, detail, size, nullptr, nullptr))
            paths.emplace_back(detail->DevicePath);
    }
    SetupDiDestroyDeviceInfoList(set);
    return paths;
}

std::wstring Lower(std::wstring text)
{
    std::transform(text.begin(), text.end(), text.begin(), [](wchar_t c) { return static_cast<wchar_t>(std::towlower(c)); });
    return text;
}

class WinUsbBox final : public UsbDevice
{
public:
    WinUsbBox(HANDLE file, WINUSB_INTERFACE_HANDLE usb) : file(file), usb(usb) {}

    ~WinUsbBox() override
    {
        WinUsb_Free(usb);
        CloseHandle(file);
    }

    int Write(const uint8_t* data, int length, int timeoutMs, int& transferred) override
    {
        return Transfer(WriteEndpoint, const_cast<uint8_t*>(data), length, timeoutMs, transferred, true);
    }

    int Read(uint8_t* buffer, int length, int timeoutMs, int& transferred) override
    {
        return Transfer(ReadEndpoint, buffer, length, timeoutMs, transferred, false);
    }

private:
    int Transfer(UCHAR pipe, uint8_t* buffer, int length, int timeoutMs, int& transferred, bool write)
    {
        transferred = 0;
        ULONG timeout = static_cast<ULONG>(timeoutMs < 0 ? 0 : timeoutMs);
        if (!WinUsb_SetPipePolicy(usb, pipe, PIPE_TRANSFER_TIMEOUT, sizeof timeout, &timeout))
            return static_cast<int>(GetLastError());
        ULONG done = 0;
        const auto ok = write ? WinUsb_WritePipe(usb, pipe, buffer, static_cast<ULONG>(length), &done, nullptr)
                              : WinUsb_ReadPipe(usb, pipe, buffer, static_cast<ULONG>(length), &done, nullptr);
        transferred = static_cast<int>(done);
        if (ok)
            return 0;
        const auto error = GetLastError();
        if (error == ERROR_SEM_TIMEOUT)
            return IoTimedOut;
        return error == 0 || error == static_cast<DWORD>(IoTimedOut) ? -1 : static_cast<int>(error);
    }

    HANDLE file;
    WINUSB_INTERFACE_HANDLE usb;
};

std::unique_ptr<UsbDevice> OpenPath(const std::wstring& path)
{
    const auto file = CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
        OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OVERLAPPED, nullptr);
    if (file == INVALID_HANDLE_VALUE)
        return nullptr;
    WINUSB_INTERFACE_HANDLE usb = nullptr;
    if (!WinUsb_Initialize(file, &usb))
    {
        CloseHandle(file);
        return nullptr;
    }
    return std::make_unique<WinUsbBox>(file, usb);
}

} // namespace

std::unique_ptr<UsbDevice> UsbDevice::Open(uint16_t vendorId, uint16_t productId)
{
    for (const auto& path : DevicePaths(BoxInterface))
    {
        if (auto device = OpenPath(path))
            return device;
    }
    wchar_t ids[32];
    swprintf(ids, 32, L"vid_%04x&pid_%04x", vendorId, productId);
    for (const auto& path : DevicePaths(UsbDeviceInterface))
    {
        if (Lower(path).find(ids) == std::wstring::npos)
            continue;
        if (auto device = OpenPath(path))
            return device;
    }
    return nullptr;
}

} // namespace mlsrv
