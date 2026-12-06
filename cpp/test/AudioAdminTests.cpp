// C++ port of AudioAdminTests.cs.
// Units BOaudio, MLsrvAdm, PLmsgCtr and HWpstOfc per spec-audioadmin.md and spec-hwpstofc.md. Without box: sent
// telegrams arrive as debug lines "TX FAIL(2): ... [Raw ...]" (OnDebug); the admin is never started (Start opens the box).
#include "MLsystemTests.h"

#include "BOaudio.h"
#include "MLctrSrc.h"
#include "MLsrvAdm.h"
#include "MLsysDev.h"
#include "PCsrc.h"
#include "PCsysDev.h"
#include "PLmsgCtr.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

using namespace mlsrv;
using testrunner::Contains;
using testrunner::Hex;
using testrunner::Last;

namespace {

class AdminRig
{
public:
    TMLserverSettings Registry;
    std::vector<std::string> Writes;
    std::vector<std::string> Sent;
    // C++ port: held by unique_ptr, because the handler on Registry must be in place before the admin is constructed.
    std::unique_ptr<TMLserverAdmin> Admin;

    explicit AdminRig(uint8_t conf = 3)
    {
        Registry.OnWriteInteger += [this](const std::string&, const std::string& name, int value) {
            Writes.push_back(name + "=" + std::to_string(value));
        };
        Admin = std::make_unique<TMLserverAdmin>(false, false, true, true, 500, 1, 0x29, true, false, conf, 1, 0, false, true, Registry);
        MLsystemTests::Rig::Capture(Admin->PostOffice(), Sent);
    }

    AdminRig(const AdminRig&) = delete;
    AdminRig& operator=(const AdminRig&) = delete;

    TBOaudio& Audio() { return Admin->BOaudio(); }

    // Switch sound active and clear the list.
    void SoundOn()
    {
        Audio().SetSoundActive(true);
        Sent.clear();
    }
};

using Strings = std::vector<std::string>;

} // namespace

TEST(AudioAdminTests, Constructor_WritesMissingRegistryDefaults)
{
    AdminRig rig;
    CHECK(Contains(rig.Writes, "DefaultVolume=20"));
    CHECK(Contains(rig.Writes, "MixerMuteTime=2000"));
    CHECK(Contains(rig.Writes, "NMusicDefaultAddress=122"));
    CHECK(Contains(rig.Writes, "NRadioDefaultLSAddress=147"));
    CHECK(Contains(rig.Writes, "TimeoutState=14000"));
    CHECK(Contains(rig.Writes, "TimeoutInitialiseUSB=12000"));
    CHECK(Contains(rig.Writes, "CompatabilityAssociation=22"));
    CHECK_EQ(TMLserverAdmin::cAdminStopped, rig.Admin->RunState());
    CHECK(rig.Admin->PLmsgCtr() == nullptr);
}

TEST(AudioAdminTests, Constructor_TakesNetSourceAddressesFromRegistry)
{
    TMLserverSettings registry;
    registry.Load(TMLserverSettings::BeoLinkPC, "NMusicDefaultAddress", 0x7B);
    TMLserverAdmin admin(false, false, true, true, 500, 1, 0x29, true, false, 3, 1, 0, false, true, registry);
    CHECK_EQ(static_cast<MlSource>(0x7B), admin.CentralSources().Nmusic().Source());
    CHECK_EQ(0x7B, admin.PCsources().Music().Source());
}

TEST(AudioAdminTests, Audio_SendsNothingWhileSoundInactive)
{
    AdminRig rig;
    rig.Audio().VolumeUp();
    rig.Audio().BassChange(1);
    rig.Audio().SetSpeakerMute(false);
    CHECK(rig.Sent.empty());
    CHECK(!rig.Audio().SpeakerMute());
}

TEST(AudioAdminTests, Audio_VolumeChange_RangeAndEven)
{
    AdminRig rig;
    rig.SoundOn();
    rig.Audio().VolumeChange(0x49); // above 72
    CHECK(rig.Sent.empty());
    rig.Audio().VolumeChange(0x15);
    CHECK_EQ(std::string("6002EB1461"), Last(rig.Sent));
}

TEST(AudioAdminTests, Audio_BalanceChange_SignedRange)
{
    AdminRig rig;
    rig.SoundOn();
    rig.Audio().BalanceChange(0xF8); // -8
    CHECK(rig.Sent.empty());
    rig.Audio().BalanceChange(0xF9); // -7
    CHECK_EQ(std::string("6002EEF961"), Last(rig.Sent));
}

TEST(AudioAdminTests, Audio_VolumeUp_UnmutesAndIsThrottled)
{
    AdminRig rig;
    rig.Audio().SetSoundActive(true);
    rig.Audio().SetPowerLinkPower(true);
    rig.Audio().SetSpeakerMute(true);
    rig.Sent.clear();
    rig.Audio().VolumeUp();
    CHECK_EQ((Strings{"6002EA8161", "6002EB8061"}), rig.Sent);
    rig.Audio().VolumeUp(); // within 20 ms
    CHECK_EQ(2u, rig.Sent.size());
}

TEST(AudioAdminTests, Audio_VolumeDn_FastStepWithVersion)
{
    AdminRig rig(4);
    CHECK(rig.Audio().Version());
    rig.SoundOn();
    rig.Audio().VolumeDn();
    rig.Audio().VolumeDn();
    CHECK_EQ(std::string("6002EB8361"), Last(rig.Sent));
}

TEST(AudioAdminTests, Audio_SoundTelegram_TakesValuesAndUserSound)
{
    AdminRig rig;
    int volumeEvents = 0;
    rig.Audio().OnVolume += [&](TObject*) { volumeEvents++; };
    rig.Audio().SoundTelegram(&rig.Admin->PostOffice(), UsbObject::UserSound, {0x94, 0x02, 0xFE, 0x01});
    CHECK_EQ(0x14, rig.Audio().Volume());
    CHECK(rig.Audio().Loudness());
    CHECK_EQ(2, rig.Audio().Bass());
    CHECK_EQ(-2, rig.Audio().Treble());
    CHECK_EQ(1, rig.Audio().Balance());
    CHECK(rig.Audio().UserSound());
    CHECK_EQ(1, volumeEvents);
    rig.Audio().SoundTelegram(&rig.Admin->PostOffice(), UsbObject::Sound, {0x14, 0x00, 0x00, 0x00});
    CHECK(!rig.Audio().UserSound());
    CHECK_EQ(1, volumeEvents);
}

TEST(AudioAdminTests, Audio_IllegalSoundTelegram_Warns)
{
    AdminRig rig;
    Strings warnings;
    rig.Admin->PostOffice().OnWarning += [&](TObject*, int code, const std::string& text) {
        warnings.push_back(std::to_string(code) + ":" + text);
    };
    rig.Audio().SoundTelegram(&rig.Admin->PostOffice(), UsbObject::Sound, {0x14});
    CHECK(Contains(warnings, "45:Illegal Sound Telegram"));
}

TEST(AudioAdminTests, Audio_IrMuteKey_TogglesSpeakerAndDisplay)
{
    AdminRig rig;
    rig.Audio().SetSoundActive(true);
    rig.Audio().SetPowerLinkPower(true);
    rig.Audio().SetSpeakerMute(false);
    rig.Sent.clear();
    rig.Audio().TGIRprocess({0x00, 0x01, 0x00, 0x0D});
    CHECK(rig.Audio().SpeakerMute());
    CHECK_EQ(std::string("Vol --"), rig.Audio().DisplayText());
    CHECK_EQ(std::string("6002EA8061"), Last(rig.Sent));
}

TEST(AudioAdminTests, Audio_IrSoundMenu_BassUp)
{
    AdminRig rig;
    rig.Audio().SetSoundActive(true);
    rig.Audio().SetPowerLinkPower(true);
    rig.Sent.clear();
    rig.Audio().TGIRprocess({0x00, 0x01, 0x00, 0x4D});
    CHECK(rig.Audio().IsAdjusting());
    rig.Audio().TGIRprocess({0x00, 0x01, 0x00, 0x1E});
    CHECK_EQ(std::string("6002EC0161"), Last(rig.Sent));
    rig.Audio().TGIRprocess({0x00, 0x01, 0x00, 0x7F});
    CHECK(!rig.Audio().IsAdjusting());
}

TEST(AudioAdminTests, Audio_Initialize_Telegrams)
{
    AdminRig rig;
    rig.Audio().Initialize();
    CHECK_EQ((Strings{"6002E70161", "60012661"}), rig.Sent);
    CHECK(rig.Audio().SpeakerMute());
    CHECK_EQ(1, rig.Audio().SoundSwMute());
}

TEST(AudioAdminTests, Admin_PcSourceSwitchesBoxSoundOn)
{
    AdminRig rig;
    rig.Admin->PCsources().Music().ActivateLocallySelected(3);
    CHECK_EQ((Strings{"6002E70061", std::string("6005E314000000") + "61", "6005E50100000061", "6002EAFF61", "6002EA8161"}), rig.Sent);
    rig.Sent.clear();
    rig.Admin->PCsources().Music().DeactivateLocallySelected(false);
    CHECK_EQ((Strings{"6002EA8061", "6002EA0061", "6002F20061", "6005E50000000161", "6002E70161"}), rig.Sent);
}

TEST(AudioAdminTests, Admin_MuteByMasterBlocksSwitch)
{
    AdminRig rig;
    rig.Admin->MuteByMaster(true);
    // CD only reports "mute" when selected (device field +0x3b = 0); N.MUSIC would release again by itself afterwards.
    rig.Admin->PCsources().Cd().ActivateLocallySelected(3);
    CHECK(rig.Sent.empty());
}

// SystemConfiguration 1: sender 0xC1.
TEST(AudioAdminTests, Admin_AnswerProgramStatus)
{
    AdminRig rig(1);
    MLsystemTests::Rig::Ready(rig.Admin->PostOffice());
    MLsystemTests::Rig::Drain(rig.Admin->PostOffice(), rig.Sent);
    rig.Sent.clear();
    rig.Admin->AnswerProgramStatus(0x2A);
    MLsystemTests::Rig::Drain(rig.Admin->PostOffice(), rig.Sent);
    CHECK_EQ(std::string("2AC1011400") + "00003C010FC1" + "0D00", MLsystemTests::Rig::Unframe(Last(rig.Sent)));
}

// [Theory] with 3 cases.
TEST(AudioAdminTests, HexTextToBytes)
{
    const std::vector<std::pair<std::string, std::optional<std::string>>> cases = {
        {"01 02 0A 0D", "01020A0D"},
        {"c2 c0 01 ;Kommentar", "C2C001"},
        {"01 0G", std::nullopt},
    };
    for (const auto& c : cases)
    {
        const auto bytes = TMLserverAdmin::HexTextToBytes(c.first, 0x12C);
        CHECK_EQ(c.second, bytes ? std::optional<std::string>(Hex(*bytes)) : std::nullopt);
    }
}

TEST(AudioAdminTests, PokeReceiveTGIR_RejectsWrongLength)
{
    AdminRig rig;
    THROWS(FormatException, rig.Admin->PokeReceiveTGIR("01 02 03"));
}

TEST(AudioAdminTests, PLmsgCtr_OnlyWithConfiguration4678)
{
    AdminRig rig5(5);
    CHECK(rig5.Admin->PLmsgCtr() == nullptr);
    AdminRig rig4(4);
    CHECK(rig4.Admin->PLmsgCtr() != nullptr);
}

TEST(AudioAdminTests, PLmsgCtr_VolumeMessage)
{
    AdminRig rig(4);
    auto& pl = NotNull(rig.Admin->PLmsgCtr());
    rig.Audio().SoundTelegram(&rig.Admin->PostOffice(), UsbObject::Sound, {0x14, 0x00, 0x00, 0x00});
    // Event +0x58 -> TriggerVolume -> send immediately; volume 0x14 -> PL 0x50.
    CHECK_EQ(std::string("6007FA30D06580501461"), Last(rig.Sent));
    CHECK_EQ(std::string("30D065805014"), Hex(pl.Message()));
}

TEST(AudioAdminTests, PLmsgCtr_AddBitsMsbFirst)
{
    AdminRig rig(4);
    auto& pl = NotNull(rig.Admin->PLmsgCtr());
    pl.Clear();
    pl.AddBits(4, 3);
    pl.AddBits(1, 1);
    pl.AddBits(0, 4);
    CHECK_EQ(std::string("90"), Hex(pl.Message()));
    CHECK_EQ(0x00, pl.LsToPLAdr(0x80));
    CHECK_EQ(0x07, pl.LsToPLAdr(0x8D));
    CHECK_EQ(0x01, pl.LsToPLAdr(0x99));
}

TEST(AudioAdminTests, PostOffice_InitialisationFlow)
{
    AdminRig rig;
    auto& proxy = rig.Admin->PostOffice().USBproxy();
    int initChanges = 0;
    rig.Admin->PostOffice().OnInitChanged += [&](TObject*) { initChanges++; };
    proxy.SetInitialised(true);
    CHECK(proxy.Initialising());
    // Start delay elapsed -> STR/ML (without box: only warning "Not connected").
    MLsystemTests::Rig::Elapse();
    proxy.SimulateReceive({0x60, 0x04, 0x01, 0x01, 0x00, 0x2A, 0x61});
    CHECK_EQ(0x2A, proxy.NodeAddress());
    CHECK_EQ(0x2A, rig.Admin->MLsystem().Node());
    CHECK(!proxy.Initialised());
    proxy.SimulateReceive({0x60, 0x05, 0x49, 0x01, 0x30, 0x01, 0x03, 0x61});
    CHECK(proxy.Initialised());
    CHECK(rig.Admin->PostOffice().Initialised());
    CHECK_EQ(0x0130, proxy.FirmSWver());
    CHECK_EQ(3, proxy.BLHWVersion());
    CHECK_EQ(2, initChanges);
    // prPstOffInitChanged writes hardware and firmware.
    CHECK(Contains(rig.Writes, "BLHWVersion=3"));
    CHECK(Contains(rig.Writes, "FirmSWver=304"));
}

TEST(AudioAdminTests, PostOffice_IgnoresTelegramsBeforeReady)
{
    AdminRig rig;
    std::vector<bool> keys;
    rig.Admin->PostOffice().OnKey += [&](TObject*, bool granted) { keys.push_back(granted); };
    rig.Admin->PostOffice().USBproxy().SimulateReceive({0x60, 0x02, 0x44, 0x02, 0x61});
    CHECK(keys.empty());
}

TEST(AudioAdminTests, PostOffice_IrPackingAndKeyDeny)
{
    AdminRig rig;
    auto& proxy = rig.Admin->PostOffice().USBproxy();
    proxy.SetInitialised(true);
    MLsystemTests::Rig::Elapse();
    proxy.SimulateReceive({0x60, 0x04, 0x01, 0x01, 0x00, 0x2A, 0x61});
    proxy.SimulateReceive({0x60, 0x05, 0x49, 0x01, 0x30, 0x01, 0x03, 0x61});
    Strings irs;
    std::vector<bool> keys;
    rig.Admin->PostOffice().OnReceiveTGIR += [&](TObject*, const std::vector<uint8_t>& ir) { irs.push_back(Hex(ir)); };
    rig.Admin->PostOffice().OnKey += [&](TObject*, bool granted) { keys.push_back(granted); };
    proxy.SimulateReceive({0x60, 0x05, 0x02, 0x00, 0x01, 0x07, 0x60, 0x61});
    CHECK_EQ(Strings{"00010060"}, irs);
    proxy.SimulateReceive({0x60, 0x02, 0x44, 0x02, 0x61});
    CHECK_EQ(std::vector<bool>{false}, keys);
}

TEST(AudioAdminTests, ProxyOptionData_NoneOutsideRange)
{
    CHECK(!TUSBMLproxy::OptionData(0).has_value());
}

// Destructor 0x421029c and the destructors of the sub-objects run without box; the queue of the state stack is empty.
TEST(AudioAdminTests, Dispose_FreesTheSubObjects)
{
    TMLserverSettings registry;
    TMLserverAdmin admin(false, false, true, true, 500, 1, 0x29, true, false, 4, 1, 0, false, true, registry);
    admin.Dispose();
    CHECK(MLsystemTests::Queue(admin.StateStack()).empty());
}
