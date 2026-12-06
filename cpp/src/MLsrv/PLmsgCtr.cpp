// C++ port of PLmsgCtr.cs.
#include "PLmsgCtr.h"

#include "BOaudio.h"
#include "HWpstOfc.h"
#include "MLctrSrc.h"
#include "MLsrvAdm.h"
#include "MLsystem.h"
#include "PCsrc.h"

#include <string_view>

namespace mlsrv {

namespace {

// Table 0x421a83c: 0x28 + 2·v for v = 0..90; beyond that the original reads unrelated data (here as in the image).
const std::vector<uint8_t>& VolumeTable()
{
    static const std::vector<uint8_t> table = [] {
        constexpr std::string_view hex =
            "282A2C2E30323436383A3C3E40424446484A4C4E50525456585A5C5E60626466686A6C6E70727476787A7C7E80828486888A8C8E90929496989A9C9EA0A2A4A6A8AAACAEB0B2B4B6B8BABCBEC0C2C4C6C8CACCCED0D2D4D6D8DADC906CA721048CD721049CD72104A4D72104A0D7210460A7210464DC210418902104CC93210404A6210474A72104C891";
        auto nibble = [](char c) { return c <= '9' ? c - '0' : c - 'A' + 10; };
        std::vector<uint8_t> bytes;
        for (size_t i = 0; i + 1 < hex.size(); i += 2)
            bytes.push_back(static_cast<uint8_t>(nibble(hex[i]) << 4 | nibble(hex[i + 1])));
        return bytes;
    }();
    return table;
}

} // namespace

TPLmsgCtr::TPLmsgCtr(TMLserverAdmin* owner, TBOaudio* audio, TPCsources* pcSources, TMLcentralSources* central,
    TMLserverSettings& registry)
    : admin(owner), audio(audio), pcSources(pcSources), central(central), registry(registry)
{
    timer.Interval(0x154);
    timer.Enabled(false);
    timer.OnTimer([this] { OnTimer(); });
    if (central != nullptr)
    {
        systemStatusToken = central->OnSystemStatus += [this](TObject* sender) { SourceAndVolume(sender); };
        standbyToken = central->OnStandby += [this](TObject* sender) { SourceOnly(sender); };
    }
    pcSources->OnAfterDeviceChange += [this](TPCgenericDevice* d) { SourceAndVolume(d); };   // TPCsources +0x80 → 0x420e394
    pcSources->OnDeactivatedByStandby += [this](TPCgenericDevice* d) { SourceOnly(d); };     // TPCsources +0x60 → 0x420e3a8
    speakerVolumeToken = audio->OnSpeakerVolume += [this](TObject* sender) { VolumeOnly(sender); };
    FStaticPLAdr = registry.RegReadInt(TMLserverSettings::BeoLinkPC, "StaticPLAdr", 0);
}

void TPLmsgCtr::Destroy()
{
    timer.Enabled(false);
}

void TPLmsgCtr::AddBits(uint8_t value, uint8_t count)
{
    for (int i = 0; i < count; i++)
    {
        const auto bit = bitCount & 7;
        if (bit == 0)
            message.push_back(0);
        const auto mask = u8(0x80 >> bit);
        if ((value >> (count - 1 - i) & 1) != 0)
            message.back() |= mask;
        else
            message.back() &= u8(~mask);
        bitCount++;
    }
}

void TPLmsgCtr::Clear()
{
    message.clear();
    bitCount = 0;
}

uint8_t TPLmsgCtr::VolToPL(uint8_t volume)
{
    // C++ port: .at() throws std::out_of_range where C# throws IndexOutOfRangeException (volume ≥ 138).
    return VolumeTable().at(volume);
}

uint8_t TPLmsgCtr::LsToPLAdr(uint8_t key)
{
    FStaticPLAdr = registry.RegReadInt(TMLserverSettings::BeoLinkPC, "StaticPLAdr", 0);
    if (FStaticPLAdr != 0)
        return u8(FStaticPLAdr);
    switch (static_cast<Beo4Key>(key))
    {
        case Beo4Key::Tv: return 0x00;
        case Beo4Key::Radio: return 0x01;
        case Beo4Key::VAux: return 0x02;
        case Beo4Key::AAux: return 0x03;
        case Beo4Key::VTape: return 0x05;
        case Beo4Key::Dvd: return 0x06;
        case Beo4Key::Sat: return 0x0A;
        case Beo4Key::DoorCam: return 0x07;
        case Beo4Key::ATape: return 0x11;
        case Beo4Key::Cd: return 0x12;
        case Beo4Key::NRadio: return 0x13;
        case Beo4Key::NMusic: return 0x14;
        default: return 0x01;
    }
}

uint8_t TPLmsgCtr::ActivityMap(uint8_t value)
{
    switch (value)
    {
        case 1: return 3;
        case 3: return 1;
        case 4: return 2;
        default: return 0;
    }
}

void TPLmsgCtr::CollectSourceState()
{
    uint8_t a = 0, b = 0, c = 0;
    const auto pcSource = pcSources->SourceOfLocallySelected();
    if (pcSource != 0)
    {
        auto& device = NotNull(pcSources->FindBySource(pcSource));
        a = LsToPLAdr(device.LinkKey());
        b = ActivityMap(u8(device.NavigatorState() >> 24));
        c = device.SlNavigatorValue();
    }
    if (central != nullptr && central->GetActiveSource() != 0 && pcSource == 0)
    {
        auto& device = NotNull(central->FindBySource(central->GetActiveSource()));
        a = LsToPLAdr(device.Beo4Key());
        b = ActivityMap(device.StatusActivity());
        c = device.StatusPosition();
    }
    plAddress = a;
    activity = b;
    position = c;
}

void TPLmsgCtr::BuildVolumeMsg()
{
    BuildVolume(std::nullopt);
}

void TPLmsgCtr::BuildVolume(std::optional<uint8_t> value)
{
    AddBits(0x30, 8);
    AddBits(0xD0, 8);
    AddBits(6, 4);
    AddBits(5, 4);
    const auto conf = admin->MLsystem().SystemConfiguration();
    if (conf < 4 || conf > 8)
        return;
    AddBits(4, 3);
    const auto mute = audio->SpeakerMute();
    const uint8_t v = mute ? u8(0xFF) : value.value_or(u8(audio->Volume()));
    AddBits(u8(mute ? 1 : 0), 1);
    AddBits(0, 4);
    AddBits(v == 0xFF ? u8(0) : VolToPL(v), 8);
    AddBits(v, 8);
}

void TPLmsgCtr::BuildSourceMsg()
{
    AddBits(0x38, 8);
    AddBits(0xF0, 8);
    AddBits(u8(plAddress << 3), 8);
    AddBits(4, 4);
    AddBits(0, 2);
    AddBits(0, 3);
    AddBits(0, 1);
    AddBits(activity, 2);
    AddBits(0, 2);
    const auto busy = admin->GetBusyState();
    auto anyLocallySelected = false;
    for (auto d : pcSources->Devices())
    {
        if (d->LocallySelected())
        {
            anyLocallySelected = true;
            break;
        }
    }
    const auto free = (busy >= 5 && busy <= 9) ||
        (!anyLocallySelected && (central == nullptr || central->GetActiveSource() == 0));
    AddBits(u8(free ? 1 : 0), 1);
    AddBits(0, 1);
    AddBits(position, 8);
}

void TPLmsgCtr::OnTimer()
{
    timer.Enabled(false);
    if (stateB == 0)
        stateB = 2;
    if (stateA == 0)
        stateA = 2;
    if (stateB == 1)
    {
        stateB = 0;
        Clear();
        CollectSourceState();
        BuildSourceMsg();
        Send();
        timer.Enabled(true);
    }
    if (stateA == 1)
    {
        stateA = 0;
        Clear();
        BuildVolumeMsg();
        Send();
        timer.Enabled(true);
    }
}

void TPLmsgCtr::TriggerSource()
{
    switch (stateA)
    {
        case 0:
            stateA = 1;
            break;
        case 2:
            stateA = 0;
            Clear();
            CollectSourceState();
            BuildSourceMsg();
            Send();
            timer.Enabled(true);
            break;
        default:
            break;
    }
}

void TPLmsgCtr::TriggerVolume()
{
    switch (stateA)
    {
        case 0:
            stateA = 1;
            break;
        case 2:
            stateA = 0;
            Clear();
            BuildVolumeMsg();
            Send();
            timer.Enabled(true);
            break;
        default:
            break;
    }
}

void TPLmsgCtr::SourceAndVolume(TObject* sender)
{
    (void)sender;
    TriggerSource();
    TriggerVolume();
}

void TPLmsgCtr::SourceOnly(TObject* sender)
{
    (void)sender;
    TriggerSource();
}

void TPLmsgCtr::VolumeOnly(TObject* sender)
{
    (void)sender;
    TriggerVolume();
}

void TPLmsgCtr::SendVolume(uint8_t volume)
{
    Clear();
    BuildVolume(volume);
    const auto conf = admin->MLsystem().SystemConfiguration();
    if (conf >= 4 && conf <= 8)
        Send();
}

void TPLmsgCtr::Unhook()
{
    if (central != nullptr)
    {
        central->OnSystemStatus -= systemStatusToken;
        central->OnStandby -= standbyToken;
    }
    audio->OnSpeakerVolume -= speakerVolumeToken;
}

void TPLmsgCtr::Send()
{
    admin->PostOffice().Transmit(UsbService::Wr, UsbObject::PlLinkData, message);
}

} // namespace mlsrv
