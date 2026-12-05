// C++ port of usbdvtp.cs (helpers for Enum.IsDefined / Enum.ToString).
#include "usbdvtp.h"

namespace mlsrv {

static const char* ServiceName(UsbService value)
{
    switch (value)
    {
    case UsbService::Inf: return "Inf";
    case UsbService::Rd: return "Rd";
    case UsbService::Rds: return "Rds";
    case UsbService::Str: return "Str";
    case UsbService::Stp: return "Stp";
    case UsbService::Wr: return "Wr";
    }
    return nullptr;
}

static const char* ObjectName(UsbObject value)
{
    switch (value)
    {
    case UsbObject::Ml: return "Ml";
    case UsbObject::MlStatus: return "MlStatus";
    case UsbObject::Ir: return "Ir";
    case UsbObject::Sound: return "Sound";
    case UsbObject::Key: return "Key";
    case UsbObject::SoundSw: return "SoundSw";
    case UsbObject::HeadPhoneSwitch: return "HeadPhoneSwitch";
    case UsbObject::Device: return "Device";
    case UsbObject::Regs: return "Regs";
    case UsbObject::Versions: return "Versions";
    case UsbObject::PowerLink: return "PowerLink";
    case UsbObject::Volume: return "Volume";
    case UsbObject::Bass: return "Bass";
    case UsbObject::Treble: return "Treble";
    case UsbObject::Balance: return "Balance";
    case UsbObject::Loudness: return "Loudness";
    case UsbObject::Flash: return "Flash";
    case UsbObject::Debug: return "Debug";
    case UsbObject::HeadPhoneMute: return "HeadPhoneMute";
    case UsbObject::DeviceId: return "DeviceId";
    case UsbObject::FlashExtended: return "FlashExtended";
    case UsbObject::PowerState: return "PowerState";
    case UsbObject::Option: return "Option";
    case UsbObject::FanControl: return "FanControl";
    case UsbObject::PlLinkData: return "PlLinkData";
    case UsbObject::FanStatus: return "FanStatus";
    case UsbObject::UserSound: return "UserSound";
    }
    return nullptr;
}

bool IsDefined(UsbService value) { return ServiceName(value) != nullptr; }

bool IsDefined(UsbObject value) { return ObjectName(value) != nullptr; }

std::string ToString(UsbService value)
{
    const auto name = ServiceName(value);
    return name != nullptr ? name : std::to_string(static_cast<int>(value));
}

std::string ToString(UsbObject value)
{
    const auto name = ObjectName(value);
    return name != nullptr ? name : std::to_string(static_cast<int>(value));
}

} // namespace mlsrv
