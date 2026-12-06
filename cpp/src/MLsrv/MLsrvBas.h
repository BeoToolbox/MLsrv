// C++ port of MLsrvBas.cs. Also holds the C++ port infrastructure that replaces .NET facilities (common base
// class TObject for "object sender", multicast events, exceptions, small helpers).
#pragma once

#include <cstdint>
#include <functional>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

// C++ port: the C++ classes never leave a shared library (no C++ across DLL boundaries); only the C interfaces
// mlsrv.h and mlsrvcontrol.h are exported (mlsrvcontrol uses mlsrv only through mlsrv.h).
#define MLSRV_CPP_API

namespace mlsrv {

struct TStateRecord;

/// <summary>
/// C++ port: common base of all MLsrv classes that appear as "object sender" or are type-tested in C#
/// (replaces System.Object). Not copyable, as the C# reference types.
/// </summary>
class MLSRV_CPP_API TObject
{
public:
    TObject() = default;
    TObject(const TObject&) = delete;
    TObject& operator=(const TObject&) = delete;
    virtual ~TObject();
};

/// <summary>
/// C++ port of a C# event (multicast delegate): += adds a handler and returns a token for -=; invoking calls a
/// snapshot of the handlers in the order of subscription (like a C# delegate). Thread-safe like C# event add/remove.
/// </summary>
template <class... Args>
class TEvent
{
public:
    using Handler = std::function<void(Args...)>;

    TEvent() = default;
    TEvent(const TEvent&) = delete;
    TEvent& operator=(const TEvent&) = delete;

    int operator+=(Handler handler)
    {
        std::lock_guard<std::mutex> lock(mutex);
        const int token = ++lastToken;
        handlers.emplace_back(token, std::move(handler));
        return token;
    }

    void operator-=(int token)
    {
        std::lock_guard<std::mutex> lock(mutex);
        for (auto it = handlers.begin(); it != handlers.end(); ++it)
        {
            if (it->first == token)
            {
                handlers.erase(it);
                return;
            }
        }
    }

    /// <summary>The event has a receiver (C#: event != null).</summary>
    explicit operator bool() const
    {
        std::lock_guard<std::mutex> lock(mutex);
        return !handlers.empty();
    }

    /// <summary>C#: Event?.Invoke(...).</summary>
    void operator()(Args... args) const
    {
        std::vector<std::pair<int, Handler>> snapshot;
        {
            std::lock_guard<std::mutex> lock(mutex);
            snapshot = handlers;
        }
        for (auto& handler : snapshot)
            handler.second(args...);
    }

private:
    mutable std::mutex mutex;
    std::vector<std::pair<int, Handler>> handlers;
    int lastToken = 0;
};

// ---- C++ port: exceptions with the meaning of the .NET exceptions thrown by the C# code ----

class InvalidOperationException : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class FormatException : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

class ArgumentException : public std::invalid_argument
{
public:
    using std::invalid_argument::invalid_argument;
};

/// <summary>C++ port: where C# dereferences null (NullReferenceException), the port throws this instead of crashing.</summary>
class NullReferenceException : public std::runtime_error
{
public:
    using std::runtime_error::runtime_error;
};

// ---- C++ port: helpers ----

/// <summary>Cast to byte, like (byte) in C# (also for enums).</summary>
template <class T>
constexpr uint8_t u8(T value)
{
    return static_cast<uint8_t>(value);
}

/// <summary>C# null-forgiving dereference (x!.Method()): NullReferenceException on null.</summary>
template <class T>
T& NotNull(T* pointer)
{
    if (pointer == nullptr)
        throw NullReferenceException("Object reference not set to an instance of an object.");
    return *pointer;
}

/// <summary>C# value.ToString("X2") / ToString("X4"): upper-case hex with at least <paramref name="digits"/> digits.</summary>
std::string IntToHex(uint32_t value, int digits);

/// <summary>Bytes as "XX XX …" (string.Join(" ", bytes.Select(b => b.ToString("X2")))).</summary>
std::string HexJoin(const std::vector<uint8_t>& bytes);

/// <summary>C# obj.GetType().Name ("nil" for null in the callers).</summary>
std::string ClassName(const TObject* obj);

/// <summary>
/// C# Trace.WriteLine. C++ port: .NET writes it to the default trace listener (debugger output); the port drops it.
/// </summary>
void TraceWriteLine(const std::string& text);

/// <summary>C++ port: UTF-8 string to UTF-16 code units (the C# string is UTF-16; lengths and (byte)char work on them).</summary>
std::u16string Utf16(const std::string& text);

/// <summary>C++ port: UTF-16 code units to a UTF-8 string.</summary>
std::string Utf8(const std::u16string& text);

/// <summary>
/// Original: unit MLsrvBas, class TMLServerBaseComponent (method table 0x41c5618, parent class TComponent) –
/// base of all components that use services of TMLsystem: debug output and the responses
/// of the master query, LinkLog query and bus key (empty here).
/// Method names of the debug slots not confirmed in the original; the hooks are named like the triggers of the state stack.
/// </summary>
class MLSRV_CPP_API TMLServerBaseComponent : public TObject
{
public:
    /// <summary>TComponent.Name; appears in every debug line.</summary>
    const std::string& Name() const { return FName; }
    void Name(const std::string& value) { FName = value; }

    /// <summary>Debug output on (field +0x24).</summary>
    bool DebugEnabled() const { return FDebugEnabled; }

    /// <summary>Verbose debug (field +0x25); callers check it themselves before DebugOut.</summary>
    bool DebugDetail() const { return FDebugDetail; }

    /// <summary>Timestamp (GetTickCount) in debug lines (field +0x26, never set anywhere in the original).</summary>
    bool DebugTimeStamp() const { return FDebugTimeStamp; }
    void DebugTimeStamp(bool value) { FDebugTimeStamp = value; }

    /// <summary>Debug line (event +0x28, sender and text); without a receiver it goes to OutputDebugString.</summary>
    TEvent<TObject*, const std::string&> OnDebug;

    /// <summary>+0x30, 0x41c57c8: debug on/off; off also switches off verbose debug.</summary>
    virtual void SetDebug(bool value);

    /// <summary>+0x34, 0x41c57d8.</summary>
    virtual void SetDebugDetail(bool value);

    /// <summary>+0x38, 0x41c57dc: "[Ticks: ]Name: Text" to OnDebug, otherwise OutputDebugString; only when debug is on.</summary>
    virtual void DebugOut(const std::string& text);

    /// <summary>+0x3c, 0x41c58a0: response to the query to the audio master (0xC1). Empty.</summary>
    virtual void AMexist(bool exists);

    /// <summary>+0x40, 0x41c58a4: response to the query to the video master (0xC0). Empty.</summary>
    virtual void VMexist(bool exists);

    /// <summary>+0x44, 0x41c58a8: LinkLog response (sender, reported source, RecordLock). Empty.</summary>
    virtual void LinkLogReady(uint8_t source, uint8_t a, uint8_t b);

    /// <summary>+0x48, 0x41c58b0: LinkLog query without response. Empty.</summary>
    virtual void LinkLogFail();

    /// <summary>+0x4c, 0x41c58b4: bus key granted. Empty.</summary>
    virtual void KeyGranted();

    /// <summary>+0x50, 0x41c58b8: bus key refused. Empty.</summary>
    virtual void KeyDenied();

protected:
    /// <summary>Pass a sub-object's debug line unchanged to OnDebug (e.g. Admin 0x42103f0). Name not confirmed in the original.</summary>
    void ForwardDebug(TObject* sender, const std::string& text);

private:
    std::string FName;
    bool FDebugEnabled = false;
    bool FDebugDetail = false;
    bool FDebugTimeStamp = false;
};

/// <summary>
/// Original: unit MLsrvBas, class TMLServerBaseComponentWithState (method table 0x41c5704) – component with
/// state/substate for the sequences on the state stack TMLserverStateStack. The responses of the
/// services become triggers of Trigger.
/// The constants follow the confirmed naming pattern cSubStateKeyTransfer/cActionKeyGranted; their values and
/// texts are in the name tables 0x421a678 (state), 0x421a6a0 (substate), 0x421a634 (trigger).
/// </summary>
class MLSRV_CPP_API TMLServerBaseComponentWithState : public TMLServerBaseComponent
{
public:
    static constexpr uint8_t cStateIdle = 0, cStateSourceSelect = 1, cStateSourceUnselect = 2, cStateListenIn = 3,
        cStateSourceControl = 4, cStateRealHardStandby = 5, cStateHardStandby = 6, cStateSoftStandby = 7,
        cStateAllStandby = 8, cStateShutDown = 9;

    static constexpr uint8_t cSubStateIdle = 0, cSubStateKeyTransfer = 1, cSubStateMasterExist = 2, cSubStateLinkLogQuery = 3,
        cSubStateActiveSourceLogQuery = 4, cSubStateWaitLCSresult = 5, cSubStateWaitUpdSrcUsers = 6,
        cSubStateDisconnectListeners = 7;

    static constexpr uint8_t cActionBegin = 0, cActionKeyGranted = 1, cActionKeyDenied = 2, cActionMasterExist = 3,
        cActionMasterNoExist = 4, cActionLinkLogReady = 5, cActionLinkLogFail = 6, cActionActiveSourceLogReady = 7,
        cActionActiveSourceLogFail = 8, cActionLCSSuccess = 9, cActionLCSLocked = 10, cActionLCSFail = 11,
        cActionUSUSuccess = 12, cActionUSUFail = 13, cActionDisconnectNext = 14, cActionDisconnectFail = 15,
        cActionRecordLock = 16;

    /// <summary>Names of the states (table 0x421a678), e.g. for TMLserverStateStack.GetText.</summary>
    static constexpr const char* StateNames[10] =
        {"Idle", "SourceSelect", "SourceUnselect", "ListenIn", "SourceControl", "RealHardStandby", "HardStandby",
         "SoftStandby", "AllStandby", "ShutDown"};

    /// <summary>State (field +0x30).</summary>
    uint8_t State() const { return FState; }

    /// <summary>Substate (field +0x31).</summary>
    uint8_t SubState() const { return FSubState; }

    /// <summary>State or substate has changed (event +0x38, sender).</summary>
    TEvent<TObject*> OnStateChange;

    /// <summary>+0x3c, 0x41c5908.</summary>
    void AMexist(bool exists) override;

    /// <summary>+0x40, 0x41c5948.</summary>
    void VMexist(bool exists) override;

    /// <summary>+0x44, 0x41c59c0.</summary>
    void LinkLogReady(uint8_t source, uint8_t a, uint8_t b) override;

    /// <summary>+0x48, 0x41c5a00.</summary>
    void LinkLogFail() override;

    /// <summary>+0x4c, 0x41c5988.</summary>
    void KeyGranted() override;

    /// <summary>+0x50, 0x41c59a4.</summary>
    void KeyDenied() override;

    /// <summary>+0x54, 0x41c58bc: set only on a change and report OnStateChange.</summary>
    virtual void SetState(uint8_t state, uint8_t subState);

    /// <summary>+0x58, 0x41c5900: step of the state machine (trigger, parameters a, b, c). Empty.</summary>
    virtual void Trigger(uint8_t action, uint8_t a, uint8_t b, uint8_t c);

    /// <summary>+0x5c, 0x41c58e0.</summary>
    virtual void ResetState();

    /// <summary>+0x60, 0x41c58ec.</summary>
    virtual bool IsBusy();

    /// <summary>+0x64, 0x41c5a1c: the state stack starts a request; every registered component checks whether it is meant for it. Empty.</summary>
    virtual void ActivateParentState(const TStateRecord& record);

protected:
    /// <summary>
    /// Fire event +0x38 with a different sender (TMLgenericDevice.Reset reports it after the silent reset,
    /// TMLcentralSources passes it on from the devices). Name not confirmed in the original.
    /// </summary>
    void DoOnStateChange(TObject* sender);

    uint8_t FState = 0;
    uint8_t FSubState = 0;
};

/// <summary>
/// Original: unit MLsrvBas, class TMLServerBaseObject (method table 0x41c5b30, parent class TObject) – base of
/// THWpostOffice and TUSBMLproxy: Name (+0x04), Debug (+0x08), DebugAll (+0x09), timestamp (+0x0a), OnDebug (+0x10).
/// Method names not confirmed in the original.
/// </summary>
class MLSRV_CPP_API TMLServerBaseObject : public TObject
{
protected:
    /// <summary>+0x0c, 0x41c5b68: Name "MLServerBaseObject", +0x08/+0x09/+0x0a = 0.</summary>
    TMLServerBaseObject() = default;

public:
    /// <summary>Field +0x04.</summary>
    const std::string& Name() const { return FName; }

    /// <summary>Field +0x08.</summary>
    bool Debug() const { return FDebug; }

    /// <summary>Field +0x09: verbose texts (callers check it themselves).</summary>
    bool DebugAll() const { return FDebugAll; }

    /// <summary>Field +0x0a: GetTickCount before every debug line.</summary>
    bool DebugTimeStamp() const { return FDebugTimeStamp; }
    void DebugTimeStamp(bool value) { FDebugTimeStamp = value; }

    /// <summary>Event +0x10 (sender, text); without a receiver the line goes to OutputDebugString.</summary>
    TEvent<TObject*, const std::string&> OnDebug;

    /// <summary>VMT +0x00, 0x41c5bfc: off also switches off DebugAll.</summary>
    virtual void SetDebug(bool value);

    /// <summary>VMT +0x04, 0x41c5c0c.</summary>
    virtual void SetDebugAll(bool value);

    /// <summary>VMT +0x08, 0x41c5c10 (DWriteLn): only when debug is on; "[Ticks: ]Name: Text" to OnDebug, otherwise OutputDebugString.</summary>
    virtual void DWriteLn(const std::string& text);

    /// <summary>
    /// Destructor (VMT −4), 0x41c5bd4: only TObject.Destroy, nothing of its own. C++ port: the Delphi destructor body;
    /// the memory is released by the owner (delete).
    /// </summary>
    virtual void Destroy() {}

protected:
    void Name(const std::string& value) { FName = value; }

    /// <summary>Pass a sub-object's OnDebug unchanged (prDebug, 0x41cb95c / 0x41cd51c). Name not confirmed in the original.</summary>
    void ForwardDebug(TObject* sender, const std::string& text);

private:
    std::string FName = "MLServerBaseObject";
    bool FDebug = false;
    bool FDebugAll = false;
    bool FDebugTimeStamp = false;
};

} // namespace mlsrv
