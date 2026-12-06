// C++ port of HWpstOfc.cs.
#include "HWpstOfc.h"

#include "MLsrvAdm.h"
#include "UsbDevice.h"

#include <algorithm>
#include <cctype>
#include <exception>
#include <random>

namespace mlsrv {

// Delphi Random(n) (Randomize in THWpostOffice.SimulateErrors): C++ port with one generator for the unit.
static int DelphiRandom(int n)
{
    static std::mt19937 generator{std::random_device{}()};
    return std::uniform_int_distribution<int>(0, n - 1)(generator);
}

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
    // 0x41cb4a5/0x41cb52e: +0x20 = useUsb, but GetVersionEx with dwPlatformId = VER_PLATFORM_WIN32_NT (2, 0x41cb533)
    // sets it to 1. Only with +0x20 = 0 (Windows 9x) the original takes the RS232 branch 0x41cb60d (TRS232MLproxy.Create
    // 0x41c90cc with the handlers 0x41cb95c, 0x41cb9dc "RS232 ML Error 0x" and 0x41cbaac receive); on NT it jumps over
    // it (0x41cb608). The rebuild runs only on NT-type systems (or Linux/macOS, without the VXD as well): always USB.
    (void)useUsb;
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
        FUSBproxy->Destroy();
    }
    catch (...)
    {
    }
    TMLServerBaseObject::Destroy();
    if (DebugAll())
        DWriteLn("Destroy END");
}

void THWpostOffice::SimulateErrors(int flashFileErrors, int flashErrors)
{
    // Randomize: the generator of DelphiRandom is seeded already.
    if (FUSBproxy)
    {
        FUSBproxy->simulateFlashErrors = flashErrors;
        FUSBproxy->FFlash->simulateFileErrors = flashFileErrors;
    }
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
    flashBlockSize = 0x14;
    FWDM = std::make_unique<TMLServerWDM>();
    FWDM->SetDebug(debug);
    FWDM->SetDebugAll(debugAll);
    FWDM->OnDebug += [this](TObject* sender, const std::string& text) { ForwardDebug(sender, text); };
    wdmDeviceChangeToken = FWDM->OnDeviceChange += [this](TObject* sender) { prDeviceChange(sender); };
    wdmReceiveToken = FWDM->OnReceive += [this](TObject* sender, const std::vector<uint8_t>& data) { prReceiveFromWDM(sender, data); };
    FFlash = std::unique_ptr<TBLactiveFlash>(new TBLactiveFlash(this));
    FFlash->SetDebug(Debug());
    FFlash->SetDebug(DebugAll()); // as in the original (0x41cd198): SetDebug a second time, not SetDebugAll
    FFlash->OnDebug += [this](TObject* sender, const std::string& text) { ForwardDebug(sender, text); };
    startDelayTimer.Interval(delayInitialise);
    startDelayTimer.Enabled(false);
    startDelayTimer.OnTimer([this] { tmrStartDelay(); });
    initTimeoutTimer.Interval(12000);
    initTimeoutTimer.Enabled(false);
    initTimeoutTimer.OnTimer([this] { tmrInitTimeout(); });
    txBufFreeTimer.Interval(6000);
    txBufFreeTimer.Enabled(false);
    txBufFreeTimer.OnTimer([this] { tmrTxBufFree(); });
    flashTimer.Enabled(false);
    flashTimer.Interval(1000);
    flashTimer.OnTimer([this] { tmrFlash(); });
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
    if (FFlash)
        FFlash->SetDebug(value);
}

void TUSBMLproxy::SetDebugAll(bool value)
{
    TMLServerBaseObject::SetDebugAll(value);
    if (FWDM)
        FWDM->SetDebugAll(value);
    if (FFlash)
        FFlash->SetDebugAll(value);
}

void TUSBMLproxy::Destroy()
{
    if (DebugAll())
        DWriteLn("Destroy BEGIN");
    FFlash->Destroy();
    flashTimer.Enabled(false);
    txBufFreeTimer.Enabled(false);
    initTimeoutTimer.Enabled(false);
    startDelayTimer.Enabled(false);
    unsuspendTimer.Enabled(false);
    FWDM->OnReceive -= wdmReceiveToken;
    FWDM->OnDeviceChange -= wdmDeviceChangeToken;
    FWDM->Destroy();
    txQueue.clear();
    rxBuffer.clear();
    if (DebugAll())
        DWriteLn("Destroy END");
    TMLServerBaseObject::Destroy();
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
        flashTimer.Enabled(false);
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
        flashTimer.Enabled(false);
        FlashError(4);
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
        ReceiveFlash(t);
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

const char* const TUSBMLproxy::FlashErrorNames[8] = {"None", "Byte Flash Error", "Illegal Flash Error",
    "Byte Flash Timeout", "USB Device disconnected", "Required event handler not defined", "Syntax Error in HEX file",
    "Checksum Error in Hex file"};

// 0x41ce2bc (name not confirmed in the original): answer of the box to STR/WR Flash (byte 3: 0 OK, 1 byte
// flash error), during flashing send the next byte (Flash) or block (FlashExtended).
void TUSBMLproxy::ReceiveFlash(const std::vector<uint8_t>& t)
{
    // End of the data (same code in both branches of the original): error → stop without STP/Flash; otherwise
    // ask the receiver of +0xc0 (preset: cancel), cancel → without STP/Flash, activate → STP/Flash.
    const auto flashEnd = [this](bool error)
    {
        if (error)
            FlashStop(false);
        else if (OnFlashEnd)
        {
            bool cancel = true;
            DoOnFlashEnd(flashCount, cancel);
            FlashStop(!cancel);
        }
        else
            FlashStop(false);
    };

    auto result = t[3];
    if (flashActive)
    {
        flashTimer.Enabled(false);
        if (simulateFlashErrors > 0)
        {
            switch (DelphiRandom(simulateFlashErrors))
            {
            case 0:
                DWriteLn("** SIMULATING FLASH ERROR (#0)");
                result = 1;
                break;
            case 1:
                DWriteLn("** SIMULATING FLASH ERROR (#1)");
                result = 2;
                break;
            default:
                break;
            }
        }
        switch (result)
        {
        case 0:
            if (!OnFlashNextByte)
            {
                postOffice->Warning(this, 0x25, "OnFlashNextByte is not defined");
                flashActive = false;
                FlashError(5);
            }
            else if (flashExtended)
            {
                std::vector<uint8_t> buffer(static_cast<size_t>(flashBlockSize) + 2);
                bool finished = false;
                bool error = false;
                uint16_t address = 0;
                uint8_t data = 0;
                if (flashBytePending)
                {
                    address = flashPendingAddress;
                    data = flashPendingData;
                    finished = false;
                }
                else
                {
                    finished = true;
                    OnFlashNextByte(this, finished, error, address, data);
                }
                if (!finished)
                {
                    flashBytePending = false;
                    auto last = address;
                    int n = 1;
                    buffer[0] = static_cast<uint8_t>(address >> 8);
                    buffer[1] = static_cast<uint8_t>(address);
                    buffer[2] = data;
                    while (!finished && flashBlockSize > n)
                    {
                        finished = true;
                        error = false;
                        OnFlashNextByte(this, finished, error, address, data);
                        if (!finished && address == last + 1)
                        {
                            buffer[n + 2] = data;
                            n++;
                            last = address;
                        }
                        else if (!finished)
                        {
                            finished = true;
                            flashBytePending = true;
                            flashPendingAddress = address;
                            flashPendingData = data;
                        }
                    }
                    if (finished && error)
                        FlashStop(false);
                    else
                    {
                        Transmit(UsbService::Wr, UsbObject::FlashExtended, std::vector<uint8_t>(buffer.begin(), buffer.begin() + n + 2));
                        flashCount += n;
                        flashTimer.Interval(FFlashResultTimeout);
                        flashTimer.Enabled(true);
                    }
                }
                else
                    flashEnd(error);
            }
            else
            {
                bool finished = true;
                bool error = false;
                uint16_t address = 0;
                uint8_t data = 0;
                OnFlashNextByte(this, finished, error, address, data);
                if (finished)
                    flashEnd(error);
                else
                {
                    Transmit(UsbService::Wr, UsbObject::Flash, {static_cast<uint8_t>(address >> 8), static_cast<uint8_t>(address), data});
                    flashCount++;
                    flashTimer.Interval(FFlashResultTimeout);
                    flashTimer.Enabled(true);
                }
            }
            break;
        case 1:
            flashActive = false;
            if (OnFlashError)
                FlashError(1);
            else
                postOffice->Warning(this, 0x25, "OnFlashError is not defined");
            break;
        default:
            postOffice->Warning(this, 0x1d, "Bad Flash-Object value: " + IntToHex(result, 2));
            flashActive = false;
            FlashError(2);
            break;
        }
    }
    else if (flashStopSent)
    {
        if (DebugAll())
            DWriteLn("Ignoring all transmits from now on");
        ignoreTransmits = true;
        FlashStopAck();
    }
    else if (TickCount() - flashLastTick > 500)
        postOffice->Warning(this, 0x1d, "Unexpected Flash Object received");
}

// VMT +0x2c, 0x41cfafc ("FlashStart BEGIN/END"): STR/Flash to the box, then the box asks for the bytes
// (ReceiveFlash); 11 s for the first answer. Called by TBLactiveFlash::FlashHex.
void TUSBMLproxy::FlashStart(bool extended)
{
    if (DebugAll())
        DWriteLn("FlashStart BEGIN");
    if (!OnFlashNextByte || !OnFlashError)
        throw InvalidOperationException("FlashStart: OnFlashNextByte and OnFlashError have not been assigned");
    if (!flashActive)
    {
        flashActive = true;
        flashStopSent = false;
        flashBytePending = false;
        flashExtended = extended;
        flashCount = 0;
        try
        {
            if (Debug())
                DWriteLn("FLASH: START");
            Transmit(UsbService::Str, UsbObject::Flash);
            flashTimer.Interval(11000);
            flashTimer.Enabled(true);
            flashStartTick = TickCount();
            flashLastTick = flashStartTick;
        }
        catch (...)
        {
            flashActive = false;
            flashTimer.Enabled(false);
            throw;
        }
    }
    else
        postOffice->Warning(this, 0x25, "FlashStart: Flashing is already active");
    if (DebugAll())
        DWriteLn("FlashStart END");
}

// VMT +0x30, 0x41cfd0c ("FlashStop BEGIN/END"): end flashing; with sendStop STP/Flash to the box (activates the
// new program) and wait 100 ms for the acknowledgement.
void TUSBMLproxy::FlashStop(bool sendStop)
{
    if (DebugAll())
        DWriteLn("FlashStop BEGIN");
    flashTimer.Enabled(false);
    if (flashActive)
    {
        if (Debug())
            DWriteLn("FLASH: STOP");
        // try/finally of the original
        struct Finally
        {
            TUSBMLproxy* self;
            ~Finally()
            {
                self->flashActive = false;
                self->flashLastTick = TickCount();
            }
        } finally{this};
        if (sendStop)
        {
            Transmit(UsbService::Stp, UsbObject::Flash);
            flashTimer.Interval(100);
            flashTimer.Enabled(true);
            flashStopSent = true;
        }
    }
    else
        postOffice->Warning(this, 0x25, "FlashStop: Flashing is not active");
    if (DebugAll())
        DWriteLn("FlashStop END");
}

// VMT +0x10, 0x41cfe6c: "ERROR: " + text, then hook +0xb8.
void TUSBMLproxy::FlashError(uint8_t code)
{
    DWriteLn(std::string("ERROR: ") + FlashErrorNames[code]);
    if (OnFlashError)
        OnFlashError(this, code);
}

// VMT +0x14, 0x41cfef8.
void TUSBMLproxy::DoOnFlashEnd(int count, bool& cancel)
{
    if (DebugAll())
        DWriteLn("DoOnFlashEnd");
    if (OnFlashEnd)
        OnFlashEnd(this, count, cancel);
}

// VMT +0x18, 0x41cff4c.
void TUSBMLproxy::FlashStopAck()
{
    flashTimer.Enabled(false);
    flashStopSent = false;
    OnFlashStopAck(this);
}

// 0x41cff88: no answer of the box in time.
void TUSBMLproxy::tmrFlash()
{
    flashTimer.Enabled(false);
    flashActive = false;
    if (flashStopSent)
    {
        postOffice->Warning(this, 0x25, "FlashStop ACK not received. Simulating it instead.");
        FlashStopAck();
    }
    else
    {
        postOffice->Warning(this, 0x25, "Flash byte Write response TIMEOUT");
        FlashError(3);
    }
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

// ==== TBLactiveFlash ====

// RTL: Copy and Delete with 1-based index, StrToIntDef with "$" for hex, Trim.
static std::string Copy(const std::string& s, int index, int count)
{
    if (index < 1)
        index = 1;
    if (index > static_cast<int>(s.size()) || count <= 0)
        return "";
    return s.substr(static_cast<size_t>(index - 1), static_cast<size_t>(count));
}

static std::string Delete(const std::string& s, int index, int count)
{
    if (index < 1 || index > static_cast<int>(s.size()) || count <= 0)
        return s;
    auto result = s;
    result.erase(static_cast<size_t>(index - 1), static_cast<size_t>(count));
    return result;
}

static int StrToIntDef(const std::string& s, int def)
{
    const bool hex = !s.empty() && s[0] == '$';
    const auto digits = hex ? s.substr(1) : s;
    if (digits.empty())
        return def;
    size_t i = 0;
    bool negative = false;
    if (!hex && (digits[0] == '-' || digits[0] == '+'))
    {
        negative = digits[0] == '-';
        i = 1;
        if (digits.size() == 1)
            return def;
    }
    int64_t value = 0;
    for (; i < digits.size(); i++)
    {
        const auto c = static_cast<unsigned char>(digits[i]);
        int digit;
        if (std::isdigit(c))
            digit = c - '0';
        else if (hex && std::isxdigit(c))
            digit = std::toupper(c) - 'A' + 10;
        else
            return def;
        value = value * (hex ? 16 : 10) + digit;
        if (value > 0xFFFFFFFFLL)
            return def;
    }
    return static_cast<int>(negative ? -value : value);
}

static std::string Trim(const std::string& s)
{
    size_t a = 0, b = s.size();
    while (a < b && static_cast<unsigned char>(s[a]) <= ' ')
        a++;
    while (b > a && static_cast<unsigned char>(s[b - 1]) <= ' ')
        b--;
    return s.substr(a, b - a);
}

static std::string PadLeft2(int value)
{
    auto text = std::to_string(value);
    return text.size() < 2 ? std::string(2 - text.size(), ' ') + text : text;
}

TBLactiveFlash::TBLactiveFlash(TUSBMLproxy* usbProxy)
    : usbProxy(usbProxy)
{
    Name("BLactiveFlash_");
    if (DebugAll())
        DWriteLn("CreateInit BEGIN");
    if (usbProxy == nullptr)
        throw InvalidOperationException("CreateInit: USBMLproxy is nil");
    usbProxy->OnFlashEnd = [this](TObject* sender, int count, bool& cancel) { prFlashEnd(sender, count, cancel); };
    if (DebugAll())
        DWriteLn("CreateInit END");
}

void TBLactiveFlash::Destroy()
{
    if (DebugAll())
        DWriteLn("Destroy");
    TMLServerBaseObject::Destroy();
}

void TBLactiveFlash::FlashHex(const std::string& fileName, uint16_t baseAddress, bool extended)
{
    if (!usbProxy->flashActive)
    {
        if (std::ifstream(fileName).good())
        {
            if (DebugAll())
                DWriteLn("FlashHex(): Version=" + GetFileVersion(fileName) + ", File=" + fileName);
            this->fileName = fileName;
            this->baseAddress = baseAddress;
            line.clear();
            lineNo = 0;
            CloseFile();
            file.clear();
            file.open(fileName, std::ios::binary);
            usbProxy->OnFlashNextByte = [this](TObject* sender, bool& finished, bool& error, uint16_t& address, uint8_t& data)
            { GetNextByte(sender, finished, error, address, data); };
            usbProxy->OnFlashError = [this](TObject* sender, uint8_t code) { prFlashError(sender, code); };
            usbProxy->FlashStart(extended);
        }
        else
            usbProxy->postOffice->Warning(this, 0x25, "FlashHex: Hex file does not exist");
    }
    else
    {
        DWriteLn("FlashHex: Flashing is already Active");
        usbProxy->postOffice->Warning(this, 0x25, "");
    }
}

void TBLactiveFlash::FlashCancel()
{
    if (usbProxy->flashActive)
    {
        usbProxy->FlashStop(false);
        DebugOut("Flash has been cancelled");
    }
}

// VMT +0x10, 0x41d01c8.
void TBLactiveFlash::DebugOut(const std::string& text)
{
    if (DebugAll())
        DWriteLn(text);
    OnMessage(this, text);
}

// VMT +0x14, 0x41d01fc.
void TBLactiveFlash::Error(uint8_t code)
{
    DWriteLn(std::string("ERROR: ") + TUSBMLproxy::FlashErrorNames[code]);
    OnError(this, code);
}

// VMT +0x18, 0x41d0288.
void TBLactiveFlash::DoFlashEnd(int count, bool& cancel)
{
    if (FOnFlashEnd)
        cancel = FOnFlashEnd(this, count);
}

// 0x41d02a8: check the Intel HEX record in line (":" count address type data checksum); afterwards line holds
// only the data hex. Fields +0x1f8 count, +0x1f4 address.
void TBLactiveFlash::ParseLine(bool& formatError, bool& checksumError)
{
    formatError = true;
    checksumError = false;
    uint8_t sum = 0;
    if (line.empty() || line[0] != ':')
        return;
    line = Delete(line, 1, 1);
    recordCount = StrToIntDef("$" + Copy(line, 1, 2), -1);
    if (recordCount < 0)
        return;
    sum = static_cast<uint8_t>(sum + recordCount);
    line = Delete(line, 1, 2);
    recordAddress = StrToIntDef("$" + Copy(line, 1, 4), -1);
    if (recordAddress < 0)
        return;
    sum = static_cast<uint8_t>(sum + (static_cast<uint16_t>(recordAddress) >> 8));
    sum = static_cast<uint8_t>(sum + recordAddress);
    line = Delete(line, 1, 4);
    const auto type = StrToIntDef(Copy(line, 1, 2), -1); // without "$" as in the original
    if (static_cast<unsigned>(type) >= 2)
        return;
    sum = static_cast<uint8_t>(sum + type);
    line = Delete(line, 1, 2);
    if (static_cast<int>(line.size()) != (recordCount + 1) * 2)
        return;
    const auto checksum = StrToIntDef("$" + Copy(line, recordCount * 2 + 1, 2), -1);
    if (checksum < 0)
        return;
    sum = static_cast<uint8_t>(sum + checksum);
    line = Delete(line, static_cast<int>(line.size()), 1);
    line = Delete(line, static_cast<int>(line.size()), 1);
    int value = 0;
    for (int i = 1; i <= recordCount && value >= 0; i++)
    {
        value = StrToIntDef("$" + Copy(line, (i - 1) * 2 + 1, 2), -1);
        sum = static_cast<uint8_t>(sum + value);
    }
    if (value < 0)
        return;
    formatError = false;
    if (sum != 0)
        checksumError = true;
}

// 0x41d0554 (hook +0xb0 of the USB proxy): next byte of the file; at the end finished, on a bad line error.
void TBLactiveFlash::GetNextByte(TObject* sender, bool& finished, bool& error, uint16_t& address, uint8_t& data)
{
    if (!line.empty())
    {
        data = static_cast<uint8_t>(StrToIntDef("$" + Copy(line, 1, 2), 0));
        line = Delete(line, 1, 2);
        address = static_cast<uint16_t>(recordAddress + baseAddress);
        recordAddress++;
        finished = false;
        return;
    }
    while (file.is_open() && file.peek() != std::char_traits<char>::eof() && line.empty())
    {
        std::getline(file, line);
        lineNo++;
        line = Trim(line);
        if (!line.empty() && line[0] != ':')
            line.clear();
    }
    if (!line.empty())
    {
        const auto original = line;
        bool formatError = false, checksumError = false;
        ParseLine(formatError, checksumError);
        if (simulateFileErrors > 0)
        {
            switch (DelphiRandom(simulateFileErrors))
            {
            case 0:
                DWriteLn("** SIMULATING FLASH FILE ERROR (#0)");
                formatError = true;
                break;
            case 1:
                DWriteLn("** SIMULATING FLASH FILE ERROR (#1)");
                checksumError = true;
                break;
            default:
                break;
            }
        }
        if (!formatError && !checksumError)
        {
            DebugOut("Line #" + std::to_string(lineNo) + ": Flashing \"" + line + "\"");
            GetNextByte(sender, finished, error, address, data);
            return;
        }
        const auto text = formatError ? "Syntax Error in HEX file: \"" + original + "\""
                                      : "Checksum Error in HEX file: \"" + original + "\"";
        DebugOut(text);
        usbProxy->postOffice->Warning(this, 0x25, text);
        CloseFile();
        finished = true;
        address = 0;
        data = 0;
        error = true;
        Error(formatError ? 6 : 7);
    }
    else
    {
        finished = true;
        address = 0;
        data = 0;
        error = false;
        CloseFile();
    }
}

// 0x41d0930 (hook +0xb8 of the USB proxy).
void TBLactiveFlash::prFlashError(TObject*, uint8_t code)
{
    DWriteLn("prFlashError(" + std::to_string(code) + ")");
    CloseFile();
    Error(code);
}

// 0x41d09d8 (hook +0xc0 of the USB proxy): ask the receiver of +0x210 whether to activate the new program.
void TBLactiveFlash::prFlashEnd(TObject*, int count, bool& cancel)
{
    if (DebugAll())
        DWriteLn("prFlashEnd BEGIN");
    DebugOut("All data flashed");
    if (FOnFlashEnd)
    {
        cancel = true;
        DoFlashEnd(count, cancel);
        DebugOut(cancel ? "Flash has been cancelled" : "Activating new program in USB device");
    }
    else
        DebugOut("Flash has been cancelled");
    if (DebugAll())
        DWriteLn("prFlashEnd END");
}

// 0x41d0b0c: version from the first line "Vmmnn..." of the file: "mm.nn" (Str with width 2), otherwise "00.00 (undefined)".
std::string TBLactiveFlash::GetFileVersion(const std::string& fileName)
{
    std::string result;
    std::ifstream reader(fileName, std::ios::binary);
    if (reader.good())
    {
        std::string s;
        while (result.empty() && std::getline(reader, s))
        {
            s = Trim(s);
            if (s.size() >= 5 && std::toupper(static_cast<unsigned char>(s[0])) == 'V')
                result = PadLeft2(StrToIntDef(Copy(s, 2, 2), 0)) + "." + PadLeft2(StrToIntDef(Copy(s, 4, 2), 0));
        }
    }
    if (result.empty())
        result = "00.00 (undefined)";
    return result;
}

void TBLactiveFlash::CloseFile()
{
    if (file.is_open())
        file.close();
}

// ==== TMLServerWDM ====

TMLServerWDM::TMLServerWDM()
{
    Name("MLServerWDM___");
}

TMLServerWDM::~TMLServerWDM() = default;

void TMLServerWDM::Destroy()
{
    if (DebugAll())
        DWriteLn("Destroy BEGIN");
    SetConnected(false);
    if (DebugAll())
        DWriteLn("Destroy END");
    TMLServerBaseObject::Destroy();
}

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
