// C++ port of MLsystem.cs.
#include "MLsystem.h"

#include "MLsrvAdm.h"

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <numeric>

namespace mlsrv {

namespace {

// C++ port of DateTime.Now: local time of day and milliseconds.
void LocalNow(std::tm& local, int& milliseconds)
{
    const auto now = std::chrono::system_clock::now();
    const auto time = std::chrono::system_clock::to_time_t(now);
    milliseconds = static_cast<int>(
        std::chrono::duration_cast<std::chrono::milliseconds>(now.time_since_epoch()).count() % 1000);
#if defined(_WIN32)
    localtime_s(&local, &time);
#else
    localtime_r(&time, &local);
#endif
}

// Days since 1970-01-01 of a proleptic Gregorian date (H. Hinnant, days_from_civil).
int64_t DaysFromCivil(int64_t y, unsigned m, unsigned d)
{
    y -= m <= 2;
    const int64_t era = (y >= 0 ? y : y - 399) / 400;
    const auto yoe = static_cast<unsigned>(y - era * 400);
    const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
    const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
    return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

// C++ port of (ulong)((DateTime.Now.Ticks - FileTimeEpochTicks) / 10000 * 10000): local time as FILETIME (100 ns since
// 1601-01-01), millisecond resolution.
uint64_t LocalFileTime(const std::tm& local, int milliseconds)
{
    const auto days = DaysFromCivil(local.tm_year + 1900, static_cast<unsigned>(local.tm_mon + 1), static_cast<unsigned>(local.tm_mday));
    const auto seconds = days * 86400 + local.tm_hour * 3600 + local.tm_min * 60 + local.tm_sec + 11644473600LL;
    return static_cast<uint64_t>(seconds * 1000 + milliseconds) * 10000;
}

} // namespace

// ==== TMLsystem ====

TMLsystem::TMLsystem(bool standbyDebug, THWpostOffice* postOffice, TMLserverStateStack* stateStack, int systemConfiguration,
    bool disablePCNavigator, bool fKeyBox, TMLserverSettings& registry)
    : registry(registry), FPostOffice(postOffice), FStateStack(stateStack)
{
    if (postOffice == nullptr)
        throw ArgumentException("TMLsystem.PostOffice has not been assigned");
    if (stateStack == nullptr)
        throw ArgumentException("TMLsystem.StateStack has not been assigned");
    if (systemConfiguration < 1 || systemConfiguration > 8)
        throw ArgumentException("TMLsystem.SystemConfiguration is illegal");
    FSystemConfiguration = static_cast<uint8_t>(systemConfiguration);
    FDisablePCNavigator = disablePCNavigator;
    if (!postOffice->UseUSB())
        fKeyBox = false;
    FMasterExist = std::unique_ptr<TMasterExist>(new TMasterExist(this));
    FAudioLinkLog = std::unique_ptr<TAudioLinkLog>(new TAudioLinkLog(this));
    FFunctionKey = std::unique_ptr<TFunctionKey>(new TFunctionKey(this, fKeyBox));
    FStandby = std::unique_ptr<TStandby>(new TStandby(standbyDebug, this));
    if (FSystemConfiguration == 1 || FSystemConfiguration == 4 || FSystemConfiguration == 5 || FSystemConfiguration == 6 ||
        FSystemConfiguration == 8)
        FAutoClock = std::unique_ptr<TAutoClock>(new TAutoClock(this));
}

void TMLsystem::Destroy()
{
    FFunctionKey->Destroy();
    FAudioLinkLog->Destroy();
    FMasterExist->Destroy();
    if (FAutoClock)
        FAutoClock->Destroy();
    FStandby->Destroy();
}

TMLsystem::~TMLsystem() = default;

void TMLsystem::TGprocess(const std::vector<uint8_t>& tg)
{
    FFunctionKey->TGprocess(tg);
    FAudioLinkLog->TGprocess(tg);
    FMasterExist->TGprocess(tg);
    if (FAutoClock)
        FAutoClock->TGprocess(tg);
}

void TMLsystem::IRprocess(const std::vector<uint8_t>& ir)
{
    FStandby->IRprocess(ir);
}

bool TMLsystem::AcceptAddr(uint8_t adr, bool allowAll, bool allowAllSourceUsers)
{
    if (allowAll && adr == u8(MlNode::All))
        return true;
    if (allowAllSourceUsers && adr == u8(MlNode::AllSourceUsers))
        return true;
    switch (FSystemConfiguration)
    {
    case 1:
        return adr == u8(MlNode::Vm) || adr == u8(MlNode::Am);
    case 2:
        return adr == u8(MlNode::Vm);
    case 3:
    case 7:
        return adr == Node();
    case 4:
    case 5:
    case 6:
    case 8:
        return adr == u8(MlNode::Am);
    default:
        return false;
    }
}

void TMLsystem::SendIRsimul(uint8_t destination, uint8_t source, uint8_t code, uint8_t x, bool flag)
{
    std::vector<uint8_t> t = {destination, source, 0x01, u8(MlTelegramType::CommandA), 0x00, u8(MlSource::VPc1), 0x00,
        u8(MlPayload::IrSimulLow), 0x05, 0x02, u8(flag ? 0x80 : 0x00), code, 0xFF, 0xFF, x};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    SendMl(t);
}

void TMLsystem::Warning(TObject* sender, int code, const std::string& text)
{
    FPostOffice->Warning(sender, code, text);
}

void TMLsystem::CrashDump()
{
    OnCrashDump(this);
}

bool TMLsystem::IsConf1or6WithoutOptionsProgramming()
{
    return (FSystemConfiguration == 1 || FSystemConfiguration == 6) && FPostOffice->OptionsProgramming() == 0;
}

void TMLsystem::FatalError(TObject* obj, const std::string& text)
{
    TraceWriteLine("A FATAL ERROR OCCURED in " + ClassName(obj) + ": " + text);
}

void TMLsystem::Box(UsbObject obj, std::initializer_list<uint8_t> data)
{
    Send(TBLActiveTG{UsbService::Wr, obj, std::vector<uint8_t>(data)});
}

void TMLsystem::SendMl(const std::vector<uint8_t>& telegram)
{
    Send(TBLActiveTG{UsbService::Wr, UsbObject::Ml, telegram});
}

void TMLsystem::Send(const TBLActiveTG& telegram)
{
    FPostOffice->Transmit(telegram.Service, telegram.Object, telegram.Data);
}

// ==== TMasterExist ====

TMasterExist::TMasterExist(TMLsystem* system) : system(system)
{
    FUserMasterExistQuery = std::unique_ptr<TUserMasterExistQuery>(new TUserMasterExistQuery(system));
    switch (system->SystemConfiguration())
    {
    case 1:
        FServe = std::unique_ptr<TMasterExistServe>(new TMasterExistServe(system));
        break;
    case 2:
        FQueryAM = std::unique_ptr<TMasterExistQuery>(new TMasterExistQuery(system, u8(MlNode::Am)));
        FServe = std::unique_ptr<TMasterExistServe>(new TMasterExistServe(system));
        if (system->registry.RegReadInt(TMLserverSettings::BeoLinkPC, "InternetSwitch", 1) == 1)
            FSL = std::unique_ptr<TMasterExistSL>(new TMasterExistSL(system));
        break;
    case 3:
    case 7:
        FQueryAM = std::unique_ptr<TMasterExistQuery>(new TMasterExistQuery(system, u8(MlNode::Am)));
        FQueryVM = std::unique_ptr<TMasterExistQuery>(new TMasterExistQuery(system, u8(MlNode::Vm)));
        if (system->registry.RegReadInt(TMLserverSettings::BeoLinkPC, "InternetSwitch", 1) == 1)
            FSL = std::unique_ptr<TMasterExistSL>(new TMasterExistSL(system));
        break;
    case 4:
    case 5:
    case 6:
    case 8:
        FQueryVM = std::unique_ptr<TMasterExistQuery>(new TMasterExistQuery(system, u8(MlNode::Vm)));
        FServe = std::unique_ptr<TMasterExistServe>(new TMasterExistServe(system));
        if (system->registry.RegReadInt(TMLserverSettings::BeoLinkPC, "InternetSwitch", 1) == 1 && !system->DisablePCNavigator())
            FSL = std::unique_ptr<TMasterExistSL>(new TMasterExistSL(system));
        break;
    default:
        break;
    }
    timer.Interval(2000);
    timer.Enabled(false);
    timer.OnTimer([this] { OnTimer(); });
}

void TMasterExist::Destroy()
{
    FUserMasterExistQuery->Destroy();
    if (FQueryAM)
        FQueryAM->Destroy();
    if (FQueryVM)
        FQueryVM->Destroy();
    if (FServe)
        FServe->Destroy();
    timer.Enabled(false);
    if (FSL)
        FSL->Destroy();
}

TMasterExist::~TMasterExist() = default;

void TMasterExist::DoPCscreenExist(TObject* sender, uint8_t value)
{
    OnPCscreenExist(sender, value);
}

void TMasterExist::TGprocess(const std::vector<uint8_t>& tg)
{
    TraceWriteLine("TMasterExist.TGprocess");
    if (FQueryAM)
        FQueryAM->TGprocess(tg);
    if (FQueryVM)
        FQueryVM->TGprocess(tg);
    FUserMasterExistQuery->TGprocess(tg);
    if (FServe)
        FServe->TGprocess(tg);
    if (FSL)
        FSL->TGprocess(tg);
}

void TMasterExist::SendProductInfo()
{
    TraceWriteLine("Her sendes PRODUCT_INFO_COMMAND-telegram");
    std::vector<uint8_t> t = {u8(MlNode::Vm), system->Node(), 0x01, u8(MlTelegramType::CommandB), 0x00, 0x00, 0x00,
        u8(MlPayload::MasterPresent), 0x01, 0x17, 0x01};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
    timer.Enabled(true);
}

// 0x41d2528.
void TMasterExist::OnTimer()
{
    timer.Enabled(false);
    OnPCscreenExist(this, 0xFF);
    TraceWriteLine("OnPcScreenExist - TIMEOUT");
}

// ==== TUserMasterExistQuery ====

TUserMasterExistQuery::TUserMasterExistQuery(TMLsystem* system)
{
    queryAM = std::unique_ptr<TMasterExistQuery>(new TMasterExistQuery(system, u8(MlNode::Am)));
    queryVM = std::unique_ptr<TMasterExistQuery>(new TMasterExistQuery(system, u8(MlNode::Vm)));
}

void TUserMasterExistQuery::Destroy()
{
    queryAM->Destroy();
    queryVM->Destroy();
    records.clear();
}

TUserMasterExistQuery::~TUserMasterExistQuery() = default;

void TUserMasterExistQuery::AMexist(bool exists)
{
    Result(u8(MlNode::Am), exists);
}

void TUserMasterExistQuery::VMexist(bool exists)
{
    Result(u8(MlNode::Vm), exists);
}

void TUserMasterExistQuery::Result(uint8_t address, bool exists)
{
    for (size_t i = 0; i < records.size();)
    {
        const auto record = records[i];
        if (record.second != address)
        {
            i++;
            continue;
        }
        OnResult(this, address, exists, record.first);
        records.erase(records.begin() + static_cast<std::ptrdiff_t>(i));
    }
}

void TUserMasterExistQuery::TGprocess(const std::vector<uint8_t>& tg)
{
    queryAM->TGprocess(tg);
    queryVM->TGprocess(tg);
}

void TUserMasterExistQuery::Query(uint8_t address, TObject* requester)
{
    records.emplace_back(requester, address);
    if (address == u8(MlNode::Am))
        queryAM->Query(this);
    else
        queryVM->Query(this);
}

// ==== TMasterExistQuery ====

TMasterExistQuery::TMasterExistQuery(TMLsystem* system, uint8_t destination) : system(system), FDestination(destination)
{
    timer.Interval(1000);
    timer.Enabled(false);
    timer.OnTimer([this] { OnTimer(); });
}

void TMasterExistQuery::Destroy()
{
    timer.Enabled(false);
    requesters.clear();
}

void TMasterExistQuery::TGprocess(const std::vector<uint8_t>& tg)
{
    if (tg.size() < 10)
        return;
    if (!(system->AcceptAddr(tg[0], false, false) || tg[0] == system->Node()))
        return;
    if (tg[1] != FDestination || tg[3] != u8(MlTelegramType::Status) || tg[6] != 0 || tg[7] != u8(MlPayload::MasterPresent) ||
        tg[9] != 0x04)
        return;
    timer.Enabled(false);
    AnswerAll(true);
}

void TMasterExistQuery::Query(TMLServerBaseComponent* requester)
{
    timer.Enabled(false);
    requesters.push_back(requester);
    SendQuery();
    timer.Enabled(true);
}

// 0x41d2648 (name not confirmed in the original): query; sender for SystemConfiguration 1, 3, 7 the own node, for 2
// 0xC0, otherwise 0xC1; bytes 10 and 11 according to SystemConfiguration.
void TMasterExistQuery::SendQuery()
{
    const int systemConfiguration = system->SystemConfiguration();
    uint8_t sender;
    switch (systemConfiguration)
    {
    case 2: sender = u8(MlNode::Vm); break;
    case 4: case 5: case 6: case 8: sender = u8(MlNode::Am); break;
    default: sender = system->Node(); break;
    }
    uint8_t tt;
    switch (systemConfiguration)
    {
    case 1: tt = 0x03; break;
    case 2: tt = 0x02; break;
    case 4: case 5: case 6: tt = 0x01; break;
    default: tt = 0x0A; break;
    }
    const uint8_t nn = systemConfiguration == 5 ? 0x02 : 0x01;
    std::vector<uint8_t> t = {FDestination, sender, 0x01, u8(MlTelegramType::CommandB), 0x00, 0x00, 0x00,
        u8(MlPayload::MasterPresent), 0x03, 0x04, tt, nn, 0x00};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// 0x41d2880.
void TMasterExistQuery::OnTimer()
{
    timer.Enabled(false);
    AnswerAll(false);
}

// As in the original: report to the front one, then remove it, until the list is empty.
void TMasterExistQuery::AnswerAll(bool exists)
{
    while (!requesters.empty())
    {
        if (FDestination == u8(MlNode::Vm))
            requesters[0]->VMexist(exists);
        else
            requesters[0]->AMexist(exists);
        requesters.erase(requesters.begin());
    }
}

// ==== TMasterExistServe ====

void TMasterExistServe::Destroy()
{
}

void TMasterExistServe::TGprocess(const std::vector<uint8_t>& tg)
{
    if (tg.size() < 10)
        return;
    if (!(tg[0] == u8(MlNode::Vm) || tg[0] == u8(MlNode::Am)) || tg[3] != u8(MlTelegramType::CommandB) || tg[6] != 0 ||
        tg[7] != u8(MlPayload::MasterPresent) || tg[8] < 3 || tg[9] != 0x04)
        return;
    switch (system->SystemConfiguration())
    {
    case 1:
        SendAnswer(tg[1], tg[0]);
        break;
    case 2:
        if (tg[0] == u8(MlNode::Vm))
            SendAnswer(tg[1], u8(MlNode::Vm));
        break;
    case 4:
    case 5:
    case 6:
    case 8:
        if (tg[0] == u8(MlNode::Am))
            SendAnswer(tg[1], u8(MlNode::Am));
        break;
    default:
        break;
    }
}

// 0x41d29bc (name not confirmed in the original): response as AM 01 01 (01 for Conf 4/5/6/8), otherwise 02 01 01.
void TMasterExistServe::SendAnswer(uint8_t destination, uint8_t sender)
{
    uint8_t x = 0x02, y = 0x01, z = 0x01;
    if (sender == u8(MlNode::Am))
    {
        x = 0x01;
        const int systemConfiguration = system->SystemConfiguration();
        z = (systemConfiguration == 4 || systemConfiguration == 5 || systemConfiguration == 6 || systemConfiguration == 8) ? 0x01 : 0x00;
    }
    std::vector<uint8_t> t = {destination, sender, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00,
        u8(MlPayload::MasterPresent), 0x03, 0x04, x, y, z, 0x00};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// ==== TMasterExistSL ====

void TMasterExistSL::Destroy()
{
}

void TMasterExistSL::TGprocess(const std::vector<uint8_t>& tg)
{
    if (tg.size() >= 11 && tg[0] == C2 && (tg[1] == u8(MlNode::Vm) || tg[1] == u8(MlNode::Am)) && tg[2] == 0x01 &&
        (tg[3] == u8(MlTelegramType::CommandB) || tg[3] == u8(MlTelegramType::CommandA)) && tg[4] == 0 && tg[5] == 0 &&
        tg[6] == 0 && tg[7] == 0x96)
    {
        if (tg[9] == 0x01 && tg[10] == 0x01)
            system->SendMl(Answer96aTelegram(tg[1], C2));
        if (tg[9] == 0x04 && tg[10] == 0x10)
            system->SendMl(Answer96bTelegram(tg[1], C2));
    }

    if (tg.size() >= 13 && tg[1] == u8(MlNode::Vm) && tg[2] == 0x01 && tg[3] == u8(MlTelegramType::Status) && tg[4] == 0 &&
        tg[5] == 0 && tg[6] == 0 && tg[7] == u8(MlPayload::MasterPresent) && tg[9] == 0x17 && tg[10] == 0x01 && tg[11] == 0x01 &&
        tg[12] == 0x80)
    {
        system->MasterExist().ProductInfoTimer().Enabled(false);
        system->MasterExist().DoPCscreenExist(this, 1);
        TraceWriteLine("FMLsystem.MasterExist.OnPcScreenExist - TRUE");
    }
}

std::vector<uint8_t> TMasterExistSL::Answer96aTelegram(uint8_t destination, uint8_t sender)
{
    std::vector<uint8_t> t = {destination, sender, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00, 0x96, 0x03,
        0x02, 0x01, 0x07, 0xFE};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    return t;
}

std::vector<uint8_t> TMasterExistSL::Answer96bTelegram(uint8_t destination, uint8_t sender)
{
    std::vector<uint8_t> t = {destination, sender, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00, 0x96, 0x06,
        0x04, 0x11, 0x35, 0x00, 0x00, 0x00, 0x10};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    return t;
}

// ==== TFunctionKey ====

TFunctionKey::TFunctionKey(TMLsystem* system, bool box) : system(system), FBox(box)
{
    if (box)
    {
        responseTimer.Interval(7000);
        responseTimer.Enabled(false);
        responseTimer.OnTimer([this] { OnResponseTimer(); });
    }
    else
    {
        responseTimer.Interval(500);
        responseTimer.Enabled(false);
        responseTimer.OnTimer([this] { OnResponseTimer(); });
        retryTimer = std::make_unique<TTimer>();
        retryTimer->Interval(300);
        retryTimer->Enabled(false);
        retryTimer->OnTimer([this] { OnRetryTimer(); });
    }
}

void TFunctionKey::Destroy()
{
    if (retryTimer)
        retryTimer->Enabled(false);
    responseTimer.Enabled(false);
    applicants.clear();
}

TFunctionKey::~TFunctionKey() = default;

int TFunctionKey::Timeout()
{
    return system->PostOffice().UseUSB() ? responseTimer.Interval() : 5000;
}

void TFunctionKey::Timeout(int value)
{
    if (system->PostOffice().UseUSB())
        responseTimer.Interval(value);
}

void TFunctionKey::TGprocess(const std::vector<uint8_t>& tg)
{
    if (FBox || tg.size() < 10)
        return;
    if (tg[0] == system->Node() && tg[3] == u8(MlTelegramType::Status) && tg[6] == 0 && tg[7] == 0x5C && tg[9] == 0x02)
    {
        FKeyAtPC = true;
        responseTimer.Enabled(false);
        SendLockCmd(tg[1], u8(MlTelegramType::CommandA), 0x04);
        if (FLocalKeyOwner == nullptr)
        {
            if (!applicants.empty())
            {
                FLocalKeyOwner = applicants[0];
                applicants.erase(applicants.begin());
                FLocalKeyOwner->KeyGranted();
            }
        }
        else
            system->Warning(this, 5, "Unexpected LOCK_MANAGER_STATUS(KEY_TRANSFER)");
        DoOnChange();
    }
    if (FKeyAtPC && (tg[0] == u8(MlNode::All) || tg[0] == system->Node()) && tg[3] == u8(MlTelegramType::CommandB) && tg[6] == 0 &&
        tg[7] == 0x5C && tg[9] == 0x01)
    {
        if (FLocalKeyOwner == nullptr)
        {
            FKeyAtPC = false;
            SendLockStatus(tg[1], true);
            DoOnChange();
        }
        else
            SendLockStatus(tg[1], false);
    }
}

void TFunctionKey::RequestKey(TMLServerBaseComponent* applicant)
{
    if (applicant == nullptr)
    {
        system->CrashDump();
        TMLsystem::FatalError(this, "RequestKey: Illegal Applicant");
        return;
    }
    if (applicant == FLocalKeyOwner)
    {
        system->Warning(this, 4, "Unexpected local Key Request");
        return;
    }
    const auto contains = [this](TMLServerBaseComponent* a) {
        return std::find(applicants.begin(), applicants.end(), a) != applicants.end();
    };
    if (FKeyAtPC)
    {
        if (FLocalKeyOwner == nullptr)
        {
            FLocalKeyOwner = applicant;
            applicant->KeyGranted();
        }
        else if (!contains(applicant))
            applicants.push_back(applicant);
        return;
    }
    if (!contains(applicant))
        applicants.push_back(applicant);
    if (responseTimer.Enabled() || (retryTimer && retryTimer->Enabled()))
        return;
    if (FBox)
    {
        if (noSendCount == 0)
            system->Send(TBLActiveTG{UsbService::Rd, UsbObject::Key, {}});
        else
        {
            noSendCount--;
            DoOnChange();
        }
        responseTimer.Enabled(true);
    }
    else
    {
        SendLockCmd(u8(MlNode::All), u8(MlTelegramType::CommandB), 0x01);
        responseTimer.Enabled(true);
        responseTimer.Tag(1);
    }
}

void TFunctionKey::ReleaseKey(TMLServerBaseComponent* applicant)
{
    TraceWriteLine("TFunctionKey.ReleaseKey(" + (applicant == nullptr ? std::string("nil") : applicant->Name()) + ")");
    if (applicant == nullptr || applicant != FLocalKeyOwner)
    {
        TraceWriteLine("Calling CrashDump");
        system->CrashDump();
        TMLsystem::FatalError(this, "ReleaseKey: Illegal Applicant (ClassName = " + ClassName(applicant) + ")");
    }
    if (!applicants.empty())
    {
        TraceWriteLine("Applicants > 0");
        FLocalKeyOwner = applicants[0];
        TraceWriteLine("Popped off \"" + FLocalKeyOwner->Name() + "\"");
        applicants.erase(applicants.begin());
        TraceWriteLine("Calling KeyGranted on " + FLocalKeyOwner->Name());
        FLocalKeyOwner->KeyGranted();
    }
    else
    {
        TraceWriteLine("Applicants = 0");
        FLocalKeyOwner = nullptr;
        if (FBox)
        {
            TraceWriteLine("Release Key back to USB device");
            system->Box(UsbObject::Key, {0x01});
            FKeyAtPC = false;
            DoOnChange();
        }
    }
}

void TFunctionKey::KeyResponse(TObject* sender, bool granted)
{
    TraceWriteLine("TFunctionKey.KeyResponse(KeyGranted=" + std::to_string(granted ? 1 : 0) + ")");
    responseTimer.Enabled(false);
    auto changed = granted != FKeyAtPC;
    FKeyAtPC = granted;
    if (granted)
    {
        if (FLocalKeyOwner == nullptr)
        {
            TraceWriteLine("TFunctionKey.KeyResponse: No local keyowner (as expected)");
            if (!applicants.empty())
            {
                TraceWriteLine("TFunctionKey.KeyResponse: " + std::to_string(applicants.size()) + " applicants waiting for key");
                FLocalKeyOwner = applicants[0];
                applicants.erase(applicants.begin());
                TraceWriteLine("TFunctionKey.KeyResponse: LocalKeyOwner.Name=" + FLocalKeyOwner->Name());
                TraceWriteLine("TFunctionKey.KeyResponse: Calling KeyGranted");
                FLocalKeyOwner->KeyGranted();
                changed = true;
            }
        }
        else
        {
            TraceWriteLine("TFunctionKey.KeyResponse: Local keyowner already existed!");
            system->Warning(this, 0, "Unexpected Key granted.");
        }
    }
    else
    {
        system->Warning(sender, 2, "Key denied");
        if (FLocalKeyOwner == nullptr)
        {
            if (!applicants.empty())
            {
                applicants[0]->KeyDenied();
                applicants.erase(applicants.begin());
                changed = true;
            }
        }
        else
            system->Warning(this, 1, "Unexpected Key denied.");
    }
    TraceWriteLine("TFunctionKey.KeyResponse: Calling DoOnStatusChange");
    if (changed)
        DoOnChange();
}

// 0x41d3428.
void TFunctionKey::OnResponseTimer()
{
    responseTimer.Enabled(false);
    if (FBox)
    {
        system->Warning(this, 3, "Timeout on Function Key Request");
        KeyResponse(this, false);
        return;
    }
    if (responseTimer.Tag() <= 5)
    {
        SendLockCmd(u8(MlNode::All), u8(MlTelegramType::CommandA), 0x05);
        NotNull(retryTimer.get()).Enabled(true);
        return;
    }
    system->Warning(this, 3, "We will steal Function Key after having retried for > 5 times");
    FKeyAtPC = true;
    DoOnChange();
    if (FLocalKeyOwner == nullptr && !applicants.empty())
    {
        FLocalKeyOwner = applicants[0];
        applicants.erase(applicants.begin());
        FLocalKeyOwner->KeyGranted();
    }
}

// 0x41d3534.
void TFunctionKey::OnRetryTimer()
{
    NotNull(retryTimer.get()).Enabled(false);
    SendLockCmd(u8(MlNode::All), u8(MlTelegramType::CommandB), 0x01);
    responseTimer.Tag(responseTimer.Tag() + 1);
    responseTimer.Enabled(true);
}

// 0x41d3560.
void TFunctionKey::SendLockCmd(uint8_t destination, uint8_t type, uint8_t sub)
{
    std::vector<uint8_t> t = {destination, system->Node(), 0x01, type, 0x00, 0x00, 0x00, 0x5C, 0x01, sub, 0x01};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// 0x41d35d4.
void TFunctionKey::SendLockStatus(uint8_t destination, bool granted)
{
    std::vector<uint8_t> t = {destination, system->Node(), 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00,
        0x5C, 0x01, u8(granted ? 0x02 : 0x03), 0x01};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// 0x41d364c.
void TFunctionKey::DoOnChange()
{
    OnChange(this);
}

// ==== TAudioLinkLog ====

TAudioLinkLog::TAudioLinkLog(TMLsystem* system)
{
    const auto conf = system->SystemConfiguration();
    if (conf != 1)
        FQuery = std::unique_ptr<TAudioLinkLogQuery>(new TAudioLinkLogQuery(system));
    if (conf == 1 || conf == 2 || conf == 4 || conf == 5 || conf == 6 || conf == 8)
        FServe = std::unique_ptr<TAudioLinkLogServe>(new TAudioLinkLogServe(system));
}

void TAudioLinkLog::Destroy()
{
    if (FQuery)
        FQuery->Destroy();
    if (FServe)
        FServe->Destroy();
}

TAudioLinkLog::~TAudioLinkLog() = default;

void TAudioLinkLog::TGprocess(const std::vector<uint8_t>& tg)
{
    if (FQuery)
        FQuery->TGprocess(tg);
    if (FServe)
        FServe->TGprocess(tg);
}

// ==== TAudioLinkLogQuery ====

TAudioLinkLogQuery::TAudioLinkLogQuery(TMLsystem* system) : system(system)
{
    timer.Interval(2000);
    timer.Enabled(false);
    timer.OnTimer([this] { OnTimer(); });
}

void TAudioLinkLogQuery::Destroy()
{
    timer.Enabled(false);
    requesters.clear();
}

void TAudioLinkLogQuery::TGprocess(const std::vector<uint8_t>& tg)
{
    if (tg.size() < 10 || !system->AcceptAddr(tg[0], false, false) || !(tg[1] == u8(MlNode::Vm) || tg[1] == u8(MlNode::Am)) ||
        tg[3] != u8(MlTelegramType::Status) || tg[6] != 0 || tg[7] != u8(MlPayload::AudioLinkLog))
        return;
    if (tg[9] == 0x04)
    {
        FSource = 0;
        FRecordLock = false;
        timer.Enabled(false);
        AnswerAll(tg[1]);
        return;
    }
    if (!(tg[9] == 0x05 || tg[9] == 0x06))
        return;
    timer.Enabled(false);
    if (tg[8] >= 2 && tg.size() >= 12 && tg[10] == 0x02 && tg[11] == 0x01)
    {
        if (tg[8] >= 3 && tg.size() >= 13)
            FRecordLock = tg[12] == 0x01;
        if (tg[8] >= 4 && tg.size() >= 14)
            FSource = tg[13];
    }
    if (tg[9] == 0x06)
        AnswerAll(tg[1]);
    else
        timer.Enabled(true);
}

void TAudioLinkLogQuery::RequestLinkLog(TMLServerBaseComponent* requester, uint8_t destination)
{
    if (requester == nullptr)
    {
        system->CrashDump();
        TMLsystem::FatalError(this, "RequestLinkLog: Illegal Requester");
        return;
    }
    if (std::find(requesters.begin(), requesters.end(), requester) == requesters.end())
        requesters.push_back(requester);
    if (timer.Enabled())
        return;
    FDestination = destination;
    FSource = 0;
    FRecordLock = false;
    system->SendMl(QueryTelegram(destination, system->Node(), system->SystemConfiguration()));
    timer.Enabled(true);
}

std::vector<uint8_t> TAudioLinkLogQuery::QueryTelegram(uint8_t destination, uint8_t node, int systemConfiguration)
{
    uint8_t sender;
    switch (systemConfiguration)
    {
    case 2: sender = u8(MlNode::Vm); break;
    case 4: case 5: case 6: case 8: sender = u8(MlNode::Am); break;
    default: sender = node; break;
    }
    std::vector<uint8_t> t = {destination, sender, 0x01, u8(MlTelegramType::CommandB), 0x00, 0x00, 0x00,
        u8(MlPayload::AudioLinkLog), 0x00, 0x01};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    return t;
}

// 0x41d3eb4.
void TAudioLinkLogQuery::OnTimer()
{
    timer.Enabled(false);
    while (!requesters.empty())
    {
        requesters[0]->LinkLogFail();
        requesters.erase(requesters.begin());
    }
}

void TAudioLinkLogQuery::AnswerAll(uint8_t sender)
{
    while (!requesters.empty())
    {
        requesters[0]->LinkLogReady(sender, FSource, u8(FRecordLock ? 1 : 0));
        requesters.erase(requesters.begin());
    }
}

// ==== TAudioLinkLogServe ====

void TAudioLinkLogServe::Destroy()
{
    listeners.clear();
}

void TAudioLinkLogServe::TGprocess(const std::vector<uint8_t>& tg)
{
    if (tg.size() < 10 || !system->AcceptAddr(tg[0], false, false) || tg[3] != u8(MlTelegramType::CommandB) || tg[6] != 0 ||
        tg[7] != u8(MlPayload::AudioLinkLog) || tg[9] != 0x01)
        return;
    switch (system->SystemConfiguration())
    {
    case 1:
        SendStatus(tg[1], tg[0]);
        break;
    case 2:
        if (tg[0] == u8(MlNode::Vm))
            SendStatus(tg[1], u8(MlNode::Vm));
        break;
    case 4:
    case 5:
    case 6:
    case 8:
        if (tg[0] == u8(MlNode::Am))
            SendStatus(tg[1], u8(MlNode::Am));
        break;
    default:
        break;
    }
}

void TAudioLinkLogServe::Activate(uint8_t source, bool recordLock, const std::vector<int>* newListeners)
{
    if (newListeners == nullptr)
    {
        system->CrashDump();
        TMLsystem::FatalError(this, "Activate: Listeners is nil");
        return;
    }
    FSource = source;
    FRecordLock = recordLock;
    listeners.clear();
    listeners.insert(listeners.end(), newListeners->begin(), newListeners->end());
    FActive = true;
    FSuspended = false;
    DoOnChange();
}

void TAudioLinkLogServe::Deactivate(uint8_t destination, uint8_t sender)
{
    if (destination != 0)
        SendDisconnect(destination, sender);
    FActive = false;
    listeners.clear();
    FSource = 0;
    FRecordLock = false;
    FSuspended = false;
    DoOnChange();
}

void TAudioLinkLogServe::Unsuspend(uint8_t source)
{
    if (!FActive)
        TMLsystem::FatalError(this, "Unsuspend: LinkLog is not Active");
    if (!FSuspended)
        TMLsystem::FatalError(this, "Unsuspend: LinkLog is not suspended");
    FSuspended = false;
    FSource = source;
    DoOnChange();
}

void TAudioLinkLogServe::AddListener(int address)
{
    if (!FActive)
        TMLsystem::FatalError(this, "AddListener: LinkLog is not Active");
    if (std::find(listeners.begin(), listeners.end(), address) != listeners.end())
        return;
    listeners.push_back(address);
    DoOnChange();
}

void TAudioLinkLogServe::RemoveListener(int address)
{
    if (!FActive)
        TMLsystem::FatalError(this, "RemoveListener: LinkLog is not Active");
    const auto it = std::find(listeners.begin(), listeners.end(), address);
    if (it == listeners.end())
        TMLsystem::FatalError(this, "RemoveListener: Listener #" + std::to_string(address) + " is not a member");
    else
        listeners.erase(it);
    if (listeners.empty())
    {
        FSource = 0;
        FRecordLock = false;
        FActive = false;
        FSuspended = false;
    }
    DoOnChange();
}

void TAudioLinkLogServe::SetSource(uint8_t value)
{
    if (!FActive)
        TMLsystem::FatalError(this, "SetSource: LinkLog is not Active");
    if (value == FSource)
        return;
    FSource = value;
    DoOnChange();
}

void TAudioLinkLogServe::SetRecordLock(bool value)
{
    if (!FActive)
        TMLsystem::FatalError(this, "SetRecordLock: LinkLog is not Active");
    if (value == FRecordLock)
        return;
    FRecordLock = value;
    DoOnChange();
}

// 0x41d4468 (name not confirmed in the original): LinkLog status, without source empty, otherwise with RecordLock and source.
void TAudioLinkLogServe::SendStatus(uint8_t destination, uint8_t sender)
{
    std::vector<uint8_t> t = FSource == 0
        ? std::vector<uint8_t>{destination, sender, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00,
              u8(MlPayload::AudioLinkLog), 0x00, 0x04}
        : std::vector<uint8_t>{destination, sender, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00,
              u8(MlPayload::AudioLinkLog), 0x04, 0x06, 0x02, 0x01, u8(FRecordLock ? 1 : 0), FSource};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// 0x41d45fc: sign off listeners (payload 0x1C).
void TAudioLinkLogServe::SendDisconnect(uint8_t destination, uint8_t sender)
{
    std::vector<uint8_t> tg{destination, sender, 0x01, u8(MlTelegramType::CommandA), 0x00, 0x00, 0x00, 0x1C,
        u8(listeners.size() + 1), 0x01, 0x01};
    for (const auto l : listeners)
        tg.push_back(u8(l));
    tg.push_back(u8(std::accumulate(tg.begin(), tg.end(), 0)));
    tg.push_back(0x00);
    system->SendMl(tg);
}

// 0x41d4040.
void TAudioLinkLogServe::DoOnChange()
{
    OnChange(this);
}

// ==== TStandby ====

TStandby::TStandby(bool debug, TMLsystem* system) : system(system)
{
    SetDebug(debug);
    system->StateStack().Register(this);
}

void TStandby::Destroy()
{
}

void TStandby::AllStandby()
{
    system->StateStack().Push(TStateRecord{.Component = this, .State = cStateAllStandby});
}

void TStandby::IRprocess(const std::vector<uint8_t>& ir)
{
    if (ir.size() >= 4 && (ir[0] & 7) < 2 && ir[1] == 0x0F && ir[3] == u8(Beo4Key::Standby))
        AllStandby();
}

void TStandby::ActivateParentState(const TStateRecord& record)
{
    if (record.Component != this)
        return;
    if (IsBusy())
    {
        system->CrashDump();
        TMLsystem::FatalError(this, "ActivateParentState: Not in idle state");
    }
    SetState(record.State, cSubStateIdle);
    Trigger(cActionBegin, 0, 0, 0);
}

void TStandby::Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c)
{
    TMLServerBaseComponentWithState::Trigger(action, a, b, c);
    if (FState == cStateIdle)
        return;
    if (FState != cStateAllStandby)
    {
        system->Warning(this, 0x31, "TStandby.prStateMachineTrigger: Illegal State \"" + std::to_string(FState));
        return;
    }
    const int conf = system->SystemConfiguration();
    const auto confAm = conf == 4 || conf == 5 || conf == 6 || conf == 8;
    switch (FSubState)
    {
    case cSubStateIdle:
        if (action == cActionBegin)
        {
            SetState(cStateAllStandby, cSubStateMasterExist);
            if (conf == 1)
                AMexist(true);
            else if (confAm)
                NotNull(system->MasterExist().QueryVM()).Query(this);
            else
                NotNull(system->MasterExist().QueryAM()).Query(this);
        }
        break;
    case cSubStateMasterExist:
        if (action == cActionMasterExist)
        {
            SetState(cStateAllStandby, cSubStateKeyTransfer);
            system->FunctionKey().RequestKey(this);
        }
        else if (action == cActionMasterNoExist)
        {
            if (confAm && a == u8(MlNode::Vm))
                AMexist(true); // PC itself is audio master: continue without video master
            else if ((conf == 3 || conf == 7) && a == u8(MlNode::Am))
            {
                SetState(cStateAllStandby, cSubStateMasterExist);
                NotNull(system->MasterExist().QueryVM()).Query(this);
            }
            else
            {
                system->Warning(this, 0x0E, "Standby failed (Master doesn't exist)");
                ResetState();
                system->StateStack().Next();
            }
        }
        break;
    case cSubStateKeyTransfer:
        if (action == cActionKeyGranted)
        {
            system->SendMl(Telegram(Sender(conf, system->Node())));
            system->FunctionKey().ReleaseKey(this);
        }
        ResetState();
        system->StateStack().Next();
        OnResult(this, action == cActionKeyGranted);
        break;
    default:
        break;
    }
}

uint8_t TStandby::Sender(int conf, uint8_t node)
{
    switch (conf)
    {
    case 1:
    case 2:
        return u8(MlNode::Vm);
    case 4:
    case 5:
    case 6:
    case 8:
        return u8(MlNode::Am);
    default:
        return node;
    }
}

std::vector<uint8_t> TStandby::Telegram(uint8_t sender)
{
    std::vector<uint8_t> t = {u8(MlNode::All), sender, 0x01, u8(MlTelegramType::CommandA), 0x00, 0x00, 0x00,
        u8(MlPayload::StandbyHard), 0x00, 0x01};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    return t;
}

// ==== TAutoClock ====

TAutoClock::TAutoClock(TMLsystem* system) : system(system)
{
    timer.Interval(10000);
    timer.Enabled(true);
    timer.OnTimer([this] { OnTimer(); });
}

void TAutoClock::Destroy()
{
    timer.Enabled(false);
}

void TAutoClock::SetEnabled(bool value)
{
    if (value == timer.Enabled())
        return;
    timer.Enabled(value);
    if (value)
        SendClock(u8(MlNode::All), u8(MlNode::Am));
}

void TAutoClock::TGprocess(const std::vector<uint8_t>& tg)
{
    if (tg.size() > 0x14 && tg[3] == u8(MlTelegramType::Status) && tg[6] == 0 && tg[7] == 0x40 && tg[9] == 0x0B)
    {
        const auto value = tg[0x14];
        if (value > highestForeignPriority)
            highestForeignPriority = value;
        if (value > priority)
            SetEnabled(false);
    }
    if (tg.size() >= 10 && system->AcceptAddr(tg[0], true, false) && tg[3] == u8(MlTelegramType::CommandB) && tg[6] == 0 &&
        tg[7] == 0x40 && tg[9] == 0x10)
        SendClock(tg[1], tg[0]);
}

void TAutoClock::RequestClock()
{
    SendClockRequest(u8(MlNode::Vm));
}

// 0x41d4d78: send and remember the time (local time). Values as BCD; year as in the code as BCD(year div 10)
// truncated to one byte (2026 → 0x42).
void TAutoClock::SendClock(uint8_t destination, uint8_t sender)
{
    std::tm now{};
    int ms = 0;
    LocalNow(now, ms);
    RememberTime(LocalFileTime(now, ms));
    char text[32];
    std::strftime(text, sizeof text, "%d.%m.%Y %H:%M:%S", &now);
    TraceWriteLine(std::string("Dato:::::") + text);
    std::vector<uint8_t> t = {destination, sender, 0x01, u8(MlTelegramType::Status), 0x00, 0x00, 0x00, 0x40, 0x0B, 0x0B,
        0x0A, 0x00, 0x03, Bcd(now.tm_hour), Bcd(now.tm_min), Bcd(now.tm_sec), 0x00, Bcd(now.tm_mday), Bcd(now.tm_mon + 1),
        Bcd((now.tm_year + 1900) / 10), priority};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// 0x41d4f54.
uint8_t TAutoClock::Bcd(int value)
{
    return static_cast<uint8_t>(((value / 10) << 4) + value % 10);
}

// 0x41d4f84.
void TAutoClock::SendClockRequest(uint8_t sender)
{
    std::tm now{};
    int ms = 0;
    LocalNow(now, ms);
    RememberTime(LocalFileTime(now, ms));
    std::vector<uint8_t> t = {u8(MlNode::All), sender, 0x01, u8(MlTelegramType::CommandB), 0x00, 0x00, 0x00,
        0x40, 0x00, 0x10};
    t.push_back(u8(std::accumulate(t.begin(), t.end(), 0)));
    t.push_back(0x00);
    system->SendMl(t);
}

// Remember local time as FILETIME (SystemTimeToFileTime on GetLocalTime, milliseconds) and GetTickCount.
void TAutoClock::RememberTime(uint64_t fileTime)
{
    fileTimeLow = static_cast<uint32_t>(fileTime);
    fileTimeHigh = static_cast<uint32_t>(fileTime >> 32);
    tickCount = TickCount();
}

// 0x41d5008: if the clock deviates from GetTickCount by more than 10 s, send the time to all. As in the original: the code
// forms the 64-bit times with shl eax, 0x20 (on x86 a shift by 0) as high OR low in 32 bits.
void TAutoClock::OnTimer()
{
    std::tm now{};
    int ms = 0;
    LocalNow(now, ms);
    const auto fileTime = LocalFileTime(now, ms);
    const auto low = static_cast<uint32_t>(fileTime), high = static_cast<uint32_t>(fileTime >> 32);
    const uint32_t ticksElapsed = TickCount() - tickCount;
    const int64_t fileTimeDiff = (static_cast<int64_t>(high | low) - static_cast<int64_t>(fileTimeHigh | fileTimeLow)) / 10000;
    if (std::llabs(fileTimeDiff - static_cast<int64_t>(ticksElapsed)) > 10000)
        SendClock(u8(MlNode::All), u8(MlNode::Am));
    fileTimeLow = low;
    fileTimeHigh = high;
    tickCount = TickCount();
}

} // namespace mlsrv
