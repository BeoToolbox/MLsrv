// C++ port of MLsrvControl.cs, on top of the C interface of MLsrv (mlsrv.h).
#include "MLsrvControl.h"

#include <algorithm>
#include <stdexcept>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <time.h>
#endif

namespace MLsrvControl {

namespace {

// C++ port of Environment.TickCount64, the time base of mlsrv_TTimer_ProcessTimers (see mlsrv.h).
int64_t TickCount64()
{
#if defined(_WIN32)
    return static_cast<int64_t>(GetTickCount64());
#else
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC, &t);
    return static_cast<int64_t>(t.tv_sec) * 1000 + t.tv_nsec / 1000000;
#endif
}

// C# Trace.WriteLine. C++ port: .NET writes it to the default trace listener (debugger output); the port drops it.
void TraceWriteLine(const std::string&) {}

} // namespace

// C#: new TMLserverAdmin(false, false, true, true, 500, 1, 0x29, true, false, systemConfiguration, 1, 0, false, true, settings).
TMLserverControl::TMLserverControl(mlsrv_TMLserverSettings* settings, uint8_t systemConfiguration)
    : TMLserverControl(mlsrv_TMLserverAdmin_Create(0, 0, 1, 1, 500, 1, 0x29, 1, 0, systemConfiguration, 1, 0, 0, 1, settings))
{
    ownsAdmin = true;
}

TMLserverControl::TMLserverControl(mlsrv_TMLserverAdmin* admin) : admin(admin), ownsAdmin(false)
{
    Wire();
    thread = std::thread([this] { Run(); });
}

TMLserverControl::~TMLserverControl()
{
    Dispose();
    Unwire();
    if (ownsAdmin)
        mlsrv_TMLserverAdmin_Destroy(admin);
}

void TMLserverControl::Wire()
{
    auto postOffice = mlsrv_TMLserverAdmin_get_PostOffice(admin);
    mlsrv_THWpostOffice_OnConnectedChanged(postOffice, OnConnectedChanged, this);
    mlsrv_TMLcentralSources_OnActiveSourceChange(mlsrv_TMLserverAdmin_get_CentralSources(admin), OnActiveSourceChange, this);
    mlsrv_TBOaudio_OnSound(Audio(), OnSound, this);
    mlsrv_THWpostOffice_OnWarning(postOffice, OnWarning, this);
    mlsrv_TUSBMLproxy_Telegram(mlsrv_THWpostOffice_get_USBproxy(postOffice), OnTelegram, this);
    mlsrv_TMLserverAdmin_OnStopped(admin, OnStopped, this);
}

// C++ port: the callbacks point to this object, so they are removed before it goes (C#: the garbage collector keeps it).
void TMLserverControl::Unwire()
{
    auto postOffice = mlsrv_TMLserverAdmin_get_PostOffice(admin);
    mlsrv_THWpostOffice_OnConnectedChanged(postOffice, nullptr, this);
    mlsrv_TMLcentralSources_OnActiveSourceChange(mlsrv_TMLserverAdmin_get_CentralSources(admin), nullptr, this);
    mlsrv_TBOaudio_OnSound(Audio(), nullptr, this);
    mlsrv_THWpostOffice_OnWarning(postOffice, nullptr, this);
    mlsrv_TUSBMLproxy_Telegram(mlsrv_THWpostOffice_get_USBproxy(postOffice), nullptr, this);
    mlsrv_TMLserverAdmin_OnStopped(admin, nullptr, this);
}

void TMLserverControl::OnConnectedChanged(void* context, mlsrv_Object*)
{
    auto self = static_cast<TMLserverControl*>(context);
    const bool connected = self->Connected();
    // C#: the handler of Connect releases its semaphore.
    if (connected)
    {
        {
            std::lock_guard<std::mutex> lock(self->signalLock);
            self->connectedSet = true;
        }
        self->signalChanged.notify_all();
    }
    if (self->ConnectedChanged)
        self->ConnectedChanged(connected);
}

void TMLserverControl::OnActiveSourceChange(void* context, mlsrv_Object*, uint8_t source)
{
    auto self = static_cast<TMLserverControl*>(context);
    if (!self->SourceChanged)
        return;
    auto device = mlsrv_TMLcentralSources_FindBySource(mlsrv_TMLserverAdmin_get_CentralSources(self->admin), source);
    self->SourceChanged(source, device != nullptr ? mlsrv_TMLgenericDevice_get_StatusPosition(device) : 0);
}

void TMLserverControl::OnSound(void* context)
{
    auto self = static_cast<TMLserverControl*>(context);
    if (self->SoundChanged)
        self->SoundChanged();
}

void TMLserverControl::OnWarning(void* context, mlsrv_Object*, int32_t code, const char* text)
{
    auto self = static_cast<TMLserverControl*>(context);
    if (self->Warning)
        self->Warning(code, text != nullptr ? std::string(text) : std::string());
}

void TMLserverControl::OnTelegram(void* context, const char* direction, const uint8_t* data, int32_t length)
{
    auto self = static_cast<TMLserverControl*>(context);
    if (self->Telegram)
        self->Telegram(direction != nullptr ? std::string(direction) : std::string(), std::vector<uint8_t>(data, data + length));
}

// C#: the handler of Disconnect sets its event.
void TMLserverControl::OnStopped(void* context, mlsrv_Object*)
{
    auto self = static_cast<TMLserverControl*>(context);
    {
        std::lock_guard<std::mutex> lock(self->signalLock);
        self->stoppedSet = true;
    }
    self->signalChanged.notify_all();
}

mlsrv_TBOaudio* TMLserverControl::Audio()
{
    return mlsrv_TMLserverAdmin_get_BOaudio(admin);
}

bool TMLserverControl::Connected()
{
    return mlsrv_THWpostOffice_get_Connected(mlsrv_TMLserverAdmin_get_PostOffice(admin)) != 0;
}

uint8_t TMLserverControl::ActiveSource()
{
    return mlsrv_TMLcentralSources_GetActiveSource(mlsrv_TMLserverAdmin_get_CentralSources(admin));
}

uint8_t TMLserverControl::Position()
{
    auto device = ActiveDevice();
    return device != nullptr ? mlsrv_TMLgenericDevice_get_StatusPosition(device) : 0;
}

int TMLserverControl::Volume() { return mlsrv_TBOaudio_get_Volume(Audio()); }
int TMLserverControl::Bass() { return mlsrv_TBOaudio_get_Bass(Audio()); }
int TMLserverControl::Treble() { return mlsrv_TBOaudio_get_Treble(Audio()); }
int TMLserverControl::Balance() { return mlsrv_TBOaudio_get_Balance(Audio()); }
bool TMLserverControl::Loudness() { return mlsrv_TBOaudio_get_Loudness(Audio()) != 0; }
bool TMLserverControl::Muted() { return mlsrv_TBOaudio_get_SpeakerMute(Audio()) != 0; }

bool TMLserverControl::LocalSelected()
{
    auto sound = mlsrv_TPCsources_get_Sound(mlsrv_TMLserverAdmin_get_PCsources(admin));
    return mlsrv_TPCgenericDevice_get_LocallySelected(reinterpret_cast<mlsrv_TPCgenericDevice*>(sound)) != 0;
}

void TMLserverControl::Post(std::function<void()> command)
{
    {
        std::lock_guard<std::mutex> lock(commandsLock);
        if (addingCompleted)
            throw std::logic_error("The collection has been marked as complete with regards to additions.");
        commands.push_back(std::move(command));
    }
    commandsChanged.notify_all();
}

bool TMLserverControl::InvokeRequired() const
{
    return std::this_thread::get_id() != thread.get_id();
}

bool TMLserverControl::Connect(std::chrono::milliseconds timeout)
{
    {
        std::lock_guard<std::mutex> lock(signalLock);
        connectedSet = false;
    }
    if (!started)
    {
        started = true;
        auto a = admin;
        Post([a] { mlsrv_TMLserverAdmin_Start(a); });
    }
    if (Connected())
        return true;
    std::unique_lock<std::mutex> lock(signalLock);
    return signalChanged.wait_for(lock, timeout, [this] { return connectedSet; });
}

void TMLserverControl::Disconnect()
{
    if (!started)
        return;
    started = false;
    {
        std::lock_guard<std::mutex> lock(signalLock);
        stoppedSet = false;
    }
    auto a = admin;
    Post([a] { mlsrv_TMLserverAdmin_Stop(a); });
    {
        std::unique_lock<std::mutex> lock(signalLock);
        signalChanged.wait_for(lock, std::chrono::milliseconds(400), [this] { return stoppedSet; });
    }
    EndThread();
    mlsrv_TMLserverAdmin_Dispose(admin);
}

void TMLserverControl::Dispose()
{
    Disconnect();
    EndThread();
}

void TMLserverControl::EndThread()
{
    {
        std::lock_guard<std::mutex> lock(commandsLock);
        if (addingCompleted)
            return;
        addingCompleted = true;
    }
    commandsChanged.notify_all();
    thread.join();
}

void TMLserverControl::Run()
{
    while (!IsCompleted())
        ProcessMessages(50);
}

void TMLserverControl::ProcessMessages(int maxWait)
{
    try
    {
        std::function<void()> command;
        while (TryTake(command, 0))
            command();
        const auto now = TickCount64();
        mlsrv_TTimer_ProcessTimers(now);
        int64_t due = 0;
        const auto wait = static_cast<int>(mlsrv_TTimer_get_NextDue(&due) != 0 ? std::clamp<int64_t>(due - now, 1, maxWait) : maxWait);
        auto postOffice = mlsrv_TMLserverAdmin_get_PostOffice(admin);
        if (mlsrv_THWpostOffice_get_Connected(postOffice) != 0)
            mlsrv_TUSBMLproxy_Poll(mlsrv_THWpostOffice_get_USBproxy(postOffice), wait);
        else if (TryTake(command, wait))
            command();
    }
    // C#: catch (InvalidOperationException) when (commands.IsCompleted) - C++ port: TryTake does not throw.
    catch (const std::exception& ex)
    {
        TraceWriteLine(std::string("TMLserverControl: ") + ex.what());
        if (ThreadException)
            ThreadException(ex);
    }
}

bool TMLserverControl::TryTake(std::function<void()>& command, int timeoutMs)
{
    std::unique_lock<std::mutex> lock(commandsLock);
    if (commands.empty() && timeoutMs > 0)
        commandsChanged.wait_for(lock, std::chrono::milliseconds(timeoutMs), [this] { return !commands.empty() || addingCompleted; });
    if (commands.empty())
        return false;
    command = std::move(commands.front());
    commands.pop_front();
    return true;
}

bool TMLserverControl::IsCompleted()
{
    std::lock_guard<std::mutex> lock(commandsLock);
    return addingCompleted && commands.empty();
}

bool TMLserverControl::Play(uint8_t source)
{
    auto device = mlsrv_TMLcentralSources_FindBySource(mlsrv_TMLserverAdmin_get_CentralSources(admin), source);
    if (device == nullptr)
        return false;
    Post([device] { mlsrv_TMLgenericDevice_Activate(device, UserActivator); });
    return true;
}

void TMLserverControl::Number(uint8_t number)
{
    Post([this, number] {
        if (auto device = ActiveDevice())
            mlsrv_TMLgenericDevice_SendNumber(device, number);
    });
}

void TMLserverControl::Key(uint8_t key)
{
    Post([this, key] {
        if (auto device = ActiveDevice())
            mlsrv_TMLgenericDevice_SendKey(device, key);
    });
}

void TMLserverControl::Standby()
{
    Post([this] {
        if (auto device = ActiveDevice())
            mlsrv_TMLgenericDevice_HardStandby(device, 1, 1, 1);
    });
}

void TMLserverControl::AllStandby()
{
    auto standby = mlsrv_TMLsystem_get_Standby(mlsrv_TMLserverAdmin_get_MLsystem(admin));
    Post([standby] { mlsrv_TStandby_AllStandby(standby); });
}

void TMLserverControl::Local(bool on)
{
    Post([this, on] {
        auto sound = reinterpret_cast<mlsrv_TPCgenericDevice*>(mlsrv_TPCsources_get_Sound(mlsrv_TMLserverAdmin_get_PCsources(admin)));
        if (on)
            mlsrv_TPCgenericDevice_ActivateLocallySelected(sound, UserActivator);
        else
            mlsrv_TPCgenericDevice_DeactivateLocallySelected(sound, 1);
    });
}

void TMLserverControl::VolumeUp()
{
    Post([this] {
        auto a = Audio();
        const auto conf = mlsrv_TMLsystem_get_SystemConfiguration(mlsrv_TMLserverAdmin_get_MLsystem(admin));
        if (mlsrv_TBOaudio_get_Volume(a) == (conf == 1 || conf == 2 || conf == 3 ? 0x48 : 0x5A))
            return;
        mlsrv_TBOaudio_VolumeUp(a);
        if (mlsrv_TBOaudio_get_SpeakerMute(a) != 0)
            mlsrv_TBOaudio_SetSpeakerMute(a, 0);
    });
}

void TMLserverControl::VolumeDown()
{
    Post([this] {
        auto a = Audio();
        mlsrv_TBOaudio_VolumeDn(a);
        if (mlsrv_TBOaudio_get_SpeakerMute(a) != 0)
            mlsrv_TBOaudio_SetSpeakerMute(a, 0);
    });
}

void TMLserverControl::BassUp()
{
    Post([this] { mlsrv_TBOaudio_BassChange(Audio(), static_cast<uint8_t>(mlsrv_TBOaudio_get_Bass(Audio()) + 1)); });
}

void TMLserverControl::BassDown()
{
    Post([this] { mlsrv_TBOaudio_BassChange(Audio(), static_cast<uint8_t>(mlsrv_TBOaudio_get_Bass(Audio()) - 1)); });
}

void TMLserverControl::TrebleUp()
{
    Post([this] { mlsrv_TBOaudio_TrebleChange(Audio(), static_cast<uint8_t>(mlsrv_TBOaudio_get_Treble(Audio()) + 1)); });
}

void TMLserverControl::TrebleDown()
{
    Post([this] { mlsrv_TBOaudio_TrebleChange(Audio(), static_cast<uint8_t>(mlsrv_TBOaudio_get_Treble(Audio()) - 1)); });
}

void TMLserverControl::BalanceLeft()
{
    Post([this] { mlsrv_TBOaudio_BalanceChange(Audio(), static_cast<uint8_t>(mlsrv_TBOaudio_get_Balance(Audio()) - 1)); });
}

void TMLserverControl::BalanceRight()
{
    Post([this] { mlsrv_TBOaudio_BalanceChange(Audio(), static_cast<uint8_t>(mlsrv_TBOaudio_get_Balance(Audio()) + 1)); });
}

void TMLserverControl::SetLoudness(bool on)
{
    Post([this, on] { mlsrv_TBOaudio_LoudnessChange(Audio(), on ? 1 : 0); });
}

void TMLserverControl::Mute()
{
    Post([this] {
        auto a = Audio();
        if (mlsrv_TBOaudio_get_HeadphonePlugged(a) != 0)
        {
            mlsrv_TBOaudio_SetPowerLinkPower(a, mlsrv_TBOaudio_get_PowerLinkPower(a) != 0 ? 0 : 1);
            if (mlsrv_TBOaudio_get_PowerLinkPower(a) != 0 && mlsrv_TBOaudio_get_SpeakerMute(a) != 0)
                mlsrv_TBOaudio_SetSpeakerMuteNotify(a, 0);
            return;
        }
        mlsrv_TBOaudio_SetSpeakerMuteNotify(a, mlsrv_TBOaudio_get_SpeakerMute(a) != 0 ? 0 : 1);
    });
}

void TMLserverControl::SaveDefaults()
{
    auto a = Audio();
    Post([a] { mlsrv_TBOaudio_SaveDefaults(a); });
}

mlsrv_TMLgenericDevice* TMLserverControl::ActiveDevice()
{
    auto central = mlsrv_TMLserverAdmin_get_CentralSources(admin);
    std::vector<mlsrv_TMLgenericDevice*> devices(static_cast<size_t>(mlsrv_TMLcentralSources_get_Devices(central, nullptr, 0)));
    mlsrv_TMLcentralSources_get_Devices(central, devices.data(), static_cast<int32_t>(devices.size()));
    for (auto device : devices)
        if (mlsrv_TMLgenericDevice_get_Active(device) != 0)
            return device;
    return nullptr;
}

} // namespace MLsrvControl
