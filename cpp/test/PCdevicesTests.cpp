// C++ port of PCdevicesTests.cs.
// Telegrams and sequences of the units PCgenDev, PCsysDev and PCsrc per the specification (spec-pcdevices.md). Without box
// the own node address is 0xFF; sent telegrams are in the USB frame WR/ML in Rig.Sent().
#include "MLsystemTests.h"

#include "MLsrvAdm.h"
#include "PCgenDev.h"
#include "PCsrc.h"
#include "PCsysDev.h"

#include <string>
#include <utility>
#include <vector>

using namespace mlsrv;
using testrunner::Contains;
using testrunner::Hex;
using testrunner::StartsWith;
using testrunner::SumOf;

namespace {

std::string Ml(const std::vector<uint8_t>& tg)
{
    return MLsystemTests::Rig::Ml(tg);
}

std::string Unframe(const std::string& frame)
{
    return MLsystemTests::Rig::Unframe(frame);
}

std::vector<uint8_t> Tg(const std::string& hex)
{
    return testrunner::FromHex(hex);
}

std::vector<std::string> Names(const std::vector<TPCgenericDevice*>& devices)
{
    std::vector<std::string> names;
    for (auto device : devices)
        names.push_back(device->Name());
    return names;
}

class PcRig
{
public:
    MLsystemTests::Rig Rig;
    // C++ port: C# passes "new TMLserverSettings()"; here it is a member, because it must outlive Sources.
    TMLserverSettings Settings;
    TPCsources Sources;

    explicit PcRig(int conf = 3, bool withSl = true) : Rig(conf), Sources(false, &Rig.System, true, withSl, Settings)
    {
        Rig.Stack.Register(&Sources);
    }

    TMLsystem& System() { return Rig.System; }

    void Receive(const std::vector<uint8_t>& tg)
    {
        System().TGprocess(tg);
        Sources.TGprocess(tg);
    }
};

using Devices = std::vector<TPCgenericDevice*>;

} // namespace

TEST(PCdevicesTests, PriSystemStatus)
{
    PcRig rig(3);
    auto& music = rig.Sources.Music();
    music.ActivateLocallySelected(3);
    music.SetPosition(3);
    rig.Rig.Sent().clear();
    music.SendPriSystemStatus(0x2A);
    CHECK_EQ(std::string("2AC20114000000820A01067A0302000000000001") + "14" + "00", Unframe(testrunner::Last(rig.Rig.Sent())));
}

namespace {

// Sent telegram of TPCMLmaster.SendLinkConnectStatus (mode 4, PC is AM 0xC1).
std::vector<uint8_t> LinkConnectStatus(uint8_t source, uint8_t type, uint8_t p5, uint16_t p6)
{
    PcRig rig(4);
    NotNull(rig.Sources.AudioMaster()).SendLinkConnectStatus(0x2A, source, type, p5, p6);
    return Tg(Unframe(testrunner::Last(rig.Rig.Sent())));
}

} // namespace

TEST(PCdevicesTests, LinkConnectStatus_Connected_Audio)
{
    CHECK_EQ(std::string("2AC10114000000440805027A0002010000") + "00" + "D000", Hex(LinkConnectStatus(0x7A, 5, 0, 0)));
}

TEST(PCdevicesTests, LinkConnectStatus_Lengths)
{
    CHECK_EQ(20u, LinkConnectStatus(0x7A, 5, 0, 0).size());
    CHECK_EQ(26u, LinkConnectStatus(0x29, 5, 0, 0).size());
    CHECK_EQ(20u, LinkConnectStatus(0x7A, 7, 3, 0).size());
    auto rejected = LinkConnectStatus(0x8D, 9, 0, 0x0020);
    CHECK_EQ(std::string("2AC10114000000440609028D0002") + "0020", Hex(rejected).substr(0, 32));
    CHECK_EQ(18u, rejected.size());
    CHECK_EQ(SumOf(rejected, 16), rejected.at(16));
}

// Invalid type: crash dump and fatal error, then the 20-byte telegram without the type-specific part.
TEST(PCdevicesTests, LinkConnectStatus_InvalidType_SendsBase)
{
    CHECK_EQ(std::string("2AC10114000000440806027A000201000000D100"), Hex(LinkConnectStatus(0x7A, 6, 0, 0)));
}

// Master (mode 4): foreign source 0x8D in the link log of the VM -> LINK_CONNECT_COMMAND / DISCONNECT_SIGNAL to 0xC0,
// NextEvent 2 (N.MUSIC is audio), 20 bytes.
TEST(PCdevicesTests, DisconnectSource)
{
    PcRig rig(4);
    rig.Receive(Tg("C1 2A 01 0B 00 00 00 45 08 01 01 7A 00 02 01 00 00 00 00"));
    rig.System().TGprocess(MLsystemTests::MasterAnswer(0xC1, 0xC0));
    rig.Rig.Sent().clear();
    rig.System().TGprocess(Tg("C1 C0 01 14 00 00 00 08 04 06 02 01 00 8D"));
    CHECK_EQ(TMLServerBaseComponentWithState::cSubStateWaitUpdSrcUsers, NotNull(rig.Sources.AudioMaster()).SubState());
    CHECK_EQ(std::string("C0C1010B000000440803028D0002010002007000"), Unframe(testrunner::Last(rig.Rig.Sent())));
}

TEST(PCdevicesTests, LinkLogAnswer)
{
    // Mode 4 (PC is AM 0xC1): link log query (0x30) from 0x2A; nothing selected -> 12 bytes without source.
    PcRig rig(4);
    rig.Receive(Tg("C1 2A 01 0B 00 00 00 30 00 02"));
    CHECK_EQ(std::string("2AC10114000000300004") + "34" + "00", Unframe(testrunner::Last(rig.Rig.Sent())));
    rig.Sources.Music().ActivateLocallySelected(3);
    rig.Receive(Tg("C1 2A 01 0B 00 00 00 30 00 02"));
    CHECK_EQ(std::string("2AC101140000003002060") + "87A", Unframe(testrunner::Last(rig.Rig.Sent())).substr(0, 24));
    CHECK_EQ(14u * 2, Unframe(testrunner::Last(rig.Rig.Sent())).size());
}

TEST(PCdevicesTests, StandbyTerminated)
{
    PcRig rig(3);
    rig.Sources.SendStandbyTerminated(0x2A, 0xC1, 0x7A);
    CHECK_EQ(std::string("2AC1010A000000100104") + "7A", Unframe(testrunner::Last(rig.Rig.Sent())).substr(0, 22));
}

TEST(PCdevicesTests, SourceStatus_Kinds)
{
    PcRig rig(3);
    auto& music = rig.Sources.Music();
    auto sent = [&](uint8_t kind) {
        music.SendSourceStatus(kind, 0, 1, 1, 0);
        return Tg(Unframe(testrunner::Last(rig.Rig.Sent())));
    };
    auto full = sent(0);
    CHECK_EQ(43u, full.size());
    CHECK(StartsWith(Hex(full), std::string("83C20114007A0087") + "1F047A01" + "00001FBE01"));
    CHECK_EQ(SumOf(full, 0x29), full.at(0x29));
    auto free = sent(1);
    CHECK_EQ(38u, free.size());
    CHECK_EQ(0x1A, free.at(8));
    CHECK_EQ(6, free.at(0x15));
    CHECK_EQ(SumOf(free, 0x24), free.at(0x24));
    auto position = sent(2);
    CHECK_EQ(0x28, position.at(0x0F));
}

TEST(PCdevicesTests, AsciiStatus_FixedLengthTwice)
{
    PcRig rig(3);
    auto& music = rig.Sources.Music();
    music.SetDisplayText("ABC");
    music.SendAsciiStatus();
    auto first = Tg(Unframe(testrunner::Last(rig.Rig.Sent(), 2)));
    auto second = Tg(Unframe(testrunner::Last(rig.Rig.Sent())));
    CHECK_EQ(12u + 0x11, first.size());
    CHECK_EQ(std::string("ABC         "), std::string(first.begin() + 0x0F, first.begin() + 0x0F + 12));
    CHECK_EQ(2, second.at(0x0B));
    CHECK_EQ(static_cast<uint8_t>(first.at(first.size() - 2) + 1), second.at(second.size() - 2));
}

// Characteristic values from PCsysDev and distributor per SystemConfiguration (jump table 0x41dd857).
TEST(PCdevicesTests, Construct_Conf3_SlWithNetSources)
{
    PcRig rig(3);
    auto& s = rig.Sources;
    CHECK(s.AudioMaster() == nullptr);
    CHECK(s.VideoMaster() == nullptr);
    CHECK(s.SLhandler() != nullptr);
    CHECK_EQ((Devices{&s.Music(), &s.Radio()}), NotNull(s.SLhandler()).Devices());
    CHECK_EQ(0xC2, s.Music().MasterNode());
    CHECK(s.Music().StatusToRequesterOnly());
    CHECK_EQ(0x8D, s.Cd().Source());
    CHECK(s.Dvd() == nullptr);
    CHECK_EQ((std::vector<std::string>{"PC", "CD", "TV", "N.MUSIC", "N.RADIO", "NAVIGATOR", "PHOTO", "PHOTO", "PHOTO"}), Names(s.Devices()));
}

TEST(PCdevicesTests, Construct_Conf3_WithoutInternetSwitch)
{
    PcRig rig(3, false);
    CHECK(NotNull(rig.Sources.SLhandler()).Devices().empty());
}

TEST(PCdevicesTests, Construct_Conf4_AudioMasterAndCdChanged)
{
    PcRig rig(4);
    auto& s = rig.Sources;
    CHECK_EQ((Devices{&s.Music(), &s.Radio()}), NotNull(s.AudioMaster()).Devices());
    CHECK_EQ((Devices{&NotNull(s.Navigator())}), NotNull(s.SLhandler()).Devices());
    CHECK_EQ(0xC1, s.Music().MasterNode());
    CHECK_EQ(0x8E, s.Cd().Source());
    CHECK_EQ(0x7A, s.Cd().LinkKey());
    CHECK(s.Dvd() != nullptr);
}

TEST(PCdevicesTests, Construct_Conf1_BothMasters)
{
    PcRig rig(1);
    auto& s = rig.Sources;
    CHECK_EQ((Devices{&s.Cd(), &s.Music(), &s.Radio()}), NotNull(s.AudioMaster()).Devices());
    CHECK_EQ((Devices{&s.Sound(), &NotNull(s.Tv())}), NotNull(s.VideoMaster()).Devices());
    CHECK(s.SLhandler() == nullptr);
}

// ActivateLocallySelected (0x41da7a8): N.MUSIC reports mute and immediately releases again (+0x3b), CD only mute.
TEST(PCdevicesTests, Activate_SelectEvents)
{
    PcRig rig(3);
    auto& s = rig.Sources;
    std::vector<std::string> events;
    s.OnSelect += [&](TPCgenericDevice* d, bool value) { events.push_back(d->Name() + ":" + (value ? "True" : "False")); };
    s.Music().ActivateLocallySelected(3);
    CHECK_EQ((std::vector<std::string>{"N.MUSIC:True", "N.MUSIC:False"}), events);
    CHECK_EQ(2, s.Music().State());
    CHECK_EQ(std::string("N.MUSIC"), s.Music().DisplayText());
    events.clear();
    s.Cd().ActivateLocallySelected(3);
    CHECK_EQ(std::vector<std::string>{"CD:True"}, events);
    CHECK(!s.Music().LocallySelected());
    events.clear();
    s.Cd().DeactivateLocallySelected(true);
    CHECK_EQ(std::vector<std::string>{"CD:False"}, events);
    CHECK_EQ(6, s.Cd().State());
}

// Mode 5 and 7: instead of selecting, IR_SIMUL_LOW to the video master.
TEST(PCdevicesTests, Activate_Conf7_SendsSimulLow)
{
    PcRig rig(7);
    rig.Sources.Music().ActivateLocallySelected(3);
    CHECK(!rig.Sources.Music().LocallySelected());
    CHECK_EQ(std::vector<std::string>{Ml(Tg("C0C1010A0047002005020001FFFF948D00"))}, rig.Rig.Sent());
}

// SL (mode 3): SOURCE_CONNECT_COMMAND for N.MUSIC -> distribute, status to the requester.
TEST(PCdevicesTests, Sl_SourceConnectCommand_StartsDistributing)
{
    PcRig rig(3);
    auto& s = rig.Sources;
    s.Cd().ActivateLocallySelected(3);
    rig.Rig.Sent().clear();
    rig.Receive(Tg("C2 2A 01 0B 7A 00 00 6C 03 01 00 00 00"));
    CHECK(s.Music().Distributing());
    CHECK_EQ(0x2A, s.Music().Requester());
    CHECK(s.Music().LocallySelected());
    CHECK(!s.Cd().LocallySelected());
    CHECK(Contains(rig.Rig.Sent(), Ml(TPCSLhandler::SourceConnectStatusTelegram(0x2A, 0x7A, 1))));
    CHECK(Contains(rig.Rig.Sent(), Ml(Tg("2AC20114000000820A01067A00020000000000011100"))));
    auto sent = rig.Rig.Sent();
    s.Music().SendSourceStatus(0, 0, 1, 1, 0);
    CHECK(Contains(sent, testrunner::Last(rig.Rig.Sent())));

    // STANDBY to 0xC2 ends the distributing.
    rig.Receive(Tg("C2 2A 01 0A 7A 00 00 10 00 03"));
    CHECK(!s.Music().Distributing());
}

// Master (mode 4, PC is AM): LINK_CONNECT_COMMAND -> ask VM, Link Log at the VM empty -> own Link Log, distribute.
TEST(PCdevicesTests, Master_LinkConnectCommand_OwnLinkLog)
{
    PcRig rig(4);
    auto& s = rig.Sources;
    rig.Receive(Tg("C1 2A 01 0B 00 00 00 45 08 01 01 7A 00 02 01 00 00 00 00"));
    auto& audioMaster = NotNull(s.AudioMaster());
    CHECK_EQ(TMLServerBaseComponentWithState::cStateSourceSelect, audioMaster.State());
    CHECK_EQ(TMLServerBaseComponentWithState::cSubStateMasterExist, audioMaster.SubState());
    rig.System().TGprocess(MLsystemTests::MasterAnswer(0xC1, 0xC0));
    CHECK_EQ(TMLServerBaseComponentWithState::cSubStateLinkLogQuery, audioMaster.SubState());
    rig.Rig.Sent().clear();
    rig.System().TGprocess(Tg("C1 C0 01 14 00 00 00 08 00 04"));
    CHECK(!audioMaster.IsBusy());
    CHECK(s.Music().Distributing());
    auto& serve = NotNull(rig.System().AudioLinkLog().Serve());
    CHECK(serve.Active());
    CHECK_EQ(0x7A, serve.Source());
    CHECK_EQ(std::vector<int>{0x2A}, serve.Listeners());
    CHECK(Contains(rig.Rig.Sent(), Ml(Tg("2AC10114000000440805027A000201000000D000"))));
}

// Master: foreign source -> LINK_CONNECT_STATUS(REJECTED, 0x0020).
TEST(PCdevicesTests, Master_LinkConnectCommand_NotOurDevice)
{
    PcRig rig(4);
    rig.Receive(Tg("C1 2A 01 0B 00 00 00 45 08 01 01 6F 00"));
    CHECK_EQ(std::vector<std::string>{Ml(Tg("2AC10114000000440609026F00020020E600"))}, rig.Rig.Sent());
}

// CanActivate (0x420eeb4): SourceUnselect to TPCMLmaster may start while an ML device is selecting a source.
TEST(PCdevicesTests, Stack_CanActivate_MasterUnselectDuringMlSelect)
{
    TMLserverSettings settings;
    TMLserverAdmin admin(false, false, true, true, 500, 1, 0x29, true, false, 4, 1, 0, false, true, settings);
    admin.CentralSources().Cd().Activate(3);
    CHECK_EQ(TMLServerBaseComponentWithState::cStateSourceSelect, admin.CentralSources().Cd().State());
    auto master = admin.PCsources().AudioMaster();
    CHECK(master != nullptr);
    const TStateRecord unselect{.Component = master, .State = TMLServerBaseComponentWithState::cStateSourceUnselect};
    const TStateRecord shutDown{.Component = master, .State = TMLServerBaseComponentWithState::cStateShutDown};
    CHECK(admin.StateStack().CanActivate(&unselect));
    CHECK(!admin.StateStack().CanActivate(&shutDown));
}

// [Theory] with 4 cases.
TEST(PCdevicesTests, SourceName)
{
    const std::vector<std::pair<uint8_t, std::string>> cases = {{0x8D, "A_CD1 "}, {0x7A, "N_MUSIC "}, {0x47, "V_PC1 "}, {0x50, " "}};
    for (const auto& c : cases)
        CHECK_EQ(c.second, TPCsources::SourceName(c.first));
}
