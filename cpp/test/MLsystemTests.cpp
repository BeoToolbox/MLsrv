// C++ port of MLsystemTests.cs (the Rig is in MLsystemTests.h).
// TTimer works with a shared list; the runner never runs tests in parallel.
#include "MLsystemTests.h"

#include "MLctrSrc.h"
#include "MLgenDev.h"

#include <ctime>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace mlsrv;
using MLsystemTests::MasterAnswer;
using MLsystemTests::Queue;
using MLsystemTests::Rig;
using testrunner::Contains;
using testrunner::Hex;
using testrunner::Last;
using testrunner::StartsWith;

namespace {

class Applicant final : public TMLServerBaseComponent
{
public:
    int Granted = 0;

    void KeyGranted() override { Granted++; }
};

std::pair<int, int> StateOf(TMLServerBaseComponentWithState& component)
{
    return {component.State(), component.SubState()};
}

} // namespace

TEST(MLsystemTests, MasterQuery_Conf3)
{
    Rig rig(3);
    Applicant applicant;
    rig.System.MasterExist().QueryAM()->Query(&applicant);
    CHECK_EQ(std::string("C1FF010B000000040304") + "0A01" + "00" + "E200", Rig::Unframe(Last(rig.Sent())));
}

TEST(MLsystemTests, MasterQuery_Conf5_SenderAmAndNn2)
{
    Rig rig(5);
    Applicant applicant;
    rig.System.MasterExist().QueryVM()->Query(&applicant);
    CHECK(StartsWith(Rig::Unframe(Last(rig.Sent())), "C0C1010B0000000403040102"));
}

// [Theory] with 4 cases.
TEST(MLsystemTests, OptionData)
{
    const std::vector<std::pair<int, std::string>> cases = {{1, "02C0C180"}, {2, "01C08083"}, {3, "00828083"}, {7, "1080808307"}};
    for (const auto& c : cases)
        CHECK_EQ(c.second, Hex(TUSBMLproxy::OptionData(c.first).value()));
}

TEST(MLsystemTests, AllStandby_SenderByConfiguration)
{
    CHECK_EQ(std::string("802A010A000000110001C700"), Hex(TStandby::Telegram(0x2A)));
    CHECK(StartsWith(Hex(TStandby::Telegram(0xC0)), "80C0"));
}

TEST(MLsystemTests, MasterExistServe_AnswerAsAm)
{
    Rig rig(4);
    rig.System.TGprocess({0xC1, 0x2A, 0x01, 0x0B, 0x00, 0x00, 0x00, 0x04, 0x03, 0x04, 0x0A, 0x01, 0x00});
    CHECK_EQ(std::string("2AC10114000000040304010101"), Rig::Unframe(Last(rig.Sent())).substr(0, 26));
}

TEST(MLsystemTests, LinkLogQuery_ObservedBytes)
{
    CHECK(StartsWith(Hex(TAudioLinkLogQuery::QueryTelegram(0xC0, 0x2A, 4)), "C0C1010B000000080001"));
}

// Clock request from 0x80 to the AM (SystemConfiguration 1): answer with the local time as BCD, year as BCD(year div 10)
// truncated to one byte (2026 -> 0x42), priority 2.
TEST(MLsystemTests, Clock_BcdAndYearAsInOriginal)
{
    Rig rig(1);
    // C++ port: DateTime.Now as local std::tm.
    const std::time_t time = std::time(nullptr);
    std::tm now{};
#ifdef _WIN32
    localtime_s(&now, &time);
#else
    localtime_r(&time, &now);
#endif
    rig.System.TGprocess({0xC1, 0x80, 0x01, 0x0B, 0x00, 0x00, 0x00, 0x40, 0x00, 0x10});
    auto tg = testrunner::FromHex(Rig::Unframe(Last(rig.Sent())));
    auto bcd = [](int value) { return static_cast<uint8_t>(((value / 10) << 4) + value % 10); };
    CHECK_EQ(23u, tg.size());
    CHECK_EQ(std::string("80C10114000000400B0B0A0003"), Hex(testrunner::Head(tg, 13)));
    CHECK_EQ((std::vector<uint8_t>{0x00, bcd(now.tm_mday), bcd(now.tm_mon + 1), bcd((now.tm_year + 1900) / 10), 0x02}),
        (std::vector<uint8_t>(tg.begin() + 16, tg.begin() + 21)));
    CHECK_EQ(testrunner::SumOf(tg, 21), tg[21]);
}

TEST(MLsystemTests, IrSimul)
{
    Rig rig;
    rig.System.SendIRsimul(0xC1, 0x2A, 0x1E, 0x00, true);
    CHECK_EQ(std::string("C12A010A004700200502801EFFFF00"), Rig::Unframe(Last(rig.Sent())).substr(0, 30));
}

TEST(MLsystemTests, Constructor_RejectsIllegalConfiguration)
{
    auto postOffice = Rig::NewPostOffice();
    TMLserverStateStack stack(postOffice.get());
    TMLserverSettings settings;
    auto ex = THROWS(ArgumentException, TMLsystem(false, postOffice.get(), &stack, 9, false, true, settings));
    CHECK_EQ(std::string("TMLsystem.SystemConfiguration is illegal"), std::string(ex.what()));
}

TEST(MLsystemTests, SubObjectsByConfiguration)
{
    Rig rig1(1);
    auto& conf1 = rig1.System;
    CHECK(conf1.MasterExist().Serve() != nullptr);
    CHECK(conf1.MasterExist().QueryAM() == nullptr);
    CHECK(conf1.AudioLinkLog().Query() == nullptr);
    CHECK(conf1.AutoClock() != nullptr);
    CHECK(conf1.AcceptAddr(0xC0, false, false));

    Rig rig3(3);
    auto& conf3 = rig3.System;
    CHECK(conf3.MasterExist().QueryAM() != nullptr);
    CHECK(conf3.MasterExist().QueryVM() != nullptr);
    CHECK(conf3.MasterExist().Serve() == nullptr);
    CHECK(conf3.AutoClock() == nullptr);
    CHECK(conf3.AcceptAddr(0xFF, false, false));
    CHECK(!conf3.AcceptAddr(0xC1, false, false));
    CHECK(conf3.AcceptAddr(0x80, true, false));
}

// AllStandby with SystemConfiguration 3: master query to 0xC1, key, broadcast, key back, result.
TEST(MLsystemTests, Standby_Flow)
{
    Rig rig;
    std::optional<bool> result;
    rig.System.Standby().OnResult += [&](TObject*, bool ok) { result = ok; };

    rig.System.Standby().AllStandby();
    CHECK_EQ(std::vector<std::string>{Rig::Ml("C1FF010B0000000403040A0100E200")}, rig.Sent());
    CHECK_EQ((std::pair<int, int>(8, 2)), StateOf(rig.System.Standby()));

    rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
    CHECK_EQ(std::string("60012461"), Last(rig.Sent()));
    CHECK_EQ((std::pair<int, int>(8, 1)), StateOf(rig.System.Standby()));

    rig.System.FunctionKey().KeyResponse(&rig.PostOffice, true);
    CHECK_EQ(Rig::Ml(TStandby::Telegram(0xFF)), Last(rig.Sent(), 2));
    CHECK_EQ(std::string("6002E40161"), Last(rig.Sent()));
    CHECK(result == true);
    CHECK(!rig.System.Standby().IsBusy());
    CHECK(rig.System.FunctionKey().LocalKeyOwner() == nullptr);
}

// No audio master: with Conf 3 the video master is asked; if it is missing too, warning 0x0E without result.
TEST(MLsystemTests, Standby_NoMaster)
{
    Rig rig;
    std::optional<bool> result;
    rig.System.Standby().OnResult += [&](TObject*, bool ok) { result = ok; };

    rig.System.Standby().AllStandby();
    rig.Pass(600000);
    CHECK_EQ(Rig::Ml("C0FF010B0000000403040A0100E100"), Last(rig.Sent()));
    rig.Pass(600000);
    CHECK(Contains(rig.Warnings, "14:Standby failed (Master doesn't exist)"));
    CHECK(!result.has_value());
    CHECK(!rig.System.Standby().IsBusy());
}

TEST(MLsystemTests, Standby_KeyDenied)
{
    Rig rig;
    std::optional<bool> result;
    rig.System.Standby().OnResult += [&](TObject*, bool ok) { result = ok; };
    rig.System.Standby().AllStandby();
    rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));

    rig.Pass(600000); // 7 s without reply from the box
    CHECK(Contains(rig.Warnings, "3:Timeout on Function Key Request"));
    CHECK(result == false);
    CHECK(!Contains(rig.Sent(), "6002E40161"));
}

// The second job waits until the first ends with Next.
TEST(MLsystemTests, Stack_SecondOrderWaits)
{
    Rig rig;
    rig.System.Standby().AllStandby();
    rig.System.Standby().AllStandby();
    CHECK_EQ(1u, Queue(rig.Stack).size());
    CHECK_EQ(1u, rig.Sent().size());

    rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
    rig.System.FunctionKey().KeyResponse(&rig.PostOffice, true);
    CHECK(Queue(rig.Stack).empty());
    CHECK_EQ(Rig::Ml("C1FF010B0000000403040A0100E200"), Last(rig.Sent()));
}

// The watchdog measures how long a job waits: it expires while the first sequence waits for the key.
TEST(MLsystemTests, Stack_WatchdogClearsQueue)
{
    Rig rig;
    TObject* timeout = nullptr;
    rig.Stack.OnTimeout += [&](TObject* sender) { timeout = sender; };
    rig.Stack.Timeout(5000);
    rig.System.Standby().AllStandby();
    rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
    rig.System.Standby().AllStandby();

    TTimer::ProcessTimers(TickCount64() + 6000);
    CHECK(Contains(rig.Warnings, "51:States Stack Timeout (Stack Progress is too low)"));
    CHECK(Queue(rig.Stack).empty());
    CHECK(timeout == &rig.Stack);
}

// Two local candidates: the second gets the key directly from the first, only then does it go back to the box.
TEST(MLsystemTests, FunctionKey_PassesToNextApplicant)
{
    Rig rig;
    Applicant a;
    Applicant b;
    auto& key = rig.System.FunctionKey();

    key.RequestKey(&a);
    key.RequestKey(&b);
    CHECK(testrunner::Single(rig.Sent(), "60012461"));
    key.KeyResponse(&rig.PostOffice, true);
    CHECK_EQ(1, a.Granted);
    key.ReleaseKey(&a);
    CHECK_EQ(1, b.Granted);
    CHECK(!Contains(rig.Sent(), "6002E40161"));
    key.ReleaseKey(&b);
    CHECK_EQ(std::string("6002E40161"), Last(rig.Sent()));
    CHECK(!key.KeyAtPC());
}

// Source selection via the stack: key, master query, selection, wait for LINK_CONNECT_STATUS.
TEST(MLsystemTests, Device_SourceSelect)
{
    Rig rig;
    TMLcentralSources sources(1, &rig.System);
    rig.Stack.Register(&sources);
    auto& radio = sources.Radio();

    radio.Activate(3);
    CHECK_EQ(std::string("60012461"), Last(rig.Sent()));
    rig.System.FunctionKey().KeyResponse(&rig.PostOffice, true);
    CHECK_EQ(Rig::Ml("C1FF010B0000000403040A0100E200"), Last(rig.Sent()));
    rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
    CHECK_EQ(Rig::Ml("C1FF010B000000450701026F00020100008D00"), Last(rig.Sent()));

    // Without LINK_CONNECT_STATUS: warning, key back, device not running.
    rig.Pass(600000);
    CHECK(Contains(rig.Warnings, "17:Missing LINK_CONNECT_STATUS response"));
    CHECK_EQ(std::string("6002E40161"), Last(rig.Sent()));
    CHECK(!radio.Active());
    CHECK(!radio.IsBusy());
}
