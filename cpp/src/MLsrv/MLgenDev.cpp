// C++ port of MLgenDev.cs.
#include "MLgenDev.h"

#include "MLsrvAdm.h"

#include "MLctrSrc.h"
#include "MLsystem.h"

#include <numeric>

namespace mlsrv {

// ==== TMLgenericDevice ====

// Convert.FromHexString("FF4F00C27F2FF4E4C00E00300000EFC30000000000000000FF1FFE03").
const uint8_t TMLgenericDevice::SourceControlKeys[28] = {0xFF, 0x4F, 0x00, 0xC2, 0x7F, 0x2F, 0xF4, 0xE4, 0xC0, 0x0E, 0x00, 0x30,
    0x00, 0x00, 0xEF, 0xC3, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0x1F, 0xFE, 0x03};

TMLgenericDevice::TMLgenericDevice(TMLcentralSources* owner, TMLsystem* system) : system(system), FOwner(owner)
{
    if (system == nullptr)
        throw ArgumentException("TMLgenericDevice.MLsystem has not been assigned");
    if (owner == nullptr)
        throw ArgumentException("TMLgenericDevice: Owner is not of class TMLcentralSources");
    FSoftStandbyAnswer = true;
    lcsTimer.Interval(10000);
    lcsTimer.Enabled(false);
    lcsTimer.OnTimer([this] { OnLcsTimer(); });
    // C++ port: in the constructor of the base class this calls TMLgenericDevice::Reset, not an override (C#: virtual
    // dispatch to TMLlistenInDevice.Reset, which additionally switches off its timer; same effect, see there).
    Reset(false);
    FInternetSwitch = system->registry.RegReadInt(TMLserverSettings::BeoLinkPC, "InternetSwitch", 1);
}

void TMLgenericDevice::Destroy()
{
    lcsTimer.Enabled(false);
}

void TMLgenericDevice::FriendlyName(const std::string& value)
{
    friendlyName = value;
    Name(value);
}

void TMLgenericDevice::Reset(bool notify)
{
    const auto wasActive = FActive;
    const auto wasBusy = FState != cStateIdle || FSubState != cSubStateIdle;
    const auto changed = wasActive || wasBusy || FStatusActivity != 0 || FStatusPosition != 0 || FStatusMediaPosition != 0 ||
        FType12 != 0 || FListenLink || FListenLocal || FField63 || FField64 || FField65 != 0 || !FStatusText.empty() ||
        FSelectedByIrType2;
    FState = cStateIdle;
    FSubState = cSubStateIdle;
    FActive = false;
    FActivator = 0;
    FListenLink = false;
    FListenLocal = false;
    FStatusActivity = 0;
    FStatusPosition = 0;
    FStatusMediaPosition = 0;
    FType12 = 0;
    FField63 = false;
    FField64 = false;
    FField65 = 0;
    FStatusText.clear();
    lcsTimer.Enabled(false);
    FSelectedByIrType2 = false;
    if (!notify)
        return;
    if (wasActive)
        OnActiveChange(this);
    if (wasBusy)
        DoOnStateChange(this);
    if (changed)
        DoStatusChange();
}

void TMLgenericDevice::SetState(uint8_t state, uint8_t subState)
{
    lcsTimer.Enabled(state == cStateSourceSelect && subState == cSubStateWaitLCSresult);
    TMLServerBaseComponentWithState::SetState(state, subState);
}

void TMLgenericDevice::ActivateInternalState(const TStateRecord& record)
{
    if (IsBusy())
    {
        system->Warning(this, 0x30, "Illegal ActivateInternalState when busy");
        return;
    }
    switch (record.State)
    {
    case cStateSourceSelect:
        FType12 = record.P1;
        FActivator = record.Activator;
        break;
    case cStateListenIn:
        FActivator = record.Activator;
        break;
    case cStateSourceControl:
        sourceControlKey = record.P2;
        break;
    case cStateHardStandby:
        hardStandbyEvent = record.P3;
        hardStandbyLink = record.P4;
        hardStandbyLocal = record.P5;
        break;
    default:
        break;
    }
    SetState(record.State, cSubStateIdle);
    Trigger(cActionBegin, 0, 0, 0);
}

void TMLgenericDevice::Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c)
{
    TMLServerBaseComponentWithState::Trigger(action, a, b, c);
    switch (FState)
    {
    case cStateIdle:
        break;
    case cStateSourceSelect:
        prStateMachineSourceSelect(action);
        break;
    case cStateSourceControl:
        prStateMachineSourceControl(action);
        break;
    case cStateHardStandby:
        prStateMachineHardStandby(action);
        break;
    case cStateSoftStandby:
        prStateMachineSoftStandby();
        break;
    default:
        system->Warning(this, 0x31, "TMLgenericDevice.prStateMachineTrigger: Illegal State #" + std::to_string(FState));
        SetState(cStateIdle, cSubStateIdle);
        system->StateStack().Next();
        break;
    }
}

// ---- Requests to the state stack ----

void TMLgenericDevice::Activate(uint8_t activator)
{
    TraceWriteLine("TMLgenericDevice.Activate(" + ActivatorName(activator) + "). FriendlyName=" + friendlyName);
    if (FActive)
        return;
    auto type12 = FType12;
    if (type12 == 0)
        type12 = static_cast<uint8_t>(FAudio ? 2 : system->LocalTVavailable() ? 1 : 2);
    system->StateStack().Push(TStateRecord{.Component = this, .State = cStateSourceSelect, .Activator = activator, .P1 = type12});
}

void TMLgenericDevice::SourceControl(uint8_t key)
{
    if (FActive)
        system->StateStack().Push(TStateRecord{.Component = this, .State = cStateSourceControl, .P2 = key});
}

void TMLgenericDevice::HardStandby(uint8_t p3, uint8_t p4, uint8_t p5)
{
    if (FActive)
        system->StateStack().Push(TStateRecord{.Component = this, .State = cStateHardStandby, .P3 = p3, .P4 = p4, .P5 = p5});
}

void TMLgenericDevice::SoftStandby()
{
    if (FActive)
        system->StateStack().Push(TStateRecord{.Component = this, .State = cStateSoftStandby});
}

void TMLgenericDevice::Play() { SourceControl(u8(mlsrv::Beo4Key::Play)); }

void TMLgenericDevice::Stop() { SourceControl(u8(mlsrv::Beo4Key::Stop)); }

void TMLgenericDevice::Wind() { SourceControl(u8(mlsrv::Beo4Key::Wind)); }

void TMLgenericDevice::Rewind() { SourceControl(u8(mlsrv::Beo4Key::Rewind)); }

void TMLgenericDevice::StepUp() { SourceControl(0x1E); }

void TMLgenericDevice::StepDown() { SourceControl(0x1F); }

void TMLgenericDevice::SendKey(uint8_t key) { SourceControl(key); }

void TMLgenericDevice::SendNumber(uint8_t n)
{
    auto rest = n;
    if (n >= 100)
        SourceControl(static_cast<uint8_t>(n / 100));
    rest = static_cast<uint8_t>(rest % 100);
    if (n >= 10)
        SourceControl(static_cast<uint8_t>(rest / 10));
    rest = static_cast<uint8_t>(rest % 10);
    FLastDigit = rest;
    SourceControl(rest);
}

uint8_t TMLgenericDevice::GetLinkBits()
{
    return static_cast<uint8_t>((FListenLocal ? 1 : 0) | (FListenLink ? 2 : 0));
}

void TMLgenericDevice::SetType12(uint8_t mode)
{
    if (!(mode == 1 || mode == 2))
    {
        system->CrashDump();
        TMLsystem::FatalError(this, "SetType12: Illegal Type 1/2 Mode");
    }
    FType12 = mode;
    if (!FActive)
        return;
    FActive = false;
    Activate(FActivator);
    FActive = true;
}

void TMLgenericDevice::DoStatusChange()
{
    OnStatusChange(this);
}

// ---- Reception ----

void TMLgenericDevice::TGprocess(const std::vector<uint8_t>& tg)
{
    const auto l = tg.size();
    if (l >= 1 && system->AcceptAddr(tg[0], false, true) && l >= 3)
    {
        if (At(tg, 3) == u8(MlTelegramType::Status) && l >= 7)
        {
            switch (At(tg, 6) << 8 | At(tg, 7))
            {
            case static_cast<int>(MlPayload::LinkConnectStatus):
                prLinkConnectStatus(tg);
                break;
            case static_cast<int>(MlPayload::PriSystemStatus):
                prPriSystemStatus(tg);
                break;
            case static_cast<int>(MlPayload::SourceStatus):
                if (l >= 9 && At(tg, 9) == 4)
                    prSourceStatus(tg);
                break;
            default:
                break;
            }
        }
        else if (At(tg, 3) == u8(MlTelegramType::InfSta) && l >= 7)
        {
            if ((At(tg, 6) << 8 | At(tg, 7)) == static_cast<int>(MlPayload::StatusText))
                prStatusText(tg);
        }
        else if (At(tg, 3) == u8(MlTelegramType::CommandA) && l >= 10 && tg[6] == 0 && tg[7] == u8(MlPayload::StandbySoft) &&
            tg[8] >= 1 && tg[9] == 4 && At(tg, 10) == u8(FSource) && FActive)
        {
            Reset(true);
            OnStandby(this);
        }
    }
    if (At(tg, 0) == u8(MlNode::All) && At(tg, 3) == u8(MlTelegramType::CommandA) && At(tg, 6) == 0 &&
        At(tg, 7) == u8(MlPayload::StandbyHard) && At(tg, 9) == 1 && FActive)
    {
        Reset(true);
        OnStandby(this);
    }
}

void TMLgenericDevice::TGIRprocess(const std::vector<uint8_t>& ir, bool& handled)
{
    TraceWriteLine("TMLgenericDevice.TGIRprocess - toplevel!!!");
    // C++ port: ir.at() throws std::out_of_range for fewer than 4 bytes where C# throws IndexOutOfRangeException.
    if ((ir.at(0) & 0x7F) == FIrByte0 && ir.at(2) == FIrByte2 && ir.at(3) == FBeo4Key)
    {
        FSelectedByIrType2 = false;
        if (!FAudio && (ir.at(1) == 1 || system->SystemConfiguration() == 6))
        {
            SetType12(2);
            if (FRememberIrType2)
                FSelectedByIrType2 = true;
        }
        const auto wasActive = FActive;
        Activate(1);
        if (wasActive)
            OnReselected(this);
        handled = true;
    }
    if (!FActive)
        return;
    if ((ir.at(1) == FIrLink || (!FAudio && (GetLinkBits() & 2) != 0 && ir.at(1) == 1)) && (ir.at(0) & 0x7F) == FIrByte0 &&
        ir.at(2) == FIrByte2 && IsSourceControlKey(ir.at(3)))
    {
        SourceControl(ir.at(3));
        handled = true;
    }
    if (ir.at(3) != u8(mlsrv::Beo4Key::Standby))
        return;
    switch (ir.at(1))
    {
    case 0:
        if (!FAudio)
        {
            HardStandby(1, 1, 1);
            handled = true;
        }
        break;
    case 1:
        if (FAudio || (GetLinkBits() & 2) != 0)
        {
            TraceWriteLine("TMLgenericDevice.TGIRprocess - standby!!!");
            HardStandby(1, 1, 1);
            handled = true;
        }
        break;
    case 0x0F:
        Reset(true);
        OnStandby(this);
        break;
    default:
        break;
    }
}

bool TMLgenericDevice::IsSourceControlKey(uint8_t key)
{
    return key <= 0xDF && ((SourceControlKeys[key >> 3] >> (key & 7)) & 1) != 0;
}

// ---- Telegram builders ----

uint8_t TMLgenericDevice::SenderAddress(bool hardStandby)
{
    switch (system->SystemConfiguration())
    {
    case 1:
        if (hardStandby)
            return u8(MlNode::Vm);
        return system->Node();
    case 2:
        return u8(MlNode::Vm);
    case 4:
    case 5:
    case 6:
    case 8:
        return u8(MlNode::Am);
    default:
        return system->Node();
    }
}

uint8_t TMLgenericDevice::MasterAddress()
{
    return u8(FAudio ? MlNode::Am : MlNode::Vm);
}

// 0x41d8144 (name not confirmed in the original): source selection Z S 01 0B 00 00 00 45 07 01 m Q 00 02 x y 00;
// m = 1/2, x y = 00 01 in mode 1, otherwise 01 00.
void TMLgenericDevice::SendSourceSelect(uint8_t mode)
{
    std::vector<uint8_t> t = {MasterAddress(), SenderAddress(false), 0x01, u8(MlTelegramType::CommandB), 0x00, 0x00, 0x00,
        u8(MlPayload::SourceRequest), 0x07, 0x01, u8(mode == 1 ? 0x01 : 0x02), u8(FSource), 0x00, 0x02, u8(mode == 1 ? 0x00 : 0x01),
        u8(mode == 1 ? 0x01 : 0x00), 0x00};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// 0x41d824c (name not confirmed in the original): control key Z S 01 0A 00 00 00 0D 02 01 Q T.
void TMLgenericDevice::SendSourceControl(uint8_t key)
{
    std::vector<uint8_t> t = {MasterAddress(), SenderAddress(false), 0x01, u8(MlTelegramType::CommandA), 0x00, 0x00, 0x00,
        u8(MlPayload::Beo4Key), 0x02, 0x01, u8(FSource), key};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// 0x41d8324: STANDBY of this node only Z S 01 0A 00 00 00 10 03 03 a b c; with arg, the bytes 14/15/16 remembered on replacement (network source: c = 01) back and set +0x48/+0x49
// afterwards; otherwise with flag the fixed form audio 01 00 02 / video 00 01 03; otherwise a/b from the connections,
// as far as not yet released via SoftStandby (then the lock is cleared), c = 01.
void TMLgenericDevice::SendSoftStandby(uint8_t destination, bool flag, bool arg)
{
    uint8_t a, b, c;
    if (arg)
    {
        a = softStandbyA;
        b = softStandbyB;
        c = softStandbyC;
        if (softStandbySource == u8(MlSource::NMusic) || softStandbySource == u8(MlSource::NRadio))
            c = 0x01;
        audioReleasedBySoftStandby = softStandbyA == 1;
        videoReleasedBySoftStandby = softStandbyB == 1;
    }
    else if (flag)
    {
        if (FAudio)
        {
            a = 1;
            b = 0;
            c = 2;
        }
        else
        {
            a = 0;
            b = 1;
            c = 3;
        }
    }
    else
    {
        if (FListenLink && !audioReleasedBySoftStandby)
            a = 1;
        else
        {
            a = 0;
            audioReleasedBySoftStandby = false;
        }
        if (FListenLocal && !videoReleasedBySoftStandby)
            b = 1;
        else
        {
            b = 0;
            videoReleasedBySoftStandby = false;
        }
        c = 1;
    }
    std::vector<uint8_t> t = {destination, SenderAddress(false), 0x01, u8(MlTelegramType::CommandA), 0x00, 0x00, 0x00,
        u8(MlPayload::StandbySoft), 0x03, 0x03, a, b, c};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// 0x41d84a0: STANDBY releasing the connections Z S 01 0A 00 00 00 11 02 02 a b.
void TMLgenericDevice::SendHardStandby(uint8_t destination, bool link, bool local)
{
    std::vector<uint8_t> t = {destination, SenderAddress(true), 0x01, u8(MlTelegramType::CommandA), 0x00, 0x00, 0x00,
        u8(MlPayload::StandbyHard), 0x02, 0x02, u8(link ? 1 : 0), u8(local ? 1 : 0)};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// ---- State machines ----

void TMLgenericDevice::prStateMachineSourceSelect(uint8_t action)
{
    TraceWriteLine("TMLgenericDevice.prStateMachineSourceSelect");
    switch (FSubState)
    {
    case cSubStateIdle:
        if (action == cActionBegin)
        {
            SetState(cStateSourceSelect, cSubStateKeyTransfer);
            system->FunctionKey().RequestKey(this);
        }
        break;
    case cSubStateKeyTransfer:
        if (action == cActionKeyGranted)
        {
            TraceWriteLine("TMLgenericDevice.prStateMachineSourceSelect: cSubStateKeyTransfer: cActionKeyGranted");
            SetState(cStateSourceSelect, cSubStateMasterExist);
            switch (system->SystemConfiguration())
            {
            case 1:
            case 2:
            case 3:
                if (FAudio)
                    NotNull(system->MasterExist().QueryAM()).Query(this);
                else
                    NotNull(system->MasterExist().QueryVM()).Query(this);
                break;
            case 4:
            case 5:
            case 6:
            case 8:
                SetState(cStateSourceSelect, cSubStateMasterExist);
                NotNull(system->MasterExist().QueryVM()).Query(this);
                break;
            default:
                AMexist(true);
                break;
            }
        }
        else if (action == cActionKeyDenied)
        {
            SetState(cStateIdle, cSubStateIdle);
            system->StateStack().Next();
            DoStatusChange();
        }
        break;
    case cSubStateMasterExist:
        if (action == cActionMasterExist)
        {
            SetState(cStateSourceSelect, cSubStateWaitLCSresult);
            if (system->ForceType2connections())
                FType12 = 2;
            SendSourceSelect(FType12);
        }
        else if (action == cActionMasterNoExist)
        {
            system->Warning(this, 6, "Master does not exist");
            system->FunctionKey().ReleaseKey(this);
            SetState(cStateIdle, cSubStateIdle);
            system->StateStack().Next();
        }
        break;
    case cSubStateWaitLCSresult:
        system->FunctionKey().ReleaseKey(this);
        switch (action)
        {
        case cActionLCSSuccess:
        case cActionLCSFail:
            SetState(cStateIdle, cSubStateIdle);
            system->StateStack().Next();
            break;
        case cActionLCSLocked:
            // Who sends trigger 0x0A was not found in the original (0x41d75fb); rebuilt as read.
            SetState(cStateIdle, cSubStateIdle);
            FOwner->ListenIn().ListenIn(FActivator);
            break;
        case cActionRecordLock:
            Reset(true);
            system->StateStack().Next();
            OnSelectRejected(this, FRejectCode);
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
}

// 0x41d7340 ("prStateMachineSourceControl"): key, telegram, release key. In substate 1 every trigger ends the
// sequence; if the key is refused, the status afterwards.
void TMLgenericDevice::prStateMachineSourceControl(uint8_t action)
{
    TraceWriteLine("TMLgenericDevice.prStateMachineSourceControl");
    switch (FSubState)
    {
    case cSubStateIdle:
        if (action == cActionBegin)
        {
            SetState(cStateSourceControl, cSubStateKeyTransfer);
            system->FunctionKey().RequestKey(this);
        }
        break;
    case cSubStateKeyTransfer:
        if (action == cActionKeyGranted)
        {
            TraceWriteLine("TMLgenericDevice.prStateMachineSourceControl: cSubStateKeyTransfer: cActionKeyGranted");
            SendSourceControl(sourceControlKey);
            system->FunctionKey().ReleaseKey(this);
        }
        SetState(cStateIdle, cSubStateIdle);
        system->StateStack().Next();
        if (action == cActionKeyDenied)
            DoStatusChange();
        break;
    default:
        break;
    }
}

// 0x41d7708 ("prStateMachineHardStandby"): master query before the key; then release the requested connections
// (p4 link, p5 local). If a connection remains, the device keeps running (event +0xb0 on change).
void TMLgenericDevice::prStateMachineHardStandby(uint8_t action)
{
    TraceWriteLine("TMLgenericDevice.prStateMachineHardStandby");
    switch (FSubState)
    {
    case cSubStateIdle:
        if (action == cActionBegin)
        {
            SetState(cStateHardStandby, cSubStateMasterExist);
            if (FAudio)
                NotNull(system->MasterExist().QueryAM()).Query(this);
            else
                NotNull(system->MasterExist().QueryVM()).Query(this);
        }
        break;
    case cSubStateMasterExist:
        if (action == cActionMasterExist)
        {
            SetState(cStateHardStandby, cSubStateKeyTransfer);
            system->FunctionKey().RequestKey(this);
        }
        else if (action == cActionMasterNoExist)
        {
            system->Warning(this, 0x0F, "Master to send Standby to does not exist");
            Reset(true);
            system->StateStack().Next();
        }
        break;
    case cSubStateKeyTransfer:
        if (action == cActionKeyGranted)
        {
            TraceWriteLine("TMLgenericDevice.prStateMachineHardStandby: cSubStateKeyTransfer: cActionKeyGranted");
            const bool oldLink = FListenLink, oldLocal = FListenLocal;
            const auto link = FListenLink && hardStandbyLink != 0;
            const auto local = FListenLocal && hardStandbyLocal != 0;
            SendHardStandby(MasterAddress(), link, local);
            system->FunctionKey().ReleaseKey(this);
            if (FListenLink && hardStandbyLink != 0)
                FListenLink = false;
            if (FListenLocal && hardStandbyLocal != 0)
                FListenLocal = false;
            if (!FListenLink && !FListenLocal)
                Reset(true);
            else
            {
                if (oldLink != FListenLink || oldLocal != FListenLocal)
                {
                    OnConnectionChange(this);
                    DoStatusChange();
                }
                SetState(cStateIdle, cSubStateIdle);
            }
            if (!FActive && hardStandbyEvent != 0)
                OnStandby(this);
            system->StateStack().Next();
        }
        else if (action == cActionKeyDenied)
        {
            SetState(cStateIdle, cSubStateIdle);
            system->StateStack().Next();
            DoStatusChange();
            OnHardStandbyFail(this);
        }
        break;
    default:
        break;
    }
}

// 0x41d79d4 (name not confirmed in the original): on every trigger, i.e. immediately at start: send without key and
// master query, reset.
void TMLgenericDevice::prStateMachineSoftStandby()
{
    SendSoftStandby(MasterAddress(), false, false);
    Reset(true);
    system->StateStack().Next();
}

// 0x41d7a0c: no answer to the source selection; device not running, no status.
void TMLgenericDevice::OnLcsTimer()
{
    lcsTimer.Enabled(false);
    system->Warning(this, 0x11, "Missing LINK_CONNECT_STATUS response");
    if (system->FunctionKey().LocalKeyOwner() == this)
        system->FunctionKey().ReleaseKey(this);
    ResetState();
    system->StateStack().Next();
}

// ---- Evaluations (names not confirmed in the original) ----

// 0x41d8588: LINK_CONNECT_STATUS. State (byte 9) 5 = connected, 7 = replaced, 9 = rejected.
void TMLgenericDevice::prLinkConnectStatus(const std::vector<uint8_t>& tg)
{
    if (!system->AcceptAddr(tg[0], false, false))
        return;
    const auto l = tg.size();
    switch (At(tg, 9))
    {
    case u8(LinkConnectState::Connected):
    {
        if (!((FState == cStateSourceSelect && FSubState == cSubStateWaitLCSresult) || FOwner->MasterReplaced()))
            return;
        if (At(tg, 11) != u8(FSource))
            return;
        FOwner->MasterReplaced(false);
        const auto becomesActive = !FActive;
        const auto connection = At(tg, 10);
        if (connection == 1)
        {
            FField64 = true;
            FListenLocal = true;
        }
        else if (connection == 2)
        {
            FListenLink = true;
            if (becomesActive)
                FField64 = false;
        }
        if (connection == 1 || connection == 2)
            FField65 = l >= 24 ? At(tg, 24) : 0;
        FActive = true;
        if (FActivator == 0)
            FActivator = FOwner->GetActivator();
        OnMuteByMaster(this, false);
        OnActiveChange(this);
        DoStatusChange();
        Trigger(cActionLCSSuccess, 0, 0, 0);
        break;
    }
    case u8(LinkConnectState::Replaced):
        if (At(tg, 11) != u8(FSource) || !FActive)
            return;
        OnReplaced(this, true);
        OnMuteByMaster(this, true);
        if (FSoftStandbyAnswer)
        {
            softStandbyC = At(tg, 16);
            softStandbyA = At(tg, 14);
            softStandbyB = At(tg, 15);
            softStandbySource = At(tg, 22);
            SendSoftStandby(tg[1], true, true);
            if (softStandbySource == u8(MlSource::NMusic) || softStandbySource == u8(MlSource::NRadio))
            {
                FLastNetSource = softStandbySource;
                if (FInternetSwitch == 1)
                    OnNetSourceReplaced(this, softStandbySource);
                else
                    OnMuteByMaster(this, false);
            }
        }
        if (!(FListenLink && FListenLocal))
            Reset(true);
        break;
    case u8(LinkConnectState::Rejected):
        if (At(tg, 11) != u8(FSource))
        {
            Trigger(cActionLCSFail, 0, 0, 0);
            return;
        }
        switch (At(tg, 14) << 8 | At(tg, 15))
        {
        case 0x10:
        case 0x17:
        case 0x20:
            Trigger(cActionLCSFail, 0, 0, 0);
            break;
        case 0x30:
        case 0x40:
        case 0x50:
        case 0x60:
            FRejectCode = At(tg, 16);
            Trigger(cActionRecordLock, 0, 0, 0);
            break;
        default:
            break;
        }
        break;
    default:
        break;
    }
}

// 0x41d88e0: PRI_SYSTEM_STATUS of the own running source. The original assembles the text from byte 20 (PCnt − 11
// characters) and discards it; here it is omitted.
void TMLgenericDevice::prPriSystemStatus(const std::vector<uint8_t>& tg)
{
    const auto l = tg.size();
    if (!system->AcceptAddr(tg[0], false, false) || l < 11 || At(tg, 11) != u8(FSource) || !FActive)
        return;
    if (l >= 12)
        FStatusPosition = At(tg, 12);
    if (l >= 13)
        FStatusActivity = At(tg, 13);
    FStatusMediaPosition = l >= 17 ? static_cast<uint16_t>(At(tg, 17) | At(tg, 18) << 8) : static_cast<uint16_t>(0xFFFF);
    OnSystemStatus(this);
    DoStatusChange();
}

// 0x41d8a34: SOURCE_STATUS (0x87) subkind 4 of the own source, without checking whether the device is running.
void TMLgenericDevice::prSourceStatus(const std::vector<uint8_t>& tg)
{
    const auto l = tg.size();
    if (!system->AcceptAddr(tg[0], false, true) || l < 10 || At(tg, 10) != u8(FSource))
        return;
    if (l >= 17)
        FStatusMediaPosition = static_cast<uint16_t>(At(tg, 17) | At(tg, 18) << 8);
    if (l >= 19)
        FStatusPosition = At(tg, 19);
    if (l >= 21)
        FStatusActivity = At(tg, 21);
    if (l >= 22)
    {
        switch (At(tg, 22))
        {
        case 1:
            FField64 = false;
            break;
        case 2:
        case 3:
            FField64 = true;
            break;
        default:
            break;
        }
    }
    if (l >= 25)
    {
        switch (At(tg, 25))
        {
        case 1:
            FField63 = false;
            break;
        case 2:
        case 3:
        case 4:
            FField63 = true;
            break;
        default:
            break;
        }
    }
    DoStatusChange();
}

// 0x41d8b14: type 0x2C, payload 0x0006: text of the own source (source in byte 5).
void TMLgenericDevice::prStatusText(const std::vector<uint8_t>& tg)
{
    const auto b11 = At(tg, 11), b10 = At(tg, 10);
    if (!system->AcceptAddr(tg[0], false, true) || At(tg, 5) != u8(FSource) || At(tg, 8) < 5 || !(b11 == 1 || b11 == 2) ||
        !(b10 == 1 || b10 == 2 || b10 == 3))
        return;
    // C++ port: each byte is a char (Latin-1) as in C#; the text is kept as UTF-8.
    std::u16string chars(static_cast<size_t>(At(tg, 8) - 5), u'\0');
    for (size_t i = 0; i < chars.size(); i++)
        chars[i] = static_cast<char16_t>(At(tg, 15 + i));
    FStatusText = Utf8(chars);
    DoStatusChange();
}

uint8_t TMLgenericDevice::At(const std::vector<uint8_t>& tg, size_t i)
{
    return i < tg.size() ? tg[i] : 0;
}

std::string TMLgenericDevice::ActivatorName(uint8_t activator)
{
    return activator < std::size(ActivatorNames) ? ActivatorNames[activator] : "";
}

// ==== TMLlistenInDevice ====

TMLlistenInDevice::TMLlistenInDevice(TMLcentralSources* owner, TMLsystem* system) : TMLgenericDevice(owner, system)
{
    activeSourceTimer.Interval(3000);
    activeSourceTimer.Enabled(false);
    FSource = static_cast<MlSource>(0xFF);
    FIrLink = 0xFF;
    FBeo4Key = 0xFF;
    FIrByte0 = 0xFF;
    FIrByte2 = 0xFF;
    FriendlyName("ListenIn");
    FAudio = true;
    FAcceptsNumber = true;
    FRememberIrType2 = false;
    activeSourceTimer.OnTimer([this] { OnActiveSourceTimer(); });
}

void TMLlistenInDevice::Destroy()
{
    activeSourceTimer.Enabled(false);
    TMLgenericDevice::Destroy();
}

void TMLlistenInDevice::Reset(bool notify)
{
    activeSourceTimer.Enabled(false);
    TMLgenericDevice::Reset(notify);
}

void TMLlistenInDevice::SetState(uint8_t state, uint8_t subState)
{
    activeSourceTimer.Enabled(state == cStateListenIn && subState == cSubStateActiveSourceLogQuery);
    TMLgenericDevice::SetState(state, subState);
}

void TMLlistenInDevice::TGprocess(const std::vector<uint8_t>& tg)
{
    TMLgenericDevice::TGprocess(tg);
    const auto l = tg.size();
    if (l < 1 || !system->AcceptAddr(tg[0], false, false) || l < 3 || At(tg, 3) != u8(MlTelegramType::Status) || l < 7 ||
        (tg[6] << 8 | tg[7]) != static_cast<int>(MlPayload::ActiveSourceLog) || l < 9)
        return;
    switch (At(tg, 9))
    {
    case 4:
        Trigger(cActionActiveSourceLogReady, tg[1], 0, 0);
        break;
    case 6:
        if (tg[8] >= 2)
            Trigger(cActionActiveSourceLogReady, tg[1], At(tg, 11), 0);
        break;
    default:
        break;
    }
}

void TMLlistenInDevice::ListenIn(uint8_t activator)
{
    system->StateStack().Push(TStateRecord{.Component = this, .State = cStateListenIn, .Activator = activator});
}

void TMLlistenInDevice::Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t)
{
    switch (FState)
    {
    case cStateIdle:
        break;
    case cStateSourceSelect:
        prStateMachineSourceSelect(action);
        break;
    case cStateListenIn:
        prStateMachineListenIn(action, a, b);
        break;
    default:
        system->Warning(this, 0x31, "TMLlistenInDevice.prStateMachineTrigger: Illegal State #" + std::to_string(FState));
        SetState(cStateIdle, cSubStateIdle);
        system->StateStack().Next();
        break;
    }
}

std::vector<uint8_t> TMLlistenInDevice::ActiveSourceTelegram(uint8_t destination, uint8_t sender)
{
    std::vector<uint8_t> t = {destination, sender, 0x01, u8(MlTelegramType::CommandB), 0x00, 0x00, 0x00,
        u8(MlPayload::ActiveSourceLog), 0x00, 0x02};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    t.push_back(0x00);
    t.push_back(0x00);
    return t;
}

// 0x41d8f04.
void TMLlistenInDevice::OnActiveSourceTimer()
{
    activeSourceTimer.Enabled(false);
    Trigger(cActionActiveSourceLogFail, 0, 0, 0);
}

// VMT +0xa8, 0x41d8f64 (name not confirmed in the original): find master (AM, with conf 3/7 also VM), ask LinkLog,
// otherwise ask ActiveSource (attempt 1/2/3 in +0xdc); take over the found source and select it with Activate.
void TMLlistenInDevice::prStateMachineListenIn(uint8_t action, uint8_t node, uint8_t source)
{
    const auto conf = system->SystemConfiguration();
    switch (FSubState)
    {
    case cSubStateIdle:
        if (action == cActionBegin)
        {
            attempt = 1;
            FSource = static_cast<MlSource>(0xFF);
            SetState(cStateListenIn, cSubStateMasterExist);
            NotNull(system->MasterExist().QueryAM()).Query(this);
        }
        break;
    case cSubStateMasterExist:
        if (action == cActionMasterExist)
        {
            switch (attempt)
            {
            case 1:
                SetState(cStateListenIn, cSubStateLinkLogQuery);
                NotNull(system->AudioLinkLog().Query()).RequestLinkLog(this, node);
                break;
            case 2:
                SetState(cStateListenIn, cSubStateActiveSourceLogQuery);
                system->SendMl(ActiveSourceTelegram(node, SenderAddress(false)));
                break;
            case 3:
                if (node == u8(MlNode::Am))
                {
                    FSource = MlSource::ATuner1;
                    FAudio = true;
                }
                else
                {
                    FSource = MlSource::VTuner1;
                    FAudio = false;
                }
                FActive = false;
                FType12 = 2;
                Activate(FActivator);
                Reset(false);
                system->StateStack().Next();
                break;
            default:
                break;
            }
        }
        else if (action == cActionMasterNoExist && (attempt == 1 || attempt == 2 || attempt == 3))
        {
            if (node == u8(MlNode::Am))
            {
                if (conf == 3 || conf == 7)
                {
                    SetState(cStateListenIn, cSubStateMasterExist);
                    NotNull(system->MasterExist().QueryVM()).Query(this);
                }
                else
                {
                    system->Warning(this, 0x14, "AM does not exist");
                    Reset(true);
                    system->StateStack().Next();
                }
            }
            else if (attempt == 3)
            {
                system->Warning(this, 0x14, "Neither AM nor VM exists");
                Reset(true);
                system->StateStack().Next();
            }
            else
            {
                attempt++;
                SetState(cStateListenIn, cSubStateMasterExist);
                NotNull(system->MasterExist().QueryAM()).Query(this);
            }
        }
        break;
    case cSubStateLinkLogQuery:
        if (action == cActionLinkLogReady)
        {
            if (source == 0)
                NextMaster(node, 2, conf);
            else
                Found(source, false);
        }
        else if (action == cActionLinkLogFail)
        {
            system->Warning(this, 0x12, "ListenIn LinkLog request failed");
            SetState(cStateIdle, cSubStateIdle);
            system->StateStack().Next();
        }
        break;
    case cSubStateActiveSourceLogQuery:
        if (action == cActionActiveSourceLogReady)
        {
            if (source == 0)
                NextMaster(node, 3, conf);
            else
                Found(source, true);
        }
        else if (action == cActionActiveSourceLogFail)
        {
            system->Warning(this, 0x13, "ListenIn ActiveSourceLoig request failed");
            SetState(cStateIdle, cSubStateIdle);
            system->StateStack().Next();
        }
        break;
    default:
        break;
    }
}

// No source reported: from the audio master with conf 3–8 on to the video master, otherwise next attempt at the AM.
void TMLlistenInDevice::NextMaster(uint8_t node, int nextAttempt, uint8_t conf)
{
    if (node == u8(MlNode::Am) && conf >= 3 && conf <= 8)
    {
        SetState(FState, cSubStateMasterExist);
        NotNull(system->MasterExist().QueryVM()).Query(this);
        return;
    }
    attempt = nextAttempt;
    SetState(FState, cSubStateMasterExist);
    NotNull(system->MasterExist().QueryAM()).Query(this);
}

// Source found: take over (audio if > 0x6E), Type12 2 (after LinkLog only for video), select, reset.
void TMLlistenInDevice::Found(uint8_t source, bool alwaysType2)
{
    FSource = static_cast<MlSource>(source);
    FAudio = source > 0x6E;
    FActive = false;
    if (alwaysType2 || !FAudio)
        FType12 = 2;
    Activate(FActivator);
    Reset(false);
    system->StateStack().Next();
}

} // namespace mlsrv
