// C++ port: internal USB access to the BeoPort box (replaces LibUsbDotNet / WinUSB of the C# TMLServerWDM).
// The implementation is chosen by CMake: UsbDevice_win.cpp (SetupAPI + WinUSB) or UsbDevice_libusb.cpp (libusb-1.0).
#pragma once

#include <cstdint>
#include <memory>

namespace mlsrv {

/// <summary>
/// Opened box: interrupt endpoint 0x01 (out) and 0x81 (in). Write/Read return 0 on success, IoTimedOut on a
/// timeout, any other value is an error code of the platform.
/// </summary>
class UsbDevice
{
public:
    static constexpr int IoTimedOut = 1;

    /// <summary>Open the first box with the given IDs; nullptr if none is found or it cannot be opened.</summary>
    static std::unique_ptr<UsbDevice> Open(uint16_t vendorId, uint16_t productId);

    UsbDevice() = default;
    UsbDevice(const UsbDevice&) = delete;
    UsbDevice& operator=(const UsbDevice&) = delete;
    virtual ~UsbDevice() = default;

    /// <summary>Interrupt transfer to endpoint 0x01.</summary>
    virtual int Write(const uint8_t* data, int length, int timeoutMs, int& transferred) = 0;

    /// <summary>Interrupt transfer from endpoint 0x81 (one packet of at most <paramref name="length"/> bytes).</summary>
    virtual int Read(uint8_t* buffer, int length, int timeoutMs, int& transferred) = 0;
};

} // namespace mlsrv
