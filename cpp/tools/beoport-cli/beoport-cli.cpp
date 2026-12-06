// C++ port of dotnet/tools/BeoPort.Cli (Program.cs, Commands.cs, ConsoleUi.cs, MLsrvConfig.cs) in one file.
// Development tool: operates the box directly via the device layer (MLsrv), without BeoIpc.
// Without arguments interactive (log at the top, input at the bottom); otherwise every argument is a command, run in
// order, then the program ends. Example: beoport-cli "/radio" "/wait 3000" "/status"
// C++ port: uses MLsrv only through its C interfaces (mlsrv.h, mlsrvcontrol.h); calls of mlsrv.h on the admin run in
// the box thread of MLsrvControl (mlsrvcontrol_Post), as in C# (control.Post).
#include "mlsrv.h"
#include "mlsrvcontrol.h"

#include <algorithm>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iostream>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <regex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#ifdef _WIN32
#define NOMINMAX
#include <windows.h>
#include <io.h>
#else
#include <poll.h>
#include <sys/ioctl.h>
#include <termios.h>
#include <unistd.h>
#endif

namespace {

// ---- helpers ----

std::string Lower(std::string s)
{
    for (auto& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

bool EqualsIgnoreCase(const std::string& a, const std::string& b)
{
    return Lower(a) == Lower(b);
}

bool StartsWithIgnoreCase(const std::string& s, const std::string& prefix)
{
    return s.size() >= prefix.size() && EqualsIgnoreCase(s.substr(0, prefix.size()), prefix);
}

std::string Trim(const std::string& s)
{
    const auto b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos)
        return "";
    return s.substr(b, s.find_last_not_of(" \t\r\n") - b + 1);
}

std::vector<std::string> Split(const std::string& s)
{
    std::vector<std::string> parts;
    std::istringstream in(s);
    for (std::string part; std::getline(in, part, ' ');)
        if (!part.empty())
            parts.push_back(part);
    return parts;
}

std::string Join(const std::vector<std::string>& parts, const std::string& separator, size_t from = 0)
{
    std::string text;
    for (size_t i = from; i < parts.size(); i++)
        text += (i > from ? separator : "") + parts[i];
    return text;
}

std::string PadRight(const std::string& s, size_t width)
{
    return s.size() >= width ? s : s + std::string(width - s.size(), ' ');
}

std::string HexByte(int value)
{
    char text[8];
    std::snprintf(text, sizeof text, "%02X", value & 0xFF);
    return text;
}

std::string HexNumber(int value)
{
    char text[16];
    std::snprintf(text, sizeof text, "%X", value);
    return text;
}

// UTF-8 <-> code points (the input line works on code points, as C# on chars).
std::u32string FromUtf8(const std::string& s)
{
    std::u32string out;
    for (size_t i = 0; i < s.size();)
    {
        const auto c = static_cast<unsigned char>(s[i]);
        const int n = c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4;
        char32_t cp = n == 1 ? c : n == 2 ? c & 0x1F : n == 3 ? c & 0x0F : c & 0x07;
        for (int k = 1; k < n && i + k < s.size(); k++)
            cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
        out += cp;
        i += n;
    }
    return out;
}

std::string ToUtf8(const std::u32string& s)
{
    std::string out;
    for (const auto cp : s)
    {
        if (cp < 0x80)
            out += static_cast<char>(cp);
        else if (cp < 0x800)
        {
            out += static_cast<char>(0xC0 | (cp >> 6));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            out += static_cast<char>(0xE0 | (cp >> 12));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else
        {
            out += static_cast<char>(0xF0 | (cp >> 18));
            out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    return out;
}

// C#: MlSource enum (MLsrvTyp); a value without name prints as number, as C# enum ToString.
std::string SourceName(uint8_t source)
{
    static const std::map<int, const char*> names = {
        {0x00, "Ma"}, {0x01, "NonConfSub"}, {0x0A, "VTuner"}, {0x0B, "VTuner1"}, {0x14, "VTape"}, {0x15, "VTape1"},
        {0x16, "VTape2"}, {0x1E, "VSat"}, {0x1F, "VSat1"}, {0x28, "VCd"}, {0x29, "VCd1"}, {0x2A, "VCd2"}, {0x32, "VAux"},
        {0x33, "VAux1"}, {0x3C, "VCamera"}, {0x3D, "VCamcorder"}, {0x3E, "VDoorCamera"}, {0x46, "VPc"}, {0x47, "VPc1"},
        {0x6E, "ATuner"}, {0x6F, "ATuner1"}, {0x78, "ATape"}, {0x79, "ATape1"}, {0x7A, "NMusic"}, {0x8C, "ACd"},
        {0x8D, "ACd1"}, {0x96, "AAux"}, {0x97, "AAux1"}, {0xA0, "APhono"}, {0xA1, "NRadio"}, {0xFF, "SubAll"},
    };
    const auto it = names.find(source);
    return it != names.end() ? it->second : std::to_string(source);
}

// ---- TMLserverConfig (MLsrvConfig.cs) ----

std::string Base64Encode(const std::vector<uint8_t>& data)
{
    static const char* table = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    for (size_t i = 0; i < data.size(); i += 3)
    {
        const uint32_t n = (data[i] << 16) | (i + 1 < data.size() ? data[i + 1] << 8 : 0) | (i + 2 < data.size() ? data[i + 2] : 0);
        out += table[(n >> 18) & 63];
        out += table[(n >> 12) & 63];
        out += i + 1 < data.size() ? table[(n >> 6) & 63] : '=';
        out += i + 2 < data.size() ? table[n & 63] : '=';
    }
    return out;
}

std::vector<uint8_t> Base64Decode(const std::string& text)
{
    std::vector<uint8_t> out;
    uint32_t buffer = 0;
    int bits = 0;
    for (const char c : text)
    {
        int v;
        if (c >= 'A' && c <= 'Z') v = c - 'A';
        else if (c >= 'a' && c <= 'z') v = c - 'a' + 26;
        else if (c >= '0' && c <= '9') v = c - '0' + 52;
        else if (c == '+') v = 62;
        else if (c == '/') v = 63;
        else continue;
        buffer = (buffer << 6) | static_cast<uint32_t>(v);
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            out.push_back(static_cast<uint8_t>(buffer >> bits));
        }
    }
    return out;
}

/// <summary>
/// Rebuild-specific: configuration file of BeoPort.Cli (BeoIpcML reads CompatibilityMode from the same file).
/// C++ port: JSON read and written here (C#: System.Text.Json), in the same layout.
/// </summary>
class TMLserverConfig
{
public:
    static constexpr const char* Root = "Software\\Bang & Olufsen\\";

    // MLsrv keys (TMLserverSettings.BeoLinkPC/BeoLinkMedia, MLsrvAdm.h).
    static constexpr const char* BeoLinkPC = "SOFTWARE\\Bang & Olufsen\\BeoLink PC";
    static constexpr const char* BeoLinkMedia = "Software\\Bang & Olufsen\\BeoLinkMedia";

    /// <summary>File in ApplicationData (Windows %APPDATA%, Linux ~/.config).</summary>
    static std::filesystem::path FilePath()
    {
#ifdef _WIN32
        // wide: the path may contain non-ANSI characters
        wchar_t* base = nullptr;
        size_t length = 0;
        std::filesystem::path dir = _wdupenv_s(&base, &length, L"APPDATA") == 0 && base != nullptr ? std::filesystem::path(base)
                                                                                                   : std::filesystem::path(".");
        std::free(base);
#else
        const char* xdg = std::getenv("XDG_CONFIG_HOME");
        const char* home = std::getenv("HOME");
        std::filesystem::path dir = xdg != nullptr && *xdg != 0 ? std::filesystem::path(xdg)
                                  : std::filesystem::path(home != nullptr ? home : ".") / ".config";
#endif
        return dir / "Bang & Olufsen" / "BeoPort" / "beoport.config.json";
    }

    /// <summary>true = behave as the original (TMLcentralSources.OriginalCompatibility).</summary>
    bool CompatibilityMode = false;

    /// <summary>Integer values, "BeoLink PC\UseUSB" (key relative to Software\Bang &amp; Olufsen); keys compared case-insensitively.</summary>
    std::vector<std::pair<std::string, int>> Values;

    /// <summary>Binary values, as Values.</summary>
    std::vector<std::pair<std::string, std::vector<uint8_t>>> Binaries;

    static TMLserverConfig Load()
    {
        TMLserverConfig config;
        std::ifstream in(FilePath(), std::ios::binary);
        if (!in)
            return config;
        std::stringstream text;
        text << in.rdbuf();
        Parser parser{text.str()};
        parser.Object([&](const std::string& name) {
            if (name == "CompatibilityMode")
                config.CompatibilityMode = parser.Bool();
            else if (name == "Values")
                parser.Object([&](const std::string& key) { config.SetValue(key, static_cast<int>(parser.Number())); });
            else if (name == "Binaries")
                parser.Object([&](const std::string& key) { config.SetBinary(key, Base64Decode(parser.String())); });
            else
                parser.Skip();
        });
        return config;
    }

    void Save() const
    {
        std::lock_guard<std::mutex> lock(Lock());
        std::filesystem::create_directories(FilePath().parent_path());
        std::ofstream out(FilePath(), std::ios::binary | std::ios::trunc);
        out << "{\n  \"CompatibilityMode\": " << (CompatibilityMode ? "true" : "false") << ",\n  \"Values\": {";
        for (size_t i = 0; i < Values.size(); i++)
            out << (i > 0 ? "," : "") << "\n    " << Quote(Values[i].first) << ": " << Values[i].second;
        out << (Values.empty() ? "" : "\n  ") << "},\n  \"Binaries\": {";
        for (size_t i = 0; i < Binaries.size(); i++)
            out << (i > 0 ? "," : "") << "\n    " << Quote(Binaries[i].first) << ": " << Quote(Base64Encode(Binaries[i].second));
        out << (Binaries.empty() ? "" : "\n  ") << "}\n}";
    }

    std::optional<int> Value(const std::string& key) const
    {
        for (const auto& [k, v] : Values)
            if (EqualsIgnoreCase(k, key))
                return v;
        return std::nullopt;
    }

    void SetValue(const std::string& key, int value)
    {
        for (auto& [k, v] : Values)
            if (EqualsIgnoreCase(k, key))
            {
                v = value;
                return;
            }
        Values.emplace_back(key, value);
    }

    void SetBinary(const std::string& key, std::vector<uint8_t> value)
    {
        for (auto& [k, v] : Binaries)
            if (EqualsIgnoreCase(k, key))
            {
                v = std::move(value);
                return;
            }
        Binaries.emplace_back(key, std::move(value));
    }

    /// <summary>
    /// Load all values of the keys BeoLink PC and BeoLinkMedia into settings and store its writes.
    /// C++ port: this object must live as long as settings (callback context).
    /// </summary>
    void Attach(mlsrv_TMLserverSettings* settings)
    {
        for (const auto* key : {BeoLinkPC, BeoLinkMedia})
        {
            const auto prefix = Relative(key) + "\\";
            for (const auto& [id, value] : Values)
                if (StartsWithIgnoreCase(id, prefix))
                    mlsrv_TMLserverSettings_Load(settings, key, id.substr(prefix.size()).c_str(), value);
            for (const auto& [id, value] : Binaries)
                if (StartsWithIgnoreCase(id, prefix))
                    mlsrv_TMLserverSettings_Load_2(settings, key, id.substr(prefix.size()).c_str(), value.data(), static_cast<int32_t>(value.size()));
        }
        mlsrv_TMLserverSettings_OnWriteInteger(settings, [](void* ctx, const char* key, const char* name, int32_t value) {
            auto self = static_cast<TMLserverConfig*>(ctx);
            {
                std::lock_guard<std::mutex> lock(Lock());
                self->SetValue(Relative(key) + "\\" + name, value);
            }
            self->Save();
        }, this);
        mlsrv_TMLserverSettings_OnWriteBinary(settings, [](void* ctx, const char* key, const char* name, const uint8_t* value, int32_t length) {
            auto self = static_cast<TMLserverConfig*>(ctx);
            {
                std::lock_guard<std::mutex> lock(Lock());
                self->SetBinary(Relative(key) + "\\" + name, std::vector<uint8_t>(value, value + length));
            }
            self->Save();
        }, this);
    }

    // "SOFTWARE\Bang & Olufsen\BeoLink PC" → "BeoLink PC".
    static std::string Relative(std::string key)
    {
        key.erase(0, key.find_first_not_of('\\'));
        return StartsWithIgnoreCase(key, Root) ? key.substr(std::string(Root).size()) : key;
    }

private:
    static std::mutex& Lock()
    {
        static std::mutex lock;
        return lock;
    }

    static std::string Quote(const std::string& s)
    {
        std::string out = "\"";
        for (const char c : s)
        {
            if (c == '"' || c == '\\')
                out += '\\';
            out += c;
        }
        return out + "\"";
    }

    // Minimal JSON reader for the layout above.
    struct Parser
    {
        const std::string& text;
        size_t pos = 0;

        void Space()
        {
            while (pos < text.size() && std::isspace(static_cast<unsigned char>(text[pos])))
                pos++;
        }

        bool Take(char c)
        {
            Space();
            if (pos < text.size() && text[pos] == c)
            {
                pos++;
                return true;
            }
            return false;
        }

        void Expect(char c)
        {
            if (!Take(c))
                throw std::runtime_error(std::string("beoport.config.json: '") + c + "' expected");
        }

        void Object(const std::function<void(const std::string&)>& member)
        {
            Expect('{');
            if (Take('}'))
                return;
            do
            {
                auto name = String();
                Expect(':');
                member(name);
            } while (Take(','));
            Expect('}');
        }

        std::string String()
        {
            Expect('"');
            std::u32string out;
            while (pos < text.size() && text[pos] != '"')
            {
                if (text[pos] != '\\')
                {
                    const auto start = pos++;
                    while (pos < text.size() && (static_cast<unsigned char>(text[pos]) & 0xC0) == 0x80)
                        pos++;
                    out += FromUtf8(text.substr(start, pos - start));
                    continue;
                }
                const char e = text.at(++pos);
                pos++;
                switch (e)
                {
                    case 'n': out += U'\n'; break;
                    case 't': out += U'\t'; break;
                    case 'r': out += U'\r'; break;
                    case 'b': out += U'\b'; break;
                    case 'f': out += U'\f'; break;
                    case 'u': out += static_cast<char32_t>(std::stoi(text.substr(pos, 4), nullptr, 16)); pos += 4; break;
                    default: out += static_cast<char32_t>(e); break;
                }
            }
            Expect('"');
            return ToUtf8(out);
        }

        double Number()
        {
            Space();
            size_t used = 0;
            const double value = std::stod(text.substr(pos), &used);
            pos += used;
            return value;
        }

        bool Bool()
        {
            Space();
            if (text.compare(pos, 4, "true") == 0) { pos += 4; return true; }
            if (text.compare(pos, 5, "false") == 0) { pos += 5; return false; }
            throw std::runtime_error("beoport.config.json: true or false expected");
        }

        void Skip()
        {
            Space();
            if (pos >= text.size())
                return;
            if (text[pos] == '{')
                Object([&](const std::string&) { Skip(); });
            else if (text[pos] == '[')
            {
                pos++;
                if (!Take(']'))
                {
                    do Skip(); while (Take(','));
                    Expect(']');
                }
            }
            else if (text[pos] == '"')
                String();
            else
                while (pos < text.size() && text[pos] != ',' && text[pos] != '}' && text[pos] != ']')
                    pos++;
        }
    };
};

// ---- ConsoleUi (ConsoleUi.cs) ----

/// <summary>
/// Console layout with ANSI sequences: log in a scroll region at the top, status line and input line fixed at the
/// bottom. Without a terminal (output redirected, commands as arguments) plain line output.
/// </summary>
class ConsoleUi
{
public:
    explicit ConsoleUi(bool interactive)
    {
#ifdef _WIN32
        SetConsoleOutputCP(CP_UTF8);
        const bool terminal = _isatty(_fileno(stdin)) && _isatty(_fileno(stdout));
#else
        const bool terminal = isatty(STDIN_FILENO) && isatty(STDOUT_FILENO);
#endif
        Interactive = interactive && terminal && EnableAnsi();
        if (Interactive)
            Layout();
    }

    /// <summary>Split screen with input line; false = plain line output.</summary>
    bool Interactive = false;

    /// <summary>All further output is also written here (/log save).</summary>
    std::unique_ptr<std::ofstream> File;

    /// <summary>Line into the log region; color as ANSI code (e.g. "32" green), empty = default.</summary>
    void WriteLine(const std::string& text, const std::string& color = "")
    {
        std::lock_guard<std::recursive_mutex> lock(sync);
        if (File)
            *File << text << std::endl;
        if (!Interactive)
        {
            std::cout << text << std::endl;
            return;
        }
        CheckSize();
        const auto line = color.empty() ? text : "\x1b[" + color + "m" + text + "\x1b[0m";
        Write("\x1b[" + std::to_string(height - 2) + ";1H\n" + line + "\x1b[K");
        DrawInput();
    }

    /// <summary>Text of the status line above the input.</summary>
    void SetStatus(const std::string& text)
    {
        std::lock_guard<std::recursive_mutex> lock(sync);
        status = text;
        if (Interactive)
            DrawInput();
    }

    void Clear()
    {
        std::lock_guard<std::recursive_mutex> lock(sync);
        if (Interactive)
            Layout();
    }

    /// <summary>Read one input line with editing, history (↑/↓) and completion (Tab); nullopt at Ctrl+C or end of input.</summary>
    std::optional<std::string> ReadLine(const std::function<std::vector<std::string>(const std::string&)>& complete)
    {
        if (!Interactive)
        {
            std::string line;
            if (!std::getline(std::cin, line))
                return std::nullopt;
            return line;
        }
        RawInput(true);
        auto index = history.size();
        while (true)
        {
            const auto key = ReadKey();
            std::lock_guard<std::recursive_mutex> lock(sync);
            switch (key.Code)
            {
                case Key::Enter:
                {
                    const auto line = input;
                    input.clear();
                    cursor = 0;
                    if (!Trim(ToUtf8(line)).empty() && (history.empty() || history.back() != line))
                        history.push_back(line);
                    DrawInput();
                    RawInput(false);
                    return ToUtf8(line);
                }
                case Key::CtrlC:
                    RawInput(false);
                    return std::nullopt;
                case Key::Backspace:
                    if (cursor > 0)
                        input.erase(--cursor, 1);
                    break;
                case Key::Delete:
                    if (cursor < input.size())
                        input.erase(cursor, 1);
                    break;
                case Key::Left:
                    if (cursor > 0)
                        cursor--;
                    break;
                case Key::Right:
                    if (cursor < input.size())
                        cursor++;
                    break;
                case Key::Home:
                    cursor = 0;
                    break;
                case Key::End:
                    cursor = input.size();
                    break;
                case Key::Escape:
                    input.clear();
                    cursor = 0;
                    break;
                case Key::Up:
                    if (index > 0)
                        SetInput(history[--index]);
                    break;
                case Key::Down:
                    if (index < history.size())
                        SetInput(++index < history.size() ? history[index] : U"");
                    break;
                case Key::Tab:
                    Complete(complete);
                    break;
                case Key::Char:
                    if (key.Char >= 0x20 && key.Char != 0x7F)
                        input.insert(cursor++, 1, key.Char);
                    break;
                case Key::None:
                    break;
            }
            DrawInput();
        }
    }

    /// <summary>Reset the scroll region and leave the cursor below the log.</summary>
    void Close()
    {
        std::lock_guard<std::recursive_mutex> lock(sync);
        if (Interactive)
            Write("\x1b[r\x1b[" + std::to_string(height) + ";1H\x1b[2K");
        File.reset();
    }

private:
    static constexpr const char* Prompt = "> ";
    static constexpr int PromptLength = 2;

    enum class Key { None, Char, Enter, CtrlC, Backspace, Delete, Left, Right, Home, End, Escape, Up, Down, Tab };

    struct KeyInfo
    {
        Key Code = Key::None;
        char32_t Char = 0;
    };

    std::recursive_mutex sync;
    std::vector<std::u32string> history;
    std::u32string input;
    size_t cursor = 0;
    int height = 0, width = 0;
    std::string status;

    static void Write(const std::string& text)
    {
        std::fwrite(text.data(), 1, text.size(), stdout);
        std::fflush(stdout);
    }

    void SetInput(const std::u32string& text)
    {
        input = text;
        cursor = input.size();
    }

    // Complete the word in front of the cursor; with several candidates show them and fill the common prefix.
    void Complete(const std::function<std::vector<std::string>(const std::string&)>& complete)
    {
        const auto text = ToUtf8(input.substr(0, cursor));
        const auto start = text.rfind(' ') == std::string::npos ? 0 : text.rfind(' ') + 1;
        const auto word = text.substr(start);
        std::vector<std::string> candidates;
        for (const auto& c : complete(text))
            if (StartsWithIgnoreCase(c, word) && std::find(candidates.begin(), candidates.end(), c) == candidates.end())
                candidates.push_back(c);
        if (candidates.empty())
            return;
        auto prefix = candidates[0];
        for (size_t i = 1; i < candidates.size(); i++)
        {
            size_t n = 0;
            while (n < prefix.size() && n < candidates[i].size()
                   && std::tolower(static_cast<unsigned char>(prefix[n])) == std::tolower(static_cast<unsigned char>(candidates[i][n])))
                n++;
            prefix.resize(n);
        }
        if (candidates.size() == 1)
            prefix += " ";
        else if (prefix.size() == word.size())
        {
            if (File)
                *File << Join(candidates, "  ") << std::endl;
            Write("\x1b[" + std::to_string(height - 2) + ";1H\n\x1b[90m" + Join(candidates, "  ") + "\x1b[0m\x1b[K");
        }
        const auto wordStart = FromUtf8(text.substr(0, start)).size();
        const auto wordLength = FromUtf8(word).size();
        const auto inserted = FromUtf8(prefix);
        input.replace(wordStart, wordLength, inserted);
        cursor = wordStart + inserted.size();
    }

    void Layout()
    {
        WindowSize(height, width);
        Write("\x1b[2J\x1b[1;" + std::to_string(height - 2) + "r");
        DrawInput();
    }

    void CheckSize()
    {
        int h, w;
        WindowSize(h, w);
        if (h != height || w != width)
            Layout();
    }

    // Status line (inverse) and input line; with a long input only its end is visible.
    void DrawInput()
    {
        auto bar = FromUtf8(" " + status);
        bar.resize(static_cast<size_t>(std::max(width, 0)), U' ');
        const auto room = static_cast<size_t>(std::max(1, width - PromptLength - 1));
        const auto offset = cursor > room ? cursor - room : 0;
        const auto shown = input.substr(offset, std::min(input.size() - offset, room));
        Write("\x1b[" + std::to_string(height - 1) + ";1H\x1b[7m" + ToUtf8(bar) + "\x1b[0m\x1b[" + std::to_string(height)
              + ";1H\x1b[2K\x1b[1m" + Prompt + "\x1b[0m" + ToUtf8(shown) + "\x1b[" + std::to_string(height) + ";"
              + std::to_string(PromptLength + cursor - offset + 1) + "H");
    }

#ifdef _WIN32
    DWORD inputMode = 0;
    bool rawInput = false;

    static void WindowSize(int& h, int& w)
    {
        CONSOLE_SCREEN_BUFFER_INFO info{};
        GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info);
        h = info.srWindow.Bottom - info.srWindow.Top + 1;
        w = info.srWindow.Right - info.srWindow.Left + 1;
    }

    // Windows: switch on ANSI processing of the console (Windows Terminal does it itself, conhost not always).
    static bool EnableAnsi()
    {
        const auto handle = GetStdHandle(STD_OUTPUT_HANDLE);
        DWORD mode = 0;
        return GetConsoleMode(handle, &mode) && SetConsoleMode(handle, mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING);
    }

    // C#: Console.TreatControlCAsInput = true.
    void RawInput(bool on)
    {
        const auto handle = GetStdHandle(STD_INPUT_HANDLE);
        if (on && !rawInput)
        {
            GetConsoleMode(handle, &inputMode);
            SetConsoleMode(handle, inputMode & ~(ENABLE_PROCESSED_INPUT | ENABLE_LINE_INPUT | ENABLE_ECHO_INPUT));
        }
        else if (!on && rawInput)
            SetConsoleMode(handle, inputMode);
        rawInput = on;
    }

    static KeyInfo ReadKey()
    {
        const auto handle = GetStdHandle(STD_INPUT_HANDLE);
        while (true)
        {
            INPUT_RECORD record{};
            DWORD read = 0;
            if (!ReadConsoleInputW(handle, &record, 1, &read))
                return {Key::CtrlC, 0};
            if (read == 0 || record.EventType != KEY_EVENT || !record.Event.KeyEvent.bKeyDown)
                continue;
            const auto& k = record.Event.KeyEvent;
            const bool ctrl = (k.dwControlKeyState & (LEFT_CTRL_PRESSED | RIGHT_CTRL_PRESSED)) != 0;
            switch (k.wVirtualKeyCode)
            {
                case VK_RETURN: return {Key::Enter, 0};
                case VK_BACK: return {Key::Backspace, 0};
                case VK_DELETE: return {Key::Delete, 0};
                case VK_LEFT: return {Key::Left, 0};
                case VK_RIGHT: return {Key::Right, 0};
                case VK_HOME: return {Key::Home, 0};
                case VK_END: return {Key::End, 0};
                case VK_ESCAPE: return {Key::Escape, 0};
                case VK_UP: return {Key::Up, 0};
                case VK_DOWN: return {Key::Down, 0};
                case VK_TAB: return {Key::Tab, 0};
                case 'C': if (ctrl) return {Key::CtrlC, 0}; break;
                default: break;
            }
            if (k.uChar.UnicodeChar != 0)
                return {Key::Char, static_cast<char32_t>(k.uChar.UnicodeChar)};
        }
    }
#else
    termios inputMode{};
    bool rawInput = false;

    static void WindowSize(int& h, int& w)
    {
        winsize size{};
        ioctl(STDOUT_FILENO, TIOCGWINSZ, &size);
        h = size.ws_row;
        w = size.ws_col;
    }

    static bool EnableAnsi() { return true; }

    // C#: Console.TreatControlCAsInput = true; keys without echo and line buffering.
    void RawInput(bool on)
    {
        if (on && !rawInput)
        {
            tcgetattr(STDIN_FILENO, &inputMode);
            auto raw = inputMode;
            raw.c_lflag &= ~static_cast<tcflag_t>(ICANON | ECHO | ISIG);
            raw.c_iflag &= ~static_cast<tcflag_t>(IXON | ICRNL);
            raw.c_cc[VMIN] = 1;
            raw.c_cc[VTIME] = 0;
            tcsetattr(STDIN_FILENO, TCSANOW, &raw);
        }
        else if (!on && rawInput)
            tcsetattr(STDIN_FILENO, TCSANOW, &inputMode);
        rawInput = on;
    }

    static int ReadByte(int timeoutMs)
    {
        if (timeoutMs >= 0)
        {
            pollfd p{STDIN_FILENO, POLLIN, 0};
            if (poll(&p, 1, timeoutMs) <= 0)
                return -1;
        }
        unsigned char c;
        return read(STDIN_FILENO, &c, 1) == 1 ? c : -2;
    }

    static KeyInfo ReadKey()
    {
        const int c = ReadByte(-1);
        switch (c)
        {
            case -2: case 3: return {Key::CtrlC, 0};
            case '\r': case '\n': return {Key::Enter, 0};
            case 0x7F: case 8: return {Key::Backspace, 0};
            case '\t': return {Key::Tab, 0};
            case 0x1B:
            {
                const int b = ReadByte(30);
                if (b != '[' && b != 'O')
                    return {Key::Escape, 0};
                std::string sequence;
                for (int d = ReadByte(30); d >= 0; d = ReadByte(30))
                {
                    sequence += static_cast<char>(d);
                    if (d >= 0x40 && d <= 0x7E)
                        break;
                }
                if (sequence == "A") return {Key::Up, 0};
                if (sequence == "B") return {Key::Down, 0};
                if (sequence == "C") return {Key::Right, 0};
                if (sequence == "D") return {Key::Left, 0};
                if (sequence == "H" || sequence == "1~" || sequence == "7~") return {Key::Home, 0};
                if (sequence == "F" || sequence == "4~" || sequence == "8~") return {Key::End, 0};
                if (sequence == "3~") return {Key::Delete, 0};
                return {Key::None, 0};
            }
            default:
                break;
        }
        if (c < 0x80)
            return {Key::Char, static_cast<char32_t>(c)};
        // UTF-8 sequence
        std::string bytes(1, static_cast<char>(c));
        const int n = c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
        for (int i = 0; i < n; i++)
        {
            const int d = ReadByte(30);
            if (d < 0)
                break;
            bytes += static_cast<char>(d);
        }
        const auto cp = FromUtf8(bytes);
        return {Key::Char, cp.empty() ? 0 : cp[0]};
    }
#endif
};

// ---- Commands (Commands.cs) ----

/// <summary>
/// Command table of the CLI and the box: creates the admin (on the first box command), runs commands typed in or
/// given as arguments and writes the telegram log. User commands go through MLsrvControl (mlsrvcontrol.h), developer
/// commands (/send, /poke, /ir …) directly to MLsrv (mlsrv.h), posted to the box thread of MLsrvControl.
/// </summary>
class Commands
{
public:
    explicit Commands(ConsoleUi& ui) : ui(ui)
    {
        Add("help", {"?"}, "[command]", "Overview, or help on one command", false, [this](const Args& a) { Help(a); });
        Add("exit", {"quit"}, "", "Quit", false, [this](const Args&) { Exit = true; });
        Add("clear", {}, "", "Clear the log area", false, [this](const Args&) { this->ui.Clear(); });
        Add("wait", {}, "<ms>", "Wait (for commands given as arguments)", false,
            [](const Args& a) { std::this_thread::sleep_for(std::chrono::milliseconds(Number(a, 0))); });

        Add("source", {}, "<name>", "Activate a source: " + Join(SourceNames(), ", "), true, [this](const Args& a) { Activate(Arg(a, 0)); });
        for (const auto* name : {"radio", "cd", "aaux", "nmusic", "nradio"})
            Add(name, {}, "", std::string("Activate source ") + name, true, [this, name](const Args&) { Activate(name); });
        Add("standby", {}, "", "Active source to standby", true, [this](const Args&) { mlsrvcontrol_Standby(control); });
        Add("alloff", {}, "", "All devices on the Master Link to standby", true, [this](const Args&) { mlsrvcontrol_AllStandby(control); });
        Add("status", {}, "", "Active source, activator, busy state, link bits, node address", true,
            [this](const Args&) { Box([this](mlsrv_TMLserverAdmin* x) { Status(x); }); });
        Add("key", {}, "<code>", "Key to the active source (hex or decimal)", true,
            [this](const Args& a) { mlsrvcontrol_Key(control, static_cast<uint8_t>(Number(a, 0))); });
        Add("num", {}, "<n>", "Number as digit keys to the active source", true,
            [this](const Args& a) { mlsrvcontrol_Number(control, static_cast<uint8_t>(Number(a, 0))); });

        Add("vol", {}, "+|-|<n>", "Volume", true,
            [this](const Args& a) { Sound(a, mlsrvcontrol_VolumeUp, mlsrvcontrol_VolumeDown, mlsrv_TBOaudio_VolumeChange); });
        Add("bass", {}, "+|-|<n>", "Bass", true,
            [this](const Args& a) { Sound(a, mlsrvcontrol_BassUp, mlsrvcontrol_BassDown, mlsrv_TBOaudio_BassChange); });
        Add("treble", {}, "+|-|<n>", "Treble", true,
            [this](const Args& a) { Sound(a, mlsrvcontrol_TrebleUp, mlsrvcontrol_TrebleDown, mlsrv_TBOaudio_TrebleChange); });
        Add("balance", {}, "+|-|<n>", "Balance", true,
            [this](const Args& a) { Sound(a, mlsrvcontrol_BalanceRight, mlsrvcontrol_BalanceLeft, mlsrv_TBOaudio_BalanceChange); });
        Add("loudness", {}, "on|off", "Loudness", true, [this](const Args& a) {
            const int on = OnOff(a, 0);
            if (SoundOn())
                mlsrvcontrol_SetLoudness(control, on);
        });
        Add("mute", {}, "speaker|hp on|off", "Mute speakers or headphones", true, [this](const Args& a) { Mute(a); });
        Add("sound", {}, "", "Request sound values from the device", true,
            [this](const Args&) {
                if (SoundOn())
                    Box([](mlsrv_TMLserverAdmin* x) { mlsrv_TBOaudio_RequestSound(mlsrv_TMLserverAdmin_get_BOaudio(x)); });
            });
        Add("powerlink", {}, "on|off", "PowerLink power", true, [this](const Args& a) {
            const int on = OnOff(a, 0);
            Box([on](mlsrv_TMLserverAdmin* x) { mlsrv_TBOaudio_SetPowerLinkPower(mlsrv_TMLserverAdmin_get_BOaudio(x), on); });
        });

        Add("ir", {}, "<hex>", "Inject an IR telegram (4 bytes)", true, [this](const Args& a) {
            const auto t = Hex(a);
            Box([t](mlsrv_TMLserverAdmin* x) { mlsrv_TMLserverAdmin_PokeReceiveTGIR(x, t.c_str()); });
        });
        Add("send", {}, "<hex>", "Send an ML telegram", true, [this](const Args& a) {
            const auto t = Hex(a);
            Box([t](mlsrv_TMLserverAdmin* x) { mlsrv_THWpostOffice_TransmitMLasText(mlsrv_TMLserverAdmin_get_PostOffice(x), t.c_str()); });
        });
        Add("poke", {}, "<hex>", "Simulate ML reception", true, [this](const Args& a) {
            const auto t = Hex(a);
            Box([t](mlsrv_TMLserverAdmin* x) { mlsrv_TMLserverAdmin_PokeReceiveTGML(x, t.c_str()); });
        });
        Add("deviceid", {}, "", "Query the box device ID", true, [this](const Args&) {
            Box([](mlsrv_TMLserverAdmin* x) { mlsrv_TUSBMLproxy_RequestDeviceID(mlsrv_THWpostOffice_get_USBproxy(mlsrv_TMLserverAdmin_get_PostOffice(x))); });
        });
        Add("clock", {}, "", "Request the clock", true, [this](const Args&) {
            Box([this](mlsrv_TMLserverAdmin* x) {
                const auto system = mlsrv_TMLserverAdmin_get_MLsystem(x);
                if (auto clock = mlsrv_TMLsystem_get_AutoClock(system))
                    mlsrv_TAutoClock_RequestClock(clock);
                else
                    this->ui.WriteLine("No clock with SystemConfiguration " + std::to_string(mlsrv_TMLsystem_get_SystemConfiguration(system))
                                 + " (only 1, 4, 5, 6, 8).", "31");
            });
        });

        Add("config", {}, "[beoport|bo <name> <value>]", "Show or change settings: BeoPort and B&O system (see /help config)", false,
            [this](const Args& a) { Config(a); });
        Add("restart", {}, "", "Rebuild the admin with the start values", false, [this](const Args&) { Restart(); });
        Add("log", {}, "raw|parsed|off|filter <text>|save [file]", "Control the log output", false, [this](const Args& a) { LogCommand(a); });
    }

    ~Commands() { Stop(); }

    /// <summary>/exit was given.</summary>
    bool Exit = false;

    /// <summary>Run one command line ("/" optional); errors go to the log.</summary>
    void Execute(const std::string& line)
    {
        auto text = Trim(line);
        text.erase(0, text.find_first_not_of('/'));
        const auto parts = Split(text);
        if (parts.empty())
            return;
        const auto* command = Find(parts[0]);
        if (command == nullptr)
        {
            ui.WriteLine("Unknown command: " + parts[0] + " (/help)", "31");
            return;
        }
        try
        {
            if (command->Box)
                EnsureStarted();
            command->Run(Args(parts.begin() + 1, parts.end()));
        }
        catch (const std::exception& ex)
        {
            ui.WriteLine("Error: " + std::string(ex.what()) + "  (" + command->Name + " " + command->ArgsText + ")", "31");
        }
    }

    /// <summary>Candidates for Tab completion of the word in front of the cursor.</summary>
    std::vector<std::string> Complete(const std::string& text) const
    {
        auto trimmed = text;
        trimmed.erase(0, trimmed.find_first_not_of(' '));
        std::vector<std::string> parts;
        std::istringstream in(trimmed);
        for (std::string part; std::getline(in, part, ' ');)
            parts.push_back(part);
        if (!trimmed.empty() && trimmed.back() == ' ')
            parts.emplace_back();
        if (parts.size() <= 1)
        {
            auto first = parts.empty() ? std::string() : parts[0];
            first.erase(0, first.find_first_not_of('/'));
            std::vector<std::string> names;
            for (const auto& c : commands)
            {
                std::vector<std::string> all{c.Name};
                all.insert(all.end(), c.Aliases.begin(), c.Aliases.end());
                for (const auto& n : all)
                    if (StartsWithIgnoreCase(n, first))
                        names.push_back("/" + n);
            }
            return names;
        }
        const auto* command = Find(parts[0]);
        const auto name = command != nullptr ? command->Name : "";
        if (name == "source")
            return SourceNames();
        if (name == "help")
        {
            std::vector<std::string> names;
            for (const auto& c : commands)
                names.push_back(c.Name);
            return names;
        }
        if (name == "config")
        {
            if (parts.size() == 2)
                return {"beoport", "bo"};
            if (parts.size() == 3 && EqualsIgnoreCase(parts[1], "bo"))
            {
                std::vector<std::string> names;
                for (const auto& b : BoValues())
                    names.push_back(b.Name);
                return names;
            }
            if (parts.size() == 3)
            {
                std::vector<std::string> names{"compat"};
                for (const auto& [k, v] : config)
                    names.push_back(k);
                return names;
            }
            if (EqualsIgnoreCase(parts[2], "compat") || EqualsIgnoreCase(parts[2], "loudness"))
                return {"on", "off"};
            return {};
        }
        if (name == "log")
            return {"raw", "parsed", "off", "filter", "save"};
        if (name == "mute" && parts.size() == 2)
            return {"speaker", "hp"};
        if (name == "loudness" || name == "powerlink" || name == "mute")
            return {"on", "off"};
        return {};
    }

    /// <summary>Start the admin when it is not running yet.</summary>
    void EnsureStarted()
    {
        if (admin != nullptr)
            return;
        auto B = [this](const char* name) { return ConfigValue(name) != 0 ? 1 : 0; };
        auto Y = [this](const char* name) { return static_cast<uint8_t>(ConfigValue(name)); };
        attachedConfig = std::make_unique<TMLserverConfig>(TMLserverConfig::Load());
        settings = mlsrv_TMLserverSettings_Create();
        attachedConfig->Attach(settings);
        admin = mlsrv_TMLserverAdmin_Create(B("Debug"), B("DebugAll"), B("UseUSB"), B("UseGrayBox"),
            static_cast<uint16_t>(ConfigValue("DelayInitialise")), 1, Y("LastLegalAdr"), B("LocalTVavailable"), B("ForceType2connections"),
            Y("SystemConfiguration"), Y("InternetSwitch"), Y("OptionsProgramming"), B("DisablePCNavigator"), B("FKeyBox"), settings);
        control = mlsrvcontrol_CreateFromAdmin(admin);
        auto postOffice = mlsrv_TMLserverAdmin_get_PostOffice(admin);
        auto central = mlsrv_TMLserverAdmin_get_CentralSources(admin);
        mlsrv_TMLcentralSources_set_OriginalCompatibility(central, attachedConfig->CompatibilityMode ? 1 : 0);
        // The telegrams come as debug lines "TX: … [Raw …]" / "RX: … [Raw …]" of the USB proxy (only with Debug on).
        auto proxy = reinterpret_cast<mlsrv_TMLServerBaseObject*>(mlsrv_THWpostOffice_get_USBproxy(postOffice));
        mlsrv_TMLServerBaseObject_SetDebug(proxy, 1);
        mlsrv_TMLServerBaseObject_OnDebug(proxy, OnProxyDebug, this);
        mlsrv_THWpostOffice_OnWarning(postOffice, OnWarning, this);
        mlsrv_THWpostOffice_OnConnectedChanged(postOffice, OnStatusChanged, this);
        mlsrv_THWpostOffice_OnInitChanged(postOffice, OnStatusChanged, this);
        mlsrvcontrol_ThreadException(control, OnThreadException, this);
        mlsrvcontrol_SetCallbacks(control, this, nullptr, nullptr, OnSound, nullptr);
        mlsrv_TMLcentralSources_OnActiveSourceChange(central, OnActiveSourceChange, this);
        Box(mlsrv_TMLserverAdmin_Start);
        UpdateStatus();
    }

    /// <summary>Wait until the box thread has processed all commands so far, then stop the admin (at most 400 ms like BeoIpcML).</summary>
    void Stop()
    {
        if (admin == nullptr || control == nullptr)
            return;
        TSignal done;
        Post([&done] { done.Set(); });
        done.Wait(2000);
        TSignal stopped;
        mlsrv_TMLserverAdmin_OnStopped(admin, [](void* ctx, mlsrv_Object*) { static_cast<TSignal*>(ctx)->Set(); }, &stopped);
        Box(mlsrv_TMLserverAdmin_Stop);
        stopped.Wait(400);
        mlsrvcontrol_Destroy(control);
        mlsrv_TMLserverAdmin_Dispose(admin);
        // C++ port: C# leaves admin and settings to the garbage collector.
        mlsrv_TMLserverAdmin_Destroy(admin);
        mlsrv_TMLserverSettings_Destroy(settings);
        admin = nullptr;
        control = nullptr;
        settings = nullptr;
        attachedConfig.reset();
    }

private:
    using Args = std::vector<std::string>;

    struct Command
    {
        std::string Name;
        std::vector<std::string> Aliases;
        std::string ArgsText;
        std::string HelpText;
        bool Box;
        std::function<void(const Args&)> Run;
    };

    struct BoValue
    {
        std::string Name;
        std::string Value;
        int Default;
    };

    // C#: ManualResetEventSlim.
    struct TSignal
    {
        std::mutex Lock;
        std::condition_variable Changed;
        bool IsSet = false;

        void Set()
        {
            {
                std::lock_guard<std::mutex> lock(Lock);
                IsSet = true;
            }
            Changed.notify_all();
        }

        void Wait(int ms)
        {
            std::unique_lock<std::mutex> lock(Lock);
            Changed.wait_for(lock, std::chrono::milliseconds(ms), [this] { return IsSet; });
        }
    };

    ConsoleUi& ui;
    std::vector<Command> commands;
    const std::chrono::steady_clock::time_point clockStart = std::chrono::steady_clock::now();
    std::unique_ptr<TMLserverConfig> attachedConfig;   // C#: local of EnsureStarted, kept by the settings callbacks
    mlsrv_TMLserverSettings* settings = nullptr;
    mlsrv_TMLserverAdmin* admin = nullptr;
    mlsrvcontrol* control = nullptr;
    std::string logMode = "parsed";
    std::string logFilter;

    // Constructor values of TMLserverAdmin (defaults of MLsrvRegistrySettingsRead); changed by /config beoport, effective after /restart.
    std::vector<std::pair<std::string, int>> config = {
        {"Debug", 0}, {"DebugAll", 0}, {"UseUSB", 1}, {"UseGrayBox", 1}, {"DelayInitialise", 500},
        {"LastLegalAdr", 0x29}, {"LocalTVavailable", 1}, {"ForceType2connections", 0}, {"SystemConfiguration", 3},
        {"InternetSwitch", 1}, {"OptionsProgramming", 0}, {"DisablePCNavigator", 0}, {"FKeyBox", 1},
    };

    static const std::vector<std::string>& SourceNames()
    {
        static const std::vector<std::string> names = {"radio", "cd", "atape", "aaux", "nradio", "nmusic", "tv", "vtape", "vtape2", "vaux", "sat", "dvd", "doorcam"};
        return names;
    }

    // Master Link source numbers of SourceNames, in the same order (MlSource ATuner1, ACd1, ATape1, AAux1, NRadio,
    // NMusic, VTuner1, VTape1, VTape2, VAux1, VSat1, VCd1, VDoorCamera).
    static constexpr uint8_t SourceIds[] = {0x6F, 0x8D, 0x79, 0x97, 0xA1, 0x7A, 0x0B, 0x15, 0x16, 0x33, 0x1F, 0x29, 0x3E};

    // /config bo: B&O system values (key BeoLink PC): name → value name and default (TBOaudio).
    static const std::vector<BoValue>& BoValues()
    {
        static const std::vector<BoValue> values = {
            {"volume", "DefaultVolume", 20}, {"bass", "DefaultBass", 0}, {"treble", "DefaultTreble", 0},
            {"balance", "DefaultBalance", 0}, {"loudness", "DefaultLoudness", 0},
        };
        return values;
    }

    static const std::vector<std::string>& ConfigHelp()
    {
        static const std::vector<std::string> lines = {
            "  /config                           Show all settings",
            "  /config beoport <name> <value>    BeoPort settings",
            "      compat on|off                 behave exactly like the original B&O software",
            "      UseUSB, SystemConfiguration … start values of beoport-cli",
            "  /config bo <name> <value>         B&O system settings",
            "      volume, bass, treble, balance, loudness",
            "  Changes take effect after /restart.",
        };
        return lines;
    }

    void Add(const std::string& name, std::vector<std::string> aliases, const std::string& args, const std::string& help, bool box,
             std::function<void(const Args&)> run)
    {
        commands.push_back({name, std::move(aliases), args, help, box, std::move(run)});
    }

    const Command* Find(const std::string& name) const
    {
        for (const auto& c : commands)
        {
            if (EqualsIgnoreCase(c.Name, name))
                return &c;
            for (const auto& a : c.Aliases)
                if (EqualsIgnoreCase(a, name))
                    return &c;
        }
        return nullptr;
    }

    int ConfigValue(const std::string& name) const
    {
        for (const auto& [k, v] : config)
            if (EqualsIgnoreCase(k, name))
                return v;
        throw std::invalid_argument("Unknown setting: " + name);
    }

    // C#: control.Post(command). C++ port: mlsrvcontrol_Post takes a C function; the command travels on the heap.
    void Post(std::function<void()> command)
    {
        mlsrvcontrol_Post(control, [](void* ctx) {
            std::unique_ptr<std::function<void()>> f(static_cast<std::function<void()>*>(ctx));
            (*f)();
        }, new std::function<void()>(std::move(command)));
    }

    // C++ port: C# throws an exception of MLsrv in the action into TMLserverControl.ThreadException; mlsrv.h keeps it for
    // mlsrv_LastError instead, so the action reports it the same way.
    void Box(std::function<void(mlsrv_TMLserverAdmin*)> action)
    {
        auto a = admin;
        Post([this, a, action = std::move(action)] {
            action(a);
            const auto size = mlsrv_LastError(nullptr, 0);
            if (size < 0)
                return;
            std::string message(static_cast<size_t>(size), '\0');
            mlsrv_LastError(message.data(), size);
            message.resize(static_cast<size_t>(size) - 1);
            OnThreadException(this, message.c_str());
        });
    }

    // ---- events from the box thread ----

    static void OnSound(void* ctx)
    {
        auto self = static_cast<Commands*>(ctx);
        const auto c = self->control;
        self->ui.WriteLine("Sound: volume " + std::to_string(mlsrvcontrol_Volume(c)) + ", bass " + std::to_string(mlsrvcontrol_Bass(c))
                           + ", treble " + std::to_string(mlsrvcontrol_Treble(c)) + ", balance " + std::to_string(mlsrvcontrol_Balance(c))
                           + ", loudness " + (mlsrvcontrol_Loudness(c) ? "on" : "off"), "1");
    }

    static void OnThreadException(void* ctx, const char* message)
    {
        static_cast<Commands*>(ctx)->ui.WriteLine(std::string("Error: ") + (message != nullptr ? message : ""), "31");
    }

    static void OnStatusChanged(void* ctx, mlsrv_Object*)
    {
        static_cast<Commands*>(ctx)->UpdateStatus();
    }

    static void OnActiveSourceChange(void* ctx, mlsrv_Object*, uint8_t source)
    {
        auto self = static_cast<Commands*>(ctx);
        self->ui.WriteLine("== Source: " + SourceName(source), "1;35");
        self->UpdateStatus();
    }

    static void OnWarning(void* ctx, mlsrv_Object*, int32_t code, const char* text)
    {
        static_cast<Commands*>(ctx)->ui.WriteLine("WARNING " + std::to_string(code) + ": " + (text != nullptr ? text : ""), "33");
    }

    static void OnProxyDebug(void* ctx, mlsrv_Object*, const char* line)
    {
        static const std::regex telegramLine(R"(: (TX|RX): (?!IGNORING).*\[Raw ([0-9A-F ]*)\]$)");
        std::cmatch m;
        if (line == nullptr || !std::regex_search(line, m, telegramLine))
            return;
        std::vector<uint8_t> bytes;
        std::istringstream hex(m[2].str());
        std::string b;
        while (hex >> b)
            bytes.push_back(static_cast<uint8_t>(std::stoi(b, nullptr, 16)));
        static_cast<Commands*>(ctx)->Log(m[1].str(), bytes);
    }

    // ---- commands ----

    void Help(const Args& args)
    {
        if (!args.empty())
        {
            auto name = args[0];
            name.erase(0, name.find_first_not_of('/'));
            const auto* c = Find(name);
            if (c == nullptr)
                throw std::invalid_argument("Unknown command: " + args[0]);
            const auto aliases = c->Aliases.empty() ? "" : "  (also /" + Join(c->Aliases, ", /") + ")";
            ui.WriteLine("/" + c->Name + " " + c->ArgsText + aliases, "1");
            ui.WriteLine("  " + c->HelpText);
            if (c->Name == "config")
                for (const auto& line : ConfigHelp())
                    ui.WriteLine(line);
            return;
        }
        for (const auto& c : commands)
            ui.WriteLine("  " + PadRight("/" + c.Name + " " + c.ArgsText, 50) + " " + c.HelpText);
        ui.WriteLine("  Tab completes, ↑/↓ history, Esc clears the line, Ctrl+C quits.", "90");
    }

    void Activate(const std::string& name)
    {
        const auto& names = SourceNames();
        const auto it = std::find(names.begin(), names.end(), Lower(name));
        if (it == names.end())
            throw std::invalid_argument("Unknown source: " + name);
        if (!mlsrvcontrol_Play(control, SourceIds[it - names.begin()]))
            ui.WriteLine("Source " + name + " does not exist with SystemConfiguration "
                         + std::to_string(mlsrv_TMLsystem_get_SystemConfiguration(mlsrv_TMLserverAdmin_get_MLsystem(admin))) + ".", "31");
    }

    void Status(mlsrv_TMLserverAdmin* a)
    {
        auto postOffice = mlsrv_TMLserverAdmin_get_PostOffice(a);
        auto s = mlsrv_TMLserverAdmin_get_CentralSources(a);
        ui.WriteLine(std::string("Box: ") + (mlsrv_THWpostOffice_get_Connected(postOffice) ? "connected" : "not connected")
                     + ", initialised: " + (mlsrv_THWpostOffice_get_Initialised(postOffice) ? "True" : "False") + ", Node 0x"
                     + HexByte(mlsrv_THWpostOffice_GetNodeAddress(postOffice)) + ", Admin-State "
                     + std::to_string(mlsrv_TMLserverAdmin_get_RunState(a)));
        ui.WriteLine("Source: " + SourceName(mlsrv_TMLcentralSources_GetActiveSource(s)) + ", Activator 0x"
                     + HexByte(mlsrv_TMLcentralSources_GetActivator(s)) + ", Busy " + std::to_string(mlsrv_TMLcentralSources_GetBusyState(s))
                     + ", Link-Bits " + std::to_string(mlsrv_TMLcentralSources_GetLinkBits(s)));
    }

    // "+" and "-" one step through MLsrvControl; a number sets the value directly in TBOaudio.
    void Sound(const Args& args, void (*up)(mlsrvcontrol*), void (*down)(mlsrvcontrol*), void (*set)(mlsrv_TBOaudio*, uint8_t))
    {
        const auto& a = Arg(args, 0);
        if (!SoundOn())
            return;
        if (a == "+")
            up(control);
        else if (a == "-")
            down(control);
        else
        {
            const auto v = static_cast<uint8_t>(Number(args, 0));
            Box([set, v](mlsrv_TMLserverAdmin* x) { set(mlsrv_TMLserverAdmin_get_BOaudio(x), v); });
        }
    }

    // TBOaudio sends sound telegrams only while audio is active (0x41e77b8 and the setters); otherwise say why nothing happens.
    bool SoundOn()
    {
        if (mlsrv_TBOaudio_get_SoundActive(mlsrv_TMLserverAdmin_get_BOaudio(admin)))
            return true;
        ui.WriteLine("No source active – sound commands need a running source.", "31");
        return false;
    }

    void Mute(const Args& args)
    {
        const int on = OnOff(args, 1);
        const auto which = Lower(Arg(args, 0));
        if (which == "speaker")
            Box([on](mlsrv_TMLserverAdmin* x) { mlsrv_TBOaudio_SetSpeakerMute(mlsrv_TMLserverAdmin_get_BOaudio(x), on); });
        else if (which == "hp")
            Box([on](mlsrv_TMLserverAdmin* x) { mlsrv_TBOaudio_SetHeadphoneMute(mlsrv_TMLserverAdmin_get_BOaudio(x), on); });
        else
            throw std::invalid_argument("speaker or hp expected");
    }

    void Config(const Args& args)
    {
        auto serverConfig = TMLserverConfig::Load();
        // C++ port: the settings are freed at the end (C#: garbage collector).
        const std::unique_ptr<mlsrv_TMLserverSettings, void (*)(mlsrv_TMLserverSettings*)> s(mlsrv_TMLserverSettings_Create(), mlsrv_TMLserverSettings_Destroy);
        serverConfig.Attach(s.get());
        if (args.empty())
        {
            ui.WriteLine("BeoPort", "1");
            ui.WriteLine("  " + PadRight("compat", 22) + " " + (serverConfig.CompatibilityMode ? "on" : "off"));
            for (const auto& [key, value] : config)
                ui.WriteLine("  " + PadRight(key, 22) + " " + std::to_string(value) + " (0x" + HexNumber(value) + ")");
            ui.WriteLine("B&O system", "1");
            for (const auto& b : BoValues())
            {
                const auto current = mlsrv_TMLserverSettings_ValueExists(s.get(), TMLserverConfig::BeoLinkPC, b.Value.c_str())
                                         ? mlsrv_TMLserverSettings_ReadInteger(s.get(), TMLserverConfig::BeoLinkPC, b.Value.c_str())
                                         : b.Default;
                ui.WriteLine("  " + PadRight(b.Name, 22) + " " + (b.Name == "loudness" ? (current != 0 ? "on" : "off") : std::to_string(current)));
            }
            ui.WriteLine("Changes take effect after /restart.", "90");
            return;
        }
        const auto section = Lower(Arg(args, 0));
        const auto setting = Arg(args, 1);
        const auto bo = std::find_if(BoValues().begin(), BoValues().end(), [&](const BoValue& b) { return EqualsIgnoreCase(b.Name, setting); });
        const auto beoport = std::find_if(config.begin(), config.end(), [&](const auto& c) { return EqualsIgnoreCase(c.first, setting); });
        if (section == "beoport" && EqualsIgnoreCase(setting, "compat"))
        {
            serverConfig.CompatibilityMode = OnOff(args, 2);
            serverConfig.Save();
        }
        else if (section == "beoport" && beoport != config.end())
            beoport->second = Number(args, 2);
        else if (section == "bo" && bo != BoValues().end())
            mlsrv_TMLserverSettings_WriteInteger(s.get(), TMLserverConfig::BeoLinkPC, bo->Value.c_str(),
                EqualsIgnoreCase(setting, "loudness") ? (OnOff(args, 2) ? 1 : 0) : Number(args, 2));
        else
            throw std::invalid_argument("/config beoport|bo <name> <value>, see /help config");
        ui.WriteLine(section + " " + setting + " = " + Join(args, " ", 2) + ", effective after /restart");
    }

    void Restart()
    {
        Stop();
        EnsureStarted();
        ui.WriteLine("Admin restarted.");
    }

    void LogCommand(const Args& args)
    {
        const auto mode = Lower(Arg(args, 0));
        if (mode == "raw" || mode == "parsed" || mode == "off")
            logMode = mode;
        else if (mode == "filter")
        {
            logFilter = Join(args, " ", 1);
            ui.WriteLine(!logFilter.empty() ? "Filter: " + logFilter : "Filter off");
        }
        else if (mode == "save" && args.size() > 1)
        {
            ui.File = std::make_unique<std::ofstream>(args[1], std::ios::app);
            ui.WriteLine("Logging to " + std::filesystem::absolute(args[1]).string() + ".");
        }
        else if (mode == "save")
        {
            ui.File.reset();
            ui.WriteLine("Log file closed.");
        }
        else
            throw std::invalid_argument("raw, parsed, off, filter or save expected");
    }

    void UpdateStatus()
    {
        if (admin == nullptr)
            return;
        auto postOffice = mlsrv_TMLserverAdmin_get_PostOffice(admin);
        auto central = mlsrv_TMLserverAdmin_get_CentralSources(admin);
        const auto box = mlsrv_THWpostOffice_get_Connected(postOffice) ? mlsrv_THWpostOffice_get_Initialised(postOffice) ? "box ready" : "box connected" : "no box";
        const auto compat = mlsrv_TMLcentralSources_get_OriginalCompatibility(central) ? "on" : "off";
        ui.SetStatus(std::string("BeoPort  │  ") + box + "  │  Source: " + SourceName(mlsrv_TMLcentralSources_GetActiveSource(central))
                     + "  │  Log: " + logMode + "  │  Compat: " + compat + "  │  /help");
    }

    void Log(const std::string& direction, const std::vector<uint8_t>& bytes)
    {
        if (logMode == "off")
            return;
        auto text = HexBytes(bytes, 0, bytes.size());
        if (logMode == "parsed")
        {
            try
            {
                text += Parsed(bytes);
            }
            catch (const std::runtime_error& ex)
            {
                text += std::string("  ?? ") + ex.what();
            }
        }
        const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - clockStart).count();
        char stamp[32];
        std::snprintf(stamp, sizeof stamp, "%7lld", static_cast<long long>(ms));
        const auto line = direction + " " + stamp + " ms  " + text;
        if (logFilter.empty() || Lower(line).find(Lower(logFilter)) != std::string::npos)
            ui.WriteLine(line, direction == "TX" ? "36" : "32");
    }

    // C#: Convert.ToHexString(bytes[from..to]).
    static std::string HexBytes(const std::vector<uint8_t>& bytes, size_t from, size_t to)
    {
        std::string text;
        for (size_t i = from; i < to; i++)
            text += HexByte(bytes[i]);
        return text;
    }

    // USB frame (60, length, service|object, data, 61) and, for ML, the Master Link header as text.
    // C++ port: mlsrv.h has the enums of MLsrv (UsbService, UsbObject, MlNode, MlTelegramType) as values only, so their
    // names are listed here; C# FormatException is std::runtime_error.
    static std::string Parsed(const std::vector<uint8_t>& bytes)
    {
        static const std::map<int, const char*> services = {{0x00, "Inf"}, {0x20, "Rd"}, {0x40, "Rds"}, {0x80, "Str"}, {0xA0, "Stp"}, {0xE0, "Wr"}};
        static const std::map<int, const char*> objects = {
            {0x00, "Ml"}, {0x01, "MlStatus"}, {0x02, "Ir"}, {0x03, "Sound"}, {0x04, "Key"}, {0x05, "SoundSw"}, {0x06, "HeadPhoneSwitch"},
            {0x07, "Device"}, {0x08, "Regs"}, {0x09, "Versions"}, {0x0A, "PowerLink"}, {0x0B, "Volume"}, {0x0C, "Bass"},
            {0x0D, "Treble"}, {0x0E, "Balance"}, {0x0F, "Loudness"}, {0x10, "Flash"}, {0x11, "Debug"}, {0x12, "HeadPhoneMute"},
            {0x13, "DeviceId"}, {0x14, "FlashExtended"}, {0x15, "PowerState"}, {0x16, "Option"}, {0x19, "FanControl"},
            {0x1A, "PlLinkData"}, {0x1C, "FanStatus"}, {0x1D, "UserSound"},
        };
        static const std::map<int, const char*> nodes = {
            {0x80, "All"}, {0x81, "Audio"}, {0x83, "AllSourceUsers"}, {0xC0, "Vm"}, {0xC1, "Am"}, {0xFD, "ProductionTest"},
            {0xFE, "IosTest"}, {0xFF, "MlTool"},
        };
        static const std::map<int, const char*> types = {
            {0x0A, "CommandA"}, {0x0B, "CommandB"}, {0x14, "Status"}, {0x28, "ReqMenu"}, {0x2A, "InfMenu"}, {0x2C, "InfSta"},
            {0x2E, "ResDr"}, {0x2F, "ResDs"}, {0x40, "Test"}, {0x5E, "Conf3"},
        };
        auto name = [](const std::map<int, const char*>& names, int value) {
            const auto it = names.find(value);
            return it != names.end() ? std::string(it->second) : std::to_string(value);
        };
        if (bytes.size() < 4)
            throw std::runtime_error("Bad USB Telegram Size: " + std::to_string(bytes.size()));
        if (bytes[0] != 0x60 || bytes.back() != 0x61)
            throw std::runtime_error("Bad USB Telegram Header: 0x" + HexByte(bytes[0]) + "/0x" + HexByte(bytes.back()));
        if (bytes[1] != bytes.size() - 3)
            throw std::runtime_error("Bad USB Telegram Data Size: " + std::to_string(bytes[1]));
        const int service = bytes[2] & 0xE0;
        if (services.count(service) == 0)
            throw std::runtime_error("Bad Telegram Service: 0x" + HexByte(service));
        const int obj = bytes[2] & 0x1F;
        if (objects.count(obj) == 0)
            throw std::runtime_error("Bad Telegram Object: 0x" + HexByte(obj));
        auto text = "  " + name(services, service) + "/" + name(objects, obj);
        if (obj == 0x00 && service != 0x80)
        {
            const std::vector<uint8_t> data(bytes.begin() + 3, bytes.end() - 1);
            if (data.size() < 9)
                throw std::runtime_error("Illegal ML Telegram length: " + std::to_string(data.size()));
            if (data[2] != 0x01)
                throw std::runtime_error("Unbekanntes ML-Telegrammformat: 0x" + HexByte(data[2]));
            char typ[8];
            std::snprintf(typ, sizeof typ, "%04X", data[6] << 8 | data[7]);
            text += "  " + name(nodes, data[1]) + ">" + name(nodes, data[0]) + " " + name(types, data[3]) + " " + SourceName(data[4]) + "/"
                    + SourceName(data[5]) + " Typ 0x" + typ + " [" + HexBytes(data, 9, data.size()) + "]";
        }
        return text;
    }

    // ---- argument helpers ----

    static const std::string& Arg(const Args& args, size_t i)
    {
        if (i >= args.size())
            throw std::invalid_argument("Argument missing");
        return args[i];
    }

    // Decimal or hex with 0x prefix.
    static int Number(const Args& args, size_t i)
    {
        const auto& s = Arg(args, i);
        const bool hex = StartsWithIgnoreCase(s, "0x");
        size_t used = 0;
        int value;
        try
        {
            value = std::stoi(hex ? s.substr(2) : s, &used, hex ? 16 : 10);
        }
        catch (const std::exception&)
        {
            throw std::invalid_argument("The input string '" + s + "' was not in a correct format.");
        }
        if (used != (hex ? s.size() - 2 : s.size()))
            throw std::invalid_argument("The input string '" + s + "' was not in a correct format.");
        return value;
    }

    static bool OnOff(const Args& args, size_t i)
    {
        const auto v = Lower(Arg(args, i));
        if (v == "on" || v == "1")
            return true;
        if (v == "off" || v == "0")
            return false;
        throw std::invalid_argument("on or off expected");
    }

    // Hex bytes with or without spaces into the form "XX XX …" that HexTextToBytes expects.
    static std::string Hex(const Args& args)
    {
        std::string digits;
        for (const auto& a : args)
            for (const char c : a)
                if (c != '-')
                    digits += c;
        if (digits.empty() || digits.size() % 2 != 0)
            throw std::invalid_argument("Hex bytes expected, e.g. 0102A0");
        std::string text;
        for (size_t i = 0; i < digits.size(); i += 2)
            text += (i > 0 ? " " : "") + digits.substr(i, 2);
        return text;
    }
};

} // namespace

// ---- Program (Program.cs) ----

int main(int argc, char** argv)
{
    ConsoleUi ui(argc <= 1);
    {
        Commands commands(ui);
        if (argc > 1)
        {
            for (int i = 1; i < argc; i++)
            {
                commands.Execute(argv[i]);
                if (commands.Exit)
                    break;
            }
        }
        else
        {
            commands.EnsureStarted();
            ui.WriteLine("beoport-cli – /help lists the commands", "1");
            while (!commands.Exit)
            {
                const auto line = ui.ReadLine([&](const std::string& text) { return commands.Complete(text); });
                if (!line)
                    break;
                commands.Execute(*line);
            }
        }
        commands.Stop();
    }
    ui.Close();
    return 0;
}
