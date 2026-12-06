// C++ port of MLctrSrc.cs.
#include "MLctrSrc.h"

#include "MLsystem.h"

#include <algorithm>

namespace mlsrv {

TMLcentralSources::TMLcentralSources(uint8_t internetSwitch, TMLsystem* system) : system(system)
{
    if (system == nullptr)
        throw ArgumentException("TMLcentralSources.MLsystem has not been assigned");
    FInternetSwitch = internetSwitch;
    FRadio = Add(std::make_unique<TMLradioDevice>(this, system));
    FCd = Add(std::make_unique<TMLcdDevice>(this, system));
    FAtape = Add(std::make_unique<TMLatapeDevice>(this, system));
    FAaux = Add(std::make_unique<TMLaauxDevice>(this, system));
    FNradio = Add(std::make_unique<TMLnradioDevice>(this, system));
    FNmusic = Add(std::make_unique<TMLnmusicDevice>(this, system));
    const auto conf = system->SystemConfiguration();
    if (conf == 1 || (conf >= 3 && conf <= 8))
    {
        FTv = Add(std::make_unique<TMLtvDevice>(this, system));
        FVtape = Add(std::make_unique<TMLvtapeDevice>(this, system));
        FVtape2 = Add(std::make_unique<TMLvtape2Device>(this, system));
        FVaux = Add(std::make_unique<TMLvauxDevice>(this, system));
        FSat = Add(std::make_unique<TMLsatDevice>(this, system));
        FDvd = Add(std::make_unique<TMLdvdDevice>(this, system));
        FDoorCamera = Add(std::make_unique<TMLdoorCameraDevice>(this, system));
    }
    FListenIn = std::make_unique<TMLlistenInDevice>(this, system);
    for (auto device : devices)
    {
        device->OnActiveChange += [this](TObject* sender) { DeviceActiveChange(sender); };
        device->OnMuteByMaster += [this](TObject* sender, bool value) { DeviceMuteByMaster(sender, value); };
        device->OnReplaced += [this](TObject* sender, bool value) { DeviceReplaced(sender, value); };
        device->OnStateChange += [this](TObject* sender) { DeviceStateChange(sender); };
        device->OnStandby += [this](TObject* sender) { DeviceStandby(sender); };
        device->OnReselected += [this](TObject* sender) { DeviceReselected(sender); };
        device->OnHardStandbyFail += [this](TObject* sender) { DeviceHardStandbyFail(sender); };
        device->OnConnectionChange += [this](TObject* sender) { DeviceConnectionChange(sender); };
        device->OnSelectRejected += [this](TObject* sender, uint8_t code) { DeviceSelectRejected(sender, code); };
        device->OnNetSourceReplaced += [this](TObject* sender, uint8_t source) { DeviceNetSourceReplaced(sender, source); };
        device->OnSystemStatus += [this](TObject* sender) { DeviceSystemStatus(sender); };
    }
    FListenIn->OnStateChange += [this](TObject* sender) { DeviceStateChange(sender); };
}

void TMLcentralSources::Destroy()
{
    FListenIn->Destroy();
    FRadio->Destroy();
    FCd->Destroy();
    FAtape->Destroy();
    if (FTv)
        FTv->Destroy();
    if (FVtape)
        FVtape->Destroy();
    if (FVtape2)
        FVtape2->Destroy();
    if (FVaux)
        FVaux->Destroy();
    if (FSat)
        FSat->Destroy();
    FNradio->Destroy();
    FNmusic->Destroy();
    if (FDvd)
        FDvd->Destroy();
    FAaux->Destroy();
    if (FDoorCamera)
        FDoorCamera->Destroy();
    devices.clear();
}

TMLcentralSources::~TMLcentralSources() = default;

void TMLcentralSources::ResetState()
{
    if (auto device = GetBusyDevice())
        device->ResetState();
}

bool TMLcentralSources::IsBusy()
{
    if (FListenIn->IsBusy())
        return true;
    for (auto device : devices)
    {
        if (device->IsBusy())
            return true;
    }
    return false;
}

void TMLcentralSources::ActivateParentState(const TStateRecord& record)
{
    if (auto device = dynamic_cast<TMLgenericDevice*>(record.Component))
        device->ActivateInternalState(record);
}

TMLgenericDevice* TMLcentralSources::FindByName(const std::string& name)
{
    for (auto device : devices)
    {
        if (device->FriendlyName() == name)
            return device;
    }
    return nullptr;
}

TMLgenericDevice* TMLcentralSources::FindBySource(uint8_t source)
{
    for (auto device : devices)
    {
        if (u8(device->Source()) == source)
            return device;
    }
    return nullptr;
}

void TMLcentralSources::TGprocess(const std::vector<uint8_t>& tg)
{
    const auto l = tg.size();
    if (l >= 21 && system->AcceptAddr(tg[0], false, true) && tg[3] == u8(MlTelegramType::Status) && tg[6] == 0 &&
        tg[7] == u8(MlPayload::LinkConnectStatus) && tg[9] == u8(LinkConnectState::Connected) && tg[10] == 1 &&
        (tg[11] == u8(MlSource::VTuner1) || tg[11] == u8(MlSource::VTape1) || tg[11] == u8(MlSource::VSat1) ||
            tg[11] == u8(MlSource::VCd1)) &&
        tg[15] == 1 && tg[16] == 2)
    {
        // The original reads byte 22 past the end when L = 21/22; here 0.
        FVideoLinkStatus = static_cast<uint16_t>(tg[21] << 8 | (l > 22 ? tg[22] : 0));
        OnVideoLinkStatus(this, FVideoLinkStatus);
    }
    if (l >= 10 && system->AcceptAddr(tg[0], false, false) && tg[3] == u8(MlTelegramType::CommandA) && tg[6] == 0 &&
        tg[7] == u8(MlPayload::IrSimulLow) && tg[8] >= 5 && tg[9] == 2)
    {
        // The original reads byte 13/14 without a length check; here 0 past the end.
        const std::vector<uint8_t> ir{tg[10], l > 11 ? tg[11] : u8(0), l > 13 ? tg[13] : u8(0), l > 14 ? tg[14] : u8(0)};
        auto handled = false;
        IRprocess(ir, handled);
    }
    if ((l >= 22 || (!FOriginalCompatibility && l >= 10 && GetActiveSource() != 0)) && system->AcceptAddr(tg[0], false, false) &&
        tg[3] == u8(MlTelegramType::Status) && tg[6] == 0 && tg[7] == u8(MlPayload::LinkConnectStatus) &&
        tg[9] == u8(LinkConnectState::Replaced))
        FMasterReplaced = true;
    FListenIn->TGprocess(tg);
    const auto snapshot = devices;
    for (auto device : snapshot)
        device->TGprocess(tg);
}

void TMLcentralSources::IRprocess(const std::vector<uint8_t>& ir, bool& handled)
{
    const auto snapshot = devices;
    for (auto device : snapshot)
        device->TGIRprocess(ir, handled);
}

void TMLcentralSources::BoxReset()
{
    AllHardStandby();
}

void TMLcentralSources::AllHardStandby()
{
    const auto snapshot = devices;
    for (auto device : snapshot)
        device->HardStandby(1, 1, 1);
}

void TMLcentralSources::ResetAll()
{
    const auto snapshot = devices;
    for (auto device : snapshot)
        device->Reset(true);
    OnStandby(this);
}

uint8_t TMLcentralSources::GetActiveSource()
{
    for (auto device : devices)
    {
        if (device->Active())
            return u8(device->Source());
    }
    return 0;
}

uint8_t TMLcentralSources::GetActivator()
{
    uint8_t activator = 0;
    for (size_t i = 0; i < devices.size() && activator == 0; i++)
    {
        const auto device = devices[i];
        if (!device->Active())
            continue;
        activator = device->Activator();
        if (activator == 0 && FListenIn->Active() && device->Source() == FListenIn->Source())
            activator = FListenIn->Activator();
    }
    return activator;
}

TMLgenericDevice* TMLcentralSources::GetBusyDevice()
{
    if (FListenIn->State() != cStateIdle)
        return FListenIn.get();
    for (auto device : devices)
    {
        if (device->State() != cStateIdle)
            return device;
    }
    return nullptr;
}

uint8_t TMLcentralSources::GetBusyState()
{
    const auto device = GetBusyDevice();
    return device != nullptr ? device->State() : 0;
}

uint8_t TMLcentralSources::GetLinkBits()
{
    int bits = 0;
    for (auto device : devices)
        bits |= device->GetLinkBits();
    return static_cast<uint8_t>(bits);
}

void TMLcentralSources::DeviceMuteByMaster(TObject* sender, bool value)
{
    OnMuteByMaster(sender, value);
}

void TMLcentralSources::DeviceReplaced(TObject* sender, bool value)
{
    OnReplaced(sender, value);
}

void TMLcentralSources::DeviceStateChange(TObject* sender)
{
    DoOnStateChange(sender);
}

void TMLcentralSources::DeviceStandby(TObject* sender)
{
    OnStandby(sender);
}

void TMLcentralSources::DeviceReselected(TObject* sender)
{
    OnReselected(sender);
}

void TMLcentralSources::DeviceHardStandbyFail(TObject* sender)
{
    OnHardStandbyFail(sender);
}

void TMLcentralSources::DeviceConnectionChange(TObject* sender)
{
    OnConnectionChange(sender);
}

void TMLcentralSources::DeviceSelectRejected(TObject* sender, uint8_t code)
{
    OnSelectRejected(sender, code);
}

void TMLcentralSources::DeviceNetSourceReplaced(TObject* sender, uint8_t source)
{
    OnNetSourceReplaced(sender, source);
}

void TMLcentralSources::DeviceSystemStatus(TObject* sender)
{
    OnSystemStatus(sender);
}

void TMLcentralSources::DeviceActiveChange(TObject* sender)
{
    auto device = dynamic_cast<TMLgenericDevice*>(sender);
    if (device == nullptr)
        throw InvalidOperationException("Specified cast is not valid."); // C#: InvalidCastException
    if (device->Active() && !keepOthers)
    {
        const auto snapshot = devices;
        for (auto other : snapshot)
        {
            if (other->Source() != device->Source() && other->Active())
                other->SoftStandby();
        }
    }
    OnActiveChange(device);
    OnActiveSourceChange(device, GetActiveSource());
}

} // namespace mlsrv
