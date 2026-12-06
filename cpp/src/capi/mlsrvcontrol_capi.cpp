// C++ port: C interface of MLsrvControl (mlsrvcontrol.h), built like NativeApi.cs (no C# original for this file).
#include "mlsrvcontrol.h"

#include "../MLsrvControl/MLsrvControl.h"   // relative: "mlsrvcontrol.h" in include/ has the same name on case-insensitive file systems

#include <algorithm>
#include <chrono>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <type_traits>
#include <vector>

using namespace MLsrvControl;

struct mlsrvcontrol
{
    std::unique_ptr<TMLserverControl> Control;

    struct TCallbacks
    {
        void* Context = nullptr;
        mlsrvcontrol_connected_cb Connected = nullptr;
        mlsrvcontrol_source_cb Source = nullptr;
        mlsrvcontrol_sound_cb Sound = nullptr;
        mlsrvcontrol_warning_cb Warning = nullptr;
        mlsrvcontrol_ThreadException_cb ThreadException = nullptr;
        void* ThreadExceptionContext = nullptr;
    };
    std::mutex callbacksLock;
    TCallbacks callbacks;

    TCallbacks Callbacks()
    {
        std::lock_guard<std::mutex> lock(callbacksLock);
        return callbacks;
    }
};

namespace {

// ---- Errors: no exception leaves a C function; the last call of this thread keeps its message (see mlsrvcontrol.h) ----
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

// Default value on an exception: 0, NULL or nothing.
template <class F>
auto Guard(F&& f) noexcept -> decltype(f())
{
    using R = decltype(f());
    try
    {
        if constexpr (std::is_void_v<R>)
        {
            f();
            lastError.reset();
        }
        else
        {
            R result = f();
            lastError.reset();
            return result;
        }
    }
    catch (...)
    {
        KeepError();
        if constexpr (!std::is_void_v<R>)
            return R{};
    }
}

int Int(bool value)
{
    return value ? 1 : 0;
}

std::string Text(const char* text)
{
    return text != nullptr ? std::string(text) : std::string();
}

// Forwards the events of TMLserverControl to the callbacks of mlsrvcontrol_SetCallbacks.
mlsrvcontrol* Wire(std::unique_ptr<mlsrvcontrol> c)
{
    auto s = c.get();
    auto& control = *c->Control;
    control.ConnectedChanged = [s](bool connected) {
        const auto cb = s->Callbacks();
        if (cb.Connected != nullptr)
            cb.Connected(cb.Context, Int(connected));
    };
    control.SourceChanged = [s](uint8_t source, int position) {
        const auto cb = s->Callbacks();
        if (cb.Source != nullptr)
            cb.Source(cb.Context, source, position);
    };
    control.SoundChanged = [s] {
        const auto cb = s->Callbacks();
        if (cb.Sound != nullptr)
            cb.Sound(cb.Context);
    };
    control.Warning = [s](int code, const std::string& text) {
        const auto cb = s->Callbacks();
        if (cb.Warning != nullptr)
            cb.Warning(cb.Context, code, text.c_str());
    };
    control.ThreadException = [s](const std::exception& ex) {
        const auto cb = s->Callbacks();
        if (cb.ThreadException != nullptr)
            cb.ThreadException(cb.ThreadExceptionContext, ex.what());
    };
    return c.release();
}

} // namespace

extern "C" {

mlsrvcontrol* mlsrvcontrol_Create(mlsrv_TMLserverSettings* settings, uint8_t systemConfiguration)
{
    return Guard([&] {
        auto c = std::make_unique<mlsrvcontrol>();
        c->Control = std::make_unique<TMLserverControl>(settings, systemConfiguration);
        return Wire(std::move(c));
    });
}

mlsrvcontrol* mlsrvcontrol_CreateFromAdmin(mlsrv_TMLserverAdmin* admin)
{
    return Guard([&] {
        auto c = std::make_unique<mlsrvcontrol>();
        c->Control = std::make_unique<TMLserverControl>(admin);
        return Wire(std::move(c));
    });
}

void mlsrvcontrol_Destroy(mlsrvcontrol* control)
{
    Guard([&] {
        // TMLserverControl disconnects and frees its own admin (mlsrv_TMLserverAdmin_Destroy). Dispose first, so that its
        // exception reaches mlsrvcontrol_LastError; the object is freed anyway.
        std::unique_ptr<mlsrvcontrol> owner(control);
        if (owner)
            owner->Control->Dispose();
    });
}

void mlsrvcontrol_SetCallbacks(mlsrvcontrol* control, void* ctx, mlsrvcontrol_connected_cb connected, mlsrvcontrol_source_cb source,
    mlsrvcontrol_sound_cb sound, mlsrvcontrol_warning_cb warning)
{
    Guard([&] {
        std::lock_guard<std::mutex> lock(control->callbacksLock);
        control->callbacks.Context = ctx;
        control->callbacks.Connected = connected;
        control->callbacks.Source = source;
        control->callbacks.Sound = sound;
        control->callbacks.Warning = warning;
    });
}

void mlsrvcontrol_ThreadException(mlsrvcontrol* control, mlsrvcontrol_ThreadException_cb callback, void* context)
{
    Guard([&] {
        std::lock_guard<std::mutex> lock(control->callbacksLock);
        control->callbacks.ThreadException = callback;
        control->callbacks.ThreadExceptionContext = context;
    });
}

int32_t mlsrvcontrol_LastError(char* buffer, int32_t size)
{
    if (!lastError)
        return -1;
    const auto length = static_cast<int32_t>(lastError->size()) + 1;
    if (buffer != nullptr && size > 0)
    {
        const auto n = std::min(length - 1, size - 1);
        std::copy_n(lastError->data(), n, buffer);
        buffer[n] = '\0';
    }
    return length;
}

mlsrv_TMLserverAdmin* mlsrvcontrol_Admin(mlsrvcontrol* control)
{
    return Guard([&] { return control->Control->Admin(); });
}

void mlsrvcontrol_Post(mlsrvcontrol* control, void (*fn)(void* ctx), void* ctx)
{
    Guard([&] { control->Control->Post([fn, ctx] { fn(ctx); }); });
}

int mlsrvcontrol_InvokeRequired(mlsrvcontrol* control)
{
    return Guard([&] { return Int(control->Control->InvokeRequired()); });
}

int mlsrvcontrol_Connect(mlsrvcontrol* control, int timeoutMs)
{
    return Guard([&] { return Int(control->Control->Connect(std::chrono::milliseconds(timeoutMs))); });
}

void mlsrvcontrol_Disconnect(mlsrvcontrol* control)
{
    Guard([&] { control->Control->Disconnect(); });
}

void mlsrvcontrol_Dispose(mlsrvcontrol* control)
{
    Guard([&] { control->Control->Dispose(); });
}

int mlsrvcontrol_Connected(mlsrvcontrol* control)
{
    return Guard([&] { return Int(control->Control->Connected()); });
}

uint8_t mlsrvcontrol_ActiveSource(mlsrvcontrol* control)
{
    return Guard([&] { return control->Control->ActiveSource(); });
}

uint8_t mlsrvcontrol_Position(mlsrvcontrol* control)
{
    return Guard([&] { return control->Control->Position(); });
}

int mlsrvcontrol_Volume(mlsrvcontrol* control)
{
    return Guard([&] { return control->Control->Volume(); });
}

int mlsrvcontrol_Bass(mlsrvcontrol* control)
{
    return Guard([&] { return control->Control->Bass(); });
}

int mlsrvcontrol_Treble(mlsrvcontrol* control)
{
    return Guard([&] { return control->Control->Treble(); });
}

int mlsrvcontrol_Balance(mlsrvcontrol* control)
{
    return Guard([&] { return control->Control->Balance(); });
}

int mlsrvcontrol_Loudness(mlsrvcontrol* control)
{
    return Guard([&] { return Int(control->Control->Loudness()); });
}

int mlsrvcontrol_Muted(mlsrvcontrol* control)
{
    return Guard([&] { return Int(control->Control->Muted()); });
}

int mlsrvcontrol_LocalSelected(mlsrvcontrol* control)
{
    return Guard([&] { return Int(control->Control->LocalSelected()); });
}

int mlsrvcontrol_Play(mlsrvcontrol* control, uint8_t source)
{
    return Guard([&] { return Int(control->Control->Play(source)); });
}

void mlsrvcontrol_Number(mlsrvcontrol* control, uint8_t number)
{
    Guard([&] { control->Control->Number(number); });
}

void mlsrvcontrol_Key(mlsrvcontrol* control, uint8_t key)
{
    Guard([&] { control->Control->Key(key); });
}

void mlsrvcontrol_Standby(mlsrvcontrol* control)
{
    Guard([&] { control->Control->Standby(); });
}

void mlsrvcontrol_AllStandby(mlsrvcontrol* control)
{
    Guard([&] { control->Control->AllStandby(); });
}

void mlsrvcontrol_Local(mlsrvcontrol* control, int on)
{
    Guard([&] { control->Control->Local(on != 0); });
}

void mlsrvcontrol_VolumeUp(mlsrvcontrol* control)
{
    Guard([&] { control->Control->VolumeUp(); });
}

void mlsrvcontrol_VolumeDown(mlsrvcontrol* control)
{
    Guard([&] { control->Control->VolumeDown(); });
}

void mlsrvcontrol_BassUp(mlsrvcontrol* control)
{
    Guard([&] { control->Control->BassUp(); });
}

void mlsrvcontrol_BassDown(mlsrvcontrol* control)
{
    Guard([&] { control->Control->BassDown(); });
}

void mlsrvcontrol_TrebleUp(mlsrvcontrol* control)
{
    Guard([&] { control->Control->TrebleUp(); });
}

void mlsrvcontrol_TrebleDown(mlsrvcontrol* control)
{
    Guard([&] { control->Control->TrebleDown(); });
}

void mlsrvcontrol_BalanceLeft(mlsrvcontrol* control)
{
    Guard([&] { control->Control->BalanceLeft(); });
}

void mlsrvcontrol_BalanceRight(mlsrvcontrol* control)
{
    Guard([&] { control->Control->BalanceRight(); });
}

void mlsrvcontrol_SetLoudness(mlsrvcontrol* control, int on)
{
    Guard([&] { control->Control->SetLoudness(on != 0); });
}

void mlsrvcontrol_Mute(mlsrvcontrol* control)
{
    Guard([&] { control->Control->Mute(); });
}

void mlsrvcontrol_SaveDefaults(mlsrvcontrol* control)
{
    Guard([&] { control->Control->SaveDefaults(); });
}

} // extern "C"
