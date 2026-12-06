// C++ port of MLgenDevTests.cs.
// Telegrams and sequences of the units MLgenDev, MLsysDev and MLctrSrc per the specification (spec-mldevices.md).
// Expected bytes follow the telegrams sent to the system on 2026-11-29 (node 0x2A), here with the node address without
// box, 0xFF (other sender byte and checksum); with SystemConfiguration 3, telegrams to 0xFF count as "for me".
#include "MLsystemTests.h"

#include "MLctrSrc.h"
#include "MLgenDev.h"
#include "MLsysDev.h"

#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace mlsrv;
using MLsystemTests::MasterAnswer;
using MLsystemTests::Queue;
using testrunner::FromHex;
using testrunner::Hex;
using testrunner::Last;

namespace {

std::string Ml(const std::vector<uint8_t>& tg)
{
    return MLsystemTests::Rig::Ml(tg);
}

std::string Ml(const std::string& hex)
{
    return Ml(FromHex(hex));
}

std::pair<int, int> StateOf(TMLServerBaseComponentWithState& component)
{
    return {component.State(), component.SubState()};
}

class Sources
{
public:
    MLsystemTests::Rig Rig;
    TMLcentralSources Central;

    explicit Sources(int conf = 3) : Rig(conf), Central(1, &Rig.System) { Rig.Stack.Register(&Central); }

    TMLsystem& System() { return Rig.System; }

    // The box has answered the telegrams sent so far (TxBufFree) before the next one arrives.
    void Receive(const std::string& hex)
    {
        Rig.Sent();
        auto tg = FromHex(hex);
        System().TGprocess(tg);
        Central.TGprocess(tg);
    }

    // Selection up to the wait for LINK_CONNECT_STATUS: key, master query, source selection.
    void Select(TMLgenericDevice& device)
    {
        device.Activate(3);
        System().FunctionKey().KeyResponse(&Rig.PostOffice, true);
        System().TGprocess(MasterAnswer(0xFF, device.Audio() ? 0xC1 : 0xC0));
    }
};

} // namespace

TEST(MLgenDevTests, SelectSource_Radio)
{
    Sources s;
    s.Select(s.Central.Radio());
    CHECK_EQ(Ml("C1FF010B000000450701026F00020100008D00"), Last(s.Rig.Sent()));
}

TEST(MLgenDevTests, SelectSource_Cd)
{
    Sources s;
    s.Select(s.Central.Cd());
    CHECK_EQ(Ml("C1FF010B000000450701028D0002010000AB00"), Last(s.Rig.Sent()));
}

TEST(MLgenDevTests, AllStandby)
{
    CHECK_EQ(FromHex("802A010A000000110001C700"), TStandby::Telegram(0x2A));
}

TEST(MLgenDevTests, ActiveSourceQuery_14Bytes)
{
    CHECK_EQ(std::string("C12A010B00000030000229000000"), Hex(TMLlistenInDevice::ActiveSourceTelegram(0xC1, 0x2A)));
}

TEST(MLgenDevTests, SourceControlKeySet)
{
    CHECK(TMLgenericDevice::IsSourceControlKey(0x1E));
    CHECK(TMLgenericDevice::IsSourceControlKey(0xD9));
    CHECK(!TMLgenericDevice::IsSourceControlKey(0x0C));
    CHECK(!TMLgenericDevice::IsSourceControlKey(0xE0));
}

// Devices and order by SystemConfiguration; ListenIn not in the list.
TEST(MLgenDevTests, Devices_ByConfiguration)
{
    Sources sources3(3);
    auto& conf3 = sources3.Central;
    std::vector<std::string> names;
    for (auto device : conf3.Devices())
        names.push_back(device->FriendlyName());
    CHECK_EQ((std::vector<std::string>{"A.TUNER", "A.CD", "A.TAPE", "A.AUX", "N.RADIO", "N.MUSIC", "TV", "V.TAPE", "V.DVD", "V.AUX",
                 "SAT", "DVD", "V.DOORCAM"}),
        names);
    CHECK_EQ(std::string("ListenIn"), conf3.ListenIn().FriendlyName());
    CHECK(conf3.FindBySource(0x8D) == &conf3.Cd());
    CHECK(conf3.FindByName("SAT") == conf3.Sat());

    Sources sources2(2);
    auto& conf2 = sources2.Central;
    CHECK_EQ(6u, conf2.Devices().size());
    CHECK(conf2.Tv() == nullptr);
}

// Source selection radio up to confirmation (capture 2026-11-29): device runs via the link, key back with the
// reply, events via TMLcentralSources; then status from PRI_SYSTEM_STATUS.
TEST(MLgenDevTests, SourceSelect_Connected)
{
    Sources s;
    auto& radio = s.Central.Radio();
    std::vector<std::string> active;
    std::optional<bool> mute;
    s.Central.OnActiveChange += [&](TObject* sender) {
        auto& device = dynamic_cast<TMLgenericDevice&>(NotNull(sender));
        active.push_back(device.FriendlyName() + "=" + (device.Active() ? "True" : "False"));
    };
    s.Central.OnMuteByMaster += [&](TObject*, bool m) { mute = m; };

    s.Select(radio);
    CHECK_EQ(Ml("C1FF010B000000450701026F00020100008D00"), Last(s.Rig.Sent()));
    CHECK_EQ((std::pair<int, int>(1, 5)), StateOf(radio));

    s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
    CHECK(radio.Active());
    CHECK(radio.ListenLink());
    CHECK(!radio.ListenLocal());
    CHECK_EQ(3, radio.Activator());
    CHECK(mute == false);
    CHECK_EQ(std::vector<std::string>{"A.TUNER=True"}, active);
    CHECK_EQ(std::string("6002E40161"), Last(s.Rig.Sent()));
    CHECK(!radio.IsBusy());

    s.Receive("FF C1 01 14 00 00 00 82 09 01 04 6F 01 02 00 00 01 FF FF");
    CHECK_EQ(1, radio.StatusPosition());
    CHECK_EQ(2, radio.StatusActivity());
    CHECK_EQ(0xFFFF, radio.StatusMediaPosition());
}

// Switch radio -> CD (capture 2026-11-29): 0x44 state 7 for radio, then state 5 for CD. Radio replies to the
// master with SoftStandby from bytes 14/15/16 and is reset.
TEST(MLgenDevTests, Replaced_SoftStandbyAnswer)
{
    Sources s;
    s.Select(s.Central.Radio());
    s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
    std::optional<bool> replaced;
    s.Central.OnReplaced += [&](TObject*, bool r) { replaced = r; };

    s.Select(s.Central.Cd());
    s.Receive("FF C1 01 14 00 00 00 44 08 07 02 6F 00 02 01 00 02 00");
    CHECK_EQ(Ml("C1FF010A000000100303010002E400"), Last(s.Rig.Sent()));
    CHECK(replaced == true);
    CHECK(!s.Central.Radio().Active());

    s.Receive("FF C1 01 14 00 00 00 44 07 05 02 8D 00 02 01 00 00");
    CHECK(s.Central.Cd().Active());
    CHECK_EQ(0x8D, s.Central.GetActiveSource());
}

// When a device starts running, TMLcentralSources signs the other running devices off at the master via SoftStandby.
TEST(MLgenDevTests, Central_SoftStandbyOfOthers)
{
    Sources s;
    s.Select(s.Central.Radio());
    s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
    // State 7 with at least 22 bytes: master has taken over; afterwards state 5 also applies without own selection.
    s.Receive("FF C1 01 14 00 00 00 44 0D 07 02 79 00 02 01 00 02 00 00 00 00 00");
    CHECK(s.Central.MasterReplaced());
    s.Receive("FF C1 01 14 00 00 00 44 07 05 01 79 00 02 01 00 00");
    CHECK(s.Central.Atape().Active());
    CHECK(!s.Central.MasterReplaced());
    CHECK_EQ(Ml("C1FF010A000000100303010001E300"), Last(s.Rig.Sent()));
    CHECK(!s.Central.Radio().Active());
}

// Without LINK_CONNECT_STATUS after 10 s (original value): warning, key back, device not running; a late
// state 5 is no longer accepted.
TEST(MLgenDevTests, SourceSelect_Timeout10s)
{
    Sources s;
    auto& radio = s.Central.Radio();
    CHECK_EQ(10000, radio.Timeout());
    s.Select(radio);
    s.Rig.Pass(9000);
    CHECK(radio.IsBusy());
    s.Rig.Pass(10500);
    CHECK(testrunner::Contains(s.Rig.Warnings, "17:Missing LINK_CONNECT_STATUS response"));
    CHECK_EQ(std::string("6002E40161"), Last(s.Rig.Sent()));
    s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
    CHECK(!radio.Active());
}

// State 9 with code 0x30: selection rejected, device reset, event with byte 16.
TEST(MLgenDevTests, SourceSelect_Rejected)
{
    Sources s;
    std::optional<uint8_t> code;
    s.Central.OnSelectRejected += [&](TObject*, uint8_t c) { code = c; };
    s.Select(s.Central.Cd());
    s.Receive("FF C1 01 14 00 00 00 44 08 09 02 8D 00 00 00 30 07 00");
    CHECK(code == uint8_t(7));
    CHECK(!s.Central.Cd().IsBusy());
    CHECK_EQ(std::string("6002E40161"), Last(s.Rig.Sent()));
}

// HardStandby of the local connection only, while the link also exists: telegram 00 01, device keeps running.
TEST(MLgenDevTests, HardStandby_Partial)
{
    Sources s;
    auto& cd = s.Central.Cd();
    s.Select(cd);
    s.Receive("FF C1 01 14 00 00 00 44 07 05 02 8D 00 02 01 00 00");
    s.Receive("FF C1 01 14 00 00 00 44 0D 07 02 79 00 02 01 00 02 00 00 00 00 00"); // sets MasterReplaced
    s.Receive("FF C1 01 14 00 00 00 44 07 05 01 8D 00 02 01 00 00");
    CHECK(cd.ListenLink() && cd.ListenLocal());
    bool connectionChanged = false;
    s.Central.OnConnectionChange += [&](TObject*) { connectionChanged = true; };

    cd.HardStandby(0, 0, 1);
    s.Rig.Sent(); // the box has answered the master query (TxBufFree)
    s.System().TGprocess(MasterAnswer(0xFF, 0xC1));
    s.System().FunctionKey().KeyResponse(&s.Rig.PostOffice, true);
    CHECK_EQ(Ml("C1FF010A0000001102020001E100"), Last(s.Rig.Sent(), 2));
    CHECK(cd.Active());
    CHECK(!cd.ListenLocal());
    CHECK(connectionChanged);
}

// Broadcast "standby to all" resets running devices (event +0x98 via central +0x78).
TEST(MLgenDevTests, StandbyBroadcast_ResetsDevice)
{
    Sources s;
    s.Select(s.Central.Radio());
    s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
    TObject* standby = nullptr;
    s.Central.OnStandby += [&](TObject* sender) { standby = sender; };
    s.Receive("80 C1 01 0A 00 00 00 11 00 01");
    CHECK(!s.Central.Radio().Active());
    CHECK(standby == static_cast<TObject*>(&s.Central.Radio()));
}

// IR_SIMUL_LOW with the Beo4 key CD (0x92): selection via the stack with trigger IR.
TEST(MLgenDevTests, IrSimul_SelectsCd)
{
    Sources s;
    s.Receive("FF C1 01 0A 00 47 00 20 05 02 00 01 FF 00 92");
    CHECK_EQ(std::string("60012461"), Last(s.Rig.Sent()));
    CHECK_EQ((std::pair<int, int>(1, 1)), StateOf(s.Central.Cd()));
}

// Sender by SystemConfiguration: 2 -> 0xC0 (PC is video master), reception at 0xC0.
TEST(MLgenDevTests, Sender_Conf2)
{
    Sources s(2);
    s.Central.Radio().Activate(3);
    s.System().FunctionKey().KeyResponse(&s.Rig.PostOffice, true);
    CHECK_EQ(Ml("C1C0010B0000000403040201009B00"), Last(s.Rig.Sent()));
    s.System().TGprocess(MasterAnswer(0xC0, 0xC1));
    CHECK_EQ(Ml("C1C0010B000000450701026F00020100004E00"), Last(s.Rig.Sent()));
}

// SendNumber 105: keys 1, 0, 5 (the tens digit checks the initial number).
TEST(MLgenDevTests, SendNumber_Digits)
{
    Sources s;
    auto& radio = s.Central.Radio();
    s.Select(radio);
    s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
    radio.SendNumber(105);
    // The first key press (1) is already running and waiting for the key, 0 and 5 wait at the stack.
    CHECK_EQ((std::pair<int, int>(4, 1)), StateOf(radio));
    // GetText shows the two waiting SourceControl requests (the digit P2 is not part of the text for a device).
    const auto queue = Queue(s.Rig.Stack);
    CHECK_EQ(2u, queue.size());
    for (const auto& line : queue)
        CHECK(line.find("SourceControl") != std::string::npos);
    CHECK_EQ(5, radio.LastDigit());
}

// ListenIn: LinkLog at the audio master reports CD; the device becomes the CD and selects it.
TEST(MLgenDevTests, ListenIn_LinkLog)
{
    Sources s;
    auto& listenIn = s.Central.ListenIn();
    listenIn.ListenIn(1);
    CHECK_EQ(Ml("C1FF010B0000000403040A0100E200"), Last(s.Rig.Sent()));
    s.System().TGprocess(MasterAnswer(0xFF, 0xC1));
    CHECK_EQ(Ml(TAudioLinkLogQuery::QueryTelegram(0xC1, 0xFF, 3)), Last(s.Rig.Sent()));
    s.System().TGprocess(FromHex(std::string("FFC10114000000080406020100") + "8D"));
    CHECK_EQ(MlSource::ACd1, listenIn.Source());
    CHECK(listenIn.Audio());
    CHECK_EQ((std::pair<int, int>(1, 1)), StateOf(listenIn));
    CHECK_EQ(std::string("60012461"), Last(s.Rig.Sent()));
}
