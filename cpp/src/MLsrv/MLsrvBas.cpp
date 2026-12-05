// C++ port of MLsrvBas.cs (plus the port helpers declared in MLsrvBas.h).
#include "MLsrvBas.h"

#include "ExtCtrls.h"
#include "MLsrvSSK.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <typeinfo>

#if defined(__GNUG__)
#include <cxxabi.h>
#endif

namespace mlsrv {

TObject::~TObject() = default;

// ---- Helpers ----

std::string IntToHex(uint32_t value, int digits)
{
    char buffer[16];
    std::snprintf(buffer, sizeof buffer, "%0*X", digits, static_cast<unsigned>(value));
    return buffer;
}

std::string HexJoin(const std::vector<uint8_t>& bytes)
{
    std::string text;
    for (size_t i = 0; i < bytes.size(); i++)
    {
        if (i > 0)
            text += ' ';
        text += IntToHex(bytes[i], 2);
    }
    return text;
}

std::string ClassName(const TObject* obj)
{
    if (obj == nullptr)
        return "nil";
    std::string name = typeid(*obj).name();
#if defined(__GNUG__)
    int status = 0;
    char* demangled = abi::__cxa_demangle(name.c_str(), nullptr, nullptr, &status);
    if (status == 0 && demangled != nullptr)
        name = demangled;
    std::free(demangled);
#endif
    for (const char* prefix : {"class ", "struct "})
    {
        if (name.rfind(prefix, 0) == 0)
            name.erase(0, std::strlen(prefix));
    }
    const auto pos = name.rfind("::");
    if (pos != std::string::npos)
        name.erase(0, pos + 2);
    return name;
}

void TraceWriteLine(const std::string& text)
{
    (void)text;
}

std::u16string Utf16(const std::string& text)
{
    std::u16string result;
    size_t i = 0;
    while (i < text.size())
    {
        const auto c = static_cast<unsigned char>(text[i]);
        uint32_t cp;
        int extra;
        if (c < 0x80)
        {
            cp = c;
            extra = 0;
        }
        else if ((c & 0xE0) == 0xC0)
        {
            cp = c & 0x1F;
            extra = 1;
        }
        else if ((c & 0xF0) == 0xE0)
        {
            cp = c & 0x0F;
            extra = 2;
        }
        else if ((c & 0xF8) == 0xF0)
        {
            cp = c & 0x07;
            extra = 3;
        }
        else
        {
            result += static_cast<char16_t>(0xFFFD);
            i++;
            continue;
        }
        bool valid = true;
        for (int k = 1; k <= extra; k++)
        {
            if (i + k >= text.size() || (static_cast<unsigned char>(text[i + k]) & 0xC0) != 0x80)
            {
                valid = false;
                break;
            }
            cp = (cp << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
        }
        if (!valid)
        {
            result += static_cast<char16_t>(0xFFFD);
            i++;
            continue;
        }
        i += extra + 1;
        if (cp >= 0x10000)
        {
            cp -= 0x10000;
            result += static_cast<char16_t>(0xD800 + (cp >> 10));
            result += static_cast<char16_t>(0xDC00 + (cp & 0x3FF));
        }
        else
            result += static_cast<char16_t>(cp);
    }
    return result;
}

std::string Utf8(const std::u16string& text)
{
    std::string result;
    for (size_t i = 0; i < text.size(); i++)
    {
        uint32_t cp = text[i];
        if (cp >= 0xD800 && cp <= 0xDBFF && i + 1 < text.size() && text[i + 1] >= 0xDC00 && text[i + 1] <= 0xDFFF)
        {
            cp = 0x10000 + ((cp - 0xD800) << 10) + (text[i + 1] - 0xDC00);
            i++;
        }
        if (cp < 0x80)
            result += static_cast<char>(cp);
        else if (cp < 0x800)
        {
            result += static_cast<char>(0xC0 | (cp >> 6));
            result += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else if (cp < 0x10000)
        {
            result += static_cast<char>(0xE0 | (cp >> 12));
            result += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            result += static_cast<char>(0x80 | (cp & 0x3F));
        }
        else
        {
            result += static_cast<char>(0xF0 | (cp >> 18));
            result += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
            result += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
            result += static_cast<char>(0x80 | (cp & 0x3F));
        }
    }
    return result;
}

// ---- TMLServerBaseComponent ----

void TMLServerBaseComponent::SetDebug(bool value)
{
    FDebugEnabled = value;
    if (!value)
        FDebugDetail = false;
}

void TMLServerBaseComponent::SetDebugDetail(bool value)
{
    FDebugDetail = value;
}

void TMLServerBaseComponent::DebugOut(const std::string& text)
{
    if (!FDebugEnabled)
        return;
    const auto line = FDebugTimeStamp ? std::to_string(TickCount()) + ": " + FName + ": " + text : FName + ": " + text;
    if (OnDebug)
        OnDebug(this, line);
    else
        TraceWriteLine(line);
}

void TMLServerBaseComponent::ForwardDebug(TObject* sender, const std::string& text)
{
    OnDebug(sender, text);
}

void TMLServerBaseComponent::AMexist(bool) {}

void TMLServerBaseComponent::VMexist(bool) {}

void TMLServerBaseComponent::LinkLogReady(uint8_t, uint8_t, uint8_t) {}

void TMLServerBaseComponent::LinkLogFail() {}

void TMLServerBaseComponent::KeyGranted() {}

void TMLServerBaseComponent::KeyDenied() {}

// ---- TMLServerBaseComponentWithState ----

void TMLServerBaseComponentWithState::AMexist(bool exists)
{
    TMLServerBaseComponent::AMexist(exists);
    Trigger(exists ? cActionMasterExist : cActionMasterNoExist, 0xC1 /* MlNode.Am */, 0, 0);
}

void TMLServerBaseComponentWithState::VMexist(bool exists)
{
    TMLServerBaseComponent::VMexist(exists);
    Trigger(exists ? cActionMasterExist : cActionMasterNoExist, 0xC0 /* MlNode.Vm */, 0, 0);
}

void TMLServerBaseComponentWithState::LinkLogReady(uint8_t source, uint8_t a, uint8_t b)
{
    TMLServerBaseComponent::LinkLogReady(source, a, b);
    Trigger(cActionLinkLogReady, source, a, b);
}

void TMLServerBaseComponentWithState::LinkLogFail()
{
    TMLServerBaseComponent::LinkLogFail();
    Trigger(cActionLinkLogFail, 0, 0, 0);
}

void TMLServerBaseComponentWithState::KeyGranted()
{
    TMLServerBaseComponent::KeyGranted();
    Trigger(cActionKeyGranted, 0, 0, 0);
}

void TMLServerBaseComponentWithState::KeyDenied()
{
    TMLServerBaseComponent::KeyDenied();
    Trigger(cActionKeyDenied, 0, 0, 0);
}

void TMLServerBaseComponentWithState::SetState(uint8_t state, uint8_t subState)
{
    if (state == FState && subState == FSubState)
        return;
    FState = state;
    FSubState = subState;
    OnStateChange(this);
}

void TMLServerBaseComponentWithState::DoOnStateChange(TObject* sender)
{
    OnStateChange(sender);
}

void TMLServerBaseComponentWithState::Trigger(uint8_t, uint8_t, uint8_t, uint8_t) {}

void TMLServerBaseComponentWithState::ResetState()
{
    SetState(cStateIdle, cSubStateIdle);
}

bool TMLServerBaseComponentWithState::IsBusy()
{
    return FState != 0 || FSubState != 0;
}

void TMLServerBaseComponentWithState::ActivateParentState(const TStateRecord&) {}

// ---- TMLServerBaseObject ----

void TMLServerBaseObject::SetDebug(bool value)
{
    FDebug = value;
    if (!value)
        FDebugAll = false;
}

void TMLServerBaseObject::SetDebugAll(bool value)
{
    FDebugAll = value;
}

void TMLServerBaseObject::DWriteLn(const std::string& text)
{
    if (!FDebug)
        return;
    const auto line = FDebugTimeStamp ? std::to_string(TickCount()) + ": " + FName + ": " + text : FName + ": " + text;
    if (OnDebug)
        OnDebug(this, line);
    else
        TraceWriteLine(line);
}

void TMLServerBaseObject::ForwardDebug(TObject* sender, const std::string& text)
{
    OnDebug(sender, text);
}

} // namespace mlsrv
