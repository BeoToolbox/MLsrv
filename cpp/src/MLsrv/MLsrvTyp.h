// C++ port of MLsrvTyp.cs.
// Original: unit MLsrvTyp (assignment presumed from the name). The type names in this file do not appear
// in the original.
#pragma once

#include "MLsrvBas.h"

#include <cstddef>
#include <cstdint>
#include <vector>

namespace mlsrv {

/// <summary>Master Link node address. 0x01–0x7F are individual nodes without a name of their own.</summary>
enum class MlNode : uint8_t
{
    All = 0x80,
    Audio = 0x81,
    AllSourceUsers = 0x83,
    Vm = 0xC0,
    Am = 0xC1,
    ProductionTest = 0xFD,
    IosTest = 0xFE,
    MlTool = 0xFF,
};

/// <summary>Master Link telegram type (offset 3). Names of the first three values are not confirmed from the binary.</summary>
enum class MlTelegramType : uint8_t
{
    CommandA = 0x0A,
    CommandB = 0x0B,
    Status = 0x14,
    ReqMenu = 0x28,
    InfMenu = 0x2A,
    InfSta = 0x2C,
    ResDr = 0x2E,
    ResDs = 0x2F,
    Test = 0x40,
    Conf3 = 0x5E,
};

/// <summary>Master Link source (offsets 4 and 5).</summary>
enum class MlSource : uint8_t
{
    Ma = 0x00,
    NonConfSub = 0x01,
    VTuner = 0x0A,
    VTuner1 = 0x0B,
    VTape = 0x14,
    VTape1 = 0x15,
    VTape2 = 0x16,
    VSat = 0x1E,
    VSat1 = 0x1F,
    VCd = 0x28,
    VCd1 = 0x29,
    VCd2 = 0x2A,
    VAux = 0x32,
    VAux1 = 0x33,
    VCamera = 0x3C,
    VCamcorder = 0x3D,
    VDoorCamera = 0x3E,
    VPc = 0x46,
    VPc1 = 0x47,
    ATuner = 0x6E,
    ATuner1 = 0x6F,
    ATape = 0x78,
    ATape1 = 0x79,
    NMusic = 0x7A,
    ACd = 0x8C,
    ACd1 = 0x8D,
    AAux = 0x96,
    AAux1 = 0x97,
    APhono = 0xA0,
    NRadio = 0xA1,
    SubAll = 0xFF,
};

/// <summary>
/// Master Link payload type (offsets 6–7). Rebuild-specific names taken from the code comments; only
/// LINK_CONNECT_STATUS is confirmed in the original (prTGtrxLINK_CONNECT_STATUS). Values whose meaning is not
/// clarified (0x1C, 0x25, 0x5C, 0x96) are not listed and stay numbers in the code.
/// </summary>
enum class MlPayload : uint16_t
{
    MasterPresent = 0x0004,
    StatusText = 0x0006,
    AudioLinkLog = 0x0008,
    Beo4Key = 0x000D,
    StandbySoft = 0x0010,
    StandbyHard = 0x0011,
    IrSimulLow = 0x0020,
    ActiveSourceLog = 0x0030,
    PlayTimer = 0x003C,
    LinkConnectStatus = 0x0044,
    SourceRequest = 0x0045,
    PriSystemStatus = 0x0082,
    SourceStatus = 0x0087,
};

/// <summary>State in byte 9 of MlPayload::LinkConnectStatus (names not confirmed in the original).</summary>
enum class LinkConnectState : uint8_t
{
    Disconnect = 3,
    Connected = 5,
    Replaced = 7,
    Rejected = 9,
};

/// <summary>Byte 0 of UsbObject::SoundSw: which input the box plays (names not confirmed in the original).</summary>
enum class SoundSwSource : uint8_t
{
    Off = 0,
    PcInput = 1,
    Mix = 3,
    MasterLink = 4,
};

/// <summary>
/// Beo4 key codes used by the rebuild. Names not confirmed in the original: control keys are named after the IPC command
/// that sends them, source keys after the device that uses them (usual Beo4 assignment, Assumption).
/// </summary>
enum class Beo4Key : uint8_t
{
    Standby = 0x0C,
    Mute = 0x0D,
    Rewind = 0x32,
    Wind = 0x34,
    Play = 0x35,
    Stop = 0x36,
    Language = 0x46,
    Exit = 0x7F,
    Tv = 0x80,
    Radio = 0x81,
    VAux = 0x82,
    AAux = 0x83,
    VTape = 0x85,
    Dvd = 0x86,
    Sat = 0x8A,
    DoorCam = 0x8D,
    ATape = 0x91,
    Cd = 0x92,
    NRadio = 0x93,
    NMusic = 0x94,
    Random = 0xC1,
    Yellow = 0xD4,
    Green = 0xD5,
    Blue = 0xD8,
    Red = 0xD9,
};

/// <summary>
/// Master Link telegram as it appears in the payload of UsbObject::Ml.
/// Byte 0 is the destination, byte 1 the sender (observed on the system: a broadcast to ALL is in byte 0).
/// C++ port: the C# record (internal) becomes a struct with value equality.
/// </summary>
struct MLSRV_CPP_API MasterLinkTelegram
{
    MlNode Destination;
    MlNode Source;
    MlTelegramType Type;
    MlSource Source0;
    MlSource Source1;
    uint16_t PayloadType;
    uint8_t PayloadCount;
    std::vector<uint8_t> Payload;

    /// <summary>Header up to and including PayloadCount.</summary>
    static constexpr int HeaderLength = 9;

    bool operator==(const MasterLinkTelegram&) const = default;
};

} // namespace mlsrv
