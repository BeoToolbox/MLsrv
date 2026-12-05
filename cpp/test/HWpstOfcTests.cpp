// C++ port of HWpstOfcTests.cs.
#include "TestRunner.h"

#include "HWpstOfc.h"
#include "MLsystemTests.h"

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
