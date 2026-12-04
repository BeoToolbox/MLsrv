// Original: unit usbdvtp (assignment presumed from the name). The enumeration names do not appear
// in the original; the values come from the tables at 0x421a784 (service) and 0x421a7a8 (object).
namespace MLsrv;

/// <summary>Service: upper 3 bits of byte 2 of a USB telegram.</summary>
public enum UsbService : byte
{
    Inf = 0x00,
    Rd = 0x20,
    Rds = 0x40,
    Str = 0x80,
    Stp = 0xA0,
    Wr = 0xE0,
}

/// <summary>Object: lower 5 bits of byte 2 of a USB telegram.</summary>
public enum UsbObject : byte
{
    Ml = 0x00,
    MlStatus = 0x01,
    Ir = 0x02,
    Sound = 0x03,
    Key = 0x04,
    SoundSw = 0x05,
    HeadPhoneSwitch = 0x06,
    Device = 0x07,
    Regs = 0x08,
    Versions = 0x09,
    PowerLink = 0x0A,
    Volume = 0x0B,
    Bass = 0x0C,
    Treble = 0x0D,
    Balance = 0x0E,
    Loudness = 0x0F,
    Flash = 0x10,
    Debug = 0x11,
    HeadPhoneMute = 0x12,
    DeviceId = 0x13,
    FlashExtended = 0x14,
    PowerState = 0x15,
    Option = 0x16,
    FanControl = 0x19,
    PlLinkData = 0x1A,
    FanStatus = 0x1C,
    UserSound = 0x1D,
}
