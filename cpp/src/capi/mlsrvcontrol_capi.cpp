// C++ port: C interface of MLsrvControl (mlsrvcontrol.h), built like NativeApi.cs (no C# original for this file).
#include "mlsrvcontrol.h"

#include "../MLsrvControl/MLsrvControl.h"   // relative: "mlsrvcontrol.h" in include/ has the same name on case-insensitive file systems

#include <chrono>
#include <memory>
#include <mutex>
#include <string>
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
        mlsrvcontrol_telegram_cb Telegram = nullptr;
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

// An exception must not leave a C function: it ends the process (std::terminate), as .NET fail-fast would.
template <class F>
auto Guard(F&& f) noexcept -> decltype(f())
{
    return f();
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
    control.Telegram = [s](const std::string& direction, const std::vector<uint8_t>& bytes) {
        const auto cb = s->Callbacks();
        if (cb.Telegram != nullptr)
            cb.Telegram(cb.Context, direction.c_str(), bytes.data(), static_cast<int>(bytes.size()));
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
    Guard([&] { delete control; });   // TMLserverControl disconnects and frees its own admin (mlsrv_TMLserverAdmin_Destroy)
}

void mlsrvcontrol_SetCallbacks(mlsrvcontrol* control, void* ctx, mlsrvcontrol_connected_cb connected, mlsrvcontrol_source_cb source,
    mlsrvcontrol_sound_cb sound, mlsrvcontrol_warning_cb warning, mlsrvcontrol_telegram_cb telegram)
{
    Guard([&] {
        std::lock_guard<std::mutex> lock(control->callbacksLock);
        control->callbacks.Context = ctx;
        control->callbacks.Connected = connected;
        control->callbacks.Source = source;
        control->callbacks.Sound = sound;
        control->callbacks.Warning = warning;
        control->callbacks.Telegram = telegram;
    });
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
