// C++ port of PCgenDev.cs.
#include "PCgenDev.h"

#include "MLgenDev.h"
#include "MLsrvAdm.h"
#include "MLsystem.h"

#include <numeric>

namespace mlsrv {

TPCgenericDevice::TPCgenericDevice(TMLsystem* system, TMLserverSettings& registry, uint8_t source, uint8_t linkId,
    uint8_t linkKey, bool irAlways, const std::string& name, bool audio, bool sendTextStatus, bool autoDeblank,
    bool positionFromConnect)
    : system(system), registry(registry)
{
    FState = 0;
    FPosition = 0;
    FTimeValue = 0;
    FDisplayText = "";
    FTextLength = 0x0C;
    FTextTwice = true;
    // Parameters from PCsysDev (+0x37/+0x38 are 0 for all devices).
    FSource = source;
    FLinkId = linkId;
    FLinkKey = linkKey;
    FIrAlways = irAlways;
    Name(name);
    FAudio = audio;
    FSendTextStatus = sendTextStatus;
    FAutoDeblank = autoDeblank;
    FPositionFromConnect = positionFromConnect;
}

void TPCgenericDevice::Destroy()
{
}

// ---- Virtual methods ----

void TPCgenericDevice::UpdateState()
{
    if (IsActive())
    {
        FState = 2;
        FTimeValue = 0;
        FDisplayText = Name();
    }
    else
    {
        FState = 6;
        FPosition = 0;
        FTimeValue = 0;
        FDisplayText = "";
        FRequester = 0;
    }
    OnStateChange(this);
}

void TPCgenericDevice::BroadcastStatus(uint8_t kind)
{
    if (!FDistributing)
        return;
    SendSourceStatus(kind, 0, 1, 1, 0);
    if (FStatusToRequesterOnly)
        SendPriSystemStatus(FRequester);
    else if (auto serve = system->AudioLinkLog().Serve())
    {
        const auto listeners = serve->Listeners();
        for (const auto listener : listeners)
            SendPriSystemStatus(u8(listener));
    }
}

void TPCgenericDevice::DoStatus()
{
    OnStatus(this);
}

void TPCgenericDevice::TGprocess(const std::vector<uint8_t>& tg)
{
    const auto l = tg.size();
    if (l >= 11 && tg[0] == FMasterNode && tg[3] == u8(MlTelegramType::CommandA) && tg[6] == 0 && tg[7] == u8(MlPayload::Beo4Key) &&
        tg[8] >= 2 && tg[9] == 1 && IsActive() && FDistributing && OnKey)
    {
        if (tg[5] == 0 && tg[4] == 0 && tg[10] == FSource)
        {
            if (tg[8] == 2)
                OnKey(this, 0, At(tg, 11), 0, 0);
            else
                OnKey(this, 0, At(tg, 11), 0, At(tg, 12));
        }
        else if (IsAlias(Name(), tg[4]) && tg[8] >= 5)
            OnKey(this, 0, At(tg, 11), At(tg, 14), At(tg, 12));
        else if (IsAlias(Name(), tg[4]) && tg[8] < 5)
            OnKey(this, 0, At(tg, 11), 0, 0);
    }
    if (l >= 9 && tg[0] == FMasterNode && (tg[1] == 0xC0 || tg[1] == 0xC1 || tg[1] == 0xC2) && tg[3] == u8(MlTelegramType::CommandA) &&
        tg[4] == FSource && tg[6] == 0 && tg[7] == u8(MlPayload::StandbyHard) && tg.at(9) == 2)
    {
        // C++ port: tg.at(9) throws std::out_of_range for 9 bytes where C# throws IndexOutOfRangeException.
        TraceWriteLine("** HARD STANDBY receive from Master!");
        if (tg[4] == u8(MlSource::VPc1))
        {
            TraceWriteLine("STANDBY on Navigator was received");
            NavStateEvent(At(tg, 13));
            if (FNavigatorState == 0)
            {
                SetDistributingKeepActivator(false);
                FWantedSignal = 0xFF;
                TraceWriteLine("HARD STANDBY on Navigator was performed");
                SetSpeakerMode(0);
            }
        }
        else
        {
            TraceWriteLine("** Stopping Distribution");
            SetDistributingKeepActivator(false);
        }
    }
    // No length check in the original.
    if (At(tg, 1) == u8(MlNode::Am) && At(tg, 2) == 1 && At(tg, 3) == u8(MlTelegramType::CommandA) && At(tg, 4) == FSource &&
        At(tg, 5) == 0 && At(tg, 6) == 0 && At(tg, 7) == u8(MlPayload::StandbySoft) && At(tg, 8) == 0 && At(tg, 9) == 3)
    {
        TraceWriteLine("STANDBY-SOFT_SOUREC received");
        SetDistributingKeepActivator(false);
    }
}

void TPCgenericDevice::IRprocess(const std::vector<uint8_t>& ir, bool& handled)
{
    const auto conf = system->SystemConfiguration();
    if (!(conf == 1 || (conf == 2 && !FAudio) || (conf == 6 && FAudio) || FIrAlways))
        return;
    // C++ port: ir.at() throws std::out_of_range for fewer than 4 bytes where C# throws IndexOutOfRangeException.
    if ((ir.at(0) & 0x7F) == FIrByte0 && ir.at(2) == FIrByte2 && ir.at(3) == FLinkKey && !(!FAudio && (ir.at(0) & 0x80) != 0 && conf == 3))
    {
        const auto was = FLocallySelected;
        ActivateLocallySelected(1);
        if (was)
            OnReselect(this);
        handled = true;
    }
    if (!FLocallySelected)
        return;
    if (ir.at(1) == FLinkId && (ir.at(0) & 0x7F) == FIrByte0 && ir.at(2) == FIrByte2 && TMLgenericDevice::IsSourceControlKey(ir.at(3)))
    {
        OnKey(this, 1, ir.at(3), 0, 0);
        handled = true;
    }
    if (ir.at(3) != u8(Beo4Key::Standby))
        return;
    switch (ir.at(1))
    {
    case 0:
        if (!FAudio)
        {
            DeactivateLocallySelected(true);
            handled = true;
        }
        break;
    case 1:
        if (FAudio)
        {
            DeactivateLocallySelected(true);
            handled = true;
        }
        break;
    default:
        break;
    }
}

void TPCgenericDevice::SendPriSystemStatus(uint8_t destination)
{
    // 22 bytes.
    std::vector<uint8_t> t = {destination, FMasterNode, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00,
        u8(MlPayload::PriSystemStatus), 0x0A, u8(FAudio ? 1 : 2), 0x06, FSource, FPosition, FState, 0x00, 0x00, 0x00,
        u8(FTimeValue >> 8), u8(FTimeValue), 0x01};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

void TPCgenericDevice::SendSourceStatus(uint8_t kind, uint8_t a, uint8_t p4, uint8_t p5, uint8_t p6)
{
    std::vector<uint8_t> t(0x2B);
    t[0] = u8(MlNode::AllSourceUsers);
    t[1] = FMasterNode;
    t[2] = 0x01;
    t[3] = u8(MlTelegramType::Status);
    t[4] = 0x00;
    t[5] = FSource;
    t[6] = 0x00;
    t[7] = u8(MlPayload::SourceStatus);
    t[8] = 0x1A;
    t[9] = 0x04;
    t[10] = FSource;
    // Mask 0x1FBE or 0x0028: bytes 12/13 from 0x4191b68 (Assumption: HiWord, i.e. 0).
    switch (kind)
    {
    case 0:
        t[8] = 0x1F;
        t[0x0B] = 1;
        t[0x0E] = 0x1F;
        t[0x0F] = 0xBE;
        t[0x10] = 1;
        StatusBody(t);
        t[0x17] = a;
        t[0x18] = 3;
        t[0x19] = p5;
        t[0x1A] = 1;
        t[0x1B] = 1;
        t[0x1C] = 3;
        t[0x1D] = 0;
        t[0x1E] = 2;
        t[0x22] = a;
        t[0x23] = p4;
        t[0x28] = p6;
        t[0x29] = Sum(t, 0x29);
        t[0x2A] = 0;
        break;
    case 1:
        t.resize(0x26);
        t[0x0B] = 1;
        t[0x0E] = 0x1F;
        t[0x0F] = 0xBE;
        t[0x10] = 1;
        for (auto i = 0x11; i <= 0x14; i++)
            t[i] = 0xFF;
        t[0x15] = 6;
        for (auto i = 0x16; i <= 0x1E; i++)
            t[i] = 0xFF;
        t[0x22] = a;
        t[0x23] = p4;
        t[0x24] = Sum(t, 0x24);
        t[0x25] = 0;
        break;
    case 2:
        t.resize(0x26);
        t[0x0B] = 1;
        t[0x0E] = 0x00;
        t[0x0F] = 0x28;
        t[0x10] = 1;
        StatusBody(t);
        t[0x17] = a;
        t[0x18] = 3;
        t[0x19] = 1;
        t[0x1A] = 1;
        t[0x1B] = 1;
        t[0x1C] = 3;
        t[0x1D] = 0;
        t[0x1E] = 2;
        t[0x22] = a;
        t[0x23] = p4;
        t[0x24] = Sum(t, 0x24);
        t[0x25] = 0;
        break;
    default:
        break;
    }
    system->SendMl(t);
}

// Common part of kinds 0 and 2: time, position, state, audio or navigator state.
void TPCgenericDevice::StatusBody(std::vector<uint8_t>& t)
{
    t[0x11] = u8(FTimeValue >> 8);
    t[0x12] = u8(FTimeValue);
    t[0x13] = FPosition;
    t[0x14] = 0xFF;
    t[0x15] = FState;
    t[0x16] = u8(FAudio ? 1 : 2);
    if (FSource == u8(MlSource::VPc1))
    {
        if (FNavigatorState == 1)
            t[0x16] = 1;
        if (FNavigatorState == 2)
            t[0x16] = 2;
        if (FNavigatorState == 3)
            t[0x16] = 3;
    }
}

void TPCgenericDevice::SendAsciiStatus()
{
    // C++ port: the text is counted in UTF-16 code units and each unit is cast to a byte, as with the C# string.
    const auto displayText = Utf16(FDisplayText);
    std::u16string text;
    size_t n;
    if (FTextLength == 0)
    {
        text = displayText.size() > 0x20 ? displayText.substr(0, 0x20) : displayText;
        n = text.size();
    }
    else
    {
        n = FTextLength;
        text = displayText.size() > n ? displayText.substr(0, n) : displayText + std::u16string(n - displayText.size(), u' ');
    }
    std::vector<uint8_t> t(n + 0x11);
    t[0] = u8(MlNode::AllSourceUsers);
    t[1] = FMasterNode;
    t[2] = 0x01;
    t[3] = u8(MlTelegramType::InfSta);
    t[4] = 0x00;
    t[5] = FSource;
    t[6] = 0x00;
    t[7] = u8(MlPayload::StatusText);
    t[8] = u8(n + 5);
    t[9] = 0x00;
    t[0x0A] = 0x03;
    t[0x0B] = 0x01;
    t[0x0C] = 0x01;
    t[0x0D] = 0x00;
    t[0x0E] = 0x00;
    for (size_t i = 0; i < n; i++)
        t[0x0F + i] = u8(text[i]);
    t[n + 0x0F] = Sum(t, n + 0x0F);
    t[n + 0x10] = 0;
    system->SendMl(t);
    if (!FTextTwice)
        return;
    auto second = t;
    second[0x0B] = 2;
    second[n + 0x0F] = u8(second[n + 0x0F] + 1);
    system->SendMl(second);
}

void TPCgenericDevice::ActivateLocallySelected(uint8_t activator)
{
    if (FLocallySelected)
        return;
    const auto conf = system->SystemConfiguration();
    if (conf == 5 || conf == 7)
    {
        system->SendIRsimul(u8(MlNode::Vm), u8(MlNode::Am), FLinkId, FLinkKey, false);
        TraceWriteLine("TPCgenericDevice.ActivateLocallySelected - TransmitSimulLowTg");
        return;
    }
    const auto was = IsActive();
    TraceWriteLine("TPCgenericDevice.ActivateLocallySelected - THE REST!!!!");
    OnSelect(this, true);
    FLocallySelected = true;
    FActivator = activator;
    OnLocallySelectedChange(this);
    if (was != IsActive())
        UpdateState();
    DoStatus();
    if (FAutoDeblank)
        OnSelect(this, false);
}

void TPCgenericDevice::DeactivateLocallySelected(bool byStandby)
{
    if (!FLocallySelected)
        return;
    const auto was = IsActive();
    FLocallySelected = false;
    FActivator = 0;
    if (was && !FAutoDeblank)
        OnSelect(this, false);
    OnLocallySelectedChange(this);
    if (was != IsActive())
        UpdateState();
    DoStatus();
    if (byStandby)
        OnDeactivatedByStandby(this);
}

void TPCgenericDevice::Deblank()
{
    if (FLocallySelected || FDistributing)
        OnSelect(this, false);
    else
        system->Warning(this, 0x35, "Unnecessary Deblanking");
}

// ---- Non-virtual methods ----

void TPCgenericDevice::SetDistributingKeepActivator(bool value)
{
    SetDistributing(value, FActivator);
}

void TPCgenericDevice::SetDistributing(bool value, uint8_t activator)
{
    TraceWriteLine(ClassName(this) + ".SetDistributing: AfDistributing: " + std::to_string(value ? 1 : 0));
    if (value == FDistributing)
        return;
    const auto was = IsActive();
    FDistributing = value;
    FActivator = activator;
    TraceWriteLine("TimerHunt3: " + std::to_string(activator));
    OnDistributingChange(this);
    if (was != IsActive())
        UpdateState();
    DoStatus();
}

void TPCgenericDevice::SetActivator(uint8_t activator)
{
    FActivator = activator;
    TraceWriteLine("Update Activator e.g for TimerPlay: " + std::to_string(activator));
}

void TPCgenericDevice::SetPosition(uint8_t position)
{
    FPositionStore = FPosition;
    if (position == FPosition)
        return;
    FPosition = position;
    BroadcastStatus(2);
    DoStatus();
}

void TPCgenericDevice::SetDisplayText(const std::string& text)
{
    FDisplayText = text;
    if (!FSendTextStatus || !FDistributing)
        return;
    SendAsciiStatus();
    DoStatus();
}

void TPCgenericDevice::SendStaticText(const std::vector<uint8_t>& header, const std::string& text)
{
    FTextTwice = false;
    system->SendMl(StaticTextTelegram(header, text));
}

std::vector<uint8_t> TPCgenericDevice::StaticTextTelegram(const std::vector<uint8_t>& header, const std::string& text)
{
    auto chars = Utf16(text);
    if (chars.size() > 0x17)
        chars = chars.substr(0, 0x17);
    const auto n = chars.size();
    std::vector<uint8_t> t(n + 0x18);
    t[0] = u8(MlNode::AllSourceUsers);
    t[1] = FMasterNode;
    t[2] = 0x01;
    t[3] = u8(MlTelegramType::InfSta);
    t[4] = 0x00;
    t[5] = FSource;
    t[6] = 0x00;
    t[7] = 0x0B;
    t[8] = u8(n + 0x0E);
    t[9] = 0x00;
    for (size_t i = 0; i < 6; i++)
        t[0x0A + i] = At(header, i);
    t[0x10] = 0;
    t[0x11] = 0;
    for (size_t i = 0; i < 6; i++)
        t[0x12 + i] = At(header, 6 + i);
    for (size_t i = 0; i < n; i++)
        t[0x18 + i] = u8(chars[i]);
    return t;
}

void TPCgenericDevice::SetNavState(int value)
{
    switch (FNavigatorState)
    {
    case 0:
        FNavigatorState = value;
        break;
    case 1:
        if (value == 3 || value == 2)
            FNavigatorState = 2;
        break;
    case 3:
        if (value == 1)
            FNavigatorState = 2;
        break;
    default:
        break;
    }
    TraceWriteLine("Navigator State=" + std::to_string(FNavigatorState));
}

void TPCgenericDevice::NavStateEvent(int value)
{
    if (value == 2)
        FNavigatorState = 0;
    else
    {
        switch (FNavigatorState)
        {
        case 1:
            if (value == 1)
                FNavigatorState = 0;
            break;
        case 2:
            if (value == 1)
            {
                FNavigatorState = 3;
                OnNavigatorActivate(this);
            }
            if (value == 2)
                FNavigatorState = 0;
            if (value == 3)
            {
                FNavigatorState = 1;
                OnNavigatorActivate(this);
            }
            break;
        case 3:
            if (value == 3)
                FNavigatorState = 0;
            break;
        default:
            break;
        }
    }
    if (value == 0xFF)
        FNavigatorState = 0;
    TraceWriteLine("Navigator State=" + std::to_string(FNavigatorState));
}

void TPCgenericDevice::SendNavigatorStatus()
{
    std::vector<uint8_t> t = {u8(MlNode::Vm), FMasterNode, 0x01, u8(MlTelegramType::Status), 0x00, u8(MlSource::VPc1),
        0x00, 0x10, 0x05, 0x05, 0x02, 0x00, 0x01, 0x01, u8(FNavigatorState)};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
    NavStateEvent(0xFF);
}

bool TPCgenericDevice::IsAlias(const std::string& name, uint8_t source)
{
    return (name == "NAVIGATOR" && source == u8(MlSource::VPc1)) || (name == "N.MUSIC" && source == u8(MlSource::NMusic)) ||
        (name == "N.RADIO" && source == u8(MlSource::NRadio));
}

void TPCgenericDevice::SetSpeakerMode(uint8_t value)
{
    FSpeakerMode = value;
    TraceWriteLine("NU SKRIVER VI SPEAKERMODE: " + std::to_string(value));
}

uint8_t TPCgenericDevice::GetSpeakerMode()
{
    TraceWriteLine("NU L\xC3\x86SER VI SPEAKERMODE: " + std::to_string(FSpeakerMode));
    return FSpeakerMode;
}

std::string TPCgenericDevice::GetMenuName()
{
    const std::string key = "Software\\Bang & Olufsen\\Beolink PC";
    if (FMenuNameKey == "N.MUSIC")
    {
        const auto value = registry.RegReadInt(key, "NMusicDefaultAddress", 0);
        if (value == u8(MlSource::ATape1))
            return "A.MEM";
        if (value == u8(MlSource::NMusic))
            return "N.MUSIC";
        if (value == u8(MlSource::ACd1))
            return "CD";
        return "N.MUSIC";
    }
    if (FMenuNameKey == "N.RADIO")
    {
        const auto value = registry.RegReadInt(key, "NRadioDefaultAddress", 0);
        if (value == u8(MlSource::ATuner1))
            return "RADIO";
        if (value == u8(MlSource::NRadio))
            return "N.RADIO";
        return "N.RADIO";
    }
    return " ";
}

uint8_t TPCgenericDevice::WantedSignalType(TMLserverSettings& registry, uint8_t index)
{
    const uint8_t result = 1;
    auto data = registry.ReadBinary(TMLserverSettings::BeoLinkMedia, "WantedSignalType");
    if (!(data && data->size() == 6))
    {
        // 0x41dc188 (name not confirmed in the original): default 01 01 02 01 04 01, then read again.
        registry.WriteBinary(TMLserverSettings::BeoLinkMedia, "WantedSignalType", {1, 1, 2, 1, 4, 1});
        data = registry.ReadBinary(TMLserverSettings::BeoLinkMedia, "WantedSignalType");
    }
    return data && data->size() == 6 && index < 6 ? (*data)[index] : result;
}

uint8_t TPCgenericDevice::At(const std::vector<uint8_t>& d, size_t i)
{
    return i < d.size() ? d[i] : 0;
}

uint8_t TPCgenericDevice::Sum(const std::vector<uint8_t>& t, size_t count)
{
    uint8_t sum = 0;
    for (size_t i = 0; i < count; i++)
        sum = static_cast<uint8_t>(sum + t[i]);
    return sum;
}

} // namespace mlsrv
