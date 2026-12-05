// C++ port: UsbDevice with libusb-1.0 (replaces LibUsbDotNet's UsbDeviceFinder path of the C# TMLServerWDM).
#include "UsbDevice.h"

#include <libusb.h>

namespace mlsrv {

namespace {

constexpr unsigned char WriteEndpoint = 0x01;
constexpr unsigned char ReadEndpoint = 0x81;

class LibUsbBox final : public UsbDevice
{
public:
    LibUsbBox(libusb_context* context, libusb_device_handle* handle) : context(context), handle(handle) {}

    // C#: Close() closes the device and calls UsbDevice.Exit().
    ~LibUsbBox() override
    {
        libusb_release_interface(handle, 0);
        libusb_close(handle);
        libusb_exit(context);
    }

    int Write(const uint8_t* data, int length, int timeoutMs, int& transferred) override
    {
        return Transfer(WriteEndpoint, const_cast<uint8_t*>(data), length, timeoutMs, transferred);
    }

    int Read(uint8_t* buffer, int length, int timeoutMs, int& transferred) override
    {
        return Transfer(ReadEndpoint, buffer, length, timeoutMs, transferred);
    }

private:
    int Transfer(unsigned char endpoint, uint8_t* buffer, int length, int timeoutMs, int& transferred)
    {
        transferred = 0;
        const auto result = libusb_interrupt_transfer(handle, endpoint, buffer, length, &transferred,
            static_cast<unsigned int>(timeoutMs < 0 ? 0 : timeoutMs));
        if (result == 0)
            return 0;
        if (result == LIBUSB_ERROR_TIMEOUT)
            return IoTimedOut;
        return result; // negative libusb error code
    }

    libusb_context* context;
    libusb_device_handle* handle;
};

} // namespace

std::unique_ptr<UsbDevice> UsbDevice::Open(uint16_t vendorId, uint16_t productId)
{
    libusb_context* context = nullptr;
    if (libusb_init(&context) != 0)
        return nullptr;
    auto handle = libusb_open_device_with_vid_pid(context, vendorId, productId);
    if (handle == nullptr)
    {
        libusb_exit(context);
        return nullptr;
    }
    // C++ port: libusb needs the interface claimed (LibUsbDotNet does it implicitly when opening the endpoints).
    libusb_set_auto_detach_kernel_driver(handle, 1);
    if (libusb_claim_interface(handle, 0) != 0)
    {
        libusb_close(handle);
        libusb_exit(context);
        return nullptr;
    }
    return std::make_unique<LibUsbBox>(context, handle);
}

} // namespace mlsrv
