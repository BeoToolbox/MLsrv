// C++ port of PCsrc.cs.
#include "PCsrc.h"

#include "MLsrvAdm.h"
#include "MLsrvSSK.h"
#include "MLsystem.h"

#include <algorithm>
#include <numeric>

namespace mlsrv {

// ==== TPCsources ====

TPCsources::TPCsources(bool debug, TMLsystem* system, bool localTvAvailable, bool withSl, TMLserverSettings& registry)
    : system(system), withSl(withSl)
{
    SetDebug(debug);
    if (system == nullptr)
        throw ArgumentException("TPCsources.MLsystem has not been assigned");
    FSound = Add(std::make_unique<TPCsoundDevice>(system, registry));
    FCd = Add(std::make_unique<TPCcdDevice>(system, registry));
    if (localTvAvailable)
        FTv = Add(std::make_unique<TPCtvDevice>(system, registry));
    FMusic = Add(std::make_unique<TPCmusicDevice>(system, registry));
    FRadio = Add(std::make_unique<TPCradioDevice>(system, registry));
    if (system->SystemConfiguration() >= 4 && system->SystemConfiguration() <= 8)
        FDvd = Add(std::make_unique<TPCdvdDevice>(system, registry));
    if (!system->DisablePCNavigator())
    {
        FNavigator = Add(std::make_unique<TPCnavigatorDevice>(system, registry));
        TraceWriteLine("PCnavigatorDevice IS CREATED");
    }
    else
        TraceWriteLine("PCnavigatorDevice IS NOT CREATED");
    FPhoto = Add(std::make_unique<TPCPhotoDevice>(system, registry));
    FWeb = Add(std::make_unique<TPCWebDevice>(system, registry));
    FVideo = Add(std::make_unique<TPCVideoDevice>(system, registry));
    for (auto device : devices)
    {
        device->OnDistributingChange += [this](TPCgenericDevice* d) { OnDistributingChange(d); };       // +0x68 → 0x41de75c
        device->OnLocallySelectedChange += [this](TPCgenericDevice* d) { prLocallySelectedChange(d); }; // +0x70 → 0x41de890
        device->OnReselect += [this](TPCgenericDevice* d) { OnReselect(d); };                           // +0x80 → 0x41deafc
        device->OnNavigatorActivate += [this](TPCgenericDevice* d) { OnReactivateFromML(d); };          // +0x88 → 0x41deb10
        device->OnSelect += [this](TPCgenericDevice* d, bool value) { OnSelect(d, value); };            // +0xa0 → 0x41deb24
        device->OnDeactivatedByStandby += [this](TPCgenericDevice* d) { OnDeactivatedByStandby(d); };   // +0xa8 → 0x41deb38
    }
    DebugOut("** SystemConfiguration:=" + std::to_string(system->SystemConfiguration()));
    SetDebug(debug);

    // Jump table 0x41dd857 (mode > 8 like 0).
    switch (system->SystemConfiguration())
    {
        case 1:
            FAudioMaster = std::make_unique<TPCMLmaster>(this, DebugEnabled(), system, u8(MlNode::Am));
            AddTo(FAudioMaster.get(), FCd.get());
            if (withSl)
            {
                AddTo(FAudioMaster.get(), FMusic.get());
                AddTo(FAudioMaster.get(), FRadio.get());
                DebugOut("We now create the SL-Nmusic and SL-Nradio!");
            }
            else
                DebugOut("We do not create the SL-Nmusic and SL-Nradio!");
            FVideoMaster = std::make_unique<TPCMLmaster>(this, DebugEnabled(), system, u8(MlNode::Vm));
            AddTo(FVideoMaster.get(), FSound.get());
            AddTo(FVideoMaster.get(), FTv.get());
            AddTo(FVideoMaster.get(), FDvd.get());
            break;
        case 2:
            FVideoMaster = std::make_unique<TPCMLmaster>(this, DebugEnabled(), system, u8(MlNode::Vm));
            AddTo(FVideoMaster.get(), FSound.get());
            AddTo(FVideoMaster.get(), FTv.get());
            AddTo(FVideoMaster.get(), FDvd.get());
            FSLhandler = std::make_unique<TPCSLhandler>(this, system, registry);
            AddTo(FSLhandler.get(), FMusic.get());
            AddTo(FSLhandler.get(), FRadio.get());
            AddTo(FSLhandler.get(), FNavigator.get());
            break;
        case 3:
            FSLhandler = std::make_unique<TPCSLhandler>(this, system, registry);
            if (withSl)
            {
                AddTo(FSLhandler.get(), FMusic.get());
                AddTo(FSLhandler.get(), FRadio.get());
                DebugOut("We now create the SL-Nmusic and SL-Nradio!");
            }
            else
                DebugOut("We do not create the SL-Nmusic and SL-Nradio!");
            break;
        case 4:
        case 5:
        case 6:
        case 8:
            FAudioMaster = std::make_unique<TPCMLmaster>(this, DebugEnabled(), system, u8(MlNode::Am));
            AddTo(FAudioMaster.get(), FMusic.get());
            AddTo(FAudioMaster.get(), FRadio.get());
            FSLhandler = std::make_unique<TPCSLhandler>(this, system, registry);
            AddTo(FSLhandler.get(), FNavigator.get());
            ChangeCd();
            break;
        case 7:
            FSLhandler = std::make_unique<TPCSLhandler>(this, system, registry);
            AddTo(FSLhandler.get(), FMusic.get());
            AddTo(FSLhandler.get(), FRadio.get());
            AddTo(FSLhandler.get(), FNavigator.get());
            ChangeCd();
            break;
        default:
            break;
    }

    if (auto am = FAudioMaster.get())
    {
        am->OnStateChange += [this](TObject* sender) { DoOnStateChange(sender); };    // +0x38 → 0x41de748
        am->OnKeyDenied += [this](TPCgenericDevice* d) { OnKeyDenied(d); };          // +0x60 → 0x41deb4c
    }
    if (auto vm = FVideoMaster.get())
    {
        vm->OnStateChange += [this](TObject* sender) { DoOnStateChange(sender); };
        vm->OnKeyDenied += [this](TPCgenericDevice* d) { OnKeyDenied(d); };
    }
    if (auto sl = FSLhandler.get())
    {
        sl->OnStateChange += [this](TObject* sender) { DoOnStateChange(sender); };
        sl->OnKeyDenied += [this](TPCgenericDevice* d) { OnKeyDenied(d); };          // +0x58 → 0x41deb4c
    }
}

void TPCsources::Destroy()
{
    if (FSLhandler)
        FSLhandler->Destroy();
    if (FVideoMaster)
        FVideoMaster->Destroy();
    if (FAudioMaster)
        FAudioMaster->Destroy();
    if (FDvd)
        FDvd->Destroy();
    FRadio->Destroy();
    FMusic->Destroy();
    if (FTv)
        FTv->Destroy();
    FCd->Destroy();
    FSound->Destroy();
    devices.clear();
}

TPCsources::~TPCsources() = default;

void TPCsources::ChangeCd()
{
    FCd->Source(0x8E);
    FCd->LinkKey(0x7A);
}

void TPCsources::AddTo(TPCMLmaster* master, TPCgenericDevice* device)
{
    if (device != nullptr)
        master->AddDevice(device);
}

void TPCsources::AddTo(TPCSLhandler* handler, TPCgenericDevice* device)
{
    if (device != nullptr)
        handler->AddDevice(device);
}

void TPCsources::ResetState()
{
    if (auto handler = BusyHandler())
        handler->ResetState();
}

bool TPCsources::IsBusy()
{
    return BusyHandler() != nullptr;
}

TMLServerBaseComponentWithState* TPCsources::BusyHandler()
{
    if (auto am = FAudioMaster.get(); am != nullptr && am->IsBusy())
        return am;
    if (auto vm = FVideoMaster.get(); vm != nullptr && vm->IsBusy())
        return vm;
    if (auto sl = FSLhandler.get(); sl != nullptr && sl->IsBusy())
        return sl;
    return nullptr;
}

uint8_t TPCsources::BusyState()
{
    const auto handler = BusyHandler();
    return handler != nullptr ? handler->State() : 0;
}

void TPCsources::ActivateParentState(const TStateRecord& record)
{
    if (auto master = dynamic_cast<TPCMLmaster*>(record.Component))
        master->ActivateInternalState(record.State, record.P1, record.Activator, record.P2, record.P3);
    else if (auto handler = dynamic_cast<TPCSLhandler*>(record.Component))
        handler->ActivateInternalState(record.State);
}

bool TPCsources::AnyDistributing() const
{
    return std::any_of(devices.begin(), devices.end(), [](TPCgenericDevice* d) { return d->Distributing(); });
}

bool TPCsources::AnyLocallySelected() const
{
    return std::any_of(devices.begin(), devices.end(), [](TPCgenericDevice* d) { return d->LocallySelected(); });
}

uint8_t TPCsources::SourceOfLocallySelected()
{
    for (auto d : devices)
    {
        if (d->LocallySelected())
            return d->Source();
    }
    return 0;
}

uint8_t TPCsources::SourceOfDistributing()
{
    for (auto d : devices)
    {
        if (d->Distributing())
            return d->Source();
    }
    return 0;
}

TPCgenericDevice* TPCsources::FindByName(const std::string& name)
{
    for (auto d : devices)
    {
        if (d->Name() == name)
            return d;
    }
    return nullptr;
}

TPCgenericDevice* TPCsources::FindBySource(uint8_t source)
{
    for (auto d : devices)
    {
        if (d->Source() == source)
            return d;
    }
    return nullptr;
}

void TPCsources::SendStandbyTerminated(uint8_t destination, uint8_t sender, uint8_t source)
{
    // 13 bytes.
    std::vector<uint8_t> t = {destination, sender, 0x01, u8(MlTelegramType::CommandA), 0x00, 0x00, 0x00,
        u8(MlPayload::StandbySoft), 0x01, 0x04, source};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

void TPCsources::TGprocess(const std::vector<uint8_t>& tg)
{
    if (At(tg, 0) == u8(MlNode::All) && At(tg, 3) == u8(MlTelegramType::CommandA) && At(tg, 6) == 0 &&
        At(tg, 7) == u8(MlPayload::StandbyHard) && At(tg, 9) == 1)
    {
        const auto snapshot = devices;
        for (auto device : snapshot)
            device->DeactivateLocallySelected(true);
    }
    if (auto sl = FSLhandler.get())
        sl->TGprocess(tg);
    if (auto am = FAudioMaster.get())
        am->TGprocess(tg);
    if (auto vm = FVideoMaster.get())
        vm->TGprocess(tg);
    const auto snapshot = devices;
    for (auto device : snapshot)
        device->TGprocess(tg);
}

void TPCsources::IRprocess(const std::vector<uint8_t>& ir, bool& handled)
{
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    if (ir.at(1) == 0x0F && ir.at(3) == u8(Beo4Key::Standby))
    {
        const auto snapshot = devices;
        for (auto device : snapshot)
            device->DeactivateLocallySelected(true);
    }
    if (auto sl = FSLhandler.get())
        sl->IRprocess(ir);
    if (auto am = FAudioMaster.get())
        am->IRprocess(ir);
    if (auto vm = FVideoMaster.get())
        vm->IRprocess(ir);
    const auto snapshot = devices;
    for (auto device : snapshot)
        device->IRprocess(ir, handled);
}

void TPCsources::AllStandby()
{
    const auto snapshot = devices;
    for (auto device : snapshot)
        device->DeactivateLocallySelected(true);
    if (auto sl = FSLhandler.get())
        sl->Shutdown();
    if (auto am = FAudioMaster.get())
        am->Shutdown();
    if (auto vm = FVideoMaster.get())
        vm->Shutdown();
}

void TPCsources::ShutdownDistributingDevice(uint8_t source)
{
    DebugOut("TPCsources.ShutdownDistributingDevice called");
    const auto device = FindBySource(source);
    if (device == nullptr || !device->Distributing())
    {
        system->Warning(this, 0x36, "ShutdownDistributingDevice: Device 0x" + IntToHex(source, 2) + " is not distributing");
        return;
    }
    TMLServerBaseComponentWithState* handler = nullptr;
    if (auto am = FAudioMaster.get(); am != nullptr && am->Administers(source))
    {
        handler = am;
        DebugOut("PCMLaudioMaster is in charge for terminating distr.");
    }
    else if (auto vm = FVideoMaster.get(); vm != nullptr && vm->Administers(source))
    {
        handler = vm;
        DebugOut("PCMLvideoMaster is in charge for terminating distr.");
    }
    else if (auto sl = FSLhandler.get(); sl != nullptr && sl->Administers(source))
    {
        handler = sl;
        DebugOut("PCSLhandler is in charge for terminating distr.");
    }
    else
        system->Warning(this, 0x36, "ShutdownDistributingDevice: Distributor of 0x" + IntToHex(source, 2) + " not found");
    if (handler == nullptr)
        return;
    system->StateStack().Push(TStateRecord{.Component = handler, .State = cStateShutDown});
    DebugOut("cStateShutDown is pop-ed on state-machine stack!");
}

void TPCsources::OnDistributingChange(TPCgenericDevice* device)
{
    if (device->Distributing())
    {
        const auto snapshot = devices;
        for (auto other : snapshot)
        {
            if (other == device || !other->LocallySelected() || device->Name() == "NAVIGATOR" || other->Name() == "N.RADIO" ||
                other->Name() == "N.MUSIC" || other->Name() == "PHOTO")
                continue;
            device->ActivateLocallySelected(0);
            other->DeactivateLocallySelected(false);
        }
    }
    OnDeviceChange(device);
    OnAfterDeviceChange(device);
}

void TPCsources::prLocallySelectedChange(TPCgenericDevice* device)
{
    TraceWriteLine("TPCsources.prLocallySelectedChange-KLU");
    if (device->LocallySelected())
    {
        const auto snapshot = devices;
        for (auto other : snapshot)
        {
            if (other == device)
                continue;
            if (other->LocallySelected())
                other->DeactivateLocallySelected(false);
            if (!other->Distributing() || other->Name() == "NAVIGATOR")
                continue;
            const auto source = device->Source();
            TPCMLmaster* master = nullptr;
            if (auto am = FAudioMaster.get(); am != nullptr && am->Administers(source))
                master = am;
            else if (auto vm = FVideoMaster.get(); vm != nullptr && vm->Administers(source))
                master = vm;
            if (master != nullptr)
            {
                const auto serve = system->AudioLinkLog().Serve();
                const auto p1 = serve != nullptr && !serve->Listeners().empty() ? u8(serve->Listeners()[0]) : u8(0);
                system->StateStack().Push(
                    TStateRecord{.Component = master, .State = cStateSourceSelect, .Activator = 0, .P1 = p1, .P2 = source});
            }
            else if (!(device->Name() == "N.MUSIC" && other->Name() == "N.RADIO") &&
                !(device->Name() == "N.RADIO" && other->Name() == "N.MUSIC"))
                ShutdownDistributingDevice(other->Source());
        }
    }
    OnDeviceChange(device);
    OnAfterDeviceChange(device);
}

std::string TPCsources::SourceName(uint8_t source)
{
    switch (static_cast<MlSource>(source))
    {
        case MlSource::Ma: return "MA ";
        case MlSource::NonConfSub: return "NON_CONF_SUB ";
        case MlSource::VTuner: return "V_TUNER ";
        case MlSource::VTuner1: return "V_TUNER1 ";
        case MlSource::VTape: return "V_TAPE ";
        case MlSource::VTape1: return "V_TAPE1 ";
        case MlSource::VTape2: return "V_TAPE2 ";
        case MlSource::VSat: return "V_SAT ";
        case MlSource::VSat1: return "V_SAT1 ";
        case MlSource::VCd: return "V_CD ";
        case MlSource::VCd1: return "V_CD1 ";
        case MlSource::VCd2: return "V_CD2 ";
        case MlSource::VAux: return "V_AUX ";
        case MlSource::VAux1: return "V_AUX1 ";
        case MlSource::VCamera: return "V_CAMERA ";
        case MlSource::VCamcorder: return "V_CAMCORDER ";
        case MlSource::VDoorCamera: return "V_DOORCAMERA ";
        case MlSource::VPc: return "V_PC ";
        case MlSource::VPc1: return "V_PC1 ";
        case MlSource::ATuner: return "A_TUNER ";
        case MlSource::ATuner1: return "A_TUNER1 ";
        case MlSource::ATape: return "A_TAPE ";
        case MlSource::ATape1: return "A_TAPE1 ";
        case MlSource::NMusic: return "N_MUSIC ";
        case MlSource::ACd: return "A_CD ";
        case MlSource::ACd1: return "A_CD1 ";
        case MlSource::AAux: return "A_AUX ";
        case MlSource::AAux1: return "A_AUX1 ";
        case MlSource::APhono: return "A_PHONO ";
        case MlSource::NRadio: return "N_RADIO ";
        case MlSource::SubAll: return "SUB_ALL ";
        default: return " ";
    }
}

uint8_t TPCsources::At(const std::vector<uint8_t>& d, size_t i)
{
    return i < d.size() ? d[i] : 0;
}

uint8_t TPCsources::Sum(const std::vector<uint8_t>& t, size_t count)
{
    uint8_t sum = 0;
    for (size_t i = 0; i < count; i++)
        sum = static_cast<uint8_t>(sum + t[i]);
    return sum;
}

// ==== TPCMLmaster ====

TPCMLmaster::TPCMLmaster(TPCsources* owner, bool debug, TMLsystem* system, uint8_t node) : system(system), sources(owner)
{
    if (node != u8(MlNode::Vm) && node != u8(MlNode::Am))
        throw ArgumentException("TPCMLmaster: Illegal Master Address");
    SetDebug(debug);
    FNode = node;
    FActiveSourceDefault = u8(MlSource::NMusic);
    FActiveSourceDefaultForce = true;
    usuTimer.Interval(600);
    usuTimer.Enabled(false);
    usuTimer.OnTimer([this] { OnUsuTimer(); });
    disconnectTimer.Interval(2000);
    disconnectTimer.Enabled(false);
    disconnectTimer.OnTimer([this] { OnDisconnectTimer(); });
}

void TPCMLmaster::Destroy()
{
    devices.clear();
    disconnectTimer.Enabled(false);
    usuTimer.Enabled(false);
}

void TPCMLmaster::SetState(uint8_t state, uint8_t subState)
{
    usuTimer.Enabled(state == cStateSourceSelect && subState == cSubStateWaitUpdSrcUsers);
    disconnectTimer.Enabled(state == cStateSourceUnselect && subState == cSubStateDisconnectListeners);
    TMLServerBaseComponentWithState::SetState(state, subState);
}

bool TPCMLmaster::Administers(uint8_t source)
{
    return std::any_of(devices.begin(), devices.end(), [source](TPCgenericDevice* d) { return d->Source() == source; });
}

TPCgenericDevice* TPCMLmaster::FindDevice(uint8_t source)
{
    for (auto d : devices)
    {
        if (d->Source() == source)
            return d;
    }
    system->CrashDump();
    TMLsystem::FatalError(this, "fnBOdevToPCdevInst: We don't administer Device 0x" + IntToHex(source, 2));
    return nullptr;
}

void TPCMLmaster::AddDevice(TPCgenericDevice* device)
{
    if (std::find(devices.begin(), devices.end(), device) != devices.end())
        return;
    devices.push_back(device);
    device->StatusToRequesterOnly(false);
    device->MasterNode(FNode);
}

void TPCMLmaster::StopAll()
{
    const auto snapshot = devices;
    for (auto device : snapshot)
    {
        if (device->Distributing())
        {
            device->SetDistributingKeepActivator(false);
            device->SendSourceStatus(1, 0, 1, 1, 0);
        }
        device->DeactivateLocallySelected(true);
    }
}

void TPCMLmaster::Fake_Link_Connect_Command(uint8_t source)
{
    DebugOut("** Fake_Link_Connect_Command(" + IntToHex(source, 2) + ")");
    if (Administers(source))
    {
        system->StateStack().Push(
            TStateRecord{.Component = this, .State = cStateSourceSelect, .Activator = 0, .P1 = 0xFE, .P2 = source, .P3 = 0});
        DebugOut("** Fake SourceSelect placed on stack");
    }
    else
        DebugOut("** Fake_Link_Connect_Command: Failed (Not our device)");
}

void TPCMLmaster::IRprocess(const std::vector<uint8_t>& ir)
{
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    if ((ir.at(0) & 0x7F) < 2 && ir.at(1) == 0x0F && ir.at(3) == u8(Beo4Key::Standby))
        system->StateStack().Push(TStateRecord{.Component = this, .State = cStateAllStandby});
}

void TPCMLmaster::Shutdown()
{
    system->StateStack().Push(TStateRecord{.Component = this, .State = cStateShutDown});
}

void TPCMLmaster::ActivateInternalState(uint8_t state, uint8_t requester, uint8_t activator, uint8_t source, uint8_t extra)
{
    if (IsBusy())
    {
        system->Warning(this, 0x30, "Illegal ActivateInternalState when busy");
        return;
    }
    this->requester = requester;
    if (state == cStateSourceSelect)
    {
        DebugOut("ActivateInternalState: cStateSourceSelect!");
        selectSource = source;
        this->activator = activator;
    }
    else if (state == cStateSourceUnselect)
        unselectSource = source;
    this->extra = extra;
    SetState(state, cSubStateIdle);
    Trigger(cActionBegin, 0, 0, 0);
}

void TPCMLmaster::Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c)
{
    StateMachineTrigger(action, a, b, c, nullptr);
}

void TPCMLmaster::StateMachineTrigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c, std::vector<int>* list)
{
    TMLServerBaseComponentWithState::Trigger(action, a, b, c);
    switch (State())
    {
        case cStateIdle:
            break;
        case cStateSourceSelect:
            prStateMachineSourceSelect(action, b, c, list);
            break;
        case cStateSourceUnselect:
            prStateMachineSourceUnselect(action);
            break;
        case cStateHardStandby:
            HardStandbyStep();
            break;
        case cStateAllStandby:
            if (auto serve = system->AudioLinkLog().Serve(); serve != nullptr && serve->Active())
                serve->Deactivate(0, 0);
            StopAll();
            ResetState();
            system->StateStack().Next();
            break;
        case cStateShutDown:
            prStateMachineShutdown(action);
            break;
        default:
            system->Warning(this, 0x31, "TPCMLmaster.StateMachineTrigger: Illegal State #" + std::to_string(State()));
            break;
    }
}

void TPCMLmaster::HardStandbyStep()
{
    auto& serve = NotNull(system->AudioLinkLog().Serve());
    if (serve.Active())
    {
        const auto& listeners = serve.Listeners();
        if (std::find(listeners.begin(), listeners.end(), static_cast<int>(requester)) != listeners.end())
        {
            if (listeners.size() == 1)
                NotNull(FindDevice(serve.Source())).SetDistributingKeepActivator(false);
            serve.RemoveListener(requester);
        }
        else
            system->Warning(this, 0x16, "Sender of Hard Standby (0x" + IntToHex(requester, 2) +
                ") is not one of the Listeners recorded in Link Log");
    }
    else
        system->Warning(this, 0x17, "Hard Standby received from 0x" + IntToHex(requester, 2) + " but our Link Log is not Active");
    ResetState();
    system->StateStack().Next();
}

void TPCMLmaster::prStateMachineSourceSelect(uint8_t action, uint8_t p4, uint8_t p5, std::vector<int>* list)
{
    // C++ port: C# "Serve!" does not check; NotNull is applied at every dereference.
    const auto serve = system->AudioLinkLog().Serve();
    const auto conf = system->SystemConfiguration();
    switch (SubState())
    {
        case cSubStateIdle:
            if (action != cActionBegin)
                break;
            DebugOut("** prStateMachineSourceSelect(cActionBeginProcess)");
            if (conf == 1 || NotNull(serve).Active())
            {
                DebugOut("** We administer link log ourselves!");
                if (NotNull(serve).Suspended())
                {
                    if (requester != 0xFE)
                        serve->AddListener(requester);
                    else
                        DebugOut("** Dropped adding fake listener to our Link Log");
                    NotNull(FindDevice(selectSource)).SetDistributing(true, activator);
                    serve->Unsuspend(selectSource);
                    auto& device = NotNull(FindDevice(selectSource));
                    device.SendSourceStatus(0, 0, 1, 1, 0);
                    SendLcsToListeners(selectSource, u8(LinkConnectState::Connected));
                    SendPriToListeners(FindDevice(selectSource));
                    ResetState();
                    system->StateStack().Next();
                }
                else if (serve->Active() && serve->Source() != selectSource)
                {
                    // First deselect the old source (request SourceUnselect at the responsible master), then select anew.
                    const auto r = requester;
                    const auto q = selectSource;
                    ResetState();
                    const auto nextEvent = NotNull(FindDevice(selectSource)).Audio() ? u8(2) : u8(3);
                    const auto old = serve->Source();
                    TPCMLmaster* master = nullptr;
                    if (auto am = sources->AudioMaster(); am != nullptr && am->Administers(old))
                        master = am;
                    else if (auto vm = sources->VideoMaster(); vm != nullptr && vm->Administers(old))
                        master = vm;
                    if (master != nullptr)
                        system->StateStack().Push(TStateRecord{
                            .Component = master, .State = cStateSourceUnselect, .P1 = FNode, .P2 = old, .P3 = nextEvent});
                    else
                        system->Warning(this, 0x0A, "No ML Master found to unselect Source 0x" + IntToHex(old, 2));
                    // The original does not set the trigger (+5) here (GetMem contents); here 0.
                    system->StateStack().Push(
                        TStateRecord{.Component = this, .State = cStateSourceSelect, .P1 = r, .P2 = q, .P3 = 0});
                }
                else
                {
                    SetState(State(), cSubStateLinkLogQuery);
                    Trigger(cActionLinkLogReady, FNode, serve->Source(), u8(serve->RecordLock() ? 1 : 0));
                }
            }
            else
            {
                DebugOut("** Link log possibly on external master!");
                if (conf == 2)
                {
                    SetState(State(), cSubStateMasterExist);
                    if (auto query = system->MasterExist().QueryAM())
                        query->Query(this);
                }
                else if (conf >= 4 && conf <= 7)
                {
                    DebugOut("** Ask for VM Exist (since we want to query its Link log)!");
                    SetState(State(), cSubStateMasterExist);
                    if (auto query = system->MasterExist().QueryVM())
                        query->Query(this);
                }
                // Mode 0, 3, 8: nothing (the sequence hangs, as in the original).
            }
            break;
        case cSubStateMasterExist:
            if (action == cActionMasterExist)
            {
                SetState(State(), cSubStateLinkLogQuery);
                if (conf >= 4 && conf <= 7)
                {
                    DebugOut("** Request LinkLog from VM!");
                    if (auto query = system->AudioLinkLog().Query())
                        query->RequestLinkLog(this, u8(MlNode::Vm));
                }
                else
                {
                    DebugOut("** Request LinkLog from AM!");
                    if (auto query = system->AudioLinkLog().Query())
                        query->RequestLinkLog(this, u8(MlNode::Am));
                }
            }
            else if (action == cActionMasterNoExist)
            {
                DebugOut("** Master does not exist!");
                system->Warning(this, 8, "AM or VM does not exist. PC should be in Configuration I?");
                SetState(State(), cSubStateLinkLogQuery);
                Trigger(cActionLinkLogReady, 0, 0, 0);
            }
            break;
        case cSubStateLinkLogQuery:
            if (action == cActionLinkLogReady)
                LinkLogReadyStep(serve, p4, p5);
            else if (action == cActionLinkLogFail)
            {
                ResetState();
                system->Warning(this, 7, "Link Log not received when attempting Source Select of " +
                    TPCsources::SourceName(selectSource));
                system->StateStack().Next();
            }
            break;
        case cSubStateWaitUpdSrcUsers:
            if (action == cActionUSUSuccess)
            {
                std::vector<int> empty;
                UsuSuccessStep(serve, list != nullptr ? *list : empty);
            }
            else if (action == cActionUSUFail)
            {
                system->Warning(this, 9, "UPDATE_SOURCE_USERS telegram NOT received when disconnecting listener during Source Select of " +
                    TPCsources::SourceName(selectSource));
                ResetState();
                system->StateStack().Next();
            }
            break;
        default:
            break;
    }
}

void TPCMLmaster::LinkLogReadyStep(TAudioLinkLogServe* serve, uint8_t source, uint8_t recordLock)
{
    if (source == 0)
    {
        // No foreign link log: create own one with the requester and distribute.
        std::vector<int> listeners{requester};
        NotNull(serve).Activate(NotNull(FindDevice(selectSource)).Source(), false, &listeners);
        auto& device = NotNull(FindDevice(selectSource));
        device.SetDistributing(true, activator);
        device.SendSourceStatus(0, 0, 1, 1, 0);
        SendLcsToListeners(selectSource, u8(LinkConnectState::Connected));
        SendPriToListeners(FindDevice(selectSource));
        ResetState();
        system->StateStack().Next();
    }
    else if (recordLock == 0)
    {
        if (NotNull(serve).Active())
        {
            if (requester != 0xFE)
            {
                serve->AddListener(requester);
                SendLinkConnectStatus(requester, selectSource, u8(LinkConnectState::Connected), 0, 0);
                NotNull(FindDevice(selectSource)).SendPriSystemStatus(requester);
            }
            else
                DebugOut("** Dropped adding to LinkLog and sending LINK_CONNECT_STATUS/CONNECTED_SIGNAL to fake listener");
            if (sources->HasReactivateFromML())
            {
                auto& device = NotNull(FindDevice(selectSource));
                if (activator == 2)
                {
                    device.SetActivator(2);
                    DebugOut("Timer Activated source triggers a ReactivateFromML-event");
                }
                else
                    device.SetActivator(0);
                sources->DoReactivateFromML(FindDevice(serve->Source()));
            }
            ResetState();
            system->StateStack().Next();
        }
        else
        {
            // Foreign source in the link log: sign off there and wait for UPDATE_SOURCE_USERS.
            SetState(State(), cSubStateWaitUpdSrcUsers);
            const auto nextEvent = NotNull(FindDevice(selectSource)).Audio() ? u8(2) : u8(3);
            prTGtrxDisconnectSource(source, nextEvent, selectSource);
        }
    }
    else
    {
        // RecordLock: recording in progress, reject selection.
        if (requester != 0xFE)
            SendLinkConnectStatus(requester, selectSource, u8(LinkConnectState::Rejected), 0, 0x0060);
        ResetState();
        system->StateStack().Next();
    }
}

void TPCMLmaster::UsuSuccessStep(TAudioLinkLogServe* serve, std::vector<int>& list)
{
    auto removed = false;
    const auto conf = system->SystemConfiguration();
    const bool conf2or4to7 = conf == 2 || (conf >= 4 && conf <= 7);
    if (conf2or4to7)
    {
        // As in the original the index is incremented even after deleting (the following entry is skipped).
        for (size_t i = 0; i < list.size(); i++)
        {
            if ((conf == 2 && u8(list[i]) == u8(MlNode::Vm)) || (conf2or4to7 && u8(list[i]) == u8(MlNode::Am)))
            {
                list.erase(list.begin() + static_cast<std::ptrdiff_t>(i));
                removed = true;
            }
        }
    }
    if (requester != 0xFE)
    {
        if (std::find(list.begin(), list.end(), static_cast<int>(requester)) == list.end())
            list.push_back(requester);
    }
    else
        DebugOut("** Dropped adding fake listener to LinkLog (2)");
    NotNull(serve).Activate(selectSource, false, &list);
    auto& device = NotNull(FindDevice(selectSource));
    device.SetDistributing(true, activator);
    if (removed)
        device.ActivateLocallySelected(0);
    device.SendSourceStatus(0, 0, 1, 1, 0);
    SendLcsToListeners(selectSource, u8(LinkConnectState::Connected));
    SendPriToListeners(FindDevice(selectSource));
    ResetState();
    system->StateStack().Next();
}

void TPCMLmaster::prStateMachineSourceUnselect(uint8_t action)
{
    const auto serve = system->AudioLinkLog().Serve();
    switch (SubState())
    {
        case cSubStateIdle:
            if (action != cActionBegin)
                break;
            if (NotNull(serve).Active())
            {
                listenerIndex = 0;
                SetState(State(), cSubStateDisconnectListeners);
                Trigger(cActionDisconnectNext, 0, 0, 0);
            }
            else
            {
                system->Warning(this, 0x0C, "Source Unselect of " + TPCsources::SourceName(unselectSource) + " since Link Log is inactive");
                ResetState();
                system->StateStack().Next();
            }
            break;
        case cSubStateDisconnectListeners:
            if (action == cActionDisconnectNext)
            {
                if (listenerIndex < NotNull(serve).Listeners().size())
                {
                    SendLinkConnectStatus(u8(serve->Listeners()[listenerIndex]), serve->Source(), u8(LinkConnectState::Replaced),
                        extra, 0);
                    listenerIndex++;
                }
                else
                {
                    if (system->SystemConfiguration() == 1 || requester == FNode)
                        serve->Suspend();
                    else
                        serve->Deactivate(requester, FNode);
                    NotNull(sources->FindBySource(unselectSource)).SetDistributingKeepActivator(false);
                    ResetState();
                    system->StateStack().Next();
                }
            }
            else if (action == cActionDisconnectFail)
            {
                system->Warning(this, 0x0B, "Listener Disconnect failed during Source Unselect of " +
                    TPCsources::SourceName(unselectSource) +
                    " due to missing SOFT STANDBY response to LINK_CONNECT_STATUS(DISCONNECTED_SIGNAL).");
                SetState(State(), cSubStateIdle);
                SetState(State(), cSubStateDisconnectListeners);
                Trigger(cActionDisconnectNext, 0, 0, 0);
            }
            break;
        default:
            break;
    }
}

void TPCMLmaster::prStateMachineShutdown(uint8_t action)
{
    DebugOut("TPCMLmaster.prStateMachineShutdown");
    const auto serve = system->AudioLinkLog().Serve();
    switch (SubState())
    {
        case cSubStateIdle:
            if (action != cActionBegin)
                break;
            if (NotNull(serve).Active() && Administers(serve->Source()))
            {
                SetState(State(), cSubStateKeyTransfer);
                system->FunctionKey().RequestKey(this);
            }
            else
            {
                ResetState();
                system->StateStack().Next();
            }
            break;
        case cSubStateKeyTransfer:
            if (action == cActionKeyGranted)
            {
                DebugOut("Key Granted (1)");
                if (NotNull(serve).Active())
                {
                    DebugOut("Sending STANDBY(SIGNAL_TERMINATED) to " + std::to_string(serve->Listeners().size()) + " listeners");
                    const auto listeners = serve->Listeners();
                    for (size_t i = 0; i < listeners.size(); i++)
                    {
                        DebugOut(std::to_string(i));
                        sources->SendStandbyTerminated(u8(listeners[i]), FNode, serve->Source());
                    }
                    const auto source = serve->Source();
                    DebugOut("Clear Link Log");
                    serve->Deactivate(0, 0);
                    auto& device = NotNull(FindDevice(source));
                    if (device.Distributing())
                    {
                        DebugOut("Stop Distributing");
                        device.SetDistributingKeepActivator(false);
                        DebugOut("Transmit SOURCE_SYSTEM_STATUS to ALL_SOURCE_USERS");
                        device.SendSourceStatus(1, 0, 1, 1, 0);
                    }
                }
                DebugOut("ReleaseKey");
                system->FunctionKey().ReleaseKey(this);
            }
            ResetState();
            system->StateStack().Next();
            if (action == cActionKeyDenied && NotNull(serve).Source() != 0)
            {
                auto& device = NotNull(FindDevice(serve->Source()));
                device.DoStatus();
                if (OnKeyDenied)
                    OnKeyDenied(FindDevice(serve->Source()));
            }
            break;
        default:
            break;
    }
}

void TPCMLmaster::OnUsuTimer()
{
    // 0x41e1730.
    usuTimer.Enabled(false);
    Trigger(cActionUSUFail, 0, 0, 0);
}

void TPCMLmaster::OnDisconnectTimer()
{
    // 0x41e1750.
    disconnectTimer.Enabled(false);
    Trigger(cActionDisconnectFail, 0, 0, 0);
}

void TPCMLmaster::SendLinkConnectStatus(uint8_t destination, uint8_t source, uint8_t type, uint8_t p5, uint16_t p6)
{
    std::vector<uint8_t> t{destination, FNode, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00, u8(MlPayload::LinkConnectStatus),
        0x08, type, 0x02, source, 0x00, 0x02, 0x01, 0x00, p5, 0x00, 0x00, 0x00};
    const auto s = static_cast<MlSource>(source);
    const bool video = s == MlSource::VTuner1 || s == MlSource::VTape1 || s == MlSource::VSat1 || s == MlSource::VCd1 ||
        s == MlSource::VAux1 || s == MlSource::VCamera || s == MlSource::VCamcorder || s == MlSource::VDoorCamera ||
        s == MlSource::VPc1;
    if (type == u8(LinkConnectState::Connected) && video)
    {
        t.resize(0x1A);
        t[8] = 0x0E;
        t[0x0E] = 1;
        t[0x0F] = 0;
        t[0x10] = 0;
        t[0x11] = 0;
        t[0x12] = 0;
        t[0x13] = 0;
        t[0x14] = 2;
        t[0x15] = 0;
        t[0x16] = 0;
        t[0x17] = 0;
    }
    else if (type == u8(LinkConnectState::Connected))
    {
    }
    else if (type == u8(LinkConnectState::Replaced))
    {
        t[8] = 0x08;
        t[0x0E] = 1;
        t[0x0F] = 0;
        t[0x10] = p5;
        t[0x11] = 0;
    }
    else if (type == u8(LinkConnectState::Rejected))
    {
        t.resize(0x12);
        t[8] = 0x06;
        t[0x0E] = u8(p6 >> 8);
        t[0x0F] = u8(p6);
    }
    else
    {
        system->CrashDump();
        TMLsystem::FatalError(this, "prTGtrxLINK_CONNECT_STATUS: Invalid ConnectType");
    }
    t[t.size() - 2] = TPCsources::Sum(t, t.size() - 2);
    t[t.size() - 1] = 0;
    system->SendMl(t);
}

void TPCMLmaster::SendLcsToListeners(uint8_t source, uint8_t type)
{
    const auto listeners = NotNull(system->AudioLinkLog().Serve()).Listeners();
    for (auto listener : listeners)
        SendLinkConnectStatus(u8(listener), source, type, 0, 0);
}

void TPCMLmaster::SendPriToListeners(TPCgenericDevice* device)
{
    const auto listeners = NotNull(system->AudioLinkLog().Serve()).Listeners();
    for (auto listener : listeners)
        NotNull(device).SendPriSystemStatus(u8(listener));
}

void TPCMLmaster::prTGtrxDisconnectSource(uint8_t source, uint8_t nextEvent, uint8_t p)
{
    DebugOut("** Transmitting LINK_CONNECT_COMMAND / DISCONNECT_SIGNAL");
    uint8_t destination = 0x00;
    switch (system->SystemConfiguration())
    {
        case 2:
        case 3:
        case 7:
            destination = u8(MlNode::Am);
            break;
        case 4:
        case 5:
        case 6:
        case 8:
            destination = u8(MlNode::Vm);
            break;
        default:
            break;
    }
    std::vector<uint8_t> t{destination, FNode, 0x01, u8(MlTelegramType::CommandB), 0x00, 0x00, 0x00, u8(MlPayload::LinkConnectStatus),
        0x08, u8(LinkConnectState::Disconnect), 0x02, source, 0x00, 0x02, 0x01, 0x00, nextEvent, 0x00, 0x00};
    switch (nextEvent)
    {
        case 2:
            t.resize(0x14);
            t[8] = 0x08;
            t[0x11] = 0;
            break;
        case 3:
            t.resize(0x19);
            t[8] = 0x0D;
            t[0x11] = 1;
            t[0x12] = 0;
            t[0x13] = 0;
            t[0x14] = 0;
            t[0x15] = 2;
            t[0x16] = p;
            break;
        default:
            break;
    }
    t[t.size() - 2] = TPCsources::Sum(t, t.size() - 2);
    t[t.size() - 1] = 0;
    if (nextEvent != 2 && nextEvent != 3)
    {
        system->CrashDump();
        TMLsystem::FatalError(this, "prTGtrxDisconnectSource: Invalid NextEvent");
    }
    system->SendMl(t);
}

void TPCMLmaster::SendLinkLogAnswer(uint8_t destination, uint8_t source)
{
    std::vector<uint8_t> t = source == 0
        ? std::vector<uint8_t>{destination, FNode, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00,
              u8(MlPayload::ActiveSourceLog), 0x00, 0x04}
        : std::vector<uint8_t>{destination, FNode, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00,
              u8(MlPayload::ActiveSourceLog), 0x02, 0x06, 0x08, source};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

void TPCMLmaster::TGprocess(const std::vector<uint8_t>& tg)
{
    const auto l = tg.size();
    if (DebugEnabled())
        DebugOut("** TPCMLmaster. Processing received TG: " + HexJoin(tg));
    auto& stack = system->StateStack();
    // Standby to all.
    if (At(tg, 0) == u8(MlNode::All) && At(tg, 3) == u8(MlTelegramType::CommandA) && At(tg, 6) == 0 &&
        At(tg, 7) == u8(MlPayload::StandbyHard) && At(tg, 9) == 1)
        stack.Push(TStateRecord{.Component = this, .State = cStateAllStandby, .P1 = At(tg, 1)});
    if (At(tg, 0) != FNode)
        return;
    // HARD STANDBY of a listener.
    if (l >= 10 && tg[3] == u8(MlTelegramType::CommandA) && tg[6] == 0 && tg[7] == u8(MlPayload::StandbyHard) && tg[8] >= 1 &&
        tg[9] == 2 && At(tg, 10) == 1)
        stack.Push(TStateRecord{.Component = this, .State = cStateHardStandby, .P1 = tg[1]});
    // RECORD_COMMAND.
    if (l >= 11 && tg[3] == u8(MlTelegramType::CommandB) && tg[6] == 0 && tg[7] == 0x25 && tg[8] >= 2 && tg[9] == 1)
    {
        if (DebugEnabled())
            DebugOut("RECORD_COMMAND_1 received. Replying RECORDING_IMPOSSIBLE");
        // Answer RECORDING_IMPOSSIBLE (0x24, byte 13 = 0x20).
        std::vector<uint8_t> t = {tg[1], FNode, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00, 0x24, 0x04, 0x04, 0x01,
            At(tg, 11), At(tg, 12), 0x20};
        t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
        t.push_back(0x00);
        system->SendMl(t);
    }
    // LINK_CONNECT_COMMAND.
    if (l >= 11 && tg[3] == u8(MlTelegramType::CommandB) && tg[6] == 0 && tg[7] == u8(MlPayload::SourceRequest) && tg[8] >= 2 &&
        tg[9] == 1)
    {
        DebugOut("** LINK_CONNECT_COMMAND received");
        const auto source = At(tg, 11);
        if (Administers(source))
        {
            DebugOut("** We administer device to distribute");
            for (auto d : devices)
            {
                if (d->Source() == source)
                {
                    d->LinkConnectSender(tg[1]);
                    break;
                }
            }
            uint8_t recordActivator = 0;
            const auto position = At(tg, 12);
            if ((position != 0 && position != 0xFF) || At(tg, 18) == 0x0C)
            {
                recordActivator = 2;
                TraceWriteLine("pStackElement^.Activator := cDevActTimer");
                if (auto pc = sources->FindBySource(source))
                {
                    pc->PositionStore(position);
                    TraceWriteLine("Update PositionStore with: " + std::to_string(position));
                }
                else
                    TraceWriteLine("During updatating PostionStore - no device found!");
            }
            stack.Push(TStateRecord{
                .Component = this, .State = cStateSourceSelect, .Activator = recordActivator, .P1 = tg[1], .P2 = source, .P3 = 0});
            DebugOut("** SourceSelect placed on stack");
        }
        else
        {
            DebugOut("** We dont administer device to distribute");
            SendLinkConnectStatus(tg[1], source, u8(LinkConnectState::Rejected), 0, 0x0020);
        }
    }
    // LINK_CONNECT_COMMAND / DISCONNECT of an own device.
    // C++ port: tg.at(11) throws std::out_of_range where C# throws IndexOutOfRangeException.
    if (l >= 11 && tg[3] == u8(MlTelegramType::CommandB) && tg[6] == 0 && tg[7] == u8(MlPayload::LinkConnectStatus) && tg[8] >= 2 &&
        tg[9] == u8(LinkConnectState::Disconnect) && Administers(At(tg, 11)))
    {
        NotNull(FindDevice(tg.at(11))).SetDistributingKeepActivator(false);
        stack.Push(TStateRecord{.Component = this, .State = cStateSourceUnselect, .P1 = tg[1], .P2 = tg.at(11), .P3 = At(tg, 16)});
    }
    // UPDATE_SOURCE_USERS (Assumption based on the trigger name) during selection.
    if (State() == cStateSourceSelect && SubState() == cSubStateWaitUpdSrcUsers && l >= 11 && tg[3] == u8(MlTelegramType::CommandA) &&
        tg[6] == 0 && tg[7] == 0x1C && tg[8] >= 2 && tg[9] == 1 && tg[10] == 1)
    {
        std::vector<int> list;
        for (int i = 11; i <= 11 + tg[8] - 2; i++)
            list.push_back(At(tg, static_cast<size_t>(i)));
        StateMachineTrigger(cActionUSUSuccess, tg[10], 0, 0, &list);
    }
    // STANDBY (0x10/0x11, byte 9 = 3) of a listener.
    // C++ port: tg.at(12) throws std::out_of_range where C# throws IndexOutOfRangeException (L = 12).
    if (l >= 12 && tg[3] == u8(MlTelegramType::CommandA) && tg[6] == 0 &&
        (tg[7] == u8(MlPayload::StandbySoft) || tg[7] == u8(MlPayload::StandbyHard)) && tg[8] >= 1 && tg[9] == 3 && tg[10] == 1)
    {
        if (State() == cStateSourceUnselect && SubState() == cSubStateDisconnectListeners)
        {
            if (tg.at(12) == 1)
            {
                if (auto serve = system->AudioLinkLog().Serve(); serve != nullptr && serve->Active())
                    serve->RemoveListener(tg[1]);
            }
            Trigger(cActionDisconnectNext, 0, 0, 0);
        }
        else if (tg.at(12) == 1)
            stack.Push(TStateRecord{.Component = this, .State = cStateHardStandby, .P1 = tg[1]});
    }
    // Link log query to this master.
    if (l >= 10 && tg[3] == u8(MlTelegramType::CommandB) && tg[6] == 0 && tg[7] == u8(MlPayload::ActiveSourceLog) && tg[9] == 2)
    {
        const auto conf = system->SystemConfiguration();
        if (conf == 2)
            SendLinkLogAnswer(tg[1], 0);
        else if (conf >= 4 && conf <= 6)
        {
            const auto q = sources->SourceOfLocallySelected();
            SendLinkLogAnswer(tg[1], Administers(q) ? q : u8(0));
        }
        else
        {
            uint8_t q;
            if (FActiveSourceDefaultForce)
                q = FActiveSourceDefault;
            else
            {
                q = sources->SourceOfLocallySelected();
                if (q == 0)
                    q = FActiveSourceDefault;
            }
            SendLinkLogAnswer(tg[1], Administers(q) ? q : u8(0));
        }
    }
}

uint8_t TPCMLmaster::At(const std::vector<uint8_t>& d, size_t i)
{
    return TPCsources::At(d, i);
}

// ==== TPCSLhandler ====

TPCSLhandler::TPCSLhandler(TPCsources* owner, TMLsystem* system, TMLserverSettings& registry)
    : system(system), sources(owner), registry(registry)
{
    FNode = 0xC2;
    ReadScreenSettings();
}

void TPCSLhandler::Destroy()
{
    devices.clear();
}

void TPCSLhandler::ReadScreenSettings()
{
    FPictureFormat = registry.RegReadInt(TMLserverSettings::BeoLinkMedia, "PictureFormat", 1);
    FKeepAspectRatio = registry.RegReadInt(TMLserverSettings::BeoLinkMedia, "KeepAspectRatio", 1);
}

bool TPCSLhandler::Administers(uint8_t source)
{
    for (size_t i = 0; i < devices.size(); i++)
    {
        TraceWriteLine("Childtest: " + std::to_string(i));
        if (devices[i]->Source() == source)
            return true;
    }
    return false;
}

TPCgenericDevice* TPCSLhandler::FindDevice(uint8_t source)
{
    for (auto d : devices)
    {
        if (d->Source() == source)
            return d;
    }
    system->CrashDump();
    TMLsystem::FatalError(this, "fnBOdevToPCdevInst: Device 0x" + IntToHex(source, 2) + " is not administered by us");
    return nullptr;
}

void TPCSLhandler::AddDevice(TPCgenericDevice* device)
{
    if (std::find(devices.begin(), devices.end(), device) != devices.end())
        return;
    devices.push_back(device);
    device->StatusToRequesterOnly(true);
    device->MasterNode(0xC2);
}

void TPCSLhandler::StopAll()
{
    const auto snapshot = devices;
    for (auto device : snapshot)
    {
        if (device->Distributing())
        {
            device->SetDistributingKeepActivator(false);
            device->SendSourceStatus(1, 0, 1, 1, 0);
        }
        device->DeactivateLocallySelected(true);
    }
}

void TPCSLhandler::SendStandbyOnClose(uint8_t destination, uint8_t source)
{
    if (registry.RegReadInt(TMLserverSettings::BeoLinkPC, "TXStandbyOnClose", 0) != 1)
        return;
    std::vector<uint8_t> t = {destination, 0xC2, 0x01, u8(MlTelegramType::Status), 0x00, source, 0x00,
        u8(MlPayload::StandbySoft), 0x01, 0x05, 0x02};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

std::vector<uint8_t> TPCSLhandler::SourceConnectStatusTelegram(uint8_t destination, uint8_t source, uint8_t p)
{
    std::vector<uint8_t> t = {destination, 0xC2, 0x01, u8(MlTelegramType::Status), 0x00, source, 0x00, 0x6C, 0x01, 0x08, p};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    return t;
}

std::vector<uint8_t> TPCSLhandler::SourceConnectStatusTelegram(uint8_t destination, uint8_t source, uint8_t p1, uint8_t p4)
{
    std::vector<uint8_t> t = {destination, 0xC2, 0x01, u8(MlTelegramType::Status), 0x00, source, 0x00, 0x6C, 0x02, 0x08, p1, p4};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    return t;
}

uint8_t TPCSLhandler::SourceOfDistributing()
{
    for (auto d : devices)
    {
        if (d->Distributing())
            return d->Source();
    }
    return 0;
}

void TPCSLhandler::ScreenFormat(uint8_t code, uint8_t& format, uint8_t& keep)
{
    keep = u8(FKeepAspectRatio);
    switch (code)
    {
        case 0:
        case 1:
        case 2:
        case 4:
        case 5:
        case 6:
            format = u8(FPictureFormat == 2 ? 4 : 2);
            break;
        case 3:
            format = u8(FPictureFormat == 0 || FPictureFormat == 1 ? 2 : 4);
            break;
        default:
            format = 2;
            break;
    }
}

void TPCSLhandler::TGprocess(const std::vector<uint8_t>& tg)
{
    if (At(tg, 0) == u8(MlNode::All) && At(tg, 3) == u8(MlTelegramType::CommandA) && At(tg, 6) == 0 &&
        At(tg, 7) == u8(MlPayload::StandbyHard) && At(tg, 9) == 1)
        StopAll();
    if (At(tg, 0) == FNode && At(tg, 2) == 1 && At(tg, 3) == u8(MlTelegramType::CommandA) && At(tg, 5) == 0 && At(tg, 6) == 0 &&
        At(tg, 7) == u8(MlPayload::StandbySoft) && At(tg, 8) == 0 && At(tg, 9) == 3 && Administers(At(tg, 4)))
        NotNull(FindDevice(tg[4])).SetDistributingKeepActivator(false);
    if (At(tg, 0) != FNode || At(tg, 3) != u8(MlTelegramType::CommandB) || At(tg, 6) != 0 || At(tg, 7) != 0x6C || At(tg, 9) != 1 ||
        !Administers(At(tg, 4)))
        return;
    const auto source = tg[4];
    auto& device = NotNull(FindDevice(source));
    if (tg[8] < 0x0B)
    {
        const auto was = device.Distributing();
        device.Requester(tg[1]);
        auto timerPlay = false;
        const auto position = At(tg, 12);
        if (device.PositionFromConnect() && position != 0 && position != 0xFF)
        {
            device.SetPosition(position);
            device.PositionStore(position);
            timerPlay = true;
        }
        const auto timer = At(tg, 18) == 0x0C || timerPlay;
        if (timer)
        {
            TraceWriteLine("SL-ACTIVATION TIMER-PLAY");
            device.SetDistributing(true, 2);
        }
        else
        {
            TraceWriteLine("SL-ACTIVATION WE DONT KNOW");
            device.SetDistributing(true, 0);
        }
        if (was && sources->HasReactivateFromML())
        {
            device.SetActivator(timer ? u8(2) : u8(0));
            sources->DoReactivateFromML(&device);
        }
        system->SendMl(SourceConnectStatusTelegram(device.Requester(), source, 1));
        device.SendSourceStatus(0, 0, 1, 1, 0);
        device.SendPriSystemStatus(device.Requester());
        device.SlNavigatorValue(0);
        device.ScreenFormat(0);
        device.WantedSignal(0xFF);
    }
    else
    {
        const auto connectType = At(tg, 20);
        if (connectType == 4)
        {
            uint8_t format = 0;
            uint8_t keep = 0;
            ScreenFormat(At(tg, 17), format, keep);
            uint8_t signal;
            uint8_t mode;
            if (tg[8] >= 0x10)
            {
                signal = TPCgenericDevice::WantedSignalType(registry, At(tg, 25));
                if (device.WantedSignal() == signal)
                {
                    mode = 1;
                    device.WantedSignalChanged(0);
                }
                else
                {
                    device.WantedSignal(signal);
                    mode = 3;
                    device.WantedSignalChanged(1);
                }
            }
            else
            {
                signal = 0xFF;
                mode = 1;
                device.WantedSignal(0xFF);
                device.WantedSignalChanged(0xFF);
            }
            const auto was = device.Distributing();
            device.Requester(tg[1]);
            device.SlNavigatorValue(At(tg, 16));
            device.ScreenFormat(format);
            device.SetDistributingKeepActivator(true);
            if (was && sources->HasReactivateFromML())
                sources->DoReactivateFromML(&device);
            device.SetNavState(At(tg, 16));
            system->SendMl(SourceConnectStatusTelegram(device.Requester(), source, 1, signal));
            device.SendSourceStatus(0, format, keep, mode, device.GetSpeakerMode());
            TraceWriteLine("NU HAR VI SENDT DET AKTELELL TELEGRAM !!!!1");
            device.SendPriSystemStatus(device.Requester());
            const auto position = At(tg, 12);
            if (device.PositionFromConnect() && position != 0 && position != 0xFF)
                device.SetPosition(position);
        }
        if (connectType == 2)
        {
            const uint8_t format = 0; // In this branch the original does not compute ScreenFormat (stack contents).
            TraceWriteLine("RX:SL_CONNECT_COMMAND: SlConnectType=" + std::to_string(connectType) + ",ScreenFormat=" +
                std::to_string(format) + " received");
            TraceWriteLine("THIS IS NOT IMPLEMENTED YET");
        }
    }
}

void TPCSLhandler::IRprocess(const std::vector<uint8_t>& ir)
{
    // C++ port: ir.at() throws std::out_of_range where C# throws IndexOutOfRangeException.
    if ((ir.at(0) & 0x7F) == 0 && ir.at(1) == 0x0F && ir.at(3) == u8(Beo4Key::Standby))
        system->StateStack().Push(TStateRecord{.Component = this, .State = cStateAllStandby});
}

void TPCSLhandler::ActivateInternalState(uint8_t state)
{
    if (IsBusy())
    {
        system->Warning(this, 0x30, "Illegal ActivateInternalState when busy");
        return;
    }
    SetState(state, cSubStateIdle);
    Trigger(cActionBegin, 0, 0, 0);
}

void TPCSLhandler::Shutdown()
{
    system->StateStack().Push(TStateRecord{.Component = this, .State = cStateShutDown});
}

void TPCSLhandler::Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c)
{
    (void)a;
    (void)b;
    (void)c;
    DebugOut("TPCSLhandler.prStateMachineTrigger");
    if (State() == cStateIdle)
        return;
    if (State() != cStateAllStandby && State() != cStateShutDown)
    {
        system->Warning(this, 0x31, "TPCSLhandler.StateMachineTrigger: Illegal State #" + std::to_string(State()));
        return;
    }
    switch (SubState())
    {
        case cSubStateIdle:
            if (action != cActionBegin)
                break;
            if (SourceOfDistributing() != 0)
            {
                SetState(State(), cSubStateKeyTransfer);
                system->FunctionKey().RequestKey(this);
            }
            else
            {
                ResetState();
                system->StateStack().Next();
            }
            break;
        case cSubStateKeyTransfer:
        {
            uint8_t source = 0;
            if (action == cActionKeyGranted)
            {
                TraceWriteLine("PCSLHandler: prStateMachineTrigger(cSubStateKeyTransfer: cActionKeyGranted)");
                source = SourceOfDistributing();
                if (source != 0)
                {
                    TraceWriteLine("PCSLHandler: DistributingSource=" + std::to_string(source));
                    SendStandbyOnClose(NotNull(FindDevice(source)).Requester(), SourceOfDistributing());
                    NotNull(FindDevice(source)).SetDistributingKeepActivator(false);
                }
                system->FunctionKey().ReleaseKey(this);
            }
            ResetState();
            system->StateStack().Next();
            if (action == cActionKeyDenied)
            {
                source = SourceOfDistributing();
                if (source != 0)
                {
                    NotNull(FindDevice(source)).DoStatus();
                    if (OnKeyDenied)
                        OnKeyDenied(FindDevice(source));
                }
            }
            break;
        }
        default:
            break;
    }
}

uint8_t TPCSLhandler::At(const std::vector<uint8_t>& d, size_t i)
{
    return TPCsources::At(d, i);
}

} // namespace mlsrv
