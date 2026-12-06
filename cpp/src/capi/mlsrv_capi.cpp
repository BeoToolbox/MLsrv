// C++ port of NativeApi.cs: C interface of MLsrv (mlsrv.h). One function per public member of the public MLsrv
// classes; every call runs synchronously in the thread of the caller, callbacks arrive from the thread that drives
// TTimer::ProcessTimers and TUSBMLproxy::Poll. An exception is caught and kept for mlsrv_LastError.
#include "mlsrv.h"

#include "BOaudio.h"
#include "MLsrvAdm.h"
#include "MLsysDev.h"
#include "PCsysDev.h"

#include <algorithm>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <type_traits>
#include <utility>
#include <vector>

using namespace mlsrv;

namespace {

// ---- Errors: no exception leaves a C function (see mlsrv.h) ----
// The message of the exception the last call of this thread caught; empty: that call did not throw. A nested call
// (from a callback) finishes before the outer one, so the outer call decides what is left.
thread_local std::optional<std::string> lastError;

// In a catch block: keep the message of the current exception.
void KeepError()
{
    try
    {
        throw;
    }
    catch (const std::exception& e)
    {
        lastError = e.what();
    }
    catch (...)
    {
        lastError = "Unknown exception";
    }
}

template <class R, class F>
R Guard(R fallback, F&& f) noexcept
{
    try
    {
        R result = f();
        lastError.reset();
        return result;
    }
    catch (...)
    {
        KeepError();
        return fallback;
    }
}

// Default value on an exception: 0, NULL or nothing.
template <class F>
auto Guard(F&& f) noexcept -> decltype(f())
{
    using R = decltype(f());
    if constexpr (std::is_void_v<R>)
    {
        try
        {
            f();
            lastError.reset();
        }
        catch (...)
        {
            KeepError();
        }
    }
    else
        return Guard(R{}, std::forward<F>(f));
}

// ---- Handles ----
// A handle is the address of the object; for classes derived from TObject the address of its TObject part, so that
// a handle of a derived class is also a valid handle of its base classes and of mlsrv_Object (C: cast).

template <class H, class T>
H* ToHandle(T* object)
{
    if constexpr (std::is_base_of_v<TObject, T>)
        return reinterpret_cast<H*>(static_cast<TObject*>(object));
    else
        return reinterpret_cast<H*>(object);
}

template <class H, class T>
H* ToHandle(T& object)
{
    return ToHandle<H>(&object);
}

template <class T, class H>
T* From(H* handle)
{
    if constexpr (std::is_base_of_v<TObject, T>)
        return handle != nullptr ? dynamic_cast<T*>(reinterpret_cast<TObject*>(handle)) : nullptr;
    else
        return reinterpret_cast<T*>(handle);
}

// Handle argument: converts to T* (null allowed) and to T& (C#: the callee dereferences it).
template <class T>
struct TArg
{
    T* Object;
    operator T*() const { return Object; }
    operator T&() const { return NotNull(Object); }
};

template <class T, class H>
TArg<T> Arg(H* handle)
{
    return {From<T>(handle)};
}

// TStateRecord argument: converts to const TStateRecord& and to const TStateRecord* (NULL = C# null).
struct TRecordArg
{
    TStateRecord Record;
    bool Null;
    operator const TStateRecord&() const { return Record; }
    operator const TStateRecord*() const { return Null ? nullptr : &Record; }
};

TRecordArg Record(const mlsrv_TStateRecord* record)
{
    if (record == nullptr)
        return {TStateRecord{}, true};
    return {TStateRecord{From<TObject>(record->Component), record->State, record->Activator, record->P1, record->P2,
        record->P3, record->P4, record->P5}, false};
}

std::string Text(const char* text)
{
    return text != nullptr ? std::string(text) : std::string();
}

std::vector<uint8_t> Bytes(const uint8_t* data, int32_t length)
{
    return data != nullptr && length > 0 ? std::vector<uint8_t>(data, data + length) : std::vector<uint8_t>();
}

std::vector<int> Ints(const int32_t* data, int32_t count)
{
    return data != nullptr && count > 0 ? std::vector<int>(data, data + count) : std::vector<int>();
}

// ---- Returned strings and arrays: copy at most size elements, result = number of elements (-1 = null) ----

int32_t CopyText(const std::string& text, char* buffer, int32_t size)
{
    const auto length = static_cast<int32_t>(text.size()) + 1;
    if (buffer != nullptr && size > 0)
    {
        const auto n = std::min(length - 1, size - 1);
        std::copy_n(text.data(), n, buffer);
        buffer[n] = '\0';
    }
    return length;
}

template <class T, class E>
int32_t CopyArray(const std::vector<T>& values, E* buffer, int32_t size)
{
    const auto length = static_cast<int32_t>(values.size());
    if (buffer != nullptr && size > 0)
        std::copy_n(values.begin(), std::min(length, size), buffer);
    return length;
}

template <class T, class E>
int32_t CopyArray(const std::optional<std::vector<T>>& values, E* buffer, int32_t size)
{
    return values ? CopyArray(*values, buffer, size) : -1;
}

template <class T, class H>
int32_t CopyHandles(const std::vector<T*>& values, H** buffer, int32_t size)
{
    const auto length = static_cast<int32_t>(values.size());
    if (buffer != nullptr)
        for (int32_t i = 0; i < std::min(length, size); i++)
            buffer[i] = ToHandle<H>(values[i]);
    return length;
}

int32_t CopyRecords(const std::vector<TStateRecord>& values, mlsrv_TStateRecord* buffer, int32_t size)
{
    const auto length = static_cast<int32_t>(values.size());
    if (buffer != nullptr)
        for (int32_t i = 0; i < std::min(length, size); i++)
        {
            const auto& r = values[i];
            buffer[i] = mlsrv_TStateRecord{ToHandle<mlsrv_Object>(r.Component), r.State, r.Activator, r.P1, r.P2, r.P3, r.P4, r.P5};
        }
    return length;
}

// ---- Events: one C callback per event of an object and context ----
// The handler is subscribed once per event and context; it reads the callback from its slot, so setting the callback
// again only changes the slot (NULL: the handler does nothing). The map holds the slots by the address of the event
// and the context; a slot only the map still holds belongs to a destroyed object.

template <class Fn>
struct TSlot
{
    std::mutex Lock;
    Fn Callback = nullptr;
    void* Context = nullptr;

    std::pair<Fn, void*> Get()
    {
        std::lock_guard<std::mutex> lock(Lock);
        return {Callback, Context};
    }
};

std::mutex slotsLock;
std::map<std::pair<const void*, void*>, std::shared_ptr<void>> slots;

template <class Fn, class Event, class Make>
void SetCallback(Event& event, Fn callback, void* context, Make make)
{
    std::shared_ptr<TSlot<Fn>> slot;
    {
        std::lock_guard<std::mutex> lock(slotsLock);
        auto& entry = slots[{&event, context}];
        if (!entry || entry.use_count() == 1)
        {
            slot = std::make_shared<TSlot<Fn>>();
            entry = slot;
            event += make(slot);
        }
        else
            slot = std::static_pointer_cast<TSlot<Fn>>(entry);
    }
    std::lock_guard<std::mutex> lock(slot->Lock);
    slot->Callback = callback;
    slot->Context = context;
}

// ---- Objects of a class whose method Destroy also frees an object made by _Create (THWpostOffice) ----

std::mutex ownedLock;
std::set<const void*> owned;

void Own(const void* object)
{
    std::lock_guard<std::mutex> lock(ownedLock);
    owned.insert(object);
}

// true: the object was made by _Create and is now released by the caller.
bool Disown(const void* object)
{
    std::lock_guard<std::mutex> lock(ownedLock);
    return owned.erase(object) != 0;
}

// After an object was destroyed: drop the slots of its events.
void PurgeSlots()
{
    std::lock_guard<std::mutex> lock(slotsLock);
    for (auto it = slots.begin(); it != slots.end();)
        it = it->second.use_count() == 1 ? slots.erase(it) : std::next(it);
}

} // namespace

extern "C" {

int32_t mlsrv_LastError(char* buffer, int32_t size)
{
    return lastError ? CopyText(*lastError, buffer, size) : -1;
}

// ---- TMLServerBaseComponent (MLsrvBas) ----

void mlsrv_TMLServerBaseComponent_SetDebug(mlsrv_TMLServerBaseComponent* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->SetDebug(value != 0);
    });
}

void mlsrv_TMLServerBaseComponent_SetDebugDetail(mlsrv_TMLServerBaseComponent* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->SetDebugDetail(value != 0);
    });
}

void mlsrv_TMLServerBaseComponent_DebugOut(mlsrv_TMLServerBaseComponent* self, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->DebugOut(Text(text));
    });
}

void mlsrv_TMLServerBaseComponent_AMexist(mlsrv_TMLServerBaseComponent* self, int exists)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->AMexist(exists != 0);
    });
}

void mlsrv_TMLServerBaseComponent_VMexist(mlsrv_TMLServerBaseComponent* self, int exists)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->VMexist(exists != 0);
    });
}

void mlsrv_TMLServerBaseComponent_LinkLogReady(mlsrv_TMLServerBaseComponent* self, uint8_t source, uint8_t a, uint8_t b)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->LinkLogReady(source, a, b);
    });
}

void mlsrv_TMLServerBaseComponent_LinkLogFail(mlsrv_TMLServerBaseComponent* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->LinkLogFail();
    });
}

void mlsrv_TMLServerBaseComponent_KeyGranted(mlsrv_TMLServerBaseComponent* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->KeyGranted();
    });
}

void mlsrv_TMLServerBaseComponent_KeyDenied(mlsrv_TMLServerBaseComponent* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->KeyDenied();
    });
}

void mlsrv_TMLServerBaseComponent_OnDebug(mlsrv_TMLServerBaseComponent* self, mlsrv_TMLServerBaseComponent_OnDebug_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        SetCallback(o->OnDebug, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLServerBaseComponent_OnDebug_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1.c_str());
            };
        });
    });
}

int32_t mlsrv_TMLServerBaseComponent_get_Name(mlsrv_TMLServerBaseComponent* self, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        return CopyText(o->Name(), buffer, size);
    });
}

void mlsrv_TMLServerBaseComponent_set_Name(mlsrv_TMLServerBaseComponent* self, const char* value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->Name(Text(value));
    });
}

int mlsrv_TMLServerBaseComponent_get_DebugEnabled(mlsrv_TMLServerBaseComponent* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        return o->DebugEnabled() ? 1 : 0;
    });
}

int mlsrv_TMLServerBaseComponent_get_DebugDetail(mlsrv_TMLServerBaseComponent* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        return o->DebugDetail() ? 1 : 0;
    });
}

int mlsrv_TMLServerBaseComponent_get_DebugTimeStamp(mlsrv_TMLServerBaseComponent* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        return o->DebugTimeStamp() ? 1 : 0;
    });
}

void mlsrv_TMLServerBaseComponent_set_DebugTimeStamp(mlsrv_TMLServerBaseComponent* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponent>(self));
        o->DebugTimeStamp(value != 0);
    });
}

// ---- TMLServerBaseComponentWithState (MLsrvBas) ----

void mlsrv_TMLServerBaseComponentWithState_SetState(mlsrv_TMLServerBaseComponentWithState* self, uint8_t state, uint8_t subState)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponentWithState>(self));
        o->SetState(state, subState);
    });
}

void mlsrv_TMLServerBaseComponentWithState_Trigger(mlsrv_TMLServerBaseComponentWithState* self, uint8_t action, uint8_t a, uint8_t b, uint8_t c)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponentWithState>(self));
        o->Trigger(action, a, b, c);
    });
}

void mlsrv_TMLServerBaseComponentWithState_ResetState(mlsrv_TMLServerBaseComponentWithState* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponentWithState>(self));
        o->ResetState();
    });
}

int mlsrv_TMLServerBaseComponentWithState_IsBusy(mlsrv_TMLServerBaseComponentWithState* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponentWithState>(self));
        return o->IsBusy() ? 1 : 0;
    });
}

void mlsrv_TMLServerBaseComponentWithState_ActivateParentState(mlsrv_TMLServerBaseComponentWithState* self, const mlsrv_TStateRecord* record)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponentWithState>(self));
        o->ActivateParentState(Record(record));
    });
}

void mlsrv_TMLServerBaseComponentWithState_OnStateChange(mlsrv_TMLServerBaseComponentWithState* self, mlsrv_TMLServerBaseComponentWithState_OnStateChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponentWithState>(self));
        SetCallback(o->OnStateChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLServerBaseComponentWithState_OnStateChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

uint8_t mlsrv_TMLServerBaseComponentWithState_get_State(mlsrv_TMLServerBaseComponentWithState* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponentWithState>(self));
        return o->State();
    });
}

uint8_t mlsrv_TMLServerBaseComponentWithState_get_SubState(mlsrv_TMLServerBaseComponentWithState* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerBaseComponentWithState>(self));
        return o->SubState();
    });
}

// ---- TMLServerBaseObject (MLsrvBas) ----

void mlsrv_TMLServerBaseObject_SetDebug(mlsrv_TMLServerBaseObject* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        o->SetDebug(value != 0);
    });
}

void mlsrv_TMLServerBaseObject_SetDebugAll(mlsrv_TMLServerBaseObject* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        o->SetDebugAll(value != 0);
    });
}

void mlsrv_TMLServerBaseObject_DWriteLn(mlsrv_TMLServerBaseObject* self, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        o->DWriteLn(Text(text));
    });
}

void mlsrv_TMLServerBaseObject_Destroy(mlsrv_TMLServerBaseObject* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMLServerBaseObject_OnDebug(mlsrv_TMLServerBaseObject* self, mlsrv_TMLServerBaseObject_OnDebug_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        SetCallback(o->OnDebug, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLServerBaseObject_OnDebug_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1.c_str());
            };
        });
    });
}

int32_t mlsrv_TMLServerBaseObject_get_Name(mlsrv_TMLServerBaseObject* self, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        return CopyText(o->Name(), buffer, size);
    });
}

int mlsrv_TMLServerBaseObject_get_Debug(mlsrv_TMLServerBaseObject* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        return o->Debug() ? 1 : 0;
    });
}

int mlsrv_TMLServerBaseObject_get_DebugAll(mlsrv_TMLServerBaseObject* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        return o->DebugAll() ? 1 : 0;
    });
}

int mlsrv_TMLServerBaseObject_get_DebugTimeStamp(mlsrv_TMLServerBaseObject* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        return o->DebugTimeStamp() ? 1 : 0;
    });
}

void mlsrv_TMLServerBaseObject_set_DebugTimeStamp(mlsrv_TMLServerBaseObject* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerBaseObject>(self));
        o->DebugTimeStamp(value != 0);
    });
}

// ---- TMLserverStateStack (MLsrvSSK) ----

mlsrv_TMLserverStateStack* mlsrv_TMLserverStateStack_Create(mlsrv_THWpostOffice* postOffice)
{
    return Guard([&] {
        auto o = new TMLserverStateStack(Arg<THWpostOffice>(postOffice));
        Own(o);
        return ToHandle<mlsrv_TMLserverStateStack>(o);
    });
}

void mlsrv_TMLserverStateStack_Destroy(mlsrv_TMLserverStateStack* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMLserverStateStack_Register(mlsrv_TMLserverStateStack* self, mlsrv_TMLServerBaseComponentWithState* component)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        o->Register(Arg<TMLServerBaseComponentWithState>(component));
    });
}

void mlsrv_TMLserverStateStack_Push(mlsrv_TMLserverStateStack* self, const mlsrv_TStateRecord* record)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        o->Push(Record(record));
    });
}

void mlsrv_TMLserverStateStack_PushFront(mlsrv_TMLserverStateStack* self, const mlsrv_TStateRecord* record)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        o->PushFront(Record(record));
    });
}

void mlsrv_TMLserverStateStack_Next(mlsrv_TMLserverStateStack* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        o->Next();
    });
}

void mlsrv_TMLserverStateStack_Clear(mlsrv_TMLserverStateStack* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        o->Clear();
    });
}

int32_t mlsrv_TMLserverStateStack_GetText(mlsrv_TMLserverStateStack* self, const char* text, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        std::string textValue = Text(text);
        o->GetText(textValue);
        return CopyText(textValue, buffer, size);
    });
}

int mlsrv_TMLserverStateStack_CanActivate(mlsrv_TMLserverStateStack* self, const mlsrv_TStateRecord* record)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        return o->CanActivate(Record(record)) ? 1 : 0;
    });
}

int mlsrv_TMLserverStateStack_IsBusy(mlsrv_TMLserverStateStack* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        return o->IsBusy() ? 1 : 0;
    });
}

mlsrv_TMLServerBaseComponentWithState* mlsrv_TMLserverStateStack_GetBusyComponent(mlsrv_TMLserverStateStack* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        return ToHandle<mlsrv_TMLServerBaseComponentWithState>(o->GetBusyComponent());
    });
}

void mlsrv_TMLserverStateStack_OnTimeout(mlsrv_TMLserverStateStack* self, mlsrv_TMLserverStateStack_OnTimeout_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        SetCallback(o->OnTimeout, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverStateStack_OnTimeout_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

int mlsrv_TMLserverStateStack_get_Enabled(mlsrv_TMLserverStateStack* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        return o->Enabled() ? 1 : 0;
    });
}

void mlsrv_TMLserverStateStack_set_Enabled(mlsrv_TMLserverStateStack* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        o->Enabled(value != 0);
    });
}

int32_t mlsrv_TMLserverStateStack_get_Timeout(mlsrv_TMLserverStateStack* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        return o->Timeout();
    });
}

void mlsrv_TMLserverStateStack_set_Timeout(mlsrv_TMLserverStateStack* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverStateStack>(self));
        o->Timeout(value);
    });
}

// ---- TTimer (ExtCtrls) ----

void mlsrv_TTimer_ProcessTimers(int64_t now)
{
    Guard([&] {
        TTimer::ProcessTimers(now);
    });
}

mlsrv_TTimer* mlsrv_TTimer_Create(void)
{
    return Guard([&] {
        return ToHandle<mlsrv_TTimer>(new TTimer());
    });
}

void mlsrv_TTimer_Destroy(mlsrv_TTimer* self)
{
    Guard([&] {
        delete From<TTimer>(self);
        PurgeSlots();
    });
}

int32_t mlsrv_TTimer_get_Interval(mlsrv_TTimer* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TTimer>(self));
        return o->Interval();
    });
}

void mlsrv_TTimer_set_Interval(mlsrv_TTimer* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TTimer>(self));
        o->Interval(value);
    });
}

int mlsrv_TTimer_get_Enabled(mlsrv_TTimer* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TTimer>(self));
        return o->Enabled() ? 1 : 0;
    });
}

void mlsrv_TTimer_set_Enabled(mlsrv_TTimer* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TTimer>(self));
        o->Enabled(value != 0);
    });
}

int32_t mlsrv_TTimer_get_Tag(mlsrv_TTimer* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TTimer>(self));
        return o->Tag();
    });
}

void mlsrv_TTimer_set_Tag(mlsrv_TTimer* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TTimer>(self));
        o->Tag(value);
    });
}

void mlsrv_TTimer_OnTimer(mlsrv_TTimer* self, mlsrv_TTimer_OnTimer_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TTimer>(self));
        if (callback == nullptr)
            o->OnTimer(nullptr);
        else
            o->OnTimer([callback, context] { callback(context); });
    });
}

int mlsrv_TTimer_get_NextDue(int64_t* value)
{
    return Guard([&] {
        const auto result = TTimer::NextDue();
        if (!result)
            return 0;
        *value = *result;
        return 1;
    });
}

// ---- TMLserverSettings (MLsrvAdm) ----

void mlsrv_TMLserverSettings_Load(mlsrv_TMLserverSettings* self, const char* key, const char* name, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        o->Load(Text(key), Text(name), value);
    });
}

int mlsrv_TMLserverSettings_ValueExists(mlsrv_TMLserverSettings* self, const char* key, const char* name)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        return o->ValueExists(Text(key), Text(name)) ? 1 : 0;
    });
}

int32_t mlsrv_TMLserverSettings_ReadInteger(mlsrv_TMLserverSettings* self, const char* key, const char* name)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        return o->ReadInteger(Text(key), Text(name));
    });
}

void mlsrv_TMLserverSettings_WriteInteger(mlsrv_TMLserverSettings* self, const char* key, const char* name, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        o->WriteInteger(Text(key), Text(name), value);
    });
}

void mlsrv_TMLserverSettings_Load_2(mlsrv_TMLserverSettings* self, const char* key, const char* name, const uint8_t* value, int32_t valueLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        o->Load(Text(key), Text(name), Bytes(value, valueLength));
    });
}

int32_t mlsrv_TMLserverSettings_ReadBinary(mlsrv_TMLserverSettings* self, const char* key, const char* name, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        return CopyArray(o->ReadBinary(Text(key), Text(name)), buffer, size);
    });
}

void mlsrv_TMLserverSettings_WriteBinary(mlsrv_TMLserverSettings* self, const char* key, const char* name, const uint8_t* value, int32_t valueLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        o->WriteBinary(Text(key), Text(name), Bytes(value, valueLength));
    });
}

int32_t mlsrv_TMLserverSettings_RegReadInt(mlsrv_TMLserverSettings* self, const char* key, const char* name, int32_t defaultValue)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        return o->RegReadInt(Text(key), Text(name), defaultValue);
    });
}

int32_t mlsrv_TMLserverSettings_ReadTimeout(mlsrv_TMLserverSettings* self, const char* name, int32_t current, int writeDefault)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        return o->ReadTimeout(Text(name), current, writeDefault != 0);
    });
}

mlsrv_TMLserverSettings* mlsrv_TMLserverSettings_Create(void)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLserverSettings>(new TMLserverSettings());
    });
}

void mlsrv_TMLserverSettings_Destroy(mlsrv_TMLserverSettings* self)
{
    Guard([&] {
        delete From<TMLserverSettings>(self);
        PurgeSlots();
    });
}

void mlsrv_TMLserverSettings_OnWriteInteger(mlsrv_TMLserverSettings* self, mlsrv_TMLserverSettings_OnWriteInteger_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        SetCallback(o->OnWriteInteger, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverSettings_OnWriteInteger_cb>> slot) {
            return [slot](const auto& a0, const auto& a1, const auto& a2) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, a0.c_str(), a1.c_str(), a2);
            };
        });
    });
}

void mlsrv_TMLserverSettings_OnWriteBinary(mlsrv_TMLserverSettings* self, mlsrv_TMLserverSettings_OnWriteBinary_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverSettings>(self));
        SetCallback(o->OnWriteBinary, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverSettings_OnWriteBinary_cb>> slot) {
            return [slot](const auto& a0, const auto& a1, const auto& a2) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, a0.c_str(), a1.c_str(), a2.data(), static_cast<int32_t>(a2.size()));
            };
        });
    });
}

// ---- TMLserverAdmin (MLsrvAdm) ----

mlsrv_TMLserverAdmin* mlsrv_TMLserverAdmin_Create(int debug, int debugAll, int useUsb, int useGrayBox, uint16_t delayInitialise, uint8_t konst1, uint8_t lastLegalAdr, int localTVavailable, int forceType2connections, uint8_t systemConfiguration, uint8_t internetSwitch, uint8_t optionsProgramming, int disablePCNavigator, int fKeyBox, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLserverAdmin>(new TMLserverAdmin(debug != 0, debugAll != 0, useUsb != 0, useGrayBox != 0, delayInitialise, konst1, lastLegalAdr, localTVavailable != 0, forceType2connections != 0, systemConfiguration, internetSwitch, optionsProgramming, disablePCNavigator != 0, fKeyBox != 0, Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TMLserverAdmin_Destroy(mlsrv_TMLserverAdmin* self)
{
    Guard([&] {
        delete From<TMLserverAdmin>(self);
        PurgeSlots();
    });
}

void mlsrv_TMLserverAdmin_Dispose(mlsrv_TMLserverAdmin* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->Dispose();
    });
}

void mlsrv_TMLserverAdmin_Start(mlsrv_TMLserverAdmin* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->Start();
    });
}

void mlsrv_TMLserverAdmin_Stop(mlsrv_TMLserverAdmin* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->Stop();
    });
}

mlsrv_TMLServerBaseComponentWithState* mlsrv_TMLserverAdmin_GetBusyObject(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return ToHandle<mlsrv_TMLServerBaseComponentWithState>(o->GetBusyObject());
    });
}

uint8_t mlsrv_TMLserverAdmin_GetBusyState(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->GetBusyState();
    });
}

void mlsrv_TMLserverAdmin_LoadTimeouts(mlsrv_TMLserverAdmin* self, int writeDefaults)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->LoadTimeouts(writeDefaults != 0);
    });
}

void mlsrv_TMLserverAdmin_LoadCompatibility(mlsrv_TMLserverAdmin* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->LoadCompatibility();
    });
}

void mlsrv_TMLserverAdmin_SetCompatabilityEnabled(mlsrv_TMLserverAdmin* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->SetCompatabilityEnabled(value);
    });
}

int mlsrv_TMLserverAdmin_WndProc(mlsrv_TMLserverAdmin* self, uint32_t message, intptr_t wParam, intptr_t* value)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        const auto result = o->WndProc(message, wParam);
        if (!result)
            return 0;
        *value = *result;
        return 1;
    });
}

void mlsrv_TMLserverAdmin_PokeReceiveTGML(mlsrv_TMLserverAdmin* self, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->PokeReceiveTGML(Text(text));
    });
}

void mlsrv_TMLserverAdmin_AnswerProgramStatus(mlsrv_TMLserverAdmin* self, uint8_t destination)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->AnswerProgramStatus(destination);
    });
}

void mlsrv_TMLserverAdmin_PokeReceiveTGIR(mlsrv_TMLserverAdmin* self, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->PokeReceiveTGIR(Text(text));
    });
}

void mlsrv_TMLserverAdmin_ReceiveTGIR(mlsrv_TMLserverAdmin* self, mlsrv_Object* sender, const uint8_t* ir, int32_t irLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->ReceiveTGIR(Arg<TObject>(sender), Bytes(ir, irLength));
    });
}

void mlsrv_TMLserverAdmin_UpdateAudio(mlsrv_TMLserverAdmin* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->UpdateAudio();
    });
}

void mlsrv_TMLserverAdmin_MuteByMaster(mlsrv_TMLserverAdmin* self, int mute)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->MuteByMaster(mute != 0);
    });
}

void mlsrv_TMLserverAdmin_HandleServiceSolution(mlsrv_TMLserverAdmin* self, const uint8_t* ir, int32_t irLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->HandleServiceSolution(Bytes(ir, irLength));
    });
}

int32_t mlsrv_TMLserverAdmin_HexTextToBytes(const char* text, int32_t max, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyArray(TMLserverAdmin::HexTextToBytes(Text(text), max), buffer, size);
    });
}

void mlsrv_TMLserverAdmin_OnStarted(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnStarted_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        SetCallback(o->OnStarted, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverAdmin_OnStarted_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLserverAdmin_OnStopped(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnStopped_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        SetCallback(o->OnStopped, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverAdmin_OnStopped_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLserverAdmin_OnBeforeIR(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnBeforeIR_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        SetCallback(o->OnBeforeIR, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverAdmin_OnBeforeIR_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLserverAdmin_OnBeforeML(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnBeforeML_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        SetCallback(o->OnBeforeML, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverAdmin_OnBeforeML_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLserverAdmin_OnCrashDump(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnCrashDump_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        SetCallback(o->OnCrashDump, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverAdmin_OnCrashDump_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLserverAdmin_OnHeadphoneSwitch(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnHeadphoneSwitch_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        SetCallback(o->OnHeadphoneSwitch, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverAdmin_OnHeadphoneSwitch_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLserverAdmin_OnSubStateChange(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnSubStateChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        SetCallback(o->OnSubStateChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverAdmin_OnSubStateChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLserverAdmin_OnStandby(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_OnStandby_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        SetCallback(o->OnStandby, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLserverAdmin_OnStandby_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

mlsrv_TMLserverStateStack* mlsrv_TMLserverAdmin_get_StateStack(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return ToHandle<mlsrv_TMLserverStateStack>(o->StateStack());
    });
}

mlsrv_THWpostOffice* mlsrv_TMLserverAdmin_get_PostOffice(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return ToHandle<mlsrv_THWpostOffice>(o->PostOffice());
    });
}

mlsrv_TMLsystem* mlsrv_TMLserverAdmin_get_MLsystem(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return ToHandle<mlsrv_TMLsystem>(o->MLsystem());
    });
}

mlsrv_TMLcentralSources* mlsrv_TMLserverAdmin_get_CentralSources(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return ToHandle<mlsrv_TMLcentralSources>(o->CentralSources());
    });
}

mlsrv_TPCsources* mlsrv_TMLserverAdmin_get_PCsources(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return ToHandle<mlsrv_TPCsources>(o->PCsources());
    });
}

mlsrv_TBOaudio* mlsrv_TMLserverAdmin_get_BOaudio(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return ToHandle<mlsrv_TBOaudio>(o->BOaudio());
    });
}

mlsrv_TPLmsgCtr* mlsrv_TMLserverAdmin_get_PLmsgCtr(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return ToHandle<mlsrv_TPLmsgCtr>(o->PLmsgCtr());
    });
}

uint8_t mlsrv_TMLserverAdmin_get_RunState(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->RunState();
    });
}

int mlsrv_TMLserverAdmin_get_MutedByMaster(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->MutedByMaster() ? 1 : 0;
    });
}

int mlsrv_TMLserverAdmin_get_ReplacedByMaster(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->ReplacedByMaster() ? 1 : 0;
    });
}

int32_t mlsrv_TMLserverAdmin_get_FlsSourceActivationSequence(mlsrv_TMLserverAdmin* self, mlsrv_Object** buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return CopyHandles(o->FlsSourceActivationSequence(), buffer, size);
    });
}

int mlsrv_TMLserverAdmin_get_PlayTimer(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->PlayTimer() ? 1 : 0;
    });
}

void mlsrv_TMLserverAdmin_set_PlayTimer(mlsrv_TMLserverAdmin* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->PlayTimer(value != 0);
    });
}

int32_t mlsrv_TMLserverAdmin_get_CompatabilityEnabled(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->CompatabilityEnabled();
    });
}

int32_t mlsrv_TMLserverAdmin_get_CompatabilityAssociation(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->CompatabilityAssociation();
    });
}

int32_t mlsrv_TMLserverAdmin_get_BeoLinkMediaEnabled(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->BeoLinkMediaEnabled();
    });
}

int32_t mlsrv_TMLserverAdmin_get_CompatibilityActiveSource(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->CompatibilityActiveSource();
    });
}

int32_t mlsrv_TMLserverAdmin_get_VideoMasterOption(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->VideoMasterOption();
    });
}

int mlsrv_TMLserverAdmin_get_AvMode(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->AvMode() ? 1 : 0;
    });
}

void mlsrv_TMLserverAdmin_set_IRHook(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_set_IRHook_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        if (callback == nullptr)
            o->IRHook(nullptr);
        else
            o->IRHook([callback, context](const auto& a0, const auto& a1) { return callback(context, ToHandle<mlsrv_Object>(a0), a1.c_str()) != 0; });
    });
}

void mlsrv_TMLserverAdmin_set_MLHook(mlsrv_TMLserverAdmin* self, mlsrv_TMLserverAdmin_set_MLHook_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        if (callback == nullptr)
            o->MLHook(nullptr);
        else
            o->MLHook([callback, context](const auto& a0, const auto& a1) { return callback(context, ToHandle<mlsrv_Object>(a0), a1.c_str()) != 0; });
    });
}

int32_t mlsrv_TMLserverAdmin_get_DelayUnitialise(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->DelayUnitialise();
    });
}

void mlsrv_TMLserverAdmin_set_DelayUnitialise(mlsrv_TMLserverAdmin* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->DelayUnitialise(value);
    });
}

int32_t mlsrv_TMLserverAdmin_get_TimeoutState(mlsrv_TMLserverAdmin* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        return o->TimeoutState();
    });
}

void mlsrv_TMLserverAdmin_set_TimeoutState(mlsrv_TMLserverAdmin* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLserverAdmin>(self));
        o->TimeoutState(value);
    });
}

// ---- THWpostOffice (HWpstOfc) ----

mlsrv_THWpostOffice* mlsrv_THWpostOffice_Create(int debug, int debugAll, int useUsb, int useGrayBox, uint16_t delayInitialise, uint8_t konst1, uint8_t lastLegalAdr, uint8_t systemConfiguration)
{
    return Guard([&] {
        auto o = new THWpostOffice(debug != 0, debugAll != 0, useUsb != 0, useGrayBox != 0, delayInitialise, konst1, lastLegalAdr, systemConfiguration);
        Own(o);
        return ToHandle<mlsrv_THWpostOffice>(o);
    });
}

uint8_t mlsrv_THWpostOffice_GetNodeAddress(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return o->GetNodeAddress();
    });
}

void mlsrv_THWpostOffice_TransmitRaw(mlsrv_THWpostOffice* self, uint8_t serviceObject, const uint8_t* data, int32_t dataLength)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->TransmitRaw(serviceObject, Bytes(data, dataLength));
    });
}

void mlsrv_THWpostOffice_Transmit(mlsrv_THWpostOffice* self, uint8_t service, uint8_t obj, const uint8_t* data, int32_t dataLength)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->Transmit(static_cast<UsbService>(service), static_cast<UsbObject>(obj), Bytes(data, dataLength));
    });
}

void mlsrv_THWpostOffice_TransmitBLActiveTGasText(mlsrv_THWpostOffice* self, uint8_t serviceObject, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->TransmitBLActiveTGasText(serviceObject, Text(text));
    });
}

void mlsrv_THWpostOffice_TransmitMLasText(mlsrv_THWpostOffice* self, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->TransmitMLasText(Text(text));
    });
}

void mlsrv_THWpostOffice_LogOffFromHardware(mlsrv_THWpostOffice* self)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->LogOffFromHardware();
    });
}

void mlsrv_THWpostOffice_Warning(mlsrv_THWpostOffice* self, mlsrv_Object* sender, int32_t code, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->Warning(Arg<TObject>(sender), code, Text(text));
    });
}

void mlsrv_THWpostOffice_SetInitialised(mlsrv_THWpostOffice* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->SetInitialised(value != 0);
    });
}

void mlsrv_THWpostOffice_Destroy(mlsrv_THWpostOffice* self)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_THWpostOffice_SimulateErrors(mlsrv_THWpostOffice* self, int32_t flashFileErrors, int32_t flashErrors)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->SimulateErrors(flashFileErrors, flashErrors);
    });
}

void mlsrv_THWpostOffice_OnInitChanged(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnInitChanged_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnInitChanged, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnInitChanged_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnMLstateChange(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnMLstateChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnMLstateChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnMLstateChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnNodeAdrChange(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnNodeAdrChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnNodeAdrChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnNodeAdrChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnIRoptionsProgramming(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnIRoptionsProgramming_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnIRoptionsProgramming, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnIRoptionsProgramming_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnConnectedChanged(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnConnectedChanged_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnConnectedChanged, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnConnectedChanged_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnChange(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnReceiveTGML(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnReceiveTGML_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnReceiveTGML, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnReceiveTGML_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1.data(), static_cast<int32_t>(a1.size()));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnReceiveTGIR(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnReceiveTGIR_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnReceiveTGIR, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnReceiveTGIR_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1.data(), static_cast<int32_t>(a1.size()));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnSound(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnSound_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnSound, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnSound_cb>> slot) {
            return [slot](const auto& a0, const auto& a1, const auto& a2) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), static_cast<uint8_t>(a1), a2.data(), static_cast<int32_t>(a2.size()));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnKey(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnKey_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnKey, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnKey_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_THWpostOffice_OnPowerLink(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnPowerLink_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnPowerLink, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnPowerLink_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_THWpostOffice_OnRegsDebug(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnRegsDebug_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnRegsDebug, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnRegsDebug_cb>> slot) {
            return [slot](const auto& a0, const auto& a1, const auto& a2) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), static_cast<uint8_t>(a1), a2.data(), static_cast<int32_t>(a2.size()));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnDeviceID(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnDeviceID_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnDeviceID, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnDeviceID_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1);
            };
        });
    });
}

void mlsrv_THWpostOffice_OnFanStatus(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnFanStatus_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnFanStatus, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnFanStatus_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1.data(), static_cast<int32_t>(a1.size()));
            };
        });
    });
}

void mlsrv_THWpostOffice_OnWarning(mlsrv_THWpostOffice* self, mlsrv_THWpostOffice_OnWarning_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        SetCallback(o->OnWarning, callback, context, [](std::shared_ptr<TSlot<mlsrv_THWpostOffice_OnWarning_cb>> slot) {
            return [slot](const auto& a0, const auto& a1, const auto& a2) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1, a2.c_str());
            };
        });
    });
}

mlsrv_TUSBMLproxy* mlsrv_THWpostOffice_get_USBproxy(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return ToHandle<mlsrv_TUSBMLproxy>(o->USBproxy());
    });
}

int mlsrv_THWpostOffice_get_UseUSB(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return o->UseUSB() ? 1 : 0;
    });
}

int mlsrv_THWpostOffice_get_UseGrayBox(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return o->UseGrayBox() ? 1 : 0;
    });
}

uint8_t mlsrv_THWpostOffice_get_LastLegalAdr(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return o->LastLegalAdr();
    });
}

uint8_t mlsrv_THWpostOffice_get_OptionsProgramming(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return o->OptionsProgramming();
    });
}

void mlsrv_THWpostOffice_set_OptionsProgramming(mlsrv_THWpostOffice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->OptionsProgramming(value);
    });
}

uint8_t mlsrv_THWpostOffice_get_SystemConfiguration(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return o->SystemConfiguration();
    });
}

int mlsrv_THWpostOffice_get_SendDebugOnConnect(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return o->SendDebugOnConnect() ? 1 : 0;
    });
}

void mlsrv_THWpostOffice_set_SendDebugOnConnect(mlsrv_THWpostOffice* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        o->SendDebugOnConnect(value != 0);
    });
}

int mlsrv_THWpostOffice_get_Initialised(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return o->Initialised() ? 1 : 0;
    });
}

int mlsrv_THWpostOffice_get_Connected(mlsrv_THWpostOffice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<THWpostOffice>(self));
        return o->Connected() ? 1 : 0;
    });
}

// ---- TUSBMLproxy (HWpstOfc) ----

void mlsrv_TUSBMLproxy_TransmitRaw(mlsrv_TUSBMLproxy* self, uint8_t serviceObject, const uint8_t* data, int32_t dataLength)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->TransmitRaw(serviceObject, Bytes(data, dataLength));
    });
}

void mlsrv_TUSBMLproxy_Transmit(mlsrv_TUSBMLproxy* self, uint8_t service, uint8_t obj, const uint8_t* data, int32_t dataLength)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->Transmit(static_cast<UsbService>(service), static_cast<UsbObject>(obj), Bytes(data, dataLength));
    });
}

void mlsrv_TUSBMLproxy_SimulateReceive(mlsrv_TUSBMLproxy* self, const uint8_t* frame, int32_t frameLength)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->SimulateReceive(Bytes(frame, frameLength));
    });
}

void mlsrv_TUSBMLproxy_RequestDeviceID(mlsrv_TUSBMLproxy* self)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->RequestDeviceID();
    });
}

void mlsrv_TUSBMLproxy_SetConnected(mlsrv_TUSBMLproxy* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->SetConnected(value != 0);
    });
}

void mlsrv_TUSBMLproxy_SetInitialised(mlsrv_TUSBMLproxy* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->SetInitialised(value != 0);
    });
}

int mlsrv_TUSBMLproxy_WndProc(mlsrv_TUSBMLproxy* self, uint32_t message, intptr_t wParam, intptr_t* value)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        const auto result = o->WndProc(message, wParam);
        if (!result)
            return 0;
        *value = *result;
        return 1;
    });
}

void mlsrv_TUSBMLproxy_Poll(mlsrv_TUSBMLproxy* self, int32_t timeoutMs)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->Poll(timeoutMs);
    });
}

int32_t mlsrv_TUSBMLproxy_OptionData(int32_t systemConfiguration, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyArray(TUSBMLproxy::OptionData(systemConfiguration), buffer, size);
    });
}

int32_t mlsrv_TUSBMLproxy_FormatTelegram(const uint8_t* t, int32_t tLength, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyText(TUSBMLproxy::FormatTelegram(Bytes(t, tLength)), buffer, size);
    });
}

void mlsrv_TUSBMLproxy_OnInitChange(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnInitChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        SetCallback(o->OnInitChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TUSBMLproxy_OnInitChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TUSBMLproxy_OnMLstateChange(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnMLstateChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        SetCallback(o->OnMLstateChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TUSBMLproxy_OnMLstateChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TUSBMLproxy_OnNodeAdrChange(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnNodeAdrChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        SetCallback(o->OnNodeAdrChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TUSBMLproxy_OnNodeAdrChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TUSBMLproxy_OnConnectedChange(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnConnectedChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        SetCallback(o->OnConnectedChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TUSBMLproxy_OnConnectedChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TUSBMLproxy_OnReceive(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnReceive_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        SetCallback(o->OnReceive, callback, context, [](std::shared_ptr<TSlot<mlsrv_TUSBMLproxy_OnReceive_cb>> slot) {
            return [slot](const auto& a0, const auto& a1, const auto& a2) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), static_cast<uint8_t>(a1), a2.data(), static_cast<int32_t>(a2.size()));
            };
        });
    });
}

void mlsrv_TUSBMLproxy_OnFlashStopAck(mlsrv_TUSBMLproxy* self, mlsrv_TUSBMLproxy_OnFlashStopAck_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        SetCallback(o->OnFlashStopAck, callback, context, [](std::shared_ptr<TSlot<mlsrv_TUSBMLproxy_OnFlashStopAck_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

mlsrv_TMLServerWDM* mlsrv_TUSBMLproxy_get_WDM(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return ToHandle<mlsrv_TMLServerWDM>(o->WDM());
    });
}

mlsrv_TBLactiveFlash* mlsrv_TUSBMLproxy_get_Flash(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return ToHandle<mlsrv_TBLactiveFlash>(o->Flash());
    });
}

uint16_t mlsrv_TUSBMLproxy_get_FirmSWver(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->FirmSWver();
    });
}

uint8_t mlsrv_TUSBMLproxy_get_VersionByte5(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->VersionByte5();
    });
}

uint8_t mlsrv_TUSBMLproxy_get_BLHWVersion(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->BLHWVersion();
    });
}

uint8_t mlsrv_TUSBMLproxy_get_MLstate(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->MLstate();
    });
}

int mlsrv_TUSBMLproxy_get_TxBufFree(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->TxBufFree() ? 1 : 0;
    });
}

uint8_t mlsrv_TUSBMLproxy_get_NodeAddress(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->NodeAddress();
    });
}

int mlsrv_TUSBMLproxy_get_Initialising(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->Initialising() ? 1 : 0;
    });
}

int mlsrv_TUSBMLproxy_get_Initialised(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->Initialised() ? 1 : 0;
    });
}

uint16_t mlsrv_TUSBMLproxy_get_TGinterByteTimeout(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->TGinterByteTimeout();
    });
}

void mlsrv_TUSBMLproxy_set_TGinterByteTimeout(mlsrv_TUSBMLproxy* self, uint16_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->TGinterByteTimeout(value);
    });
}

uint16_t mlsrv_TUSBMLproxy_get_FlashResultTimeout(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->FlashResultTimeout();
    });
}

void mlsrv_TUSBMLproxy_set_FlashResultTimeout(mlsrv_TUSBMLproxy* self, uint16_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->FlashResultTimeout(value);
    });
}

uint8_t mlsrv_TUSBMLproxy_get_SystemConfiguration(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->SystemConfiguration();
    });
}

int32_t mlsrv_TUSBMLproxy_get_InitialiseTimeout(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->InitialiseTimeout();
    });
}

void mlsrv_TUSBMLproxy_set_InitialiseTimeout(mlsrv_TUSBMLproxy* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->InitialiseTimeout(value);
    });
}

int32_t mlsrv_TUSBMLproxy_get_TxBufFreeTimeout(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->TxBufFreeTimeout();
    });
}

void mlsrv_TUSBMLproxy_set_TxBufFreeTimeout(mlsrv_TUSBMLproxy* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->TxBufFreeTimeout(value);
    });
}

int32_t mlsrv_TUSBMLproxy_get_InfUnsuspendDelay(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->InfUnsuspendDelay();
    });
}

void mlsrv_TUSBMLproxy_set_InfUnsuspendDelay(mlsrv_TUSBMLproxy* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        o->InfUnsuspendDelay(value);
    });
}

int mlsrv_TUSBMLproxy_get_Connected(mlsrv_TUSBMLproxy* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TUSBMLproxy>(self));
        return o->Connected() ? 1 : 0;
    });
}

// ---- TBLactiveFlash (HWpstOfc) ----

void mlsrv_TBLactiveFlash_FlashHex(mlsrv_TBLactiveFlash* self, const char* fileName, uint16_t baseAddress, int extended)
{
    Guard([&] {
        auto o = &NotNull(From<TBLactiveFlash>(self));
        o->FlashHex(Text(fileName), baseAddress, extended != 0);
    });
}

void mlsrv_TBLactiveFlash_FlashCancel(mlsrv_TBLactiveFlash* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBLactiveFlash>(self));
        o->FlashCancel();
    });
}

void mlsrv_TBLactiveFlash_OnMessage(mlsrv_TBLactiveFlash* self, mlsrv_TBLactiveFlash_OnMessage_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TBLactiveFlash>(self));
        SetCallback(o->OnMessage, callback, context, [](std::shared_ptr<TSlot<mlsrv_TBLactiveFlash_OnMessage_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1.c_str());
            };
        });
    });
}

void mlsrv_TBLactiveFlash_OnError(mlsrv_TBLactiveFlash* self, mlsrv_TBLactiveFlash_OnError_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TBLactiveFlash>(self));
        SetCallback(o->OnError, callback, context, [](std::shared_ptr<TSlot<mlsrv_TBLactiveFlash_OnError_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1);
            };
        });
    });
}

void mlsrv_TBLactiveFlash_set_OnFlashEnd(mlsrv_TBLactiveFlash* self, mlsrv_TBLactiveFlash_set_OnFlashEnd_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TBLactiveFlash>(self));
        if (callback == nullptr)
            o->OnFlashEnd(nullptr);
        else
            o->OnFlashEnd([callback, context](const auto& a0, const auto& a1) { return callback(context, ToHandle<mlsrv_Object>(a0), a1) != 0; });
    });
}

// ---- TMLServerWDM (HWpstOfc) ----

mlsrv_TMLServerWDM* mlsrv_TMLServerWDM_Create(void)
{
    return Guard([&] {
        auto o = new TMLServerWDM();
        Own(o);
        return ToHandle<mlsrv_TMLServerWDM>(o);
    });
}

void mlsrv_TMLServerWDM_Destroy(mlsrv_TMLServerWDM* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerWDM>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMLServerWDM_SetConnected(mlsrv_TMLServerWDM* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerWDM>(self));
        o->SetConnected(value != 0);
    });
}

int32_t mlsrv_TMLServerWDM_Write(mlsrv_TMLServerWDM* self, const uint8_t* data, int32_t dataLength)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerWDM>(self));
        return o->Write(Bytes(data, dataLength));
    });
}

void mlsrv_TMLServerWDM_OnReceive(mlsrv_TMLServerWDM* self, mlsrv_TMLServerWDM_OnReceive_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerWDM>(self));
        SetCallback(o->OnReceive, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLServerWDM_OnReceive_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1.data(), static_cast<int32_t>(a1.size()));
            };
        });
    });
}

void mlsrv_TMLServerWDM_OnDeviceChange(mlsrv_TMLServerWDM* self, mlsrv_TMLServerWDM_OnDeviceChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLServerWDM>(self));
        SetCallback(o->OnDeviceChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLServerWDM_OnDeviceChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

int mlsrv_TMLServerWDM_get_Connected(mlsrv_TMLServerWDM* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLServerWDM>(self));
        return o->Connected() ? 1 : 0;
    });
}

// ---- TMLsystem (MLsystem) ----

mlsrv_TMLsystem* mlsrv_TMLsystem_Create(int standbyDebug, mlsrv_THWpostOffice* postOffice, mlsrv_TMLserverStateStack* stateStack, int32_t systemConfiguration, int disablePCNavigator, int fKeyBox, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        auto o = new TMLsystem(standbyDebug != 0, Arg<THWpostOffice>(postOffice), Arg<TMLserverStateStack>(stateStack), systemConfiguration, disablePCNavigator != 0, fKeyBox != 0, Arg<TMLserverSettings>(registry));
        Own(o);
        return ToHandle<mlsrv_TMLsystem>(o);
    });
}

void mlsrv_TMLsystem_Destroy(mlsrv_TMLsystem* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMLsystem_TGprocess(mlsrv_TMLsystem* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TMLsystem_IRprocess(mlsrv_TMLsystem* self, const uint8_t* ir, int32_t irLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        o->IRprocess(Bytes(ir, irLength));
    });
}

int mlsrv_TMLsystem_AcceptAddr(mlsrv_TMLsystem* self, uint8_t adr, int allowAll, int allowAllSourceUsers)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return o->AcceptAddr(adr, allowAll != 0, allowAllSourceUsers != 0) ? 1 : 0;
    });
}

void mlsrv_TMLsystem_SendIRsimul(mlsrv_TMLsystem* self, uint8_t destination, uint8_t source, uint8_t code, uint8_t x, int flag)
{
    Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        o->SendIRsimul(destination, source, code, x, flag != 0);
    });
}

void mlsrv_TMLsystem_Warning(mlsrv_TMLsystem* self, mlsrv_Object* sender, int32_t code, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        o->Warning(Arg<TObject>(sender), code, Text(text));
    });
}

void mlsrv_TMLsystem_CrashDump(mlsrv_TMLsystem* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        o->CrashDump();
    });
}

int mlsrv_TMLsystem_IsConf1or6WithoutOptionsProgramming(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return o->IsConf1or6WithoutOptionsProgramming() ? 1 : 0;
    });
}

void mlsrv_TMLsystem_OnCrashDump(mlsrv_TMLsystem* self, mlsrv_TMLsystem_OnCrashDump_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        SetCallback(o->OnCrashDump, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLsystem_OnCrashDump_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

uint8_t mlsrv_TMLsystem_get_SystemConfiguration(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return o->SystemConfiguration();
    });
}

int mlsrv_TMLsystem_get_LocalTVavailable(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return o->LocalTVavailable() ? 1 : 0;
    });
}

void mlsrv_TMLsystem_set_LocalTVavailable(mlsrv_TMLsystem* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        o->LocalTVavailable(value != 0);
    });
}

int mlsrv_TMLsystem_get_ForceType2connections(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return o->ForceType2connections() ? 1 : 0;
    });
}

void mlsrv_TMLsystem_set_ForceType2connections(mlsrv_TMLsystem* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        o->ForceType2connections(value != 0);
    });
}

int mlsrv_TMLsystem_get_DisablePCNavigator(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return o->DisablePCNavigator() ? 1 : 0;
    });
}

mlsrv_THWpostOffice* mlsrv_TMLsystem_get_PostOffice(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return ToHandle<mlsrv_THWpostOffice>(o->PostOffice());
    });
}

mlsrv_TMLserverStateStack* mlsrv_TMLsystem_get_StateStack(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return ToHandle<mlsrv_TMLserverStateStack>(o->StateStack());
    });
}

mlsrv_TMasterExist* mlsrv_TMLsystem_get_MasterExist(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return ToHandle<mlsrv_TMasterExist>(o->MasterExist());
    });
}

mlsrv_TAudioLinkLog* mlsrv_TMLsystem_get_AudioLinkLog(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return ToHandle<mlsrv_TAudioLinkLog>(o->AudioLinkLog());
    });
}

mlsrv_TFunctionKey* mlsrv_TMLsystem_get_FunctionKey(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return ToHandle<mlsrv_TFunctionKey>(o->FunctionKey());
    });
}

mlsrv_TStandby* mlsrv_TMLsystem_get_Standby(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return ToHandle<mlsrv_TStandby>(o->Standby());
    });
}

mlsrv_TAutoClock* mlsrv_TMLsystem_get_AutoClock(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return ToHandle<mlsrv_TAutoClock>(o->AutoClock());
    });
}

uint8_t mlsrv_TMLsystem_get_Node(mlsrv_TMLsystem* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLsystem>(self));
        return o->Node();
    });
}

// ---- TMasterExist (MLsystem) ----

void mlsrv_TMasterExist_Destroy(mlsrv_TMasterExist* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExist>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMasterExist_TGprocess(mlsrv_TMasterExist* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExist>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TMasterExist_SendProductInfo(mlsrv_TMasterExist* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExist>(self));
        o->SendProductInfo();
    });
}

void mlsrv_TMasterExist_OnPCscreenExist(mlsrv_TMasterExist* self, mlsrv_TMasterExist_OnPCscreenExist_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExist>(self));
        SetCallback(o->OnPCscreenExist, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMasterExist_OnPCscreenExist_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1);
            };
        });
    });
}

mlsrv_TMasterExistQuery* mlsrv_TMasterExist_get_QueryAM(mlsrv_TMasterExist* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMasterExist>(self));
        return ToHandle<mlsrv_TMasterExistQuery>(o->QueryAM());
    });
}

mlsrv_TMasterExistQuery* mlsrv_TMasterExist_get_QueryVM(mlsrv_TMasterExist* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMasterExist>(self));
        return ToHandle<mlsrv_TMasterExistQuery>(o->QueryVM());
    });
}

mlsrv_TUserMasterExistQuery* mlsrv_TMasterExist_get_UserMasterExistQuery(mlsrv_TMasterExist* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMasterExist>(self));
        return ToHandle<mlsrv_TUserMasterExistQuery>(o->UserMasterExistQuery());
    });
}

mlsrv_TMasterExistServe* mlsrv_TMasterExist_get_Serve(mlsrv_TMasterExist* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMasterExist>(self));
        return ToHandle<mlsrv_TMasterExistServe>(o->Serve());
    });
}

mlsrv_TMasterExistSL* mlsrv_TMasterExist_get_SL(mlsrv_TMasterExist* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMasterExist>(self));
        return ToHandle<mlsrv_TMasterExistSL>(o->SL());
    });
}

// ---- TUserMasterExistQuery (MLsystem) ----

void mlsrv_TUserMasterExistQuery_Destroy(mlsrv_TUserMasterExistQuery* self)
{
    Guard([&] {
        auto o = &NotNull(From<TUserMasterExistQuery>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TUserMasterExistQuery_Result(mlsrv_TUserMasterExistQuery* self, uint8_t address, int exists)
{
    Guard([&] {
        auto o = &NotNull(From<TUserMasterExistQuery>(self));
        o->Result(address, exists != 0);
    });
}

void mlsrv_TUserMasterExistQuery_TGprocess(mlsrv_TUserMasterExistQuery* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TUserMasterExistQuery>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TUserMasterExistQuery_Query(mlsrv_TUserMasterExistQuery* self, uint8_t address, mlsrv_Object* requester)
{
    Guard([&] {
        auto o = &NotNull(From<TUserMasterExistQuery>(self));
        o->Query(address, Arg<TObject>(requester));
    });
}

void mlsrv_TUserMasterExistQuery_OnResult(mlsrv_TUserMasterExistQuery* self, mlsrv_TUserMasterExistQuery_OnResult_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TUserMasterExistQuery>(self));
        SetCallback(o->OnResult, callback, context, [](std::shared_ptr<TSlot<mlsrv_TUserMasterExistQuery_OnResult_cb>> slot) {
            return [slot](const auto& a0, const auto& a1, const auto& a2, const auto& a3) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1, a2 ? 1 : 0, ToHandle<mlsrv_Object>(a3));
            };
        });
    });
}

// ---- TMasterExistQuery (MLsystem) ----

void mlsrv_TMasterExistQuery_Destroy(mlsrv_TMasterExistQuery* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExistQuery>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMasterExistQuery_TGprocess(mlsrv_TMasterExistQuery* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExistQuery>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TMasterExistQuery_Query(mlsrv_TMasterExistQuery* self, mlsrv_TMLServerBaseComponent* requester)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExistQuery>(self));
        o->Query(Arg<TMLServerBaseComponent>(requester));
    });
}

uint8_t mlsrv_TMasterExistQuery_get_Destination(mlsrv_TMasterExistQuery* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMasterExistQuery>(self));
        return o->Destination();
    });
}

int32_t mlsrv_TMasterExistQuery_get_Timeout(mlsrv_TMasterExistQuery* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMasterExistQuery>(self));
        return o->Timeout();
    });
}

void mlsrv_TMasterExistQuery_set_Timeout(mlsrv_TMasterExistQuery* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExistQuery>(self));
        o->Timeout(value);
    });
}

// ---- TMasterExistServe (MLsystem) ----

void mlsrv_TMasterExistServe_Destroy(mlsrv_TMasterExistServe* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExistServe>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMasterExistServe_TGprocess(mlsrv_TMasterExistServe* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExistServe>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

// ---- TMasterExistSL (MLsystem) ----

void mlsrv_TMasterExistSL_Destroy(mlsrv_TMasterExistSL* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExistSL>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMasterExistSL_TGprocess(mlsrv_TMasterExistSL* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMasterExistSL>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

int32_t mlsrv_TMasterExistSL_Answer96aTelegram(uint8_t destination, uint8_t sender, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyArray(TMasterExistSL::Answer96aTelegram(destination, sender), buffer, size);
    });
}

int32_t mlsrv_TMasterExistSL_Answer96bTelegram(uint8_t destination, uint8_t sender, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyArray(TMasterExistSL::Answer96bTelegram(destination, sender), buffer, size);
    });
}

// ---- TFunctionKey (MLsystem) ----

void mlsrv_TFunctionKey_Destroy(mlsrv_TFunctionKey* self)
{
    Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TFunctionKey_TGprocess(mlsrv_TFunctionKey* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TFunctionKey_RequestKey(mlsrv_TFunctionKey* self, mlsrv_TMLServerBaseComponent* applicant)
{
    Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        o->RequestKey(Arg<TMLServerBaseComponent>(applicant));
    });
}

void mlsrv_TFunctionKey_ReleaseKey(mlsrv_TFunctionKey* self, mlsrv_TMLServerBaseComponent* applicant)
{
    Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        o->ReleaseKey(Arg<TMLServerBaseComponent>(applicant));
    });
}

void mlsrv_TFunctionKey_KeyResponse(mlsrv_TFunctionKey* self, mlsrv_Object* sender, int granted)
{
    Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        o->KeyResponse(Arg<TObject>(sender), granted != 0);
    });
}

void mlsrv_TFunctionKey_OnChange(mlsrv_TFunctionKey* self, mlsrv_TFunctionKey_OnChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        SetCallback(o->OnChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TFunctionKey_OnChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

int mlsrv_TFunctionKey_get_Box(mlsrv_TFunctionKey* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        return o->Box() ? 1 : 0;
    });
}

int mlsrv_TFunctionKey_get_KeyAtPC(mlsrv_TFunctionKey* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        return o->KeyAtPC() ? 1 : 0;
    });
}

mlsrv_TMLServerBaseComponent* mlsrv_TFunctionKey_get_LocalKeyOwner(mlsrv_TFunctionKey* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        return ToHandle<mlsrv_TMLServerBaseComponent>(o->LocalKeyOwner());
    });
}

int32_t mlsrv_TFunctionKey_get_Timeout(mlsrv_TFunctionKey* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        return o->Timeout();
    });
}

void mlsrv_TFunctionKey_set_Timeout(mlsrv_TFunctionKey* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TFunctionKey>(self));
        o->Timeout(value);
    });
}

// ---- TAudioLinkLog (MLsystem) ----

void mlsrv_TAudioLinkLog_Destroy(mlsrv_TAudioLinkLog* self)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLog>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TAudioLinkLog_TGprocess(mlsrv_TAudioLinkLog* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLog>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

mlsrv_TAudioLinkLogQuery* mlsrv_TAudioLinkLog_get_Query(mlsrv_TAudioLinkLog* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLog>(self));
        return ToHandle<mlsrv_TAudioLinkLogQuery>(o->Query());
    });
}

mlsrv_TAudioLinkLogServe* mlsrv_TAudioLinkLog_get_Serve(mlsrv_TAudioLinkLog* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLog>(self));
        return ToHandle<mlsrv_TAudioLinkLogServe>(o->Serve());
    });
}

// ---- TAudioLinkLogQuery (MLsystem) ----

void mlsrv_TAudioLinkLogQuery_Destroy(mlsrv_TAudioLinkLogQuery* self)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogQuery>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TAudioLinkLogQuery_TGprocess(mlsrv_TAudioLinkLogQuery* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogQuery>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TAudioLinkLogQuery_RequestLinkLog(mlsrv_TAudioLinkLogQuery* self, mlsrv_TMLServerBaseComponent* requester, uint8_t destination)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogQuery>(self));
        o->RequestLinkLog(Arg<TMLServerBaseComponent>(requester), destination);
    });
}

int32_t mlsrv_TAudioLinkLogQuery_QueryTelegram(uint8_t destination, uint8_t node, int32_t systemConfiguration, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyArray(TAudioLinkLogQuery::QueryTelegram(destination, node, systemConfiguration), buffer, size);
    });
}

uint8_t mlsrv_TAudioLinkLogQuery_get_Destination(mlsrv_TAudioLinkLogQuery* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogQuery>(self));
        return o->Destination();
    });
}

uint8_t mlsrv_TAudioLinkLogQuery_get_Source(mlsrv_TAudioLinkLogQuery* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogQuery>(self));
        return o->Source();
    });
}

int mlsrv_TAudioLinkLogQuery_get_RecordLock(mlsrv_TAudioLinkLogQuery* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogQuery>(self));
        return o->RecordLock() ? 1 : 0;
    });
}

int32_t mlsrv_TAudioLinkLogQuery_get_Timeout(mlsrv_TAudioLinkLogQuery* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogQuery>(self));
        return o->Timeout();
    });
}

void mlsrv_TAudioLinkLogQuery_set_Timeout(mlsrv_TAudioLinkLogQuery* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogQuery>(self));
        o->Timeout(value);
    });
}

// ---- TAudioLinkLogServe (MLsystem) ----

void mlsrv_TAudioLinkLogServe_Destroy(mlsrv_TAudioLinkLogServe* self)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TAudioLinkLogServe_TGprocess(mlsrv_TAudioLinkLogServe* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TAudioLinkLogServe_Activate(mlsrv_TAudioLinkLogServe* self, uint8_t source, int recordLock, const int32_t* newListeners, int32_t newListenersCount)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        const auto newListenersList = Ints(newListeners, newListenersCount);
        o->Activate(source, recordLock != 0, newListeners != nullptr ? &newListenersList : nullptr);
    });
}

void mlsrv_TAudioLinkLogServe_Deactivate(mlsrv_TAudioLinkLogServe* self, uint8_t destination, uint8_t sender)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        o->Deactivate(destination, sender);
    });
}

void mlsrv_TAudioLinkLogServe_Unsuspend(mlsrv_TAudioLinkLogServe* self, uint8_t source)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        o->Unsuspend(source);
    });
}

void mlsrv_TAudioLinkLogServe_AddListener(mlsrv_TAudioLinkLogServe* self, int32_t address)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        o->AddListener(address);
    });
}

void mlsrv_TAudioLinkLogServe_RemoveListener(mlsrv_TAudioLinkLogServe* self, int32_t address)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        o->RemoveListener(address);
    });
}

void mlsrv_TAudioLinkLogServe_SetSource(mlsrv_TAudioLinkLogServe* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        o->SetSource(value);
    });
}

void mlsrv_TAudioLinkLogServe_SetRecordLock(mlsrv_TAudioLinkLogServe* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        o->SetRecordLock(value != 0);
    });
}

void mlsrv_TAudioLinkLogServe_Suspend(mlsrv_TAudioLinkLogServe* self)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        o->Suspend();
    });
}

void mlsrv_TAudioLinkLogServe_OnChange(mlsrv_TAudioLinkLogServe* self, mlsrv_TAudioLinkLogServe_OnChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        SetCallback(o->OnChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TAudioLinkLogServe_OnChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

int mlsrv_TAudioLinkLogServe_get_Active(mlsrv_TAudioLinkLogServe* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        return o->Active() ? 1 : 0;
    });
}

uint8_t mlsrv_TAudioLinkLogServe_get_Source(mlsrv_TAudioLinkLogServe* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        return o->Source();
    });
}

int mlsrv_TAudioLinkLogServe_get_RecordLock(mlsrv_TAudioLinkLogServe* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        return o->RecordLock() ? 1 : 0;
    });
}

int32_t mlsrv_TAudioLinkLogServe_get_Listeners(mlsrv_TAudioLinkLogServe* self, int32_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        return CopyArray(o->Listeners(), buffer, size);
    });
}

int mlsrv_TAudioLinkLogServe_get_Suspended(mlsrv_TAudioLinkLogServe* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAudioLinkLogServe>(self));
        return o->Suspended() ? 1 : 0;
    });
}

// ---- TStandby (MLsystem) ----

void mlsrv_TStandby_Destroy(mlsrv_TStandby* self)
{
    Guard([&] {
        auto o = &NotNull(From<TStandby>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TStandby_AllStandby(mlsrv_TStandby* self)
{
    Guard([&] {
        auto o = &NotNull(From<TStandby>(self));
        o->AllStandby();
    });
}

void mlsrv_TStandby_IRprocess(mlsrv_TStandby* self, const uint8_t* ir, int32_t irLength)
{
    Guard([&] {
        auto o = &NotNull(From<TStandby>(self));
        o->IRprocess(Bytes(ir, irLength));
    });
}

int32_t mlsrv_TStandby_Telegram(uint8_t sender, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyArray(TStandby::Telegram(sender), buffer, size);
    });
}

void mlsrv_TStandby_OnResult(mlsrv_TStandby* self, mlsrv_TStandby_OnResult_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TStandby>(self));
        SetCallback(o->OnResult, callback, context, [](std::shared_ptr<TSlot<mlsrv_TStandby_OnResult_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1 ? 1 : 0);
            };
        });
    });
}

// ---- TAutoClock (MLsystem) ----

void mlsrv_TAutoClock_Destroy(mlsrv_TAutoClock* self)
{
    Guard([&] {
        auto o = &NotNull(From<TAutoClock>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TAutoClock_SetEnabled(mlsrv_TAutoClock* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TAutoClock>(self));
        o->SetEnabled(value != 0);
    });
}

void mlsrv_TAutoClock_TGprocess(mlsrv_TAutoClock* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TAutoClock>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TAutoClock_RequestClock(mlsrv_TAutoClock* self)
{
    Guard([&] {
        auto o = &NotNull(From<TAutoClock>(self));
        o->RequestClock();
    });
}

int mlsrv_TAutoClock_get_Enabled(mlsrv_TAutoClock* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TAutoClock>(self));
        return o->Enabled() ? 1 : 0;
    });
}

// ---- TMLcentralSources (MLctrSrc) ----

mlsrv_TMLcentralSources* mlsrv_TMLcentralSources_Create(uint8_t internetSwitch, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        auto o = new TMLcentralSources(internetSwitch, Arg<TMLsystem>(system));
        Own(o);
        return ToHandle<mlsrv_TMLcentralSources>(o);
    });
}

void mlsrv_TMLcentralSources_Destroy(mlsrv_TMLcentralSources* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

mlsrv_TMLgenericDevice* mlsrv_TMLcentralSources_FindByName(mlsrv_TMLcentralSources* self, const char* name)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLgenericDevice>(o->FindByName(Text(name)));
    });
}

mlsrv_TMLgenericDevice* mlsrv_TMLcentralSources_FindBySource(mlsrv_TMLcentralSources* self, uint8_t source)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLgenericDevice>(o->FindBySource(source));
    });
}

void mlsrv_TMLcentralSources_TGprocess(mlsrv_TMLcentralSources* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TMLcentralSources_IRprocess(mlsrv_TMLcentralSources* self, const uint8_t* ir, int32_t irLength, int* handled)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        bool handledValue = *handled != 0;
        o->IRprocess(Bytes(ir, irLength), handledValue);
        *handled = handledValue ? 1 : 0;
    });
}

void mlsrv_TMLcentralSources_BoxReset(mlsrv_TMLcentralSources* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        o->BoxReset();
    });
}

void mlsrv_TMLcentralSources_AllHardStandby(mlsrv_TMLcentralSources* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        o->AllHardStandby();
    });
}

void mlsrv_TMLcentralSources_ResetAll(mlsrv_TMLcentralSources* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        o->ResetAll();
    });
}

uint8_t mlsrv_TMLcentralSources_GetActiveSource(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return o->GetActiveSource();
    });
}

uint8_t mlsrv_TMLcentralSources_GetActivator(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return o->GetActivator();
    });
}

mlsrv_TMLgenericDevice* mlsrv_TMLcentralSources_GetBusyDevice(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLgenericDevice>(o->GetBusyDevice());
    });
}

uint8_t mlsrv_TMLcentralSources_GetBusyState(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return o->GetBusyState();
    });
}

uint8_t mlsrv_TMLcentralSources_GetLinkBits(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return o->GetLinkBits();
    });
}

void mlsrv_TMLcentralSources_OnActiveChange(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnActiveChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnActiveChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnActiveChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnActiveSourceChange(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnActiveSourceChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnActiveSourceChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnActiveSourceChange_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1);
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnVideoLinkStatus(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnVideoLinkStatus_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnVideoLinkStatus, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnVideoLinkStatus_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1);
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnMuteByMaster(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnMuteByMaster_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnMuteByMaster, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnMuteByMaster_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnReplaced(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnReplaced_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnReplaced, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnReplaced_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnStandby(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnStandby_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnStandby, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnStandby_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnReselected(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnReselected_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnReselected, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnReselected_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnHardStandbyFail(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnHardStandbyFail_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnHardStandbyFail, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnHardStandbyFail_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnConnectionChange(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnConnectionChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnConnectionChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnConnectionChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnSelectRejected(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnSelectRejected_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnSelectRejected, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnSelectRejected_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1);
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnNetSourceReplaced(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnNetSourceReplaced_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnNetSourceReplaced, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnNetSourceReplaced_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1);
            };
        });
    });
}

void mlsrv_TMLcentralSources_OnSystemStatus(mlsrv_TMLcentralSources* self, mlsrv_TMLcentralSources_OnSystemStatus_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        SetCallback(o->OnSystemStatus, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLcentralSources_OnSystemStatus_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

mlsrv_TMLradioDevice* mlsrv_TMLcentralSources_get_Radio(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLradioDevice>(o->Radio());
    });
}

mlsrv_TMLcdDevice* mlsrv_TMLcentralSources_get_Cd(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLcdDevice>(o->Cd());
    });
}

mlsrv_TMLatapeDevice* mlsrv_TMLcentralSources_get_Atape(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLatapeDevice>(o->Atape());
    });
}

mlsrv_TMLtvDevice* mlsrv_TMLcentralSources_get_Tv(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLtvDevice>(o->Tv());
    });
}

mlsrv_TMLvtapeDevice* mlsrv_TMLcentralSources_get_Vtape(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLvtapeDevice>(o->Vtape());
    });
}

mlsrv_TMLvtape2Device* mlsrv_TMLcentralSources_get_Vtape2(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLvtape2Device>(o->Vtape2());
    });
}

mlsrv_TMLvauxDevice* mlsrv_TMLcentralSources_get_Vaux(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLvauxDevice>(o->Vaux());
    });
}

mlsrv_TMLsatDevice* mlsrv_TMLcentralSources_get_Sat(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLsatDevice>(o->Sat());
    });
}

mlsrv_TMLnradioDevice* mlsrv_TMLcentralSources_get_Nradio(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLnradioDevice>(o->Nradio());
    });
}

mlsrv_TMLnmusicDevice* mlsrv_TMLcentralSources_get_Nmusic(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLnmusicDevice>(o->Nmusic());
    });
}

mlsrv_TMLdvdDevice* mlsrv_TMLcentralSources_get_Dvd(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLdvdDevice>(o->Dvd());
    });
}

mlsrv_TMLaauxDevice* mlsrv_TMLcentralSources_get_Aaux(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLaauxDevice>(o->Aaux());
    });
}

mlsrv_TMLdoorCameraDevice* mlsrv_TMLcentralSources_get_DoorCamera(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLdoorCameraDevice>(o->DoorCamera());
    });
}

mlsrv_TMLlistenInDevice* mlsrv_TMLcentralSources_get_ListenIn(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return ToHandle<mlsrv_TMLlistenInDevice>(o->ListenIn());
    });
}

int32_t mlsrv_TMLcentralSources_get_Devices(mlsrv_TMLcentralSources* self, mlsrv_TMLgenericDevice** buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return CopyHandles(o->Devices(), buffer, size);
    });
}

uint8_t mlsrv_TMLcentralSources_get_InternetSwitch(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return o->InternetSwitch();
    });
}

uint16_t mlsrv_TMLcentralSources_get_VideoLinkStatus(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return o->VideoLinkStatus();
    });
}

int mlsrv_TMLcentralSources_get_MasterReplaced(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return o->MasterReplaced() ? 1 : 0;
    });
}

int mlsrv_TMLcentralSources_get_OriginalCompatibility(mlsrv_TMLcentralSources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        return o->OriginalCompatibility() ? 1 : 0;
    });
}

void mlsrv_TMLcentralSources_set_OriginalCompatibility(mlsrv_TMLcentralSources* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLcentralSources>(self));
        o->OriginalCompatibility(value != 0);
    });
}

// ---- TMLgenericDevice (MLgenDev) ----

mlsrv_TMLgenericDevice* mlsrv_TMLgenericDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        auto o = new TMLgenericDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system));
        Own(o);
        return ToHandle<mlsrv_TMLgenericDevice>(o);
    });
}

void mlsrv_TMLgenericDevice_Destroy(mlsrv_TMLgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMLgenericDevice_Reset(mlsrv_TMLgenericDevice* self, int notify)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Reset(notify != 0);
    });
}

void mlsrv_TMLgenericDevice_ActivateInternalState(mlsrv_TMLgenericDevice* self, const mlsrv_TStateRecord* record)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->ActivateInternalState(Record(record));
    });
}

void mlsrv_TMLgenericDevice_Activate(mlsrv_TMLgenericDevice* self, uint8_t activator)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Activate(activator);
    });
}

void mlsrv_TMLgenericDevice_SourceControl(mlsrv_TMLgenericDevice* self, uint8_t key)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->SourceControl(key);
    });
}

void mlsrv_TMLgenericDevice_HardStandby(mlsrv_TMLgenericDevice* self, uint8_t p3, uint8_t p4, uint8_t p5)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->HardStandby(p3, p4, p5);
    });
}

void mlsrv_TMLgenericDevice_SoftStandby(mlsrv_TMLgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->SoftStandby();
    });
}

void mlsrv_TMLgenericDevice_Play(mlsrv_TMLgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Play();
    });
}

void mlsrv_TMLgenericDevice_Stop(mlsrv_TMLgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Stop();
    });
}

void mlsrv_TMLgenericDevice_Wind(mlsrv_TMLgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Wind();
    });
}

void mlsrv_TMLgenericDevice_Rewind(mlsrv_TMLgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Rewind();
    });
}

void mlsrv_TMLgenericDevice_StepUp(mlsrv_TMLgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->StepUp();
    });
}

void mlsrv_TMLgenericDevice_StepDown(mlsrv_TMLgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->StepDown();
    });
}

void mlsrv_TMLgenericDevice_SendKey(mlsrv_TMLgenericDevice* self, uint8_t key)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->SendKey(key);
    });
}

void mlsrv_TMLgenericDevice_SendNumber(mlsrv_TMLgenericDevice* self, uint8_t n)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->SendNumber(n);
    });
}

uint8_t mlsrv_TMLgenericDevice_GetLinkBits(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->GetLinkBits();
    });
}

void mlsrv_TMLgenericDevice_SetType12(mlsrv_TMLgenericDevice* self, uint8_t mode)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->SetType12(mode);
    });
}

void mlsrv_TMLgenericDevice_DoStatusChange(mlsrv_TMLgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->DoStatusChange();
    });
}

void mlsrv_TMLgenericDevice_TGprocess(mlsrv_TMLgenericDevice* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TMLgenericDevice_TGIRprocess(mlsrv_TMLgenericDevice* self, const uint8_t* ir, int32_t irLength, int* handled)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        bool handledValue = *handled != 0;
        o->TGIRprocess(Bytes(ir, irLength), handledValue);
        *handled = handledValue ? 1 : 0;
    });
}

int mlsrv_TMLgenericDevice_IsSourceControlKey(uint8_t key)
{
    return Guard([&] {
        return TMLgenericDevice::IsSourceControlKey(key) ? 1 : 0;
    });
}

void mlsrv_TMLgenericDevice_OnActiveChange(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnActiveChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnActiveChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnActiveChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnStatusChange(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnStatusChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnStatusChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnStatusChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnMuteByMaster(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnMuteByMaster_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnMuteByMaster, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnMuteByMaster_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnReplaced(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnReplaced_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnReplaced, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnReplaced_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnStandby(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnStandby_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnStandby, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnStandby_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnReselected(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnReselected_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnReselected, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnReselected_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnHardStandbyFail(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnHardStandbyFail_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnHardStandbyFail, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnHardStandbyFail_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnConnectionChange(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnConnectionChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnConnectionChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnConnectionChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnNetSourceReplaced(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnNetSourceReplaced_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnNetSourceReplaced, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnNetSourceReplaced_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1);
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnSelectRejected(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnSelectRejected_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnSelectRejected, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnSelectRejected_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1);
            };
        });
    });
}

void mlsrv_TMLgenericDevice_OnSystemStatus(mlsrv_TMLgenericDevice* self, mlsrv_TMLgenericDevice_OnSystemStatus_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        SetCallback(o->OnSystemStatus, callback, context, [](std::shared_ptr<TSlot<mlsrv_TMLgenericDevice_OnSystemStatus_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

mlsrv_TMLcentralSources* mlsrv_TMLgenericDevice_get_Owner(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return ToHandle<mlsrv_TMLcentralSources>(o->Owner());
    });
}

int32_t mlsrv_TMLgenericDevice_get_FriendlyName(mlsrv_TMLgenericDevice* self, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return CopyText(o->FriendlyName(), buffer, size);
    });
}

uint8_t mlsrv_TMLgenericDevice_get_Source(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return static_cast<uint8_t>(o->Source());
    });
}

void mlsrv_TMLgenericDevice_set_Source(mlsrv_TMLgenericDevice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Source(static_cast<MlSource>(value));
    });
}

uint8_t mlsrv_TMLgenericDevice_get_IrLink(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->IrLink();
    });
}

uint8_t mlsrv_TMLgenericDevice_get_Beo4Key(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->Beo4Key();
    });
}

void mlsrv_TMLgenericDevice_set_Beo4Key(mlsrv_TMLgenericDevice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Beo4Key(value);
    });
}

uint8_t mlsrv_TMLgenericDevice_get_IrByte0(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->IrByte0();
    });
}

uint8_t mlsrv_TMLgenericDevice_get_IrByte2(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->IrByte2();
    });
}

int mlsrv_TMLgenericDevice_get_Audio(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->Audio() ? 1 : 0;
    });
}

int mlsrv_TMLgenericDevice_get_AcceptsNumber(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->AcceptsNumber() ? 1 : 0;
    });
}

uint8_t mlsrv_TMLgenericDevice_get_StatusActivity(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->StatusActivity();
    });
}

uint8_t mlsrv_TMLgenericDevice_get_StatusPosition(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->StatusPosition();
    });
}

uint8_t mlsrv_TMLgenericDevice_get_LastDigit(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->LastDigit();
    });
}

void mlsrv_TMLgenericDevice_set_LastDigit(mlsrv_TMLgenericDevice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->LastDigit(value);
    });
}

uint16_t mlsrv_TMLgenericDevice_get_StatusMediaPosition(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->StatusMediaPosition();
    });
}

uint8_t mlsrv_TMLgenericDevice_get_Type12(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->Type12();
    });
}

int mlsrv_TMLgenericDevice_get_ListenLink(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->ListenLink() ? 1 : 0;
    });
}

int mlsrv_TMLgenericDevice_get_ListenLocal(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->ListenLocal() ? 1 : 0;
    });
}

int mlsrv_TMLgenericDevice_get_Field63(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->Field63() ? 1 : 0;
    });
}

int mlsrv_TMLgenericDevice_get_Field64(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->Field64() ? 1 : 0;
    });
}

uint8_t mlsrv_TMLgenericDevice_get_Field65(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->Field65();
    });
}

int mlsrv_TMLgenericDevice_get_Active(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->Active() ? 1 : 0;
    });
}

uint8_t mlsrv_TMLgenericDevice_get_Activator(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->Activator();
    });
}

int32_t mlsrv_TMLgenericDevice_get_StatusText(mlsrv_TMLgenericDevice* self, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return CopyText(o->StatusText(), buffer, size);
    });
}

int mlsrv_TMLgenericDevice_get_SelectedByIrType2(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->SelectedByIrType2() ? 1 : 0;
    });
}

int32_t mlsrv_TMLgenericDevice_get_InternetSwitch(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->InternetSwitch();
    });
}

uint8_t mlsrv_TMLgenericDevice_get_LastNetSource(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->LastNetSource();
    });
}

uint8_t mlsrv_TMLgenericDevice_get_RejectCode(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->RejectCode();
    });
}

int32_t mlsrv_TMLgenericDevice_get_Timeout(mlsrv_TMLgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        return o->Timeout();
    });
}

void mlsrv_TMLgenericDevice_set_Timeout(mlsrv_TMLgenericDevice* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLgenericDevice>(self));
        o->Timeout(value);
    });
}

// ---- TMLlistenInDevice (MLgenDev) ----

mlsrv_TMLlistenInDevice* mlsrv_TMLlistenInDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        auto o = new TMLlistenInDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system));
        Own(o);
        return ToHandle<mlsrv_TMLlistenInDevice>(o);
    });
}

void mlsrv_TMLlistenInDevice_Destroy(mlsrv_TMLlistenInDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TMLlistenInDevice>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TMLlistenInDevice_ListenIn(mlsrv_TMLlistenInDevice* self, uint8_t activator)
{
    Guard([&] {
        auto o = &NotNull(From<TMLlistenInDevice>(self));
        o->ListenIn(activator);
    });
}

int32_t mlsrv_TMLlistenInDevice_ActiveSourceTelegram(uint8_t destination, uint8_t sender, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyArray(TMLlistenInDevice::ActiveSourceTelegram(destination, sender), buffer, size);
    });
}

int32_t mlsrv_TMLlistenInDevice_get_ActiveSourceTimeout(mlsrv_TMLlistenInDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TMLlistenInDevice>(self));
        return o->ActiveSourceTimeout();
    });
}

void mlsrv_TMLlistenInDevice_set_ActiveSourceTimeout(mlsrv_TMLlistenInDevice* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TMLlistenInDevice>(self));
        o->ActiveSourceTimeout(value);
    });
}

// ---- TMLradioDevice (MLsysDev) ----

mlsrv_TMLradioDevice* mlsrv_TMLradioDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLradioDevice>(new TMLradioDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLradioDevice_Destroy(mlsrv_TMLradioDevice* self)
{
    Guard([&] {
        auto o = From<TMLradioDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLcdDevice (MLsysDev) ----

mlsrv_TMLcdDevice* mlsrv_TMLcdDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLcdDevice>(new TMLcdDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLcdDevice_Destroy(mlsrv_TMLcdDevice* self)
{
    Guard([&] {
        auto o = From<TMLcdDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLatapeDevice (MLsysDev) ----

mlsrv_TMLatapeDevice* mlsrv_TMLatapeDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLatapeDevice>(new TMLatapeDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLatapeDevice_Destroy(mlsrv_TMLatapeDevice* self)
{
    Guard([&] {
        auto o = From<TMLatapeDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLtvDevice (MLsysDev) ----

mlsrv_TMLtvDevice* mlsrv_TMLtvDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLtvDevice>(new TMLtvDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLtvDevice_Destroy(mlsrv_TMLtvDevice* self)
{
    Guard([&] {
        auto o = From<TMLtvDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLvtapeDevice (MLsysDev) ----

mlsrv_TMLvtapeDevice* mlsrv_TMLvtapeDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLvtapeDevice>(new TMLvtapeDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLvtapeDevice_Destroy(mlsrv_TMLvtapeDevice* self)
{
    Guard([&] {
        auto o = From<TMLvtapeDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLvtape2Device (MLsysDev) ----

mlsrv_TMLvtape2Device* mlsrv_TMLvtape2Device_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLvtape2Device>(new TMLvtape2Device(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLvtape2Device_Destroy(mlsrv_TMLvtape2Device* self)
{
    Guard([&] {
        auto o = From<TMLvtape2Device>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLvauxDevice (MLsysDev) ----

mlsrv_TMLvauxDevice* mlsrv_TMLvauxDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLvauxDevice>(new TMLvauxDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLvauxDevice_Destroy(mlsrv_TMLvauxDevice* self)
{
    Guard([&] {
        auto o = From<TMLvauxDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLsatDevice (MLsysDev) ----

mlsrv_TMLsatDevice* mlsrv_TMLsatDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLsatDevice>(new TMLsatDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLsatDevice_Destroy(mlsrv_TMLsatDevice* self)
{
    Guard([&] {
        auto o = From<TMLsatDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLnradioDevice (MLsysDev) ----

mlsrv_TMLnradioDevice* mlsrv_TMLnradioDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLnradioDevice>(new TMLnradioDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLnradioDevice_Destroy(mlsrv_TMLnradioDevice* self)
{
    Guard([&] {
        auto o = From<TMLnradioDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLnmusicDevice (MLsysDev) ----

mlsrv_TMLnmusicDevice* mlsrv_TMLnmusicDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLnmusicDevice>(new TMLnmusicDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLnmusicDevice_Destroy(mlsrv_TMLnmusicDevice* self)
{
    Guard([&] {
        auto o = From<TMLnmusicDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLdvdDevice (MLsysDev) ----

mlsrv_TMLdvdDevice* mlsrv_TMLdvdDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLdvdDevice>(new TMLdvdDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLdvdDevice_Destroy(mlsrv_TMLdvdDevice* self)
{
    Guard([&] {
        auto o = From<TMLdvdDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLaauxDevice (MLsysDev) ----

mlsrv_TMLaauxDevice* mlsrv_TMLaauxDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLaauxDevice>(new TMLaauxDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLaauxDevice_Destroy(mlsrv_TMLaauxDevice* self)
{
    Guard([&] {
        auto o = From<TMLaauxDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TMLdoorCameraDevice (MLsysDev) ----

mlsrv_TMLdoorCameraDevice* mlsrv_TMLdoorCameraDevice_Create(mlsrv_TMLcentralSources* owner, mlsrv_TMLsystem* system)
{
    return Guard([&] {
        return ToHandle<mlsrv_TMLdoorCameraDevice>(new TMLdoorCameraDevice(Arg<TMLcentralSources>(owner), Arg<TMLsystem>(system)));
    });
}

void mlsrv_TMLdoorCameraDevice_Destroy(mlsrv_TMLdoorCameraDevice* self)
{
    Guard([&] {
        auto o = From<TMLdoorCameraDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCgenericDevice (PCgenDev) ----

void mlsrv_TPCgenericDevice_Destroy(mlsrv_TPCgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TPCgenericDevice_UpdateState(mlsrv_TPCgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->UpdateState();
    });
}

void mlsrv_TPCgenericDevice_BroadcastStatus(mlsrv_TPCgenericDevice* self, uint8_t kind)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->BroadcastStatus(kind);
    });
}

void mlsrv_TPCgenericDevice_DoStatus(mlsrv_TPCgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->DoStatus();
    });
}

void mlsrv_TPCgenericDevice_TGprocess(mlsrv_TPCgenericDevice* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TPCgenericDevice_IRprocess(mlsrv_TPCgenericDevice* self, const uint8_t* ir, int32_t irLength, int* handled)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        bool handledValue = *handled != 0;
        o->IRprocess(Bytes(ir, irLength), handledValue);
        *handled = handledValue ? 1 : 0;
    });
}

void mlsrv_TPCgenericDevice_SendPriSystemStatus(mlsrv_TPCgenericDevice* self, uint8_t destination)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SendPriSystemStatus(destination);
    });
}

void mlsrv_TPCgenericDevice_SendSourceStatus(mlsrv_TPCgenericDevice* self, uint8_t kind, uint8_t a, uint8_t p4, uint8_t p5, uint8_t p6)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SendSourceStatus(kind, a, p4, p5, p6);
    });
}

void mlsrv_TPCgenericDevice_SendAsciiStatus(mlsrv_TPCgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SendAsciiStatus();
    });
}

void mlsrv_TPCgenericDevice_ActivateLocallySelected(mlsrv_TPCgenericDevice* self, uint8_t activator)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->ActivateLocallySelected(activator);
    });
}

void mlsrv_TPCgenericDevice_DeactivateLocallySelected(mlsrv_TPCgenericDevice* self, int byStandby)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->DeactivateLocallySelected(byStandby != 0);
    });
}

void mlsrv_TPCgenericDevice_Deblank(mlsrv_TPCgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->Deblank();
    });
}

void mlsrv_TPCgenericDevice_SetDistributingKeepActivator(mlsrv_TPCgenericDevice* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SetDistributingKeepActivator(value != 0);
    });
}

void mlsrv_TPCgenericDevice_SetDistributing(mlsrv_TPCgenericDevice* self, int value, uint8_t activator)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SetDistributing(value != 0, activator);
    });
}

void mlsrv_TPCgenericDevice_SetActivator(mlsrv_TPCgenericDevice* self, uint8_t activator)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SetActivator(activator);
    });
}

void mlsrv_TPCgenericDevice_SetPosition(mlsrv_TPCgenericDevice* self, uint8_t position)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SetPosition(position);
    });
}

void mlsrv_TPCgenericDevice_SetDisplayText(mlsrv_TPCgenericDevice* self, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SetDisplayText(Text(text));
    });
}

void mlsrv_TPCgenericDevice_SendStaticText(mlsrv_TPCgenericDevice* self, const uint8_t* header, int32_t headerLength, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SendStaticText(Bytes(header, headerLength), Text(text));
    });
}

int32_t mlsrv_TPCgenericDevice_StaticTextTelegram(mlsrv_TPCgenericDevice* self, const uint8_t* header, int32_t headerLength, const char* text, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return CopyArray(o->StaticTextTelegram(Bytes(header, headerLength), Text(text)), buffer, size);
    });
}

void mlsrv_TPCgenericDevice_SetNavState(mlsrv_TPCgenericDevice* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SetNavState(value);
    });
}

void mlsrv_TPCgenericDevice_NavStateEvent(mlsrv_TPCgenericDevice* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->NavStateEvent(value);
    });
}

int32_t mlsrv_TPCgenericDevice_GetNavState(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->GetNavState();
    });
}

void mlsrv_TPCgenericDevice_SendNavigatorStatus(mlsrv_TPCgenericDevice* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SendNavigatorStatus();
    });
}

int mlsrv_TPCgenericDevice_IsAlias(const char* name, uint8_t source)
{
    return Guard([&] {
        return TPCgenericDevice::IsAlias(Text(name), source) ? 1 : 0;
    });
}

void mlsrv_TPCgenericDevice_SetSpeakerMode(mlsrv_TPCgenericDevice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->SetSpeakerMode(value);
    });
}

uint8_t mlsrv_TPCgenericDevice_GetSpeakerMode(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->GetSpeakerMode();
    });
}

int32_t mlsrv_TPCgenericDevice_GetMenuName(mlsrv_TPCgenericDevice* self, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return CopyText(o->GetMenuName(), buffer, size);
    });
}

uint8_t mlsrv_TPCgenericDevice_WantedSignalType(mlsrv_TMLserverSettings* registry, uint8_t index)
{
    return Guard([&] {
        return TPCgenericDevice::WantedSignalType(Arg<TMLserverSettings>(registry), index);
    });
}

void mlsrv_TPCgenericDevice_OnDistributingChange(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnDistributingChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        SetCallback(o->OnDistributingChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCgenericDevice_OnDistributingChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCgenericDevice_OnLocallySelectedChange(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnLocallySelectedChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        SetCallback(o->OnLocallySelectedChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCgenericDevice_OnLocallySelectedChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCgenericDevice_OnStateChange(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnStateChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        SetCallback(o->OnStateChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCgenericDevice_OnStateChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCgenericDevice_OnReselect(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnReselect_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        SetCallback(o->OnReselect, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCgenericDevice_OnReselect_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCgenericDevice_OnNavigatorActivate(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnNavigatorActivate_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        SetCallback(o->OnNavigatorActivate, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCgenericDevice_OnNavigatorActivate_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCgenericDevice_OnStatus(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnStatus_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        SetCallback(o->OnStatus, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCgenericDevice_OnStatus_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCgenericDevice_OnKey(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnKey_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        SetCallback(o->OnKey, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCgenericDevice_OnKey_cb>> slot) {
            return [slot](const auto& a0, const auto& a1, const auto& a2, const auto& a3, const auto& a4) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0), a1, a2, a3, a4);
            };
        });
    });
}

void mlsrv_TPCgenericDevice_OnSelect(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnSelect_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        SetCallback(o->OnSelect, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCgenericDevice_OnSelect_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_TPCgenericDevice_OnDeactivatedByStandby(mlsrv_TPCgenericDevice* self, mlsrv_TPCgenericDevice_OnDeactivatedByStandby_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        SetCallback(o->OnDeactivatedByStandby, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCgenericDevice_OnDeactivatedByStandby_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

uint8_t mlsrv_TPCgenericDevice_get_Source(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->Source();
    });
}

void mlsrv_TPCgenericDevice_set_Source(mlsrv_TPCgenericDevice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->Source(value);
    });
}

uint8_t mlsrv_TPCgenericDevice_get_LinkId(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->LinkId();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_LinkKey(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->LinkKey();
    });
}

void mlsrv_TPCgenericDevice_set_LinkKey(mlsrv_TPCgenericDevice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->LinkKey(value);
    });
}

uint8_t mlsrv_TPCgenericDevice_get_IrByte0(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->IrByte0();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_IrByte2(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->IrByte2();
    });
}

int mlsrv_TPCgenericDevice_get_IrAlways(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->IrAlways() ? 1 : 0;
    });
}

int mlsrv_TPCgenericDevice_get_SendTextStatus(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->SendTextStatus() ? 1 : 0;
    });
}

int mlsrv_TPCgenericDevice_get_AutoDeblank(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->AutoDeblank() ? 1 : 0;
    });
}

uint8_t mlsrv_TPCgenericDevice_get_MasterNode(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->MasterNode();
    });
}

int mlsrv_TPCgenericDevice_get_Audio(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->Audio() ? 1 : 0;
    });
}

int mlsrv_TPCgenericDevice_get_PositionFromConnect(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->PositionFromConnect() ? 1 : 0;
    });
}

int mlsrv_TPCgenericDevice_get_StatusToRequesterOnly(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->StatusToRequesterOnly() ? 1 : 0;
    });
}

uint8_t mlsrv_TPCgenericDevice_get_Requester(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->Requester();
    });
}

int mlsrv_TPCgenericDevice_get_Distributing(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->Distributing() ? 1 : 0;
    });
}

int mlsrv_TPCgenericDevice_get_LocallySelected(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->LocallySelected() ? 1 : 0;
    });
}

uint8_t mlsrv_TPCgenericDevice_get_Activator(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->Activator();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_State(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->State();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_Position(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->Position();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_PositionStore(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->PositionStore();
    });
}

void mlsrv_TPCgenericDevice_set_PositionStore(mlsrv_TPCgenericDevice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->PositionStore(value);
    });
}

uint16_t mlsrv_TPCgenericDevice_get_TimeValue(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->TimeValue();
    });
}

int32_t mlsrv_TPCgenericDevice_get_DisplayText(mlsrv_TPCgenericDevice* self, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return CopyText(o->DisplayText(), buffer, size);
    });
}

uint8_t mlsrv_TPCgenericDevice_get_TextLength(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->TextLength();
    });
}

void mlsrv_TPCgenericDevice_set_TextLength(mlsrv_TPCgenericDevice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->TextLength(value);
    });
}

int mlsrv_TPCgenericDevice_get_TextTwice(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->TextTwice() ? 1 : 0;
    });
}

void mlsrv_TPCgenericDevice_set_TextTwice(mlsrv_TPCgenericDevice* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->TextTwice(value != 0);
    });
}

int32_t mlsrv_TPCgenericDevice_get_NavigatorState(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->NavigatorState();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_SlNavigatorValue(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->SlNavigatorValue();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_ScreenFormat(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->ScreenFormat();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_WantedSignal(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->WantedSignal();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_WantedSignalChanged(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->WantedSignalChanged();
    });
}

uint8_t mlsrv_TPCgenericDevice_get_LinkConnectSender(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->LinkConnectSender();
    });
}

void mlsrv_TPCgenericDevice_set_LinkConnectSender(mlsrv_TPCgenericDevice* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->LinkConnectSender(value);
    });
}

int32_t mlsrv_TPCgenericDevice_get_MenuNameKey(mlsrv_TPCgenericDevice* self, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return CopyText(o->MenuNameKey(), buffer, size);
    });
}

void mlsrv_TPCgenericDevice_set_MenuNameKey(mlsrv_TPCgenericDevice* self, const char* value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        o->MenuNameKey(Text(value));
    });
}

int mlsrv_TPCgenericDevice_get_IsActive(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->IsActive() ? 1 : 0;
    });
}

uint8_t mlsrv_TPCgenericDevice_get_SpeakerMode(mlsrv_TPCgenericDevice* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCgenericDevice>(self));
        return o->SpeakerMode();
    });
}

// ---- TPCsoundDevice (PCsysDev) ----

mlsrv_TPCsoundDevice* mlsrv_TPCsoundDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCsoundDevice>(new TPCsoundDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCsoundDevice_Destroy(mlsrv_TPCsoundDevice* self)
{
    Guard([&] {
        auto o = From<TPCsoundDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCcdDevice (PCsysDev) ----

mlsrv_TPCcdDevice* mlsrv_TPCcdDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCcdDevice>(new TPCcdDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCcdDevice_Destroy(mlsrv_TPCcdDevice* self)
{
    Guard([&] {
        auto o = From<TPCcdDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCtvDevice (PCsysDev) ----

mlsrv_TPCtvDevice* mlsrv_TPCtvDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCtvDevice>(new TPCtvDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCtvDevice_Destroy(mlsrv_TPCtvDevice* self)
{
    Guard([&] {
        auto o = From<TPCtvDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCmusicDevice (PCsysDev) ----

mlsrv_TPCmusicDevice* mlsrv_TPCmusicDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCmusicDevice>(new TPCmusicDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCmusicDevice_Destroy(mlsrv_TPCmusicDevice* self)
{
    Guard([&] {
        auto o = From<TPCmusicDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCnavigatorDevice (PCsysDev) ----

mlsrv_TPCnavigatorDevice* mlsrv_TPCnavigatorDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCnavigatorDevice>(new TPCnavigatorDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCnavigatorDevice_Destroy(mlsrv_TPCnavigatorDevice* self)
{
    Guard([&] {
        auto o = From<TPCnavigatorDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCPhotoDevice (PCsysDev) ----

mlsrv_TPCPhotoDevice* mlsrv_TPCPhotoDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCPhotoDevice>(new TPCPhotoDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCPhotoDevice_Destroy(mlsrv_TPCPhotoDevice* self)
{
    Guard([&] {
        auto o = From<TPCPhotoDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCWebDevice (PCsysDev) ----

mlsrv_TPCWebDevice* mlsrv_TPCWebDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCWebDevice>(new TPCWebDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCWebDevice_Destroy(mlsrv_TPCWebDevice* self)
{
    Guard([&] {
        auto o = From<TPCWebDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCVideoDevice (PCsysDev) ----

mlsrv_TPCVideoDevice* mlsrv_TPCVideoDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCVideoDevice>(new TPCVideoDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCVideoDevice_Destroy(mlsrv_TPCVideoDevice* self)
{
    Guard([&] {
        auto o = From<TPCVideoDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCradioDevice (PCsysDev) ----

mlsrv_TPCradioDevice* mlsrv_TPCradioDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCradioDevice>(new TPCradioDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCradioDevice_Destroy(mlsrv_TPCradioDevice* self)
{
    Guard([&] {
        auto o = From<TPCradioDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCdvdDevice (PCsysDev) ----

mlsrv_TPCdvdDevice* mlsrv_TPCdvdDevice_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        return ToHandle<mlsrv_TPCdvdDevice>(new TPCdvdDevice(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry)));
    });
}

void mlsrv_TPCdvdDevice_Destroy(mlsrv_TPCdvdDevice* self)
{
    Guard([&] {
        auto o = From<TPCdvdDevice>(self);
        if (o != nullptr)
            o->Destroy();
        delete o;
        PurgeSlots();
    });
}

// ---- TPCsources (PCsrc) ----

mlsrv_TPCsources* mlsrv_TPCsources_Create(int debug, mlsrv_TMLsystem* system, int localTvAvailable, int withSl, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        auto o = new TPCsources(debug != 0, Arg<TMLsystem>(system), localTvAvailable != 0, withSl != 0, Arg<TMLserverSettings>(registry));
        Own(o);
        return ToHandle<mlsrv_TPCsources>(o);
    });
}

void mlsrv_TPCsources_Destroy(mlsrv_TPCsources* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

mlsrv_TMLServerBaseComponentWithState* mlsrv_TPCsources_BusyHandler(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TMLServerBaseComponentWithState>(o->BusyHandler());
    });
}

uint8_t mlsrv_TPCsources_BusyState(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return o->BusyState();
    });
}

uint8_t mlsrv_TPCsources_SourceOfLocallySelected(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return o->SourceOfLocallySelected();
    });
}

uint8_t mlsrv_TPCsources_SourceOfDistributing(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return o->SourceOfDistributing();
    });
}

mlsrv_TPCgenericDevice* mlsrv_TPCsources_FindByName(mlsrv_TPCsources* self, const char* name)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCgenericDevice>(o->FindByName(Text(name)));
    });
}

mlsrv_TPCgenericDevice* mlsrv_TPCsources_FindBySource(mlsrv_TPCsources* self, uint8_t source)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCgenericDevice>(o->FindBySource(source));
    });
}

void mlsrv_TPCsources_SendStandbyTerminated(mlsrv_TPCsources* self, uint8_t destination, uint8_t sender, uint8_t source)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        o->SendStandbyTerminated(destination, sender, source);
    });
}

void mlsrv_TPCsources_TGprocess(mlsrv_TPCsources* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TPCsources_IRprocess(mlsrv_TPCsources* self, const uint8_t* ir, int32_t irLength, int* handled)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        bool handledValue = *handled != 0;
        o->IRprocess(Bytes(ir, irLength), handledValue);
        *handled = handledValue ? 1 : 0;
    });
}

void mlsrv_TPCsources_AllStandby(mlsrv_TPCsources* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        o->AllStandby();
    });
}

void mlsrv_TPCsources_ShutdownDistributingDevice(mlsrv_TPCsources* self, uint8_t source)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        o->ShutdownDistributingDevice(source);
    });
}

int32_t mlsrv_TPCsources_SourceName(uint8_t source, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyText(TPCsources::SourceName(source), buffer, size);
    });
}

void mlsrv_TPCsources_OnDeviceChange(mlsrv_TPCsources* self, mlsrv_TPCsources_OnDeviceChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        SetCallback(o->OnDeviceChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCsources_OnDeviceChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCsources_OnSelect(mlsrv_TPCsources* self, mlsrv_TPCsources_OnSelect_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        SetCallback(o->OnSelect, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCsources_OnSelect_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_TPCsources_OnDeactivatedByStandby(mlsrv_TPCsources* self, mlsrv_TPCsources_OnDeactivatedByStandby_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        SetCallback(o->OnDeactivatedByStandby, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCsources_OnDeactivatedByStandby_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCsources_OnReselect(mlsrv_TPCsources* self, mlsrv_TPCsources_OnReselect_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        SetCallback(o->OnReselect, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCsources_OnReselect_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCsources_OnReactivateFromML(mlsrv_TPCsources* self, mlsrv_TPCsources_OnReactivateFromML_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        SetCallback(o->OnReactivateFromML, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCsources_OnReactivateFromML_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCsources_OnKeyDenied(mlsrv_TPCsources* self, mlsrv_TPCsources_OnKeyDenied_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        SetCallback(o->OnKeyDenied, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCsources_OnKeyDenied_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

void mlsrv_TPCsources_OnAfterDeviceChange(mlsrv_TPCsources* self, mlsrv_TPCsources_OnAfterDeviceChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        SetCallback(o->OnAfterDeviceChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCsources_OnAfterDeviceChange_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

int mlsrv_TPCsources_get_WithSl(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return o->WithSl() ? 1 : 0;
    });
}

mlsrv_TPCMLmaster* mlsrv_TPCsources_get_AudioMaster(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCMLmaster>(o->AudioMaster());
    });
}

mlsrv_TPCMLmaster* mlsrv_TPCsources_get_VideoMaster(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCMLmaster>(o->VideoMaster());
    });
}

mlsrv_TPCSLhandler* mlsrv_TPCsources_get_SLhandler(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCSLhandler>(o->SLhandler());
    });
}

mlsrv_TPCsoundDevice* mlsrv_TPCsources_get_Sound(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCsoundDevice>(o->Sound());
    });
}

mlsrv_TPCcdDevice* mlsrv_TPCsources_get_Cd(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCcdDevice>(o->Cd());
    });
}

mlsrv_TPCtvDevice* mlsrv_TPCsources_get_Tv(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCtvDevice>(o->Tv());
    });
}

mlsrv_TPCmusicDevice* mlsrv_TPCsources_get_Music(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCmusicDevice>(o->Music());
    });
}

mlsrv_TPCradioDevice* mlsrv_TPCsources_get_Radio(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCradioDevice>(o->Radio());
    });
}

mlsrv_TPCdvdDevice* mlsrv_TPCsources_get_Dvd(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCdvdDevice>(o->Dvd());
    });
}

mlsrv_TPCnavigatorDevice* mlsrv_TPCsources_get_Navigator(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCnavigatorDevice>(o->Navigator());
    });
}

mlsrv_TPCPhotoDevice* mlsrv_TPCsources_get_Photo(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCPhotoDevice>(o->Photo());
    });
}

mlsrv_TPCWebDevice* mlsrv_TPCsources_get_Web(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCWebDevice>(o->Web());
    });
}

mlsrv_TPCVideoDevice* mlsrv_TPCsources_get_Video(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return ToHandle<mlsrv_TPCVideoDevice>(o->Video());
    });
}

int32_t mlsrv_TPCsources_get_Devices(mlsrv_TPCsources* self, mlsrv_TPCgenericDevice** buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TPCsources>(self));
        return CopyHandles(o->Devices(), buffer, size);
    });
}

int mlsrv_TPCsources_get_AnyDistributing(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return o->AnyDistributing() ? 1 : 0;
    });
}

int mlsrv_TPCsources_get_AnyLocallySelected(mlsrv_TPCsources* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCsources>(self));
        return o->AnyLocallySelected() ? 1 : 0;
    });
}

// ---- TPCMLmaster (PCsrc) ----

mlsrv_TPCMLmaster* mlsrv_TPCMLmaster_Create(mlsrv_TPCsources* owner, int debug, mlsrv_TMLsystem* system, uint8_t node)
{
    return Guard([&] {
        auto o = new TPCMLmaster(Arg<TPCsources>(owner), debug != 0, Arg<TMLsystem>(system), node);
        Own(o);
        return ToHandle<mlsrv_TPCMLmaster>(o);
    });
}

void mlsrv_TPCMLmaster_Destroy(mlsrv_TPCMLmaster* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

int mlsrv_TPCMLmaster_Administers(mlsrv_TPCMLmaster* self, uint8_t source)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        return o->Administers(source) ? 1 : 0;
    });
}

void mlsrv_TPCMLmaster_AddDevice(mlsrv_TPCMLmaster* self, mlsrv_TPCgenericDevice* device)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->AddDevice(Arg<TPCgenericDevice>(device));
    });
}

void mlsrv_TPCMLmaster_StopAll(mlsrv_TPCMLmaster* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->StopAll();
    });
}

void mlsrv_TPCMLmaster_Fake_Link_Connect_Command(mlsrv_TPCMLmaster* self, uint8_t source)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->Fake_Link_Connect_Command(source);
    });
}

void mlsrv_TPCMLmaster_IRprocess(mlsrv_TPCMLmaster* self, const uint8_t* ir, int32_t irLength)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->IRprocess(Bytes(ir, irLength));
    });
}

void mlsrv_TPCMLmaster_Shutdown(mlsrv_TPCMLmaster* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->Shutdown();
    });
}

void mlsrv_TPCMLmaster_ActivateInternalState(mlsrv_TPCMLmaster* self, uint8_t state, uint8_t requester, uint8_t activator, uint8_t source, uint8_t extra)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->ActivateInternalState(state, requester, activator, source, extra);
    });
}

void mlsrv_TPCMLmaster_SendLinkConnectStatus(mlsrv_TPCMLmaster* self, uint8_t destination, uint8_t source, uint8_t type, uint8_t p5, uint16_t p6)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->SendLinkConnectStatus(destination, source, type, p5, p6);
    });
}

void mlsrv_TPCMLmaster_TGprocess(mlsrv_TPCMLmaster* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TPCMLmaster_OnKeyDenied(mlsrv_TPCMLmaster* self, mlsrv_TPCMLmaster_OnKeyDenied_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        SetCallback(o->OnKeyDenied, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCMLmaster_OnKeyDenied_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

uint8_t mlsrv_TPCMLmaster_get_Node(mlsrv_TPCMLmaster* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        return o->Node();
    });
}

uint8_t mlsrv_TPCMLmaster_get_ActiveSourceDefault(mlsrv_TPCMLmaster* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        return o->ActiveSourceDefault();
    });
}

void mlsrv_TPCMLmaster_set_ActiveSourceDefault(mlsrv_TPCMLmaster* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->ActiveSourceDefault(value);
    });
}

int mlsrv_TPCMLmaster_get_ActiveSourceDefaultForce(mlsrv_TPCMLmaster* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        return o->ActiveSourceDefaultForce() ? 1 : 0;
    });
}

void mlsrv_TPCMLmaster_set_ActiveSourceDefaultForce(mlsrv_TPCMLmaster* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->ActiveSourceDefaultForce(value != 0);
    });
}

int32_t mlsrv_TPCMLmaster_get_Devices(mlsrv_TPCMLmaster* self, mlsrv_TPCgenericDevice** buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        return CopyHandles(o->Devices(), buffer, size);
    });
}

int32_t mlsrv_TPCMLmaster_get_TimeoutUpdSrcUsers(mlsrv_TPCMLmaster* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        return o->TimeoutUpdSrcUsers();
    });
}

void mlsrv_TPCMLmaster_set_TimeoutUpdSrcUsers(mlsrv_TPCMLmaster* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->TimeoutUpdSrcUsers(value);
    });
}

int32_t mlsrv_TPCMLmaster_get_TimeoutDisconListeners(mlsrv_TPCMLmaster* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        return o->TimeoutDisconListeners();
    });
}

void mlsrv_TPCMLmaster_set_TimeoutDisconListeners(mlsrv_TPCMLmaster* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TPCMLmaster>(self));
        o->TimeoutDisconListeners(value);
    });
}

// ---- TPCSLhandler (PCsrc) ----

mlsrv_TPCSLhandler* mlsrv_TPCSLhandler_Create(mlsrv_TPCsources* owner, mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        auto o = new TPCSLhandler(Arg<TPCsources>(owner), Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry));
        Own(o);
        return ToHandle<mlsrv_TPCSLhandler>(o);
    });
}

void mlsrv_TPCSLhandler_Destroy(mlsrv_TPCSLhandler* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TPCSLhandler_ReadScreenSettings(mlsrv_TPCSLhandler* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        o->ReadScreenSettings();
    });
}

int mlsrv_TPCSLhandler_Administers(mlsrv_TPCSLhandler* self, uint8_t source)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        return o->Administers(source) ? 1 : 0;
    });
}

void mlsrv_TPCSLhandler_AddDevice(mlsrv_TPCSLhandler* self, mlsrv_TPCgenericDevice* device)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        o->AddDevice(Arg<TPCgenericDevice>(device));
    });
}

void mlsrv_TPCSLhandler_StopAll(mlsrv_TPCSLhandler* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        o->StopAll();
    });
}

int32_t mlsrv_TPCSLhandler_SourceConnectStatusTelegram(uint8_t destination, uint8_t source, uint8_t p, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyArray(TPCSLhandler::SourceConnectStatusTelegram(destination, source, p), buffer, size);
    });
}

int32_t mlsrv_TPCSLhandler_SourceConnectStatusTelegram_2(uint8_t destination, uint8_t source, uint8_t p1, uint8_t p4, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        return CopyArray(TPCSLhandler::SourceConnectStatusTelegram(destination, source, p1, p4), buffer, size);
    });
}

uint8_t mlsrv_TPCSLhandler_SourceOfDistributing(mlsrv_TPCSLhandler* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        return o->SourceOfDistributing();
    });
}

void mlsrv_TPCSLhandler_ScreenFormat(mlsrv_TPCSLhandler* self, uint8_t code, uint8_t* format, uint8_t* keep)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        o->ScreenFormat(code, *format, *keep);
    });
}

void mlsrv_TPCSLhandler_TGprocess(mlsrv_TPCSLhandler* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TPCSLhandler_IRprocess(mlsrv_TPCSLhandler* self, const uint8_t* ir, int32_t irLength)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        o->IRprocess(Bytes(ir, irLength));
    });
}

void mlsrv_TPCSLhandler_ActivateInternalState(mlsrv_TPCSLhandler* self, uint8_t state)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        o->ActivateInternalState(state);
    });
}

void mlsrv_TPCSLhandler_Shutdown(mlsrv_TPCSLhandler* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        o->Shutdown();
    });
}

void mlsrv_TPCSLhandler_OnKeyDenied(mlsrv_TPCSLhandler* self, mlsrv_TPCSLhandler_OnKeyDenied_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        SetCallback(o->OnKeyDenied, callback, context, [](std::shared_ptr<TSlot<mlsrv_TPCSLhandler_OnKeyDenied_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_TPCgenericDevice>(a0));
            };
        });
    });
}

uint8_t mlsrv_TPCSLhandler_get_Node(mlsrv_TPCSLhandler* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        return o->Node();
    });
}

int32_t mlsrv_TPCSLhandler_get_PictureFormat(mlsrv_TPCSLhandler* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        return o->PictureFormat();
    });
}

int32_t mlsrv_TPCSLhandler_get_KeepAspectRatio(mlsrv_TPCSLhandler* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        return o->KeepAspectRatio();
    });
}

int32_t mlsrv_TPCSLhandler_get_Devices(mlsrv_TPCSLhandler* self, mlsrv_TPCgenericDevice** buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TPCSLhandler>(self));
        return CopyHandles(o->Devices(), buffer, size);
    });
}

// ---- TBOaudio (BOaudio) ----

mlsrv_TBOaudio* mlsrv_TBOaudio_Create(mlsrv_TMLsystem* system, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        auto o = new TBOaudio(Arg<TMLsystem>(system), Arg<TMLserverSettings>(registry));
        Own(o);
        return ToHandle<mlsrv_TBOaudio>(o);
    });
}

void mlsrv_TBOaudio_Destroy(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TBOaudio_SetVersion(mlsrv_TBOaudio* self, int version)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetVersion(version != 0);
    });
}

int mlsrv_TBOaudio_IsAdjusting(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->IsAdjusting() ? 1 : 0;
    });
}

void mlsrv_TBOaudio_SetDisplayText(mlsrv_TBOaudio* self, const char* text)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetDisplayText(Text(text));
    });
}

void mlsrv_TBOaudio_TGprocess(mlsrv_TBOaudio* self, const uint8_t* tg, int32_t tgLength)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->TGprocess(Bytes(tg, tgLength));
    });
}

void mlsrv_TBOaudio_TGIRprocess(mlsrv_TBOaudio* self, const uint8_t* ir, int32_t irLength)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->TGIRprocess(Bytes(ir, irLength));
    });
}

void mlsrv_TBOaudio_SoundTelegram(mlsrv_TBOaudio* self, mlsrv_Object* sender, uint8_t obj, const uint8_t* d, int32_t dLength)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SoundTelegram(Arg<TObject>(sender), static_cast<UsbObject>(obj), Bytes(d, dLength));
    });
}

void mlsrv_TBOaudio_Initialize(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->Initialize();
    });
}

void mlsrv_TBOaudio_Uninitialize(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->Uninitialize();
    });
}

void mlsrv_TBOaudio_RequestSound(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->RequestSound();
    });
}

void mlsrv_TBOaudio_RequestHeadphoneSwitch(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->RequestHeadphoneSwitch();
    });
}

void mlsrv_TBOaudio_VolumeUp(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->VolumeUp();
    });
}

void mlsrv_TBOaudio_VolumeDn(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->VolumeDn();
    });
}

void mlsrv_TBOaudio_BassUp(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->BassUp();
    });
}

void mlsrv_TBOaudio_BassDn(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->BassDn();
    });
}

void mlsrv_TBOaudio_TrebleUp(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->TrebleUp();
    });
}

void mlsrv_TBOaudio_TrebleDn(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->TrebleDn();
    });
}

void mlsrv_TBOaudio_BalanceUp(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->BalanceUp();
    });
}

void mlsrv_TBOaudio_BalanceDn(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->BalanceDn();
    });
}

void mlsrv_TBOaudio_VolumeChange(mlsrv_TBOaudio* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->VolumeChange(value);
    });
}

void mlsrv_TBOaudio_BalanceChange(mlsrv_TBOaudio* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->BalanceChange(value);
    });
}

void mlsrv_TBOaudio_BassChange(mlsrv_TBOaudio* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->BassChange(value);
    });
}

void mlsrv_TBOaudio_TrebleChange(mlsrv_TBOaudio* self, uint8_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->TrebleChange(value);
    });
}

void mlsrv_TBOaudio_LoudnessChange(mlsrv_TBOaudio* self, int on)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->LoudnessChange(on != 0);
    });
}

void mlsrv_TBOaudio_SetSound(mlsrv_TBOaudio* self, int32_t volume, int32_t balance, int32_t bass, int32_t treble, int loudness)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetSound(volume, balance, bass, treble, loudness != 0);
    });
}

void mlsrv_TBOaudio_SaveDefaults(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SaveDefaults();
    });
}

void mlsrv_TBOaudio_LoadDefaults(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->LoadDefaults();
    });
}

void mlsrv_TBOaudio_SetSoundSwSource(mlsrv_TBOaudio* self, uint8_t source)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetSoundSwSource(source);
    });
}

void mlsrv_TBOaudio_SetSoundSw(mlsrv_TBOaudio* self, uint8_t source, uint8_t distribute, uint8_t data, uint8_t mute)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetSoundSw(source, distribute, data, mute);
    });
}

void mlsrv_TBOaudio_SetHeadphoneMute(mlsrv_TBOaudio* self, int mute)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetHeadphoneMute(mute != 0);
    });
}

void mlsrv_TBOaudio_SetHeadphoneMuteNotify(mlsrv_TBOaudio* self, int mute)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetHeadphoneMuteNotify(mute != 0);
    });
}

void mlsrv_TBOaudio_SetPowerLinkPower(mlsrv_TBOaudio* self, int on)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetPowerLinkPower(on != 0);
    });
}

void mlsrv_TBOaudio_SetSpeakerMute(mlsrv_TBOaudio* self, int mute)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetSpeakerMute(mute != 0);
    });
}

void mlsrv_TBOaudio_SetSpeakerMuteNotify(mlsrv_TBOaudio* self, int mute)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetSpeakerMuteNotify(mute != 0);
    });
}

void mlsrv_TBOaudio_SetSoundActive(mlsrv_TBOaudio* self, int active)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->SetSoundActive(active != 0);
    });
}

void mlsrv_TBOaudio_VideoSourceSelected(mlsrv_TBOaudio* self)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->VideoSourceSelected();
    });
}

void mlsrv_TBOaudio_OnHeadphoneSwitch(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnHeadphoneSwitch_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        SetCallback(o->OnHeadphoneSwitch, callback, context, [](std::shared_ptr<TSlot<mlsrv_TBOaudio_OnHeadphoneSwitch_cb>> slot) {
            return [slot]() {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx);
            };
        });
    });
}

void mlsrv_TBOaudio_OnSound(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnSound_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        SetCallback(o->OnSound, callback, context, [](std::shared_ptr<TSlot<mlsrv_TBOaudio_OnSound_cb>> slot) {
            return [slot]() {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx);
            };
        });
    });
}

void mlsrv_TBOaudio_OnSpeakerMute(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnSpeakerMute_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        SetCallback(o->OnSpeakerMute, callback, context, [](std::shared_ptr<TSlot<mlsrv_TBOaudio_OnSpeakerMute_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_TBOaudio_OnHeadphoneMuteChange(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnHeadphoneMuteChange_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        SetCallback(o->OnHeadphoneMuteChange, callback, context, [](std::shared_ptr<TSlot<mlsrv_TBOaudio_OnHeadphoneMuteChange_cb>> slot) {
            return [slot](const auto& a0, const auto& a1) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0), a1 ? 1 : 0);
            };
        });
    });
}

void mlsrv_TBOaudio_OnVolume(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnVolume_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        SetCallback(o->OnVolume, callback, context, [](std::shared_ptr<TSlot<mlsrv_TBOaudio_OnVolume_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

void mlsrv_TBOaudio_OnSpeakerVolume(mlsrv_TBOaudio* self, mlsrv_TBOaudio_OnSpeakerVolume_cb callback, void* context)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        SetCallback(o->OnSpeakerVolume, callback, context, [](std::shared_ptr<TSlot<mlsrv_TBOaudio_OnSpeakerVolume_cb>> slot) {
            return [slot](const auto& a0) {
                const auto [fn, ctx] = slot->Get();
                if (fn != nullptr)
                    fn(ctx, ToHandle<mlsrv_Object>(a0));
            };
        });
    });
}

int32_t mlsrv_TBOaudio_get_Volume(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->Volume();
    });
}

int32_t mlsrv_TBOaudio_get_Balance(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->Balance();
    });
}

int32_t mlsrv_TBOaudio_get_Bass(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->Bass();
    });
}

int32_t mlsrv_TBOaudio_get_Treble(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->Treble();
    });
}

int mlsrv_TBOaudio_get_Loudness(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->Loudness() ? 1 : 0;
    });
}

uint8_t mlsrv_TBOaudio_get_VolumeMin(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->VolumeMin();
    });
}

uint8_t mlsrv_TBOaudio_get_VolumeMax(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->VolumeMax();
    });
}

int8_t mlsrv_TBOaudio_get_BalanceMin(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->BalanceMin();
    });
}

int8_t mlsrv_TBOaudio_get_BalanceMax(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->BalanceMax();
    });
}

int8_t mlsrv_TBOaudio_get_BassMin(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->BassMin();
    });
}

int8_t mlsrv_TBOaudio_get_BassMax(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->BassMax();
    });
}

int8_t mlsrv_TBOaudio_get_TrebleMin(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->TrebleMin();
    });
}

int8_t mlsrv_TBOaudio_get_TrebleMax(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->TrebleMax();
    });
}

int mlsrv_TBOaudio_get_UserSound(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->UserSound() ? 1 : 0;
    });
}

void mlsrv_TBOaudio_set_UserSound(mlsrv_TBOaudio* self, int value)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->UserSound(value != 0);
    });
}

uint8_t mlsrv_TBOaudio_get_SoundSwSource(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->SoundSwSource();
    });
}

uint8_t mlsrv_TBOaudio_get_SoundSwDistribute(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->SoundSwDistribute();
    });
}

uint8_t mlsrv_TBOaudio_get_SoundSwData(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->SoundSwData();
    });
}

uint8_t mlsrv_TBOaudio_get_SoundSwMute(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->SoundSwMute();
    });
}

int mlsrv_TBOaudio_get_HeadphonePlugged(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->HeadphonePlugged() ? 1 : 0;
    });
}

int mlsrv_TBOaudio_get_HeadphoneMute(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->HeadphoneMute() ? 1 : 0;
    });
}

int mlsrv_TBOaudio_get_PowerLinkPower(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->PowerLinkPower() ? 1 : 0;
    });
}

int mlsrv_TBOaudio_get_SpeakerMute(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->SpeakerMute() ? 1 : 0;
    });
}

int mlsrv_TBOaudio_get_SoundActive(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->SoundActive() ? 1 : 0;
    });
}

int mlsrv_TBOaudio_get_Version(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->Version() ? 1 : 0;
    });
}

uint8_t mlsrv_TBOaudio_get_AdjustMode(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->AdjustMode();
    });
}

int32_t mlsrv_TBOaudio_get_DisplayText(mlsrv_TBOaudio* self, char* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return CopyText(o->DisplayText(), buffer, size);
    });
}

int32_t mlsrv_TBOaudio_get_MixerMuteTime(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->MixerMuteTime();
    });
}

int32_t mlsrv_TBOaudio_get_MixerPriority(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->MixerPriority();
    });
}

int32_t mlsrv_TBOaudio_get_AdjustTimeout(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->AdjustTimeout();
    });
}

void mlsrv_TBOaudio_set_AdjustTimeout(mlsrv_TBOaudio* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->AdjustTimeout(value);
    });
}

int32_t mlsrv_TBOaudio_get_DisplayTimeout(mlsrv_TBOaudio* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        return o->DisplayTimeout();
    });
}

void mlsrv_TBOaudio_set_DisplayTimeout(mlsrv_TBOaudio* self, int32_t value)
{
    Guard([&] {
        auto o = &NotNull(From<TBOaudio>(self));
        o->DisplayTimeout(value);
    });
}

// ---- TPLmsgCtr (PLmsgCtr) ----

mlsrv_TPLmsgCtr* mlsrv_TPLmsgCtr_Create(mlsrv_TMLserverAdmin* owner, mlsrv_TBOaudio* audio, mlsrv_TPCsources* pcSources, mlsrv_TMLcentralSources* central, mlsrv_TMLserverSettings* registry)
{
    return Guard([&] {
        auto o = new TPLmsgCtr(Arg<TMLserverAdmin>(owner), Arg<TBOaudio>(audio), Arg<TPCsources>(pcSources), Arg<TMLcentralSources>(central), Arg<TMLserverSettings>(registry));
        Own(o);
        return ToHandle<mlsrv_TPLmsgCtr>(o);
    });
}

void mlsrv_TPLmsgCtr_Destroy(mlsrv_TPLmsgCtr* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->Destroy();
        if (Disown(o))
        {
            delete o;
            PurgeSlots();
        }
    });
}

void mlsrv_TPLmsgCtr_AddBits(mlsrv_TPLmsgCtr* self, uint8_t value, uint8_t count)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->AddBits(value, count);
    });
}

void mlsrv_TPLmsgCtr_Clear(mlsrv_TPLmsgCtr* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->Clear();
    });
}

uint8_t mlsrv_TPLmsgCtr_VolToPL(uint8_t volume)
{
    return Guard([&] {
        return TPLmsgCtr::VolToPL(volume);
    });
}

uint8_t mlsrv_TPLmsgCtr_LsToPLAdr(mlsrv_TPLmsgCtr* self, uint8_t key)
{
    return Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        return o->LsToPLAdr(key);
    });
}

uint8_t mlsrv_TPLmsgCtr_ActivityMap(uint8_t value)
{
    return Guard([&] {
        return TPLmsgCtr::ActivityMap(value);
    });
}

void mlsrv_TPLmsgCtr_CollectSourceState(mlsrv_TPLmsgCtr* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->CollectSourceState();
    });
}

void mlsrv_TPLmsgCtr_BuildVolumeMsg(mlsrv_TPLmsgCtr* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->BuildVolumeMsg();
    });
}

void mlsrv_TPLmsgCtr_BuildSourceMsg(mlsrv_TPLmsgCtr* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->BuildSourceMsg();
    });
}

void mlsrv_TPLmsgCtr_TriggerSource(mlsrv_TPLmsgCtr* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->TriggerSource();
    });
}

void mlsrv_TPLmsgCtr_TriggerVolume(mlsrv_TPLmsgCtr* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->TriggerVolume();
    });
}

void mlsrv_TPLmsgCtr_SendVolume(mlsrv_TPLmsgCtr* self, uint8_t volume)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->SendVolume(volume);
    });
}

void mlsrv_TPLmsgCtr_Unhook(mlsrv_TPLmsgCtr* self)
{
    Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        o->Unhook();
    });
}

int32_t mlsrv_TPLmsgCtr_get_StaticPLAdr(mlsrv_TPLmsgCtr* self)
{
    return Guard([&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        return o->StaticPLAdr();
    });
}

int32_t mlsrv_TPLmsgCtr_get_Message(mlsrv_TPLmsgCtr* self, uint8_t* buffer, int32_t size)
{
    return Guard(-1, [&] {
        auto o = &NotNull(From<TPLmsgCtr>(self));
        return CopyArray(o->Message(), buffer, size);
    });
}
} // extern "C"
