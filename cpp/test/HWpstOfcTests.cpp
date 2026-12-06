// C++ port of HWpstOfcTests.cs.
#include "TestRunner.h"

#include "HWpstOfc.h"
#include "MLsystemTests.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <vector>

using namespace mlsrv;

// USB frames as the post office sends them (without box: debug line "TX FAIL(2): ... [Raw ...]").
namespace {

std::vector<uint8_t> Transmitted(UsbService service, UsbObject obj, const std::vector<uint8_t>& data = {})
{
    auto postOffice = MLsystemTests::Rig::NewPostOffice();
    std::vector<std::string> sent;
    MLsystemTests::Rig::Capture(*postOffice, sent);
    postOffice->Transmit(service, obj, data);
    return sent.empty() ? std::vector<uint8_t>() : testrunner::FromHex(sent.back());
}

} // namespace

TEST(HWpstOfcTests, Transmit_GetVersion)
{
    CHECK_EQ((std::vector<uint8_t>{0x60, 0x01, 0x29, 0x61}), Transmitted(UsbService::Rd, UsbObject::Versions));
}

TEST(HWpstOfcTests, Transmit_MlStart)
{
    CHECK_EQ((std::vector<uint8_t>{0x60, 0x03, 0x80, 0x12, 0xFF, 0x61}), Transmitted(UsbService::Str, UsbObject::Ml, {0x12, 0xFF}));
}

TEST(HWpstOfcTests, Transmit_Option1)
{
    CHECK_EQ((std::vector<uint8_t>{0x60, 0x05, 0xF6, 0x02, 0xC0, 0xC1, 0x80, 0x61}),
        Transmitted(UsbService::Wr, UsbObject::Option, {0x02, 0xC0, 0xC1, 0x80}));
}

// Flashing (TBLactiveFlash, TUSBMLproxy 0x41ce2bc): the box answers every STR/WR Flash with INF/Flash, byte 0 = 0 OK.
namespace {

const std::vector<uint8_t> FlashOk = {0x60, 0x02, 0x10, 0x00, 0x61};

class FlashRig
{
public:
    std::vector<std::string> Sent;
    std::vector<std::string> Warnings;
    std::vector<std::string> Messages;
    std::vector<uint8_t> Errors;
    std::unique_ptr<THWpostOffice> PostOffice = MLsystemTests::Rig::NewPostOffice();
    std::string File;

    FlashRig(std::initializer_list<const char*> lines)
    {
        static int number = 0;
        File = (std::filesystem::temp_directory_path() / ("mlsrv_flash_" + std::to_string(++number) + ".hex")).string();
        {
            std::ofstream out(File, std::ios::trunc);
            for (auto line : lines)
                out << line << "\r\n";
        }
        MLsystemTests::Rig::Capture(*PostOffice, Sent);
        MLsystemTests::Rig::Ready(*PostOffice);
        PostOffice->OnWarning += [this](TObject*, int code, const std::string& text) {
            char hex[8];
            std::snprintf(hex, sizeof hex, "%02X", code);
            Warnings.push_back(std::string(hex) + ":" + text);
        };
        Flash().OnMessage += [this](TObject*, const std::string& text) { Messages.push_back(text); };
        Flash().OnError += [this](TObject*, uint8_t code) { Errors.push_back(code); };
        Sent.clear();
    }

    ~FlashRig()
    {
        PostOffice->Destroy();
        PostOffice.reset();
        std::error_code ignored; // FlashCancel leaves the file open, as in the original.
        std::filesystem::remove(File, ignored);
    }

    FlashRig(const FlashRig&) = delete;
    FlashRig& operator=(const FlashRig&) = delete;

    TBLactiveFlash& Flash() { return PostOffice->USBproxy().Flash(); }
    void Receive(const std::vector<uint8_t>& frame) { PostOffice->USBproxy().SimulateReceive(frame); }
    bool Warned(const std::string& text) const { return std::find(Warnings.begin(), Warnings.end(), text) != Warnings.end(); }
};

} // namespace

TEST(HWpstOfcTests, Flash_SingleBytes_Activate)
{
    FlashRig rig{"V0102 test", ":02010000ABCD85", ":00000001FF"};
    int count = -1;
    rig.Flash().OnFlashEnd([&count](TObject*, int n) {
        count = n;
        return false; // activate
    });
    int stopAck = 0;
    rig.PostOffice->USBproxy().OnFlashStopAck += [&stopAck](TObject*) { stopAck++; };

    rig.Flash().FlashHex(rig.File, 0, false);
    CHECK_EQ((std::vector<std::string>{"60019061"}), rig.Sent); // STR/Flash
    rig.Receive(FlashOk);
    rig.Receive(FlashOk);
    CHECK_EQ((std::vector<std::string>{"60019061", "6004F00100AB61", "6004F00101CD61"}), rig.Sent);
    rig.Receive(FlashOk);
    CHECK_EQ(2, count);
    CHECK_EQ(std::string("6001B061"), rig.Sent.back()); // STP/Flash activates the new program
    CHECK(std::find(rig.Messages.begin(), rig.Messages.end(), "Activating new program in USB device") != rig.Messages.end());
    rig.Receive(FlashOk);
    CHECK_EQ(1, stopAck);
    CHECK(rig.Errors.empty());
}

TEST(HWpstOfcTests, Flash_Extended_BlocksAndBaseAddress_CancelWithoutHandler)
{
    FlashRig rig{":0302000011223395", ":0103000044B8", ":00000001FF"};

    rig.Flash().FlashHex(rig.File, 0x1000, true);
    rig.Receive(FlashOk);
    rig.Receive(FlashOk);
    rig.Receive(FlashOk);
    // Contiguous bytes in one FlashExtended block; the byte at the gap starts the next block.
    CHECK_EQ((std::vector<std::string>{"60019061", "6006F4120011223361", "6004F413004461"}), rig.Sent);
    CHECK_EQ(std::string("Flash has been cancelled"), rig.Messages.back());
    CHECK(rig.Errors.empty());
}

TEST(HWpstOfcTests, Flash_ChecksumError)
{
    FlashRig rig{":02010000ABCD86"};

    rig.Flash().FlashHex(rig.File, 0, false);
    rig.Receive(FlashOk);
    CHECK_EQ((std::vector<std::string>{"60019061"}), rig.Sent);
    CHECK_EQ((std::vector<uint8_t>{7}), rig.Errors);
    CHECK(rig.Warned("25:Checksum Error in HEX file: \":02010000ABCD86\""));
}

TEST(HWpstOfcTests, Flash_SyntaxError)
{
    FlashRig rig{":0201000XABCD85"};

    rig.Flash().FlashHex(rig.File, 0, false);
    rig.Receive(FlashOk);
    CHECK_EQ((std::vector<uint8_t>{6}), rig.Errors);
}

TEST(HWpstOfcTests, Flash_ByteError_FromBox)
{
    FlashRig rig{":02010000ABCD85"};

    rig.Flash().FlashHex(rig.File, 0, false);
    rig.Receive({0x60, 0x02, 0x10, 0x01, 0x61});
    CHECK_EQ((std::vector<uint8_t>{1}), rig.Errors);
}

TEST(HWpstOfcTests, Flash_Timeout)
{
    FlashRig rig{":02010000ABCD85"};

    rig.Flash().FlashHex(rig.File, 0, false);
    TTimer::ProcessTimers(TickCount64() + 11001);
    CHECK(rig.Warned("25:Flash byte Write response TIMEOUT"));
    CHECK_EQ((std::vector<uint8_t>{3}), rig.Errors);
}

TEST(HWpstOfcTests, Flash_Cancel)
{
    FlashRig rig{":02010000ABCD85"};

    rig.Flash().FlashHex(rig.File, 0, false);
    rig.Flash().FlashCancel();
    CHECK_EQ(std::string("Flash has been cancelled"), rig.Messages.back());
    rig.Flash().FlashHex(rig.File, 0, false); // not active any more: starts again
    CHECK_EQ((std::vector<std::string>{"60019061", "60019061"}), rig.Sent);
}

TEST(HWpstOfcTests, Flash_MissingFile)
{
    FlashRig rig{};

    rig.Flash().FlashHex(rig.File + ".none", 0, false);
    CHECK(rig.Sent.empty());
    CHECK(rig.Warned("25:FlashHex: Hex file does not exist"));
}
