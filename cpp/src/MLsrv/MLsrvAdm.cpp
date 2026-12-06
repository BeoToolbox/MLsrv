// C++ port of MLsrvAdm.cs.
#include "MLsrvAdm.h"

#include "MLgenDev.h"
#include "MLsrvTyp.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <numeric>
#include <thread>

namespace mlsrv {

// ==== TMLserverSettings ====

bool TMLserverSettings::IgnoreCaseLess::operator()(const std::string& a, const std::string& b) const
{
    return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end(), [](char x, char y) {
        return std::toupper(static_cast<unsigned char>(x)) < std::toupper(static_cast<unsigned char>(y));
    });
}

std::string TMLserverSettings::Id(const std::string& key, const std::string& name)
{
    const auto start = key.find_first_not_of('\\');
    return (start == std::string::npos ? std::string() : key.substr(start)) + "\\" + name;
}

void TMLserverSettings::Load(const std::string& key, const std::string& name, int value)
{
    std::lock_guard<std::mutex> lock(valuesLock);
    values[Id(key, name)] = value;
}

bool TMLserverSettings::ValueExists(const std::string& key, const std::string& name)
{
    std::lock_guard<std::mutex> lock(valuesLock);
    return values.find(Id(key, name)) != values.end();
}

int TMLserverSettings::ReadInteger(const std::string& key, const std::string& name)
{
    std::lock_guard<std::mutex> lock(valuesLock);
    const auto it = values.find(Id(key, name));
    if (it == values.end())
        throw InvalidOperationException("Invalid data type for '" + name + "'");
    return it->second;
}

void TMLserverSettings::WriteInteger(const std::string& key, const std::string& name, int value)
{
    Load(key, name, value);
    OnWriteInteger(key, name, value);
}

void TMLserverSettings::Load(const std::string& key, const std::string& name, const std::vector<uint8_t>& value)
{
    std::lock_guard<std::mutex> lock(binariesLock);
    binaries[Id(key, name)] = value;
}

std::optional<std::vector<uint8_t>> TMLserverSettings::ReadBinary(const std::string& key, const std::string& name)
{
    std::lock_guard<std::mutex> lock(binariesLock);
    const auto it = binaries.find(Id(key, name));
    if (it == binaries.end())
        return std::nullopt;
    return it->second;
}

void TMLserverSettings::WriteBinary(const std::string& key, const std::string& name, const std::vector<uint8_t>& value)
{
    Load(key, name, value);
    OnWriteBinary(key, name, std::vector<uint8_t>(value));
}

int TMLserverSettings::RegReadInt(const std::string& key, const std::string& name, int defaultValue)
{
    if (ValueExists(key, name))
        return ReadInteger(key, name);
    WriteInteger(key, name, defaultValue);
    return defaultValue;
}

int TMLserverSettings::ReadTimeout(const std::string& name, int current, bool writeDefault)
{
    if (ValueExists(BeoLinkPC, name))
        return ReadInteger(BeoLinkPC, name);
    if (writeDefault)
        WriteInteger(BeoLinkPC, name, current);
    return current;
}

// ==== TMLserverAdmin ====

namespace {

const std::vector<uint8_t> NavigatorStandby{0xC2, u8(MlNode::Vm), 0x01, u8(MlTelegramType::CommandA), u8(MlSource::VPc1), 0x00, 0x00,
    u8(MlPayload::StandbyHard), 0x04, 0x02, 0x00, 0x00, 0x02, 0x02};

} // namespace

TMLserverAdmin::TMLserverAdmin(bool debug, bool debugAll, bool useUsb, bool useGrayBox, uint16_t delayInitialise, uint8_t konst1,
    uint8_t lastLegalAdr, bool localTVavailable, bool forceType2connections, uint8_t systemConfiguration, uint8_t internetSwitch,
    uint8_t optionsProgramming, bool disablePCNavigator, bool fKeyBox, TMLserverSettings& registry)
    : registry(registry)
{
    Name("MLserverAdmin_");
    SetDebug(debug);
    SetDebugDetail(debugAll);
    FRunState = cAdminStopped;

    FPostOffice = std::make_unique<THWpostOffice>(DebugEnabled(), DebugDetail(), useUsb, useGrayBox, delayInitialise, konst1,
        lastLegalAdr, systemConfiguration);
    FPostOffice->OnDebug += [this](TObject* sender, const std::string& text) { ForwardDebug(sender, text); }; // 0x42103f0
    FPostOffice->OptionsProgramming(optionsProgramming);

    FStateStack = std::make_unique<TMLserverStateStack>(FPostOffice.get());
    FStateStack->OnTimeout += [this](TObject*) { ResetState(); };                 // 0x42110f8
    FStateStack->Enabled(true);
    FStateStack->Register(this);

    FMLsystem = std::make_unique<TMLsystem>(DebugEnabled(), FPostOffice.get(), FStateStack.get(), systemConfiguration,
        disablePCNavigator, fKeyBox, registry);
    FMLsystem->LocalTVavailable(localTVavailable);
    FMLsystem->ForceType2connections(forceType2connections);
    FMLsystem->OnCrashDump += [this](TObject*) { OnCrashDump(this); };            // 0x4211e48
    FMLsystem->Standby().OnStateChange += [this](TObject* sender) { StateChanged(sender); };              // 0x4212424
    FMLsystem->Standby().OnResult += [this](TObject* sender, bool success) { ConnectionChanged(sender, success); }; // 0x421242c

    FBOaudio = std::make_unique<TBOaudio>(FMLsystem.get(), registry);
    FBOaudio->OnHeadphoneSwitch += [this] { OnHeadphoneSwitch(this); };           // 0x42123b8
    FBOaudio->SetVersion(systemConfiguration >= 4 && systemConfiguration <= 8);

    const bool plMessages = systemConfiguration == 4 || systemConfiguration == 6 || systemConfiguration == 7 || systemConfiguration == 8;

    // Original only for SystemConfiguration 1–8; TMLsystem already rejects other values.
    {
        DebugOut("Remedy 79568");
        FCentralSources = std::make_unique<TMLcentralSources>(internetSwitch, FMLsystem.get());
        auto& central = *FCentralSources;
        FStateStack->Register(&central);
        central.OnStateChange += [this](TObject* sender) { StateChanged(sender); };                         // +0x38 → 0x4212414
        central.OnActiveChange += [this](TObject* sender) { SenderActiveChange(sender); };                  // +0x50 → 0x4211e68
        central.OnMuteByMaster += [this](TObject* sender, bool value) { MuteByMasterChanged(sender, value); }; // +0x68 → 0x42125b0
        central.OnReplaced += [this](TObject*, bool value) { FReplacedByMaster = value; };                  // +0x70 → 0x42125d0
        if (!plMessages)
            central.OnStandby += [this](TObject* sender) { DoOnStandby(sender); };                         // +0x78 → 0x42125d4 (otherwise TPLmsgCtr)
        central.OnHardStandbyFail += [this](TObject*) { DeactivateAllLocallySelected(); };                  // +0x88 → 0x42125f4
        central.OnConnectionChange += [this](TObject*) { UpdateAudio(); };                                  // +0x90 → 0x421263c
        central.OnSelectRejected += [this](TObject*, uint8_t source) { ReactivateSource(source); };         // +0x98 → 0x4212644
    }
    DebugOut("KLU D");
    // TPCsources.Create(Debug +0x24, MLsystem, LocalTVavailable, InternetSwitch); registered with the stack.
    FPCsources = std::make_unique<TPCsources>(DebugEnabled(), FMLsystem.get(), localTVavailable, internetSwitch != 0, registry);
    auto& pcSources = *FPCsources;
    FStateStack->Register(&pcSources);
    pcSources.OnStateChange += [this](TObject* sender) { StateChanged(sender); };                           // +0x38 → 0x421241c
    pcSources.OnDeviceChange += [this](TPCgenericDevice* device) { PcSenderChange(device); };               // +0x50 → 0x42120ac
    pcSources.OnSelect += [this](TPCgenericDevice* device, bool value) { MuteByMasterChanged(device, value); }; // +0x58 → 0x42125b0
    if (!plMessages)
        pcSources.OnDeactivatedByStandby += [this](TPCgenericDevice* device) { DoOnStandby(device); };      // +0x60 → 0x42125d4 (otherwise TPLmsgCtr)
    pcSources.OnKeyDenied += [this](TPCgenericDevice* device) { DeactivateOtherLocallySelected(device); }; // +0x78 → 0x42126a4
    DebugOut("KLU E");
    if (plMessages)
    {
        FPLmsgCtr = std::make_unique<TPLmsgCtr>(this, FBOaudio.get(), FPCsources.get(), FCentralSources.get(), registry);
        DebugOut("Do not send PL-data for BeoPort");
    }

    // N.MUSIC/N.RADIO: source number and Beo4 key from the Registry (missing → write default).
    const auto nMusic = u8(registry.RegReadInt(TMLserverSettings::BeoLinkPC, "NMusicDefaultAddress", u8(MlSource::NMusic)));
    FCentralSources->Nmusic().Source(static_cast<MlSource>(nMusic));
    pcSources.Music().Source(nMusic);
    const auto nMusicLs = u8(registry.RegReadInt(TMLserverSettings::BeoLinkPC, "NMusicDefaultLSAddress", u8(Beo4Key::NMusic)));
    FCentralSources->Nmusic().Beo4Key(nMusicLs);
    pcSources.Music().LinkKey(nMusicLs);
    const auto nRadio = u8(registry.RegReadInt(TMLserverSettings::BeoLinkPC, "NRadioDefaultAddress", u8(MlSource::NRadio)));
    FCentralSources->Nradio().Source(static_cast<MlSource>(nRadio));
    pcSources.Radio().Source(nRadio);
    const auto nRadioLs = u8(registry.RegReadInt(TMLserverSettings::BeoLinkPC, "NRadioDefaultLSAddress", u8(Beo4Key::NRadio)));
    FCentralSources->Nradio().Beo4Key(nRadioLs);
    pcSources.Radio().LinkKey(nRadioLs);

    auto& postOffice = *FPostOffice;
    postOffice.OnConnectedChanged += [this](TObject*) { prPstOffConnectedChanged(); };     // +0x48 → 0x4211ad0
    postOffice.OnInitChanged += [this](TObject*) { prPstOffInitChanged(); };               // +0x28 → 0x4211c18
    postOffice.OnMLstateChange += [](TObject*) {};                                         // +0x30 → 0x4211e44 (empty)
    postOffice.OnReceiveTGML += [this](TObject* sender, const std::vector<uint8_t>& data) { ReceiveTGML(sender, data, false); }; // +0x58 → 0x4211690
    postOffice.OnReceiveTGIR += [this](TObject* sender, const std::vector<uint8_t>& data) { ReceiveTGIR(sender, data); };      // +0x60 → 0x42116c0
    postOffice.OnSound += [this](TObject* sender, UsbObject obj, const std::vector<uint8_t>& d) {
        FBOaudio->SoundTelegram(sender, obj, d);                                           // +0x68 → TBOaudio VMT +0x3c
    };
    postOffice.OnKey += [this](TObject* sender, bool granted) { FMLsystem->FunctionKey().KeyResponse(sender, granted); }; // +0x70 → 0x41d3660

    delayUnitialiseTimer.Interval(100);
    delayUnitialiseTimer.Enabled(false);
    delayUnitialiseTimer.OnTimer([this] { tmrDelayUnitialiseTimer(); });
    stateTimer.Interval(14000);
    stateTimer.Enabled(false);
    stateTimer.OnTimer([this] { OnStateTimer(); });
    LoadTimeouts(true);
    // +0x6c AllocateHWnd(0x4210448): see WndProc.
    LoadCompatibility();
    keyReleaseTimer.Interval(200);
    keyReleaseTimer.Enabled(false);
    keyReleaseTimer.OnTimer([this] { OnKeyReleaseTimer(); });
    FCompatibilityActiveSource = 0;
    FAvMode = false;
    DebugOut("TMLserverAdmin.CreateInit finished!!");
}

// ---- Debug ----

void TMLserverAdmin::SetDebug(bool value)
{
    TMLServerBaseComponentWithState::SetDebug(value);
    if (FPostOffice)
        FPostOffice->SetDebug(DebugEnabled());
    if (FPCsources)
        FPCsources->SetDebug(DebugEnabled());
    if (FCentralSources)
        FCentralSources->SetDebug(DebugEnabled());
}

void TMLserverAdmin::SetDebugDetail(bool value)
{
    TMLServerBaseComponentWithState::SetDebugDetail(value);
    if (FPostOffice)
        FPostOffice->SetDebugAll(value);
}

void TMLserverAdmin::DebugAll(const std::string& text)
{
    if (DebugDetail())
        DebugOut(text);
}

// Destructor 0x421029c, see the header.
void TMLserverAdmin::Dispose()
{
    DebugAll("Destroy BEGIN");
    FPCsources->Destroy();
    FCentralSources->Destroy();
    FBOaudio->Destroy();
    FMLsystem->Destroy();
    FPostOffice->Destroy();
    stateTimer.Enabled(false);
    delayUnitialiseTimer.Enabled(false);
    FStateStack->Destroy();
    activeSenders.clear();
    keyReleaseTimer.Enabled(false);
    if (FPLmsgCtr)
        FPLmsgCtr->Destroy();
    DebugAll("Destroy END");
}

// ---- Start/Stop ----

void TMLserverAdmin::Start()
{
    DebugAll("Start BEGIN");
    switch (FRunState)
    {
        case cAdminStopping:
            throw InvalidOperationException("MLserverAdmin.Start: Can not Start while Stopping");
        case cAdminStopped:
            if (!FPostOffice->Initialised())
            {
                FRunState = cAdminStarting;
                DebugAll("Start: Setting PostOffice.Initialised");
                try
                {
                    FPostOffice->SetInitialised(true);
                }
                catch (...)
                {
                    FRunState = cAdminStopped;
                    throw;
                }
            }
            else
            {
                FRunState = cAdminRunning;
                OnStarted(this);
            }
            break;
        default:
            break;
    }
    DebugAll("Start END");
}

void TMLserverAdmin::Stop()
{
    DebugAll("Stop BEGIN");
    switch (FRunState)
    {
        case cAdminStarting:
            if (FPostOffice->Initialised())
            {
                FRunState = cAdminStopping;
                DebugAll("Stop: Reseting PostOffice.Initialised");
                try
                {
                    FPostOffice->SetInitialised(false);
                }
                catch (...)
                {
                }
            }
            else
            {
                DebugAll("Stop: Generating Stopped Event(1)");
                FRunState = cAdminStopped;
                OnStopped(this);
            }
            break;
        case cAdminRunning:
            if (FPostOffice->Initialised() && FPostOffice->GetNodeAddress() != 0)
                registry.WriteInteger(TMLserverSettings::BeoLinkPC, "LastLegalAdr", FPostOffice->GetNodeAddress());
            try
            {
                FRunState = cAdminStopping;
                FCentralSources->BoxReset();
                FPCsources->AllStandby();
                DebugAll("Stop: Pushing Shutdown element onto state stack");
                FMLsystem->StateStack().Push(TStateRecord{.Component = this, .State = cStateShutDown});
            }
            catch (...)
            {
                FRunState = cAdminRunning;
                throw;
            }
            break;
        case cAdminStopped:
            DebugAll("Stop: Generating Stopped Event(2)");
            OnStopped(this);
            break;
        default:
            break;
    }
    DebugAll("Stop END");
}

void TMLserverAdmin::ActivateParentState(const TStateRecord& record)
{
    if (record.Component != this || record.State != cStateShutDown)
        return;
    ResetState();
    FBOaudio->Uninitialize();
    FPostOffice->LogOffFromHardware();
    FStateStack->Enabled(false);
    DebugOut("ActivateParentState: Starting tmrDelayUnitialiseTimer");
    delayUnitialiseTimer.Enabled(true);
}

void TMLserverAdmin::tmrDelayUnitialiseTimer()
{
    DebugAll("tmrDelayUnitialiseTimer BEGIN");
    delayUnitialiseTimer.Enabled(false);
    if (FPostOffice->Initialised())
    {
        DebugAll("tmrDelayUnitialiseTimer: Reseting PostOffice.Initialised");
        try
        {
            FPostOffice->SetInitialised(false);
        }
        catch (...)
        {
        }
    }
    else
    {
        DebugAll("tmrDelayUnitialiseTimer: Generating Stopped Event");
        FRunState = cAdminStopped;
        OnStopped(this);
    }
    DebugAll("tmrDelayUnitialiseTimer END");
}

void TMLserverAdmin::OnStateTimer()
{
    stateTimer.Enabled(false);
    FMLsystem->Warning(this, 0x32, "State Machine has Timed-out");
    ResetState();
}

void TMLserverAdmin::prPstOffConnectedChanged()
{
    DebugAll("prPstOffConnectedChanged BEGIN");
    if (!FPostOffice->Connected())
    {
        DebugAll("prPstOffConnectedChanged: Disconnected");
        if (FRunState == cAdminRunning)
            ResetState();
        else if (FRunState == cAdminStopping)
        {
            FRunState = cAdminStopped;
            DebugAll("prPstOffConnectedChanged: Generating Stopped Event");
            OnStopped(this);
        }
    }
    DebugAll("prPstOffConnectedChanged END");
}

void TMLserverAdmin::prPstOffInitChanged()
{
    DebugAll("prPstOffInitChanged BEGIN");
    const auto conf = FMLsystem->SystemConfiguration();
    if (conf == 1 || conf == 4 || conf == 5 || conf == 6 || conf == 7)
    {
        if (auto clock = FMLsystem->AutoClock())
            clock->SetEnabled(FPostOffice->Initialised());
    }
    if (FPostOffice->Initialised())
    {
        if (FRunState == cAdminRunning)
        {
            DebugAll("prPstOffInitChanged: USB Hardware issued device reset?");
            FCentralSources->BoxReset();
            FPCsources->AllStandby();
        }
        if (FPostOffice->UseUSB())
            FBOaudio->Initialize();
        if (FRunState == cAdminStarting)
        {
            FRunState = cAdminRunning;
            OnStarted(this);
        }
        registry.WriteInteger(TMLserverSettings::BeoLinkPC, "BLHWVersion", FPostOffice->USBproxy().BLHWVersion());
        registry.WriteInteger(TMLserverSettings::BeoLinkPC, "FirmSWver", FPostOffice->USBproxy().FirmSWver());
    }
    else if (FRunState == cAdminRunning)
    {
        DebugAll("prPstOffInitChanged: Surprise-removal?");
        ResetState();
        FCentralSources->BoxReset();
        FPCsources->AllStandby();
    }
    DebugAll("prPstOffInitChanged END");
}

// ---- State ----

void TMLserverAdmin::ResetState()
{
    FStateStack->Clear();
    if (auto busy = GetBusyObject())
        busy->ResetState();
    while (auto owner = FMLsystem->FunctionKey().LocalKeyOwner())
        FMLsystem->FunctionKey().ReleaseKey(owner);
}

bool TMLserverAdmin::IsBusy()
{
    return FPCsources->IsBusy() || FCentralSources->IsBusy() || FMLsystem->Standby().IsBusy();
}

TMLServerBaseComponentWithState* TMLserverAdmin::GetBusyObject()
{
    if (auto handler = FPCsources->BusyHandler())
        return handler;
    if (auto device = FCentralSources->GetBusyDevice())
        return device;
    return FMLsystem->Standby().IsBusy() ? &FMLsystem->Standby() : nullptr;
}

uint8_t TMLserverAdmin::GetBusyState()
{
    if (FPCsources->IsBusy())
        return FPCsources->BusyState();
    if (FCentralSources && FCentralSources->IsBusy())
        return FCentralSources->GetBusyState();
    if (FMLsystem->Standby().IsBusy())
        return FMLsystem->Standby().State();
    return 0;
}

void TMLserverAdmin::StateChanged(TObject* sender)
{
    stateTimer.Enabled(false);
    stateTimer.Enabled(IsBusy());
    OnSubStateChange(sender);
}

// ---- Registry ----

void TMLserverAdmin::LoadTimeouts(bool writeDefaults)
{
    auto Read = [this, writeDefaults](const std::string& name, int current) { return registry.ReadTimeout(name, current, writeDefaults); };

    DelayUnitialise(Read("DelayUnitialise", DelayUnitialise()));
    TimeoutState(Read("TimeoutState", TimeoutState()));
    FStateStack->Timeout(Read("TimeoutProgressStack", FStateStack->Timeout()));
    if (FPostOffice->UseUSB())
    {
        auto& proxy = FPostOffice->USBproxy();
        proxy.InitialiseTimeout(Read("TimeoutInitialiseUSB", proxy.InitialiseTimeout()));
        proxy.TxBufFreeTimeout(Read("TimeoutBLactiveTxBufFreeUSB", proxy.TxBufFreeTimeout()));
        proxy.TGinterByteTimeout(static_cast<uint16_t>(Read("TimeoutTGinterByteUSB", proxy.TGinterByteTimeout())));
        proxy.FlashResultTimeout(static_cast<uint16_t>(Read("TimeoutFlashResult", proxy.FlashResultTimeout())));
        proxy.InfUnsuspendDelay(Read("DelayInfUnsuspend", proxy.InfUnsuspendDelay()));
    }
    FBOaudio->AdjustTimeout(Read("TimeoutSoundAdjustOpenedAudio", FBOaudio->AdjustTimeout()));
    FBOaudio->DisplayTimeout(Read("DelayDisplayBlankAudio", FBOaudio->DisplayTimeout()));
    auto& key = FMLsystem->FunctionKey();
    key.Timeout(Read("TimeoutResponseKey", key.Timeout()));
    if (auto queryAM = FMLsystem->MasterExist().QueryAM())
        queryAM->Timeout(Read("TimeoutResponseMEQ", queryAM->Timeout()));
    if (auto queryVM = FMLsystem->MasterExist().QueryVM())
        queryVM->Timeout(Read("TimeoutResponseMEQ", queryVM->Timeout()));
    if (auto logQuery = FMLsystem->AudioLinkLog().Query())
        logQuery->Timeout(Read("TimeoutResponseLogQuery", logQuery->Timeout()));
    for (auto master : {FPCsources->AudioMaster(), FPCsources->VideoMaster()})
    {
        if (master == nullptr)
            continue;
        master->TimeoutUpdSrcUsers(Read("TimeoutUpdSrcUsersMaster", master->TimeoutUpdSrcUsers()));
        master->TimeoutDisconListeners(Read("TimeoutDisconListenersMaster", master->TimeoutDisconListeners()));
    }
    if (auto central = FCentralSources.get())
    {
        for (auto device : central->Devices())
            device->Timeout(Read("TimeoutLCSmlDev", device->Timeout()));
        central->ListenIn().ActiveSourceTimeout(Read("TimeoutActiveSourceLogQuery", central->ListenIn().ActiveSourceTimeout()));
    }
}

void TMLserverAdmin::LoadCompatibility()
{
    FCompatabilityEnabled = registry.RegReadInt(TMLserverSettings::BeoLinkMedia, "CompatabilityEnabled", 0);
    FCompatabilityAssociation = registry.RegReadInt(TMLserverSettings::BeoLinkMedia, "CompatabilityAssociation", 0x16);
    FBeoLinkMediaEnabled = registry.RegReadInt(TMLserverSettings::BeoLinkMedia, "BeoLinkMediaEnabled", 0);
    FVideoMasterOption = registry.RegReadInt(TMLserverSettings::BeoLinkMedia, "VideoMasterOption", 0);
}

void TMLserverAdmin::SetCompatabilityEnabled(int value)
{
    if (FBeoLinkMediaEnabled == 1)
    {
        registry.WriteInteger(TMLserverSettings::BeoLinkMedia, "CompatabilityEnabled", value);
        FCompatabilityEnabled = value;
    }
    else
    {
        registry.WriteInteger(TMLserverSettings::BeoLinkMedia, "CompatabilityEnabled", 0);
        FCompatabilityEnabled = 0;
    }
}

// ---- Window messages ----

std::optional<intptr_t> TMLserverAdmin::WndProc(uint32_t message, intptr_t wParam)
{
    switch (message)
    {
        case 0x11:
        {
            DebugOut("WM_QUERYENDSESSION");
            FCentralSources->AllHardStandby();
            const auto end = TickCount64() + 1000;
            while (TickCount64() < end)
            {
                // Application.ProcessMessages. Rebuild: timers and box only; commands of the host wait until WndProc returns.
                const auto now = TickCount64();
                TTimer::ProcessTimers(now);
                auto wait = static_cast<int>(std::max<int64_t>(1, end - now));
                if (const auto due = TTimer::NextDue())
                    wait = static_cast<int>(std::clamp<int64_t>(*due - now, 1, wait));
                if (FPostOffice->Connected())
                    FPostOffice->USBproxy().Poll(wait);
                else
                    std::this_thread::sleep_for(std::chrono::milliseconds(wait));
            }
            return 1;
        }
        case 0x218:
            DebugOut("WM_POWERBROADCAST");
            switch (wParam)
            {
                case 0:
                case 1:
                {
                    const auto source = FPCsources->SourceOfLocallySelected();
                    if (FPCsources->AnyDistributing() || (source != 0 && source != u8(MlSource::VPc1)) ||
                        FCentralSources->GetActiveSource() != 0)
                    {
                        DebugOut("DENY SUSPEND/STANDBY");
                        return 0x424D5144;
                    }
                    if (source == u8(MlSource::VPc1))
                    {
                        DebugOut("Deactivate PcPC");
                        FPCsources->Sound().DeactivateLocallySelected(true);
                    }
                    DebugOut("ALLOW SUSPEND/STANDBY");
                    return 1;
                }
                case 2:
                case 3:
                case 4:
                case 5:
                case 6:
                case 7:
                case 8:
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

// ---- ML reception ----

void TMLserverAdmin::PokeReceiveTGML(const std::string& text)
{
    const auto data = HexTextToBytes(text, 0x12C);
    if (!data)
        throw FormatException("MLserverAdmin.PokeReceiveTGML: Syntax Error");
    ReceiveTGML(this, *data, true);
}

void TMLserverAdmin::ReceiveTGML(TObject* sender, const std::vector<uint8_t>& data, bool poked)
{
    auto handled = false;
    if (!poked && FMLHook)
        handled = FMLHook(this, HexText(data));
    if (handled)
        return;
    OnBeforeML(sender);
    ReceiveTGMLcore(data);
}

void TMLserverAdmin::ReceiveTGMLcore(const std::vector<uint8_t>& d)
{
    const auto n = d.size();
    if (FPlayTimer && n >= 10 && FMLsystem->AcceptAddr(d[0], true, false) && d[3] == u8(MlTelegramType::CommandA) && d[6] == 0 &&
        d[7] == u8(MlPayload::PlayTimer))
    {
        switch (d[9])
        {
            case 2:
                if (d[8] < 4)
                    break;
                TimerPlay(d);
                break;
            case 8:
            {
                FCentralSources->ResetAll();
                const auto snapshot = FPCsources->Devices();
                for (auto pc : snapshot)
                    pc->DeactivateLocallySelected(true);
                break;
            }
            case 0x0F:
                AnswerProgramStatus(d[1]);
                break;
            default:
                break;
        }
    }
    FMLsystem->TGprocess(d);
    FCentralSources->TGprocess(d);
    FPCsources->TGprocess(d);
    FBOaudio->TGprocess(d);
}

void TMLserverAdmin::TimerPlay(const std::vector<uint8_t>& d)
{
    const auto source = At(d, 13);
    auto pc = FPCsources->FindBySource(source);
    auto ml = pc == nullptr ? FCentralSources->FindBySource(source) : nullptr;
    if (pc == nullptr && ml == nullptr)
    {
        FMLsystem->Warning(this, 0x34, "Unknown Device 0x" + IntToHex(source, 2) + "to Timer_Play: Prog_Stop/Start");
        return;
    }
    TraceWriteLine("Great! Device was found");
    switch (At(d, 12))
    {
        case 1:
        {
            auto number = u8(d[8] >= 5 && At(d, 14) > 0 && At(d, 14) < 0xFF ? At(d, 14) : 0);
            if (ml != nullptr)
            {
                if (ml->FriendlyName() == "DVD" && number > 0)
                    number = 1;
                ml->LastDigit(number);
                ml->Activate(2);
                if (ml->AcceptsNumber() && number > 0)
                    ml->SendNumber(number);
            }
            else
            {
                // Program number into device field +0x4a, select; with position takeover (+0x42) also the position.
                pc->PositionStore(number);
                pc->ActivateLocallySelected(2);
                if (pc->PositionFromConnect() && number > 0)
                    pc->SetPosition(number);
            }
            break;
        }
        case 2:
            if (ml != nullptr)
                ml->HardStandby(1, 1, 1);
            else
                pc->DeactivateLocallySelected(true);
            break;
        default:
            break;
    }
}

void TMLserverAdmin::AnswerProgramStatus(uint8_t destination)
{
    uint8_t sender;
    switch (FMLsystem->SystemConfiguration())
    {
        case 1:
        case 4:
        case 5:
        case 6:
        case 8:
            sender = u8(MlNode::Am);
            break;
        case 2:
            sender = u8(MlNode::Vm);
            break;
        default:
            sender = FMLsystem->Node();
            break;
    }
    std::vector<uint8_t> t = {destination, sender, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00, u8(MlPayload::PlayTimer),
        0x01, 0x0F, sender};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    FMLsystem->SendMl(t);
}

// ---- IR reception ----

void TMLserverAdmin::PokeReceiveTGIR(const std::string& text)
{
    const auto ir = HexTextToBytes(text, 4);
    if (!ir || ir->size() != 4)
        throw FormatException("MLserverAdmin.PokeReceiveTGIR: Syntax Error");
    ReceiveTGIR(this, *ir);
}

void TMLserverAdmin::ReceiveTGIR(TObject* sender, const std::vector<uint8_t>& ir)
{
    if (FCompatabilityEnabled != 0 || FMLsystem->SystemConfiguration() == 8)
    {
        HandleServiceSolution(ir);
        return;
    }
    if (FRunState != cAdminRunning)
        return;
    if (FIRHook && FIRHook(this, HexText(ir)))
        return;
    OnBeforeIR(sender);
    FBOaudio->TGIRprocess(ir);
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    const auto key = ir.at(3);
    if (FBOaudio->IsAdjusting() && (ir.at(0) & 0x7F) < 2 &&
        (key == 0x1E || key == 0x1F || key == 0x32 || key == 0x34 || (key >= 0x70 && key <= 0x73)))
        return;
    const auto conf = FMLsystem->SystemConfiguration();
    if (ir.at(0) == 0 && (key == u8(Beo4Key::Mute) || key == 0x60 || key == 0x64) && !FPCsources->AnyLocallySelected() &&
        !FMLsystem->StateStack().IsBusy() && !(conf >= 4 && conf <= 7))
    {
        const auto distributing = FPCsources->SourceOfDistributing();
        if (distributing != 0)
        {
            if (auto device = FPCsources->FindBySource(distributing))
                device->ActivateLocallySelected(1);
        }
        else if (conf == 1)
            FPCsources->Sound().ActivateLocallySelected(1);
        else if (auto central = FCentralSources.get(); central != nullptr && central->GetActiveSource() == 0)
            central->ListenIn().ListenIn(1);
    }
    FMLsystem->IRprocess(ir);
    TraceWriteLine("MLsvAdmin - IR is passed to others!!!");
    auto handled = false;
    if (TMLgenericDevice::IsSourceControlKey(key) || key == u8(Beo4Key::Standby))
    {
        TraceWriteLine("IR-bug 1");
        TraceWriteLine("FlsSourceActivationSequence.Count: " + std::to_string(activeSenders.size()));
        for (size_t k = 0; k < activeSenders.size() && !handled; k++)
        {
            TraceWriteLine("IR-bug 2a");
            // As in the original, always the last element.
            const auto last = activeSenders.back();
            if (dynamic_cast<TPCgenericDevice*>(last) != nullptr)
            {
                FPCsources->IRprocess(ir, handled);
                TraceWriteLine("IR-bug 2");
            }
            if (!handled && FCentralSources && dynamic_cast<TMLgenericDevice*>(last) != nullptr)
            {
                FCentralSources->IRprocess(ir, handled);
                TraceWriteLine("IR-bug 3");
            }
        }
    }
    else
    {
        TraceWriteLine("IR-bug 4");
        FPCsources->IRprocess(ir, handled);
        if (!handled)
        {
            TraceWriteLine("IR-bug 5");
            FCentralSources->IRprocess(ir, handled);
        }
    }
}

// ---- Events of the sources ----

void TMLserverAdmin::SenderActiveChange(TObject* sender)
{
    auto device = dynamic_cast<TMLgenericDevice*>(sender);
    if (device == nullptr)
        throw InvalidOperationException("Specified cast is not valid."); // C#: InvalidCastException
    if (device->Active())
    {
        DebugOut("Sender has just gone Active");
        activeSenders.push_back(device);
        const auto snapshot = FPCsources->Devices();
        for (auto pc : snapshot)
        {
            if (device->ListenLink() && pc->LocallySelected())
                pc->DeactivateLocallySelected(false);
            if (!device->ListenLocal())
                continue;
            if (pc->LocallySelected() && pc->Distributing())
            {
                deselectingPc = true;
                try
                {
                    pc->DeactivateLocallySelected(false);
                }
                catch (...)
                {
                    deselectingPc = false;
                    throw;
                }
                deselectingPc = false;
                FPCsources->ShutdownDistributingDevice(pc->Source());
            }
            else
            {
                if (pc->LocallySelected())
                    pc->DeactivateLocallySelected(false);
                if (pc->Distributing())
                    FPCsources->ShutdownDistributingDevice(pc->Source());
            }
        }
    }
    else
    {
        DebugOut("Sender has just gone UN-Active");
        const auto it = std::find(activeSenders.begin(), activeSenders.end(), static_cast<TObject*>(device));
        if (it != activeSenders.end())
            activeSenders.erase(it);
    }
    UpdateAudio();
}

void TMLserverAdmin::PcSenderChange(TPCgenericDevice* device)
{
    if (device->Name() == "NAVIGATOR")
        return;
    if (device->IsActive())
    {
        if (!deselectingPc)
        {
            activeSenders.push_back(device);
            if (auto central = FCentralSources.get())
            {
                for (auto ml : central->Devices())
                {
                    if (ml->Active())
                    {
                        ml->SoftStandby();
                        device->ActivateLocallySelected(0);
                    }
                }
            }
        }
    }
    else
    {
        const auto it = std::find(activeSenders.begin(), activeSenders.end(), static_cast<TObject*>(device));
        if (it != activeSenders.end())
            activeSenders.erase(it);
    }
    UpdateAudio();
}

void TMLserverAdmin::UpdateAudio()
{
    if (auto c = FCentralSources.get(); c != nullptr && (c->Nmusic().Active() || c->Nradio().Active()))
        return;
    if (!FPostOffice->UseUSB() || FMutedByMaster)
        return;

    auto& audio = *FBOaudio;
    const auto ml = FCentralSources && FCentralSources->GetActiveSource() != 0;
    const int linkBits = ml ? FCentralSources->GetLinkBits() : 0;
    const auto listenLocal = ml && (linkBits & 1) != 0;
    const auto listenLink = ml && (linkBits & 2) != 0;
    auto distributing = FPCsources->AnyDistributing();
    if (auto navigator = FPCsources->Navigator(); navigator != nullptr && navigator->Distributing())
        distributing = false;
    if (FPCsources->Music().Distributing() || FPCsources->Radio().Distributing())
        distributing = true;
    const auto locallySelected = FPCsources->AnyLocallySelected();

    if (!(locallySelected || ml))
    {
        if (!audio.SpeakerMute())
            audio.SetSpeakerMute(true);
        if (audio.PowerLinkPower())
            audio.SetPowerLinkPower(false);
        if (!audio.HeadphoneMute())
            audio.SetHeadphoneMute(true);
    }

    if (!(distributing || ml || locallySelected))
    {
        if (audio.SoundActive())
        {
            audio.SetSoundSw(0, 0, 0, 1);
            audio.SetSoundActive(false);
        }
        return;
    }

    auto justActivated = false;
    if (!audio.SoundActive())
    {
        audio.SetSoundActive(true);
        audio.LoadDefaults();
        justActivated = true;
    }

    auto source = u8(SoundSwSource::Off);
    if (listenLink)
        source = u8(SoundSwSource::MasterLink);
    else if (locallySelected || listenLocal)
        source = u8(SoundSwSource::PcInput);

    const auto force = justActivated || (source != u8(SoundSwSource::Off) && audio.SoundSwSource() == u8(SoundSwSource::Off));
    const auto distribute = u8(distributing ? 1 : 0);
    if (force || audio.SoundSwSource() != source || audio.SoundSwDistribute() != distribute || audio.SoundSwMute() != 0)
        audio.SetSoundSw(source, distribute, audio.SoundSwData(), 0);

    if (force && (ml || locallySelected))
    {
        if (audio.HeadphonePlugged())
            audio.SetHeadphoneMute(false);
        else
        {
            audio.SetPowerLinkPower(true);
            audio.SetSpeakerMute(false);
        }
    }
}

void TMLserverAdmin::ConnectionChanged(TObject* sender, bool success)
{
    (void)sender;
    if (success)
    {
        FCentralSources->ResetAll();
        if (auto am = FPCsources->AudioMaster())
            am->StopAll();
        if (auto vm = FPCsources->VideoMaster())
            vm->StopAll();
        if (auto sl = FPCsources->SLhandler())
            sl->StopAll();
        {
            const auto snapshot = FPCsources->Devices();
            for (auto pc : snapshot)
            {
                if (pc->LocallySelected())
                    pc->DeactivateLocallySelected(true);
            }
        }
        const auto conf = FMLsystem->SystemConfiguration();
        if (conf == 1 || conf == 2 || conf == 4 || conf == 5 || conf == 6 || conf == 7)
        {
            if (auto serve = FMLsystem->AudioLinkLog().Serve(); serve != nullptr && serve->Active())
                serve->Deactivate(0, 0);
            const auto snapshot = FPCsources->Devices();
            for (auto pc : snapshot)
                pc->SetDistributingKeepActivator(false);
        }
    }
    else
    {
        if (auto central = FCentralSources.get())
        {
            for (auto ml : central->Devices())
            {
                if (ml->Active())
                    ml->DoStatusChange();
            }
        }
        const auto snapshot = FPCsources->Devices();
        for (auto pc : snapshot)
        {
            if (pc->IsActive())
                pc->DoStatus();
        }
    }
}

void TMLserverAdmin::MuteByMasterChanged(TObject* sender, bool mute)
{
    (void)sender;
    MuteByMaster(mute);
    if (!mute)
        UpdateAudio();
}

void TMLserverAdmin::MuteByMaster(bool mute)
{
    FMutedByMaster = mute;
    if (!FPostOffice->UseUSB())
        return;
    if (FBOaudio->PowerLinkPower() && FBOaudio->SpeakerMute() != mute)
        FBOaudio->SetSpeakerMute(mute);
    if (FBOaudio->HeadphonePlugged() && FBOaudio->HeadphoneMute() != mute)
        FBOaudio->SetHeadphoneMute(mute);
}

void TMLserverAdmin::DoOnStandby(TObject* sender)
{
    (void)sender;
    OnStandby(this);
}

void TMLserverAdmin::DeactivateAllLocallySelected()
{
    const auto snapshot = FPCsources->Devices();
    for (auto pc : snapshot)
    {
        if (pc->LocallySelected())
            pc->DeactivateLocallySelected(false);
    }
}

void TMLserverAdmin::DeactivateOtherLocallySelected(TPCgenericDevice* device)
{
    const auto snapshot = FPCsources->Devices();
    for (auto pc : snapshot)
    {
        if (pc != device && pc->LocallySelected() && pc->Source() != u8(MlSource::VPc1))
            pc->DeactivateLocallySelected(false);
    }
}

void TMLserverAdmin::ReactivateSource(uint8_t source)
{
    for (auto device : FCentralSources->Devices())
    {
        if (u8(device->Source()) == source)
        {
            device->Activate(3);
            return;
        }
    }
}

// ---- Compatibility mode ----

void TMLserverAdmin::HandleServiceSolution(const std::vector<uint8_t>& ir)
{
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    const uint8_t format = ir.at(0), addr = ir.at(1), unit = ir.at(2), cmd = ir.at(3);
    if (DebugDetail())
    {
        DebugOut("HandleServiceSolution()");
        DebugOut(std::to_string(format) + " FORMAT");
        DebugOut(std::to_string(unit) + " UNIT");
        DebugOut(std::to_string(addr) + " ADDR");
        DebugOut(std::to_string(cmd) + " CMD");
    }
    if (CompatibilityStartKey(FCompatabilityAssociation, ir) != 0)
    {
        FCompatibilityActiveSource = FCompatabilityAssociation;
        PokeReceiveTGML(HexText({0xC2, u8(MlNode::Vm), 0x01, u8(MlTelegramType::CommandB), u8(MlSource::VPc1), 0x00, 0x00, 0x6C, 0x0B, 0x01,
            0x00, 0x00, 0x00, 0x00, 0x02, 0x01, 0x02, 0x03, 0x02, 0x00, 0x04}));
        DebugAll("IR poke Navigator START");
        FAvMode = false;
    }
    else if (FCompatibilityActiveSource != 0 && !DetectAvMode(FVideoMasterOption, ir))
    {
        if (IsOtherSourceKey(FVideoMasterOption, ir))
        {
            PokeReceiveTGML(HexText(NavigatorStandby));
            FCompatibilityActiveSource = 0;
            DebugAll("IR Another Device is activated - please poke navigator standby");
        }
        else if (IsStandbyKey(FVideoMasterOption, ir))
        {
            PokeReceiveTGML(HexText(NavigatorStandby));
            FCompatibilityActiveSource = 0;
            DebugAll("IR A STANDBY is received - please poke navigator standby");
            FAvMode = false;
        }
        else if (!(FVideoMasterOption == 1 && addr == 1) && !FAvMode)
        {
            if (cmd == 0x1E || cmd == 0x1F || cmd == u8(Beo4Key::Rewind) || cmd == u8(Beo4Key::Wind) || cmd == u8(Beo4Key::Play) ||
                cmd == u8(Beo4Key::Stop) || cmd == 0x75 || cmd == u8(Beo4Key::Yellow) || cmd == u8(Beo4Key::Green) ||
                cmd == u8(Beo4Key::Blue) || cmd == u8(Beo4Key::Red))
            {
                PokeReceiveTGML(HexText(KeyTelegram(cmd)));
                PokeReceiveTGML(HexText(KeyTelegram(0x7E)));
                DebugAll("IR SourceControl STPEUP/DW, WIND/REWIND received");
            }
            else if ((cmd >= 0x70 && cmd <= 0x73) || (cmd >= 0x76 && cmd <= 0x79))
            {
                PokeReceiveTGML(HexText(KeyTelegram(cmd)));
                StartKeyReleaseTimer(0xB4);
                DebugAll("IR SourceControl C_STPEUP/DW, C_WIND/REWIND received");
            }
            else if (cmd != 0x58 && !(cmd >= 0x75 && cmd <= 0x79))
            {
                PokeReceiveTGML(HexText(KeyTelegram(cmd)));
                DebugAll("IR SourceControl ordinary received");
            }
        }
    }
    if (format == 0 && addr == 0x0F && cmd == u8(Beo4Key::Standby))
    {
        PokeReceiveTGML(HexText(NavigatorStandby));
        FCompatibilityActiveSource = 0;
        DebugAll("IR A ALL_STANDBY is received - please poke navigator standby");
    }
    DebugAll("IR ActiveSource=: " + std::to_string(FCompatibilityActiveSource));
}

std::vector<uint8_t> TMLserverAdmin::KeyTelegram(uint8_t cmd)
{
    return {0xC2, u8(MlNode::Vm), 0x01, u8(MlTelegramType::CommandA), u8(MlSource::VPc1), 0x00, 0x00, u8(MlPayload::Beo4Key), 0x05, 0x01,
        0x47, cmd, 0x02, 0x01, 0x02};
}

int TMLserverAdmin::CompatibilityStartKey(int association, const std::vector<uint8_t>& ir)
{
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    switch (association)
    {
        case 0x14:
            return ir.at(0) == 0 && ir.at(1) == 5 && ir.at(3) == u8(Beo4Key::VTape) ? 0x14 : 0;
        case 0x16:
            return ir.at(0) == 1 && ir.at(2) == 1 && ir.at(1) == 5 && ir.at(3) == u8(Beo4Key::VTape) ? 0x16 : 0;
        case 0x32:
            return ir.at(0) == 0 && ir.at(1) == 0 && ir.at(3) == u8(Beo4Key::VAux) ? 0x32 : 0;
        case 0x47:
            return ir.at(0) == 0 && ir.at(1) == 0 && ir.at(3) == 0x8B ? 0x47 : 0;
        default:
            DebugAll("Error in Compability mode - IR dispatch");
            return 0;
    }
}

bool TMLserverAdmin::IsOtherSourceKey(int option, const std::vector<uint8_t>& ir)
{
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    const uint8_t f = ir.at(0), a = ir.at(1), u = ir.at(2), c = ir.at(3);
    if (option < 2)
    {
        if (f == 0 && a == 0)
            return (c >= 0x80 && c <= 0x87) || c == 0x89 || c == u8(Beo4Key::Sat) || c == u8(Beo4Key::DoorCam);
        if (f == 1 && u == 1 && c == u8(Beo4Key::VTape))
            return true;
        return a == 5 && c == u8(Beo4Key::VTape);
    }
    if (option == 2)
    {
        if (f != 0)
            return f == 1 && u == 1 && c == u8(Beo4Key::VTape);
        switch (a)
        {
            case 0:
                return c == u8(Beo4Key::Tv) || (c >= 0x82 && c <= 0x87) || c == 0x89 || c == u8(Beo4Key::Sat) || c == u8(Beo4Key::DoorCam);
            case 1:
                return c == u8(Beo4Key::Tv) || c == u8(Beo4Key::Radio) || (c >= 0x83 && c <= 0x8A) || c == u8(Beo4Key::DoorCam) ||
                    (c >= 0x91 && c <= 0x94) || c == 0x97;
            case 5:
                return c == u8(Beo4Key::VTape);
            default:
                return false;
        }
    }
    return false;
}

bool TMLserverAdmin::DetectAvMode(int option, const std::vector<uint8_t>& ir)
{
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    if (option > 2 || ir.at(1) != 0)
        return false;
    const auto c = ir.at(3);
    if (!(c == u8(Beo4Key::Radio) || (c >= 0x91 && c <= 0x94) || c == 0x97))
        return false;
    FAvMode = true;
    DebugAll("AV-mode detected....!");
    return true;
}

bool TMLserverAdmin::IsStandbyKey(int option, const std::vector<uint8_t>& ir)
{
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    const uint8_t a = ir.at(1), c = ir.at(3);
    if (option < 2)
        return a <= 0x0F && (0xB7B5 >> a & 1) != 0 && c == u8(Beo4Key::Standby);
    if (option == 2)
        return !(a >= 0x18 && a <= 0x1E) && c == u8(Beo4Key::Standby);
    return false;
}

void TMLserverAdmin::StartKeyReleaseTimer(int interval)
{
    keyReleaseTimer.Enabled(false);
    keyReleaseTimer.Interval(interval);
    keyReleaseTimer.Enabled(true);
}

void TMLserverAdmin::OnKeyReleaseTimer()
{
    keyReleaseTimer.Enabled(false);
    PokeReceiveTGML("C2 C0 01 0A 47 00 00 0D 05 01 47 7E 02 01 02");
    DebugAll("Simulate Timeout on Keyrelease CMD");
}

// ---- Helpers ----

std::string TMLserverAdmin::HexText(const std::vector<uint8_t>& bytes)
{
    return HexJoin(bytes);
}

std::optional<std::vector<uint8_t>> TMLserverAdmin::HexTextToBytes(const std::string& text, int max)
{
    if (max > 0x63)
        max = 0x63;
    auto hexValue = [](char c) -> int {
        if (c >= '0' && c <= '9')
            return c - '0';
        if (c >= 'A' && c <= 'F')
            return c - 'A' + 10;
        if (c >= 'a' && c <= 'f')
            return c - 'a' + 10;
        return -1;
    };
    std::vector<uint8_t> bytes;
    for (size_t i = 0; i < text.size() && bytes.size() < static_cast<size_t>(max); i += 3)
    {
        if (text[i] == ';')
            break;
        // int.TryParse(pair, AllowHexSpecifier): one or two hex digits, nothing else.
        const auto length = std::min<size_t>(2, text.size() - i);
        int value = 0;
        for (size_t j = 0; j < length; j++)
        {
            const auto digit = hexValue(text[i + j]);
            if (digit < 0)
                return std::nullopt;
            value = value * 16 + digit;
        }
        bytes.push_back(static_cast<uint8_t>(value));
    }
    return bytes;
}

uint8_t TMLserverAdmin::At(const std::vector<uint8_t>& d, size_t i)
{
    return i < d.size() ? d[i] : 0;
}

} // namespace mlsrv
