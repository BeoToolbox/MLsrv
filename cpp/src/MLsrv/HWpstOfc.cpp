// C++ port of HWpstOfc.cs.
#include "HWpstOfc.h"

#include "MLsrvAdm.h"
#include "UsbDevice.h"

#include <algorithm>
#include <exception>

namespace mlsrv {

// ==== THWpostOffice ====

THWpostOffice::THWpostOffice(bool debug, bool debugAll, bool useUsb, bool useGrayBox, uint16_t delayInitialise,
    uint8_t konst1, uint8_t lastLegalAdr, uint8_t systemConfiguration)
{
    SetDebug(debug);
    SetDebugAll(debugAll);
    FSystemConfiguration = systemConfiguration;
    Name("HWpostOffice__");
    if (DebugAll())
        DWriteLn("CreateInit BEGIN");
    FSendDebugOnConnect = true;
    (void)useUsb; // GetVersionEx: NT → USB
    FUseUSB = true;
    FUseGrayBox = useGrayBox;
    FLastLegalAdr = lastLegalAdr;
    FUSBproxy = std::unique_ptr<TUSBMLproxy>(new TUSBMLproxy(this, Debug(), DebugAll(), delayInitialise, konst1, lastLegalAdr, systemConfiguration));
    FUSBproxy->OnDebug += [this](TObject* sender, const std::string& text) { ForwardDebug(sender, text); };
    FUSBproxy->OnInitChange += [this](TObject*) { DoOnChange(); OnInitChanged(this); };      // 0x41cbc38
    FUSBproxy->OnMLstateChange += [this](TObject*) { DoOnChange(); OnMLstateChange(this); }; // 0x41cbc5c
    FUSBproxy->OnNodeAdrChange += [this](TObject*) { DoOnChange(); OnNodeAdrChange(this); }; // 0x41cbc80
    FUSBproxy->OnConnectedChange += [this](TObject* sender) { prUSBconnectedChange(sender); };
    FUSBproxy->OnReceive += [this](TObject* sender, UsbObject obj, const std::vector<uint8_t>& d) { prUSBreceive(sender, obj, d); };
    if (DebugAll())
        DWriteLn("CreateInit END");
}

THWpostOffice::~THWpostOffice() = default;

void THWpostOffice::SetDebug(bool value)
{
    TMLServerBaseObject::SetDebug(value);
    if (FUSBproxy)
        FUSBproxy->SetDebug(value);
}

void THWpostOffice::SetDebugAll(bool value)
{
    TMLServerBaseObject::SetDebugAll(value);
    if (FUSBproxy)
        FUSBproxy->SetDebugAll(value);
}

void THWpostOffice::TransmitRaw(uint8_t serviceObject, const std::vector<uint8_t>& data)
{
    FUSBproxy->TransmitRaw(serviceObject, data);
}

void THWpostOffice::Transmit(UsbService service, UsbObject obj, std::initializer_list<uint8_t> data)
{
    TransmitRaw(static_cast<uint8_t>(u8(service) | u8(obj)), std::vector<uint8_t>(data));
}

void THWpostOffice::Transmit(UsbService service, UsbObject obj, const std::vector<uint8_t>& data)
{
    TransmitRaw(static_cast<uint8_t>(u8(service) | u8(obj)), data);
}

void THWpostOffice::TransmitBLActiveTGasText(uint8_t serviceObject, const std::string& text)
{
    const auto bytes = TMLserverAdmin::HexTextToBytes(text, 300);
    if (!bytes)
        throw FormatException("THWpostOffice.TransmitBLActiveTGasText: Syntax Error");
    TransmitRaw(serviceObject, *bytes);
}

void THWpostOffice::TransmitMLasText(const std::string& text)
{
    TransmitBLActiveTGasText(static_cast<uint8_t>(u8(UsbService::Wr) | u8(UsbObject::Ml)), text);
}

void THWpostOffice::LogOffFromHardware()
{
    DWriteLn("LOG OFF FROM HARDWARE");
    Transmit(UsbService::Stp, UsbObject::Device);
}

void THWpostOffice::Warning(TObject* sender, int code, const std::string& text)
{
    DWriteLn("WARNING: " + text);
    OnWarning(sender, code, text);
}

void THWpostOffice::SetInitialised(bool value)
{
    DWriteLn("SetInitialised(" + std::to_string(value ? 1 : 0) + ")");
    auto& proxy = *FUSBproxy;
    if (value)
    {
        if (proxy.Connected())
        {
            if (!proxy.Initialised() && !proxy.Initialising())
                proxy.SetInitialised(true);
        }
        else
        {
            if (DebugAll())
                DWriteLn("SetInitialised: Setting FUSBMLproxy.Connected = True");
            proxy.SetConnected(true);
        }
    }
    else
    {
        if (proxy.Initialised() || proxy.Initialising())
            proxy.SetInitialised(false);
        if (proxy.Connected())
            proxy.SetConnected(false);
    }
}

void THWpostOffice::Destroy()
{
    if (DebugAll())
        DWriteLn("Destroy BEGIN");
    try
    {
        FUSBproxy->SetConnected(false);
    }
    catch (...)
    {
    }
    if (DebugAll())
        DWriteLn("Destroy END");
}

// 0x41cbca4 "prUSBconnectedChange".
void THWpostOffice::prUSBconnectedChange(TObject*)
{
    DWriteLn("prUSBconnectedChange: Connected=" + std::to_string(FUSBproxy->Connected() ? 1 : 0));
    if (FUSBproxy->Connected() && FSendDebugOnConnect)
    {
        if (DebugAll())
            DWriteLn("prUSBconnectedChange: Transmitting cUPsrvWR,cUPobjDebug telegram to BLActive");
        FUSBproxy->Transmit(UsbService::Wr, UsbObject::Debug);
    }
    DoOnChange();
    OnConnectedChanged(this);
}

void THWpostOffice::DoOnChange()
{
    OnChange(this);
}

// 0x41cbdec (name not confirmed in the original): distribute received payload per object to the events.
void THWpostOffice::prUSBreceive(TObject*, UsbObject obj, const std::vector<uint8_t>& d)
{
    const auto n = d.size();
    switch (obj)
    {
    case UsbObject::Ml:
        ReceiveMl(d);
        break;
    case UsbObject::Ir:
        ReceiveIr(d);
        break;
    case UsbObject::Sound:
    case UsbObject::HeadPhoneSwitch:
    case UsbObject::UserSound:
        OnSound(this, obj, d);
        break;
    case UsbObject::Key:
    {
        const uint8_t value = n > 0 ? d[0] : 0;
        DWriteLn(value == 1 ? "KEY: GRANT" : value == 2 ? "KEY: DENY" : "KEY: BAD VALUE");
        if (value == 1)
            OnKey(this, true);
        else if (value == 2)
            OnKey(this, false);
        else
            Warning(this, 0x2a, "Bad Key-object value: " + IntToHex(value, 2));
        break;
    }
    case UsbObject::Regs:
    case UsbObject::Debug:
        OnRegsDebug(this, obj, d);
        break;
    case UsbObject::DeviceId:
        if (n >= 4)
        {
            const auto id = static_cast<uint32_t>(d[0]) << 24 | static_cast<uint32_t>(d[1]) << 16 |
                static_cast<uint32_t>(d[2]) << 8 | static_cast<uint32_t>(d[3]);
            DWriteLn("DeviceID=0x" + IntToHex(id, 8));
            OnDeviceID(this, id);
        }
        else
            Warning(this, 0x2b, "Illegal size of DeviceID Telegram (" + std::to_string(n) + ")");
        break;
    case UsbObject::PowerLink:
        OnPowerLink(this, n > 0 && d[0] == 0);
        break;
    case UsbObject::FanStatus:
        if (n >= 2)
        {
            DWriteLn("FanStatus received (CPUTemp=" + std::to_string(d[0]) + ", FanSpeed=" + std::to_string(d[1]) + ")");
            OnFanStatus(this, d);
        }
        else
            Warning(this, 0x2b, "Illegal size of FanStatus Telegram (" + std::to_string(n) + ")");
        break;
    default:
        break;
    }
}

// ML branch of 0x41cbdec: minimum length 10, protocol 1; with SystemConfiguration 4–7 IR_SIMUL_LOW reaches us
// as IR (0x41cbebe). The original only checks n ≥ 10 and reads up to byte 14; beyond that the rebuild reads 0.
void THWpostOffice::ReceiveMl(const std::vector<uint8_t>& d)
{
    const auto n = d.size();
    if (n <= 9)
    {
        Warning(this, 0x2a, "Illegal ML Telegram length: " + std::to_string(n));
        return;
    }
    if (d[2] != 1)
    {
        Warning(this, 0x2a, "Illegal ML Protocol: 0x" + IntToHex(d[2], 2));
        return;
    }
    auto pass = true;
    if (FSystemConfiguration >= 4 && FSystemConfiguration <= 7)
    {
        // C++ port: d.at(10) throws std::out_of_range for n == 10 where C# throws IndexOutOfRangeException.
        const std::vector<uint8_t> ir{d.at(10), At(d, 11), 0, At(d, 14)};
        if (d[3] == u8(MlTelegramType::CommandA) && d[6] == 0 && d[7] == u8(MlPayload::IrSimulLow) && d[8] >= 5 && d[9] == 2)
        {
            OnReceiveTGIR(this, ir);
            pass = false;
        }
        else if (d[3] == u8(MlTelegramType::Test) && d[6] == 0 && d[7] == 0x5C && d[8] >= 5 && d[9] == 2)
        {
            if (OnReceiveTGIR)
            {
                OnReceiveTGIR(this, ir);
                pass = false;
            }
            // Meaning of the answer not confirmed.
            Transmit(UsbService::Wr, UsbObject::Ml,
                {u8(MlNode::ProductionTest), 0xFA, 0x01, u8(MlTelegramType::Test), 0x00, 0x00, 0x00, 0x5E, 0x00, 0x01});
        }
    }
    if (pass)
        OnReceiveTGML(this, d);
}

// IR branch of 0x41cbdec: pack, check protocol, filter by OptionsProgramming and SystemConfiguration.
void THWpostOffice::ReceiveIr(const std::vector<uint8_t>& d)
{
    const auto n = d.size();
    const auto firmware = FUSBproxy->FirmSWver();
    if (n < static_cast<size_t>(firmware >= 0x28 ? 4 : 3))
    {
        Warning(this, 0x2b, "Illegal size of IR Telegram (" + std::to_string(n) + ")");
        return;
    }
    std::vector<uint8_t> ir(4);
    ir[0] = d[0];
    ir[1] = d[1];
    if (firmware >= 0x28)
    {
        ir[2] = (d[0] & 0x7F) == 0 ? 0 : d[2];
        ir[3] = d[3];
    }
    else
    {
        ir[2] = (d[0] & 0x7F) == 0 ? 0 : 1;
        ir[3] = d[2];
    }
    if (IRoptionsProgramming(ir[1], ir[3]))
        OnIRoptionsProgramming(this);
    if ((d[0] & 7) >= 2)
    {
        Warning(this, 0x2c, "Illegal IR Protocol (" + IntToHex(d[0], 2) + ")");
        return;
    }
    auto ignore = true;
    if (FOptionsProgramming != 1 && !(FSystemConfiguration == 5 || FSystemConfiguration == 7) &&
        (FOptionsProgramming == 2) == (d[0] == 0x80))
    {
        switch (FSystemConfiguration)
        {
        case 4:
            if ((ir[1] == 1 || (ir[1] == 0x0F && ir[3] == u8(Beo4Key::Standby))) && !IgnoreIr(4, ir[1], ir[3]))
            {
                OnReceiveTGIR(this, ir);
                TraceWriteLine("IR-reception THWpostOffice  - passed to FReceiveTGIR");
                ignore = false;
            }
            break;
        case 6:
            if (!IgnoreIr(6, ir[1], ir[3]))
            {
                OnReceiveTGIR(this, ir);
                ignore = false;
            }
            break;
        default:
            OnReceiveTGIR(this, ir);
            ignore = false;
            break;
        }
    }
    if (ignore && Debug())
        DWriteLn("IR: IGNORING TELEGRAM");
}

// 0x41cc6f8 (name not confirmed in the original): discard IR per configuration? Set Q: Assumption Beo4 video source keys.
bool THWpostOffice::IgnoreIr(int conf, uint8_t link, uint8_t key)
{
    const auto q = key == u8(Beo4Key::Tv) || key == u8(Beo4Key::VAux) || key == u8(Beo4Key::VTape) ||
        key == u8(Beo4Key::Dvd) || key == 0x87 || key == u8(Beo4Key::Sat);
    if (conf == 4)
        return q;
    if (link == 0 || link == 5 || (link == 1 && q))
    {
        TraceWriteLine("Yes - video src/cmd in SysConf-6");
        return true;
    }
    TraceWriteLine("No - video src/cmd in SysConf-6");
    return false;
}

// 0x41cce20 ("WARNING - optionprogramming has been disabled operated from IR"): always returns false; the dead code
// after it (registry OptionsProgramming/SystemConfiguration via IR) is never executed.
bool THWpostOffice::IRoptionsProgramming(uint8_t, uint8_t)
{
    if (DebugAll())
        DWriteLn("WARNING - optionprogramming has been disabled operated from IR");
    return false;
}

uint8_t THWpostOffice::At(const std::vector<uint8_t>& d, size_t i)
{
    return i < d.size() ? d[i] : 0;
}

// ==== TUSBMLproxy ====

const std::vector<uint8_t> TUSBMLproxy::ObjectCodes = {u8(UsbObject::Ml), u8(UsbObject::MlStatus), u8(UsbObject::Ir),
    u8(UsbObject::Sound), u8(UsbObject::Key), u8(UsbObject::SoundSw), u8(UsbObject::HeadPhoneSwitch),
    u8(UsbObject::HeadPhoneMute), u8(UsbObject::Device), u8(UsbObject::Regs), u8(UsbObject::Versions),
    u8(UsbObject::PowerLink), u8(UsbObject::Volume), u8(UsbObject::Bass), u8(UsbObject::Treble), u8(UsbObject::Balance),
    u8(UsbObject::Loudness), u8(UsbObject::Flash), u8(UsbObject::FlashExtended), u8(UsbObject::Debug),
    u8(UsbObject::DeviceId), u8(UsbObject::PowerState), u8(UsbObject::Option), u8(UsbObject::FanControl),
    u8(UsbObject::PlLinkData), u8(UsbObject::FanStatus), u8(UsbObject::UserSound)};

TUSBMLproxy::TUSBMLproxy(THWpostOffice* postOffice, bool debug, bool debugAll, uint16_t delayInitialise, uint8_t konst1,
    uint8_t lastLegalAdr, uint8_t systemConfiguration)
    : postOffice(postOffice), konst1(konst1), nodeAdr(lastLegalAdr), FSystemConfiguration(systemConfiguration)
{
    SetDebug(debug);
    SetDebugAll(debugAll);
    if (DebugAll())
        DWriteLn("CreateInit BEGIN");
    Name("USBMLproxy____");
    if (postOffice == nullptr)
        throw ArgumentException("TUSBMLproxy: PostOffice is nil");
    FTGinterByteTimeout = 600;
    FFlashResultTimeout = 500;
    FWDM = std::make_unique<TMLServerWDM>();
    FWDM->SetDebug(debug);
    FWDM->SetDebugAll(debugAll);
    FWDM->OnDebug += [this](TObject* sender, const std::string& text) { ForwardDebug(sender, text); };
    FWDM->OnDeviceChange += [this](TObject* sender) { prDeviceChange(sender); };
    FWDM->OnReceive += [this](TObject* sender, const std::vector<uint8_t>& data) { prReceiveFromWDM(sender, data); };
    startDelayTimer.Interval(delayInitialise);
    startDelayTimer.Enabled(false);
    startDelayTimer.OnTimer([this] { tmrStartDelay(); });
    initTimeoutTimer.Interval(12000);
    initTimeoutTimer.Enabled(false);
    initTimeoutTimer.OnTimer([this] { tmrInitTimeout(); });
    txBufFreeTimer.Interval(6000);
    txBufFreeTimer.Enabled(false);
    txBufFreeTimer.OnTimer([this] { tmrTxBufFree(); });
    unsuspendTimer.Interval(2000);
    unsuspendTimer.Enabled(false);
    unsuspendTimer.OnTimer([this] { tmrInfUnsuspend(); });
    FMLstate = 0;
    FNodeAddress = 0xFF;
    if (DebugAll())
        DWriteLn("CreateInit END");
}

TUSBMLproxy::~TUSBMLproxy() = default;

void TUSBMLproxy::SetDebug(bool value)
{
    TMLServerBaseObject::SetDebug(value);
    if (FWDM)
        FWDM->SetDebug(value);
}

void TUSBMLproxy::SetDebugAll(bool value)
{
    TMLServerBaseObject::SetDebugAll(value);
    if (FWDM)
        FWDM->SetDebugAll(value);
}

std::vector<uint8_t> TUSBMLproxy::Frame(uint8_t serviceObject, const std::vector<uint8_t>& data)
{
    std::vector<uint8_t> frame;
    frame.reserve(data.size() + 4);
    frame.push_back(TBLActiveTG::Start);
    frame.push_back(static_cast<uint8_t>(data.size() + 1));
    frame.push_back(serviceObject);
    frame.insert(frame.end(), data.begin(), data.end());
    frame.push_back(TBLActiveTG::End);
    return frame;
}

void TUSBMLproxy::TransmitRaw(uint8_t serviceObject, const std::vector<uint8_t>& data)
{
    auto frame = Frame(serviceObject, data);
    if (serviceObject == (u8(UsbService::Wr) | u8(UsbObject::Ml)))
    {
        txQueue.push_back(std::move(frame));
        SendNextML();
    }
    else
        WritePipe(frame);
}

void TUSBMLproxy::Transmit(UsbService service, UsbObject obj, std::initializer_list<uint8_t> data)
{
    TransmitRaw(static_cast<uint8_t>(u8(service) | u8(obj)), std::vector<uint8_t>(data));
}

void TUSBMLproxy::Transmit(UsbService service, UsbObject obj, const std::vector<uint8_t>& data)
{
    TransmitRaw(static_cast<uint8_t>(u8(service) | u8(obj)), data);
}

void TUSBMLproxy::SimulateReceive(const std::vector<uint8_t>& frame)
{
    ReceiveTelegram(frame);
}

void TUSBMLproxy::RequestDeviceID()
{
    Transmit(UsbService::Rd, UsbObject::DeviceId);
}

void TUSBMLproxy::SetConnected(bool value)
{
    if (value == Connected())
        return;
    DWriteLn("SetConnected(" + std::to_string(value ? 1 : 0) + ")");
    ignoreTransmits = false;
    FWDM->SetConnected(value);
}

void TUSBMLproxy::SetInitialised(bool value)
{
    const auto oldInitialised = FInitialised;
    const auto oldInitialising = FInitialising;
    if (value)
    {
        if (!FInitialised && !FInitialising)
        {
            DWriteLn("INITIALISING: START DELAY");
            FInitialising = true;
            startDelayTimer.Enabled(true);
        }
    }
    else
    {
        DWriteLn("INITIALISED: FALSE");
        FInitialising = false;
        FInitialised = false;
        mlStartSent = false;
        mlStopSent = false;
        FMLstate = 0;
        FTxBufFree = false;
        FNodeAddress = 0xFF;
        startDelayTimer.Enabled(false);
        initTimeoutTimer.Enabled(false);
        txQueue.clear();
        txBufFreeTimer.Enabled(false);
        flashActive = false;
        flashStopSent = false;
    }
    if (oldInitialised != FInitialised || oldInitialising != FInitialising)
        OnInitChange(this);
}

std::optional<intptr_t> TUSBMLproxy::WndProc(uint32_t message, intptr_t wParam)
{
    switch (message)
    {
    case 0x11:
        DWriteLn("WM_QUERYENDSESSION");
        if (Connected())
        {
            DWriteLn("Sending PL-standby");
            Transmit(UsbService::Wr, UsbObject::PowerLink, {0x00});
        }
        return 1;
    case 0x218:
        switch (wParam)
        {
        case 0:
        case 1:
            DWriteLn("WM_POWERBROADCAST: QuerySuspend");
            return 1;
        case 2:
        case 3:
            DWriteLn("WM_POWERBROADCAST: Query Failed");
            return 0;
        case 4:
        case 5:
            DWriteLn("WM_POWERBROADCAST: Suspend");
            connectedBeforeSuspend = Connected();
            suspended = true;
            return 0;
        case 6:
        case 7:
        case 8:
            DWriteLn("WM_POWERBROADCAST: Resume");
            if (connectedBeforeSuspend)
            {
                connectedBeforeSuspend = false;
                DWriteLn("RECONNECT: After Suspend");
                SetConnected(true);
            }
            suspended = false;
            return 0;
        default:
            break;
        }
        return std::nullopt;
    default:
        break;
    }
    return std::nullopt;
}

void TUSBMLproxy::Poll(int timeoutMs)
{
    FWDM->Poll(timeoutMs);
}

// 0x41cd9c8: start delay elapsed → STR/ML.
void TUSBMLproxy::tmrStartDelay()
{
    startDelayTimer.Enabled(false);
    DWriteLn("INITIALISING: ML START");
    Transmit(UsbService::Str, UsbObject::Ml, {nodeAdr, u8(konst1 != 0 ? 0x00 : 0xFF)});
    mlStartSent = true;
    initTimeoutTimer.Enabled(true);
}

// 0x41cda40.
void TUSBMLproxy::tmrInitTimeout()
{
    initTimeoutTimer.Enabled(false);
    postOffice->Warning(this, 0x1b, "USB Initialisation Timeout");
    SetInitialised(false);
}

// 0x41cda90: no release from the box → STP/ML and re-initialise.
void TUSBMLproxy::tmrTxBufFree()
{
    txBufFreeTimer.Enabled(false);
    DWriteLn("TIMEOUT ON TX_BUF_FREE");
    SetInitialised(false);
    FInitialising = true;
    OnInitChange(this);
    DWriteLn("RE-INITIALISE WITH ML STOP");
    Transmit(UsbService::Stp, UsbObject::Ml, {nodeAdr, u8(konst1 != 0 ? 0xFF : 0x00)});
    mlStopSent = true;
    initTimeoutTimer.Enabled(true);
    postOffice->Warning(this, 0x24, "No TGMLtxBufFree received. Resetting.");
}

// 0x41d0040.
void TUSBMLproxy::tmrInfUnsuspend()
{
    unsuspendTimer.Enabled(false);
    if (Connected())
        Transmit(UsbService::Str, UsbObject::PowerState);
}

// 0x41cdba4 "prDeviceChange" (WDM +0x60).
void TUSBMLproxy::prDeviceChange(TObject*)
{
    DWriteLn(Connected() ? "CONNECT: TRUE" : "CONNECT: FALSE");
    ignoreTransmits = false;
    if (!Connected() && flashActive)
    {
        if (DebugAll())
            DWriteLn("prDeviceChange: Premature flashing end");
        flashActive = false;
        flashStopSent = false;
    }
    if (suspended)
    {
        if (DebugAll())
            DWriteLn("prDeviceChange: System gone into suspend mode");
        if (Connected())
            unsuspendTimer.Enabled(true);
        return;
    }
    if (DebugAll())
        DWriteLn("prDeviceChange: Passing ConnectedChange event on");
    OnConnectedChange(this);
    if (Connected())
    {
        if (DebugAll())
            DWriteLn("prDeviceChange: Setting Initialised TRUE (starts init process)");
        SetInitialised(true);
    }
    else
    {
        if (DebugAll())
            DWriteLn("prDeviceChange: Setting Initialised FALSE");
        SetInitialised(false);
    }
}

// 0x41cddfc "prReceiveFromWDM": assemble bytes one by one into telegrams.
void TUSBMLproxy::prReceiveFromWDM(TObject*, const std::vector<uint8_t>& data)
{
    if (DebugAll())
        DWriteLn("prReceiveFromWDM BEGIN");
    for (const auto b : data)
    {
        const auto t = TickCount();
        if (!rxBuffer.empty() && t - rxLastTick > FTGinterByteTimeout)
        {
            postOffice->Warning(this, 0x1d, "Telegram timed out (Space = " + std::to_string(t - rxLastTick) + " mS)");
            DWriteLn("RX DISCARD: " + Hex(rxBuffer));
            rxBuffer.clear();
        }
        rxLastTick = t;
        auto bad = false;
        switch (rxBuffer.size())
        {
        case 0:
            if (b == TBLActiveTG::Start)
                rxBuffer.push_back(b);
            else
            {
                postOffice->Warning(this, 0x1d, "Illegal Telegram Start Character: 0x" + IntToHex(b, 2));
                bad = true;
            }
            break;
        case 1:
            if (b >= 2)
                rxBuffer.push_back(b);
            else
            {
                postOffice->Warning(this, 0x1d, "Illegal Telegram Size: " + std::to_string(b));
                bad = true;
            }
            break;
        default:
            if (rxBuffer.size() == static_cast<size_t>(rxBuffer[1]) + 2)
            {
                if (b == TBLActiveTG::End)
                {
                    rxBuffer.push_back(b);
                    const auto frame = rxBuffer;
                    rxBuffer.clear();
                    rxLastTick = 0;
                    ReceiveTelegram(frame);
                }
                else
                {
                    postOffice->Warning(this, 0x1d, "Illegal Telegram Stop Character: 0x" + IntToHex(b, 2));
                    bad = true;
                }
            }
            else
                rxBuffer.push_back(b);
            break;
        }
        if (bad)
        {
            if (Debug())
            {
                rxBuffer.push_back(b);
                DWriteLn("RX DISCARD: " + Hex(rxBuffer));
            }
            rxBuffer.clear();
            rxLastTick = 0;
        }
    }
    if (DebugAll())
        DWriteLn("prReceiveFromWDM END");
}

// 0x41cec54 (name not confirmed in the original): check frame and distribute.
void TUSBMLproxy::ReceiveTelegram(const std::vector<uint8_t>& t)
{
    const auto n = t.size();
    Telegram("RX", t);
    DWriteLn("RX: " + FormatTelegram(t));
    if (n < 5)
    {
        postOffice->Warning(this, 0x1d, "Bad USB Telegram Size: " + std::to_string(n));
        return;
    }
    if (t[0] != TBLActiveTG::Start || t[n - 1] != TBLActiveTG::End)
    {
        postOffice->Warning(this, 0x1d, "Bad USB Telegram Header: 0x" + IntToHex(t[0], 2) + "/0x" + IntToHex(t[n - 1], 2));
        return;
    }
    if (t[1] != n - 3)
    {
        postOffice->Warning(this, 0x1d, "Bad USB Telegram Data Size: " + std::to_string(t[1]));
        return;
    }
    const auto service = static_cast<UsbService>(t[2] & 0xE0);
    if (!(service == UsbService::Inf || service == UsbService::Rds))
    {
        postOffice->Warning(this, 0x1d, "Bad Telegram Service: 0x" + IntToHex(u8(service), 2));
        return;
    }
    const auto obj = static_cast<UsbObject>(t[2] & 0x1F);
    if (!IsDefined(obj))
    {
        postOffice->Warning(this, 0x1d, "Bad Telegram Object: 0x" + IntToHex(u8(obj), 2));
        return;
    }
    if (!FInitialised && !(obj == UsbObject::MlStatus || obj == UsbObject::Versions))
    {
        DWriteLn("RX: IGNORING last Telegram");
        return;
    }
    switch (obj)
    {
    case UsbObject::Ml:
    case UsbObject::Ir:
    case UsbObject::Sound:
    case UsbObject::Key:
    case UsbObject::HeadPhoneSwitch:
    case UsbObject::Regs:
    case UsbObject::PowerLink:
    case UsbObject::Debug:
    case UsbObject::DeviceId:
    case UsbObject::FanStatus:
    case UsbObject::UserSound:
        OnReceive(this, obj, std::vector<uint8_t>(t.begin() + 3, t.end() - 1));
        break;
    case UsbObject::MlStatus:
        ReceiveMLstatus(t);
        break;
    case UsbObject::Device:
        if (t[3] == 0)
        {
            postOffice->Warning(this, 0x1c, "USB Device has reset itself");
            SetInitialised(false);
            SetInitialised(true);
        }
        else
            postOffice->Warning(this, 0x1d, "Illegal Device State: " + IntToHex(t[3], 2));
        break;
    case UsbObject::Versions:
        ReceiveVersions(t);
        break;
    case UsbObject::Flash:
        ReceiveFlash();
        break;
    default:
    {
        // The original outputs the ordinal, not the code (table 0x421a7a8).
        const auto it = std::find(ObjectCodes.begin(), ObjectCodes.end(), u8(obj));
        const auto index = it == ObjectCodes.end() ? -1 : static_cast<int>(it - ObjectCodes.begin());
        postOffice->Warning(this, 0x1d, "Illegal Telegram Object 0x" + IntToHex(static_cast<uint32_t>(index), 2));
        break;
    }
    }
}

// 0x41ce864 (name not confirmed in the original).
void TUSBMLproxy::ReceiveMLstatus(const std::vector<uint8_t>& t)
{
    const auto n = t.size();
    if (n < 7)
    {
        postOffice->Warning(this, 0x1d, "Bad ML-Status Telegram Size: " + std::to_string(n));
        return;
    }
    const auto stateChanged = t[3] != FMLstate;
    const auto adrChanged = t[5] != FNodeAddress;
    FMLstate = t[3];
    FTxBufFree = t[4] != 0;
    FNodeAddress = t[5];
    if (FNodeAddress != 0xFF)
    {
        if (FNodeAddress < 1 || FNodeAddress > 0x7F)
        {
            postOffice->Warning(this, 0x1e, "Illegal Node address: 0x" + IntToHex(FNodeAddress, 2));
            FNodeAddress = nodeAdr;
            DWriteLn("BAD NODE ADR: USING 0x" + IntToHex(FNodeAddress, 2));
        }
        nodeAdr = FNodeAddress;
    }
    if (FInitialised && FTxBufFree)
    {
        txBufFreeTimer.Enabled(false);
        SendNextML();
    }
    if (FInitialising && (mlStartSent || mlStopSent) && FMLstate == 1)
    {
        DWriteLn("INITIALISING: GET VERSION");
        FFirmSWver = 0;
        FVersionByte5 = 0;
        FBLHWVersion = 0;
        Transmit(UsbService::Rd, UsbObject::Versions);
    }
    if (stateChanged)
        OnMLstateChange(this);
    if (adrChanged)
        OnNodeAdrChange(this);
    switch (FMLstate)
    {
    case 0:
    case 1:
        break;
    case 2:
        postOffice->Warning(this, 0x1f, "ML-ERROR: ADR_CONFIG_IMPOSS");
        break;
    case 4:
        postOffice->Warning(this, 0x20, "ML-ERROR: LINK_TIED_DOWN");
        break;
    case 6:
        postOffice->Warning(this, 0x21, "ML-ERROR: LINK_TIED_UP");
        break;
    case 8:
        postOffice->Warning(this, 0x22, "ML-ERROR: CD_32");
        break;
    default:
        postOffice->Warning(this, 0x23, "ML-ERROR: Unknown: 0x" + IntToHex(FMLstate, 2));
        break;
    }
}

// Versions branch of 0x41cec54 (0x41cef8c ff.): remember firmware/hardware, check firmware, WR/Option, READY.
void TUSBMLproxy::ReceiveVersions(const std::vector<uint8_t>& t)
{
    const auto n = t.size();
    if (n >= 8)
    {
        FFirmSWver = static_cast<uint16_t>(t[3] << 8 | t[4]);
        FVersionByte5 = t[5];
        FBLHWVersion = t[6];
    }
    else if (n >= 6)
    {
        FFirmSWver = 9;
        FVersionByte5 = 0;
        FBLHWVersion = 1;
    }
    else
    {
        postOffice->Warning(this, 0x1d, "Bad Version Telegram Size: " + std::to_string(n));
        return;
    }
    if (FFirmSWver < 0x30)
        postOffice->Warning(this, 0x1a, "BeoLink-Active firmware version is too low (" + IntToHex(FFirmSWver, 4) + ")");
    if (!(FInitialising && (mlStartSent || mlStopSent)))
        return;
    if (FFirmSWver >= 0x75)
    {
        DWriteLn("INITIALISING: TRANSMIT OPTION");
        if (const auto option = OptionData(FSystemConfiguration))
            Transmit(UsbService::Wr, UsbObject::Option, *option);
    }
    else
        DWriteLn("INITIALISING: TRANSMIT OPTION (Dropped)");
    FInitialising = false;
    mlStartSent = false;
    mlStopSent = false;
    FInitialised = true;
    FTxBufFree = true;
    initTimeoutTimer.Enabled(false);
    DWriteLn("INITIALISING: READY");
    OnInitChange(this);
}

std::optional<std::vector<uint8_t>> TUSBMLproxy::OptionData(int systemConfiguration)
{
    switch (systemConfiguration)
    {
    case 1: return std::vector<uint8_t>{0x02, 0xC0, 0xC1, 0x80};
    case 2: return std::vector<uint8_t>{0x01, 0xC0, 0x80, 0x83};
    case 3: return std::vector<uint8_t>{0x00, 0x82, 0x80, 0x83};
    case 4: return std::vector<uint8_t>{0x10, 0xC1, 0x80, 0x83, 0x04};
    case 5: return std::vector<uint8_t>{0x10, 0xC1, 0x80, 0x83, 0x05};
    case 6: return std::vector<uint8_t>{0x10, 0xC1, 0x80, 0x83, 0x06};
    case 7: return std::vector<uint8_t>{0x10, 0x80, 0x80, 0x83, 0x07};
    case 8: return std::vector<uint8_t>{0x10, 0xC1, 0x80, 0x83, 0x08};
    default: return std::nullopt;
    }
}

// 0x41ce2bc, branch without flashing in progress (TBLactiveFlash is not rebuilt, +0x55 stays off).
void TUSBMLproxy::ReceiveFlash()
{
    if (flashActive)
        return;
    if (flashStopSent)
    {
        DWriteLn("Ignoring all transmits from now on");
        ignoreTransmits = true;
        flashStopSent = false;
    }
    else if (TickCount() - 0 > 500) // +0x70 (last flash tick) stays 0 without flashing
        postOffice->Warning(this, 0x1d, "Unexpected Flash Object received");
}

// 0x41cfa48 (name not confirmed in the original): send the next WR/ML when the box is free.
void TUSBMLproxy::SendNextML()
{
    if (txQueue.empty() || !FTxBufFree)
        return;
    const auto frame = txQueue[0];
    FTxBufFree = false;
    WritePipe(frame);
    txQueue.erase(txQueue.begin());
    txBufFreeTimer.Enabled(true);
}

// 0x41cf560 (name not confirmed in the original).
void TUSBMLproxy::WritePipe(const std::vector<uint8_t>& frame)
{
    if (!FWDM->Connected())
    {
        DWriteLn("TX FAIL(2): " + FormatTelegram(frame));
        postOffice->Warning(this, 0x18, "Not connected to USB device");
        return;
    }
    if (ignoreTransmits)
    {
        DWriteLn("TX: IGNORING " + FormatTelegram(frame));
        return;
    }
    DWriteLn("TX: " + FormatTelegram(frame));
    try
    {
        Telegram("TX", frame);
        if (FWDM->Write(frame) == 0)
            DWriteLn("X-TRA USB-TX: OK");
        else
        {
            DWriteLn("X-TRA USB-TX: Re-transmit again");
            FWDM->Write(frame);
        }
    }
    catch (const std::exception&)
    {
        DWriteLn("TX FAIL(1): " + FormatTelegram(frame));
        postOffice->Warning(this, 0x19, "Transmit failed while seemingly connected to USB device");
    }
}

std::string TUSBMLproxy::FormatTelegram(const std::vector<uint8_t>& t)
{
    const auto n = t.size();
    std::string text;
    if (n < 4)
        text = "Bad USB Telegram Size";
    else if (t[0] != TBLActiveTG::Start || t[n - 1] != TBLActiveTG::End)
        text = "Bad USB Telegram Header";
    else if (t[1] != n - 3)
        text = "Bad USB Telegram Data Size";
    else if (!IsDefined(static_cast<UsbService>(t[2] & 0xE0)))
        text = "Bad Telegram Service";
    else if (!IsDefined(static_cast<UsbObject>(t[2] & 0x1F)))
        text = "Bad Telegram Object";
    else
        text = ToString(static_cast<UsbService>(t[2] & 0xE0)) + " " + ToString(static_cast<UsbObject>(t[2] & 0x1F)) + "(" +
            Hex(std::vector<uint8_t>(t.begin() + 3, t.end() - 1)) + ")";
    return text + " [Raw " + Hex(t) + "]";
}

std::string TUSBMLproxy::Hex(const std::vector<uint8_t>& bytes)
{
    return HexJoin(bytes);
}

// ==== TMLServerWDM ====

TMLServerWDM::TMLServerWDM() = default;

TMLServerWDM::~TMLServerWDM() = default;

void TMLServerWDM::SetConnected(bool value)
{
    if (value == Connected())
        return;
    if (value)
    {
        // C++ port: LibUsbDotNet (WinUSB path list / UsbDeviceFinder) is replaced by UsbDevice::Open (UsbDevice_win.cpp
        // or UsbDevice_libusb.cpp); reader and writer are part of the opened UsbDevice.
        device = UsbDevice::Open(VendorId, ProductId);
        if (!device)
            throw InvalidOperationException("USB Device not found");
    }
    else
        Close();
    OnDeviceChange(this);
}

int TMLServerWDM::Write(const std::vector<uint8_t>& data)
{
    if (!device)
        return -1;
    int written = 0;
    const auto error = device->Write(data.data(), static_cast<int>(data.size()), 1000, written);
    return error == 0 && written == static_cast<int>(data.size()) ? 0 : error == 0 ? -1 : error;
}

void TMLServerWDM::Poll(int timeoutMs)
{
    if (!device)
        return;
    std::vector<uint8_t> buffer(MaxPacketSize);
    int read = 0;
    const auto error = device->Read(buffer.data(), MaxPacketSize, timeoutMs, read);
    if (error != 0 && error != UsbDevice::IoTimedOut)
    {
        // C++ port: the error is written as a number (C#: name of the LibUsbDotNet ErrorCode).
        DWriteLn("USB read error: " + std::to_string(error));
        Close();
        OnDeviceChange(this);
        return;
    }
    if (read > 0)
    {
        buffer.resize(static_cast<size_t>(read));
        OnReceive(this, buffer);
    }
}

void TMLServerWDM::Close()
{
    device.reset();
}

} // namespace mlsrv
