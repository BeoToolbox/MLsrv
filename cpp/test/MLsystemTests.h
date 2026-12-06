// C++ port of the shared parts of MLsystemTests.cs (internal class Rig and MasterAnswer), used by MLgenDevTests,
// PCdevicesTests and AudioAdminTests.
#pragma once

#include "TestRunner.h"

#include "HWpstOfc.h"
#include "MLsrvAdm.h"
#include "MLsrvSSK.h"
#include "MLsystem.h"

#include <memory>
#include <sstream>
#include <string>
#include <vector>

namespace MLsystemTests {

using namespace mlsrv;

class Rig
{
public:
    // C++ port: the lists are declared first, so that they outlive the objects whose events fill them.
    std::vector<std::string> sent;
    std::vector<std::string> Warnings;
    THWpostOffice PostOffice{false, false, true, true, 500, 1, 0x29, 3};
    TMLserverStateStack Stack{&PostOffice};
    TMLserverSettings Settings;
    TMLsystem System;

    explicit Rig(int conf = 3) : System(false, &PostOffice, &Stack, conf, false, true, Settings)
    {
        Capture(PostOffice, sent);
        PostOffice.OnWarning += [this](TObject*, int code, const std::string& text) {
            Warnings.push_back(std::to_string(code) + ":" + text);
        };
        Ready(PostOffice);
        Sent().clear();
        Warnings.clear();
    }

    // Sent telegrams; first the box reports TxBufFree until the queued WR/ML telegrams are out.
    std::vector<std::string>& Sent()
    {
        Drain(PostOffice, sent);
        return sent;
    }

    // The box reports TxBufFree (INF/MLstatus) until no queued WR/ML telegram is left.
    static void Drain(THWpostOffice& postOffice, const std::vector<std::string>& sent)
    {
        for (auto n = sent.size() + 1; n != sent.size();)
        {
            n = sent.size();
            postOffice.USBproxy().SimulateReceive({0x60, 0x04, 0x01, 0x01, 0x01, 0xFF, 0x61});
        }
    }

    Rig(const Rig&) = delete;
    Rig& operator=(const Rig&) = delete;

    // Sent telegrams: with debug on, WritePipe writes every frame without box as "TX FAIL(2): ... [Raw XX XX ...]".
    static void Capture(THWpostOffice& postOffice, std::vector<std::string>& sent)
    {
        postOffice.OnDebug += [&sent](TObject*, const std::string& line) {
            const auto fail = line.find("TX FAIL(2): ");
            const auto raw = line.rfind("[Raw ");
            if (fail == std::string::npos || raw == std::string::npos)
                return;
            std::string hex;
            for (auto i = raw + 5; i < line.size() && line[i] != ']'; i++)
                if (line[i] != ' ')
                    hex += line[i];
            sent.push_back(hex);
        };
        postOffice.SetDebug(true);
    }

    // Initialisation as the box answers it (STR/ML -> MLstatus, RD/Versions -> Versions, READY): from then on WR/ML
    // telegrams leave the queue as long as the box reports TxBufFree. Node address 0xFF (none) as without box.
    static void Ready(THWpostOffice& postOffice)
    {
        auto& proxy = postOffice.USBproxy();
        proxy.SetInitialised(true);
        Elapse();
        proxy.SimulateReceive({0x60, 0x04, 0x41, 0x01, 0x01, 0xFF, 0x61});
        proxy.SimulateReceive({0x60, 0x05, 0x49, 0x01, 0x30, 0x01, 0x03, 0x61});
    }

    // Post office with the default values of MLsrvRegistrySettingsRead, without box.
    static std::unique_ptr<THWpostOffice> NewPostOffice(uint8_t conf = 3)
    {
        return std::make_unique<THWpostOffice>(false, false, true, true, 500, 1, 0x29, conf);
    }

    // ML telegram in the USB frame WR/ML (60, length, service|object, data, 61).
    static std::string Ml(const std::vector<uint8_t>& tg)
    {
        std::vector<uint8_t> frame = {0x60, static_cast<uint8_t>(tg.size() + 1),
            static_cast<uint8_t>(static_cast<uint8_t>(UsbService::Wr) | static_cast<uint8_t>(UsbObject::Ml))};
        frame.insert(frame.end(), tg.begin(), tg.end());
        frame.push_back(0x61);
        return testrunner::Hex(frame);
    }

    // ML telegram of a sent USB frame.
    static std::string Unframe(const std::string& frame) { return frame.substr(6, frame.size() - 8); }

    // ML telegram as hex in the USB frame WR/ML.
    static std::string Ml(const std::string& hex) { return Ml(testrunner::FromHex(hex)); }

    static void Elapse() { TTimer::ProcessTimers(TickCount64() + 600000); }

    // Time passes in steps of 10 ms; the box answers every WR/ML telegram at once (TxBufFree), as the real box does
    // within milliseconds.
    void Pass(int64_t ms)
    {
        const auto start = TickCount64();
        for (int64_t t = 10; t <= ms; t += 10)
        {
            Sent();
            TTimer::ProcessTimers(start + t);
        }
        Sent();
    }
};

// The queue of the state stack is an internal field in the original (+0x2c); the tests read it from GetText (+0x48),
// one line per waiting request after the heading.
inline std::vector<std::string> Queue(TMLserverStateStack& stack)
{
    std::string text;
    stack.GetText(text);
    std::istringstream in(text);
    std::vector<std::string> lines;
    std::string line;
    std::getline(in, line);
    while (std::getline(in, line))
    {
        if (!line.empty() && line.back() == '\r')
            line.pop_back();
        if (!line.empty())
            lines.push_back(line);
    }
    return lines;
}

// Master's reply to the query: status 0x14, payload 0x04, byte 9 = 4.
inline std::vector<uint8_t> MasterAnswer(uint8_t to, uint8_t master)
{
    return {to, master, 0x01, 0x14, 0x00, 0x00, 0x00, 0x04, 0x03, 0x04, 0x01, 0x01, 0x00};
}

} // namespace MLsystemTests
