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

// C++ port: mlsrv.h does not throw; it keeps the message of an exception of MLsrv for mlsrv_LastError. Check after
// every call throws it again, so that it reaches the caller or ThreadException as the C# exception does.
void Check()
{
    const auto size = mlsrv_LastError(nullptr, 0);
    if (size < 0)
        return;
    std::string text(static_cast<size_t>(size), '\0');
    mlsrv_LastError(text.data(), size);
    text.resize(static_cast<size_t>(size) - 1);
    throw std::runtime_error(text);
}

template <class T>
T Checked(T result)
{
    Check();
    return result;
}

// C++ port: in C# an exception of an event handler runs out of Poll or ProcessTimers into ProcessMessages, which
// passes it to ThreadException. A callback of mlsrv.h must not throw (see mlsrv.h), so the handler passes it on itself.
template <class F>
void Handler(TMLserverControl* self, F&& f) noexcept
{
    try
    {
        f();
    }
    catch (const std::exception& ex)
    {
        TraceWriteLine(std::string("TMLserverControl: ") + ex.what());
        if (self->ThreadException)
            self->ThreadException(ex);
    }
    catch (...)
    {
    }
}

} // namespace

// C#: new TMLserverAdmin(false, false, true, true, 500, 1, 0x29, true, false, systemConfiguration, 1, 0, false, true, settings).
TMLserverControl::TMLserverControl(mlsrv_TMLserverSettings* settings, uint8_t systemConfiguration)
    : TMLserverControl(Checked(mlsrv_TMLserverAdmin_Create(0, 0, 1, 1, 500, 1, 0x29, 1, 0, systemConfiguration, 1, 0, 0, 1, settings)))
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
    // C++ port: a destructor must not throw; mlsrvcontrol_Destroy calls Dispose first, so its exception is reported there.
    try
    {
        Dispose();
    }
    catch (...)
    {
    }
    Unwire();
    if (ownsAdmin)
        mlsrv_TMLserverAdmin_Destroy(admin);
}

void TMLserverControl::Wire()
{
    auto postOffice = Checked(mlsrv_TMLserverAdmin_get_PostOffice(admin));
    mlsrv_THWpostOffice_OnConnectedChanged(postOffice, OnConnectedChanged, this);
    Check();
    mlsrv_TMLcentralSources_OnActiveSourceChange(Checked(mlsrv_TMLserverAdmin_get_CentralSources(admin)), OnActiveSourceChange, this);
    Check();
    mlsrv_TBOaudio_OnSound(Audio(), OnSound, this);
    Check();
    mlsrv_THWpostOffice_OnWarning(postOffice, OnWarning, this);
    Check();
    mlsrv_TMLserverAdmin_OnStopped(admin, OnStopped, this);
    Check();
}

// C++ port: the callbacks point to this object, so they are removed before it goes (C#: the garbage collector keeps it).
void TMLserverControl::Unwire()
{
    auto postOffice = mlsrv_TMLserverAdmin_get_PostOffice(admin);
    mlsrv_THWpostOffice_OnConnectedChanged(postOffice, nullptr, this);
    mlsrv_TMLcentralSources_OnActiveSourceChange(mlsrv_TMLserverAdmin_get_CentralSources(admin), nullptr, this);
    mlsrv_TBOaudio_OnSound(mlsrv_TMLserverAdmin_get_BOaudio(admin), nullptr, this);
    mlsrv_THWpostOffice_OnWarning(postOffice, nullptr, this);
    mlsrv_TMLserverAdmin_OnStopped(admin, nullptr, this);
}

void TMLserverControl::OnConnectedChanged(void* context, mlsrv_Object*)
{
    auto self = static_cast<TMLserverControl*>(context);
    Handler(self, [self] {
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
    });
}

void TMLserverControl::OnActiveSourceChange(void* context, mlsrv_Object*, uint8_t source)
{
    auto self = static_cast<TMLserverControl*>(context);
    Handler(self, [self, source] {
        if (!self->SourceChanged)
            return;
        auto device = Checked(mlsrv_TMLcentralSources_FindBySource(Checked(mlsrv_TMLserverAdmin_get_CentralSources(self->admin)), source));
        self->SourceChanged(source, device != nullptr ? Checked(mlsrv_TMLgenericDevice_get_StatusPosition(device)) : 0);
    });
}

void TMLserverControl::OnSound(void* context)
{
    auto self = static_cast<TMLserverControl*>(context);
    Handler(self, [self] {
        if (self->SoundChanged)
            self->SoundChanged();
    });
}

void TMLserverControl::OnWarning(void* context, mlsrv_Object*, int32_t code, const char* text)
{
    auto self = static_cast<TMLserverControl*>(context);
    Handler(self, [self, code, text] {
        if (self->Warning)
            self->Warning(code, text != nullptr ? std::string(text) : std::string());
    });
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
    return Checked(mlsrv_TMLserverAdmin_get_BOaudio(admin));
}

bool TMLserverControl::Connected()
{
    return Checked(mlsrv_THWpostOffice_get_Connected(Checked(mlsrv_TMLserverAdmin_get_PostOffice(admin)))) != 0;
}

uint8_t TMLserverControl::ActiveSource()
{
    return Checked(mlsrv_TMLcentralSources_GetActiveSource(Checked(mlsrv_TMLserverAdmin_get_CentralSources(admin))));
}

uint8_t TMLserverControl::Position()
{
    auto device = ActiveDevice();
    return device != nullptr ? Checked(mlsrv_TMLgenericDevice_get_StatusPosition(device)) : 0;
}

int TMLserverControl::Volume() { return Checked(mlsrv_TBOaudio_get_Volume(Audio())); }
int TMLserverControl::Bass() { return Checked(mlsrv_TBOaudio_get_Bass(Audio())); }
int TMLserverControl::Treble() { return Checked(mlsrv_TBOaudio_get_Treble(Audio())); }
int TMLserverControl::Balance() { return Checked(mlsrv_TBOaudio_get_Balance(Audio())); }
bool TMLserverControl::Loudness() { return Checked(mlsrv_TBOaudio_get_Loudness(Audio())) != 0; }
bool TMLserverControl::Muted() { return Checked(mlsrv_TBOaudio_get_SpeakerMute(Audio())) != 0; }

bool TMLserverControl::LocalSelected()
{
    auto sound = Checked(mlsrv_TPCsources_get_Sound(Checked(mlsrv_TMLserverAdmin_get_PCsources(admin))));
    return Checked(mlsrv_TPCgenericDevice_get_LocallySelected(reinterpret_cast<mlsrv_TPCgenericDevice*>(sound))) != 0;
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
        Post([a] {
            mlsrv_TMLserverAdmin_Start(a);
            Check();
        });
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
    Post([a] {
        mlsrv_TMLserverAdmin_Stop(a);
        Check();
    });
    {
        std::unique_lock<std::mutex> lock(signalLock);
        signalChanged.wait_for(lock, std::chrono::milliseconds(400), [this] { return stoppedSet; });
    }
    EndThread();
    mlsrv_TMLserverAdmin_Dispose(admin);
    Check();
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
        Check();
        int64_t due = 0;
        const auto wait = static_cast<int>(Checked(mlsrv_TTimer_get_NextDue(&due)) != 0 ? std::clamp<int64_t>(due - now, 1, maxWait) : maxWait);
        auto postOffice = Checked(mlsrv_TMLserverAdmin_get_PostOffice(admin));
        if (Checked(mlsrv_THWpostOffice_get_Connected(postOffice)) != 0)
        {
            mlsrv_TUSBMLproxy_Poll(Checked(mlsrv_THWpostOffice_get_USBproxy(postOffice)), wait);
            Check();
        }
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
    auto device = Checked(mlsrv_TMLcentralSources_FindBySource(Checked(mlsrv_TMLserverAdmin_get_CentralSources(admin)), source));
    if (device == nullptr)
        return false;
    Post([device] {
        mlsrv_TMLgenericDevice_Activate(device, UserActivator);
        Check();
    });
    return true;
}

void TMLserverControl::Number(uint8_t number)
{
    Post([this, number] {
        if (auto device = ActiveDevice())
        {
            mlsrv_TMLgenericDevice_SendNumber(device, number);
            Check();
        }
    });
}

void TMLserverControl::Key(uint8_t key)
{
    Post([this, key] {
        if (auto device = ActiveDevice())
        {
            mlsrv_TMLgenericDevice_SendKey(device, key);
            Check();
        }
    });
}

void TMLserverControl::Standby()
{
    Post([this] {
        if (auto device = ActiveDevice())
        {
            mlsrv_TMLgenericDevice_HardStandby(device, 1, 1, 1);
            Check();
        }
    });
}

void TMLserverControl::AllStandby()
{
    auto standby = Checked(mlsrv_TMLsystem_get_Standby(Checked(mlsrv_TMLserverAdmin_get_MLsystem(admin))));
    Post([standby] {
        mlsrv_TStandby_AllStandby(standby);
        Check();
    });
}

void TMLserverControl::Local(bool on)
{
    Post([this, on] {
        auto sound = reinterpret_cast<mlsrv_TPCgenericDevice*>(Checked(mlsrv_TPCsources_get_Sound(Checked(mlsrv_TMLserverAdmin_get_PCsources(admin)))));
        if (on)
            mlsrv_TPCgenericDevice_ActivateLocallySelected(sound, UserActivator);
        else
            mlsrv_TPCgenericDevice_DeactivateLocallySelected(sound, 1);
        Check();
    });
}

void TMLserverControl::VolumeUp()
{
    Post([this] {
        auto a = Audio();
        const auto conf = Checked(mlsrv_TMLsystem_get_SystemConfiguration(Checked(mlsrv_TMLserverAdmin_get_MLsystem(admin))));
        if (Checked(mlsrv_TBOaudio_get_Volume(a)) == (conf == 1 || conf == 2 || conf == 3 ? 0x48 : 0x5A))
            return;
        mlsrv_TBOaudio_VolumeUp(a);
        Check();
        if (Checked(mlsrv_TBOaudio_get_SpeakerMute(a)) != 0)
        {
            mlsrv_TBOaudio_SetSpeakerMute(a, 0);
            Check();
        }
    });
}

void TMLserverControl::VolumeDown()
{
    Post([this] {
        auto a = Audio();
        mlsrv_TBOaudio_VolumeDn(a);
        Check();
        if (Checked(mlsrv_TBOaudio_get_SpeakerMute(a)) != 0)
        {
            mlsrv_TBOaudio_SetSpeakerMute(a, 0);
            Check();
        }
    });
}

void TMLserverControl::BassUp()
{
    Post([this] {
        mlsrv_TBOaudio_BassChange(Audio(), static_cast<uint8_t>(Checked(mlsrv_TBOaudio_get_Bass(Audio())) + 1));
        Check();
    });
}

void TMLserverControl::BassDown()
{
    Post([this] {
        mlsrv_TBOaudio_BassChange(Audio(), static_cast<uint8_t>(Checked(mlsrv_TBOaudio_get_Bass(Audio())) - 1));
        Check();
    });
}

void TMLserverControl::TrebleUp()
{
    Post([this] {
        mlsrv_TBOaudio_TrebleChange(Audio(), static_cast<uint8_t>(Checked(mlsrv_TBOaudio_get_Treble(Audio())) + 1));
        Check();
    });
}

void TMLserverControl::TrebleDown()
{
    Post([this] {
        mlsrv_TBOaudio_TrebleChange(Audio(), static_cast<uint8_t>(Checked(mlsrv_TBOaudio_get_Treble(Audio())) - 1));
        Check();
    });
}

void TMLserverControl::BalanceLeft()
{
    Post([this] {
        mlsrv_TBOaudio_BalanceChange(Audio(), static_cast<uint8_t>(Checked(mlsrv_TBOaudio_get_Balance(Audio())) - 1));
        Check();
    });
}

void TMLserverControl::BalanceRight()
{
    Post([this] {
        mlsrv_TBOaudio_BalanceChange(Audio(), static_cast<uint8_t>(Checked(mlsrv_TBOaudio_get_Balance(Audio())) + 1));
        Check();
    });
}

void TMLserverControl::SetLoudness(bool on)
{
    Post([this, on] {
        mlsrv_TBOaudio_LoudnessChange(Audio(), on ? 1 : 0);
        Check();
    });
}

void TMLserverControl::Mute()
{
    Post([this] {
        auto a = Audio();
        if (Checked(mlsrv_TBOaudio_get_HeadphonePlugged(a)) != 0)
        {
            mlsrv_TBOaudio_SetPowerLinkPower(a, Checked(mlsrv_TBOaudio_get_PowerLinkPower(a)) != 0 ? 0 : 1);
            Check();
            if (Checked(mlsrv_TBOaudio_get_PowerLinkPower(a)) != 0 && Checked(mlsrv_TBOaudio_get_SpeakerMute(a)) != 0)
            {
                mlsrv_TBOaudio_SetSpeakerMuteNotify(a, 0);
                Check();
            }
            return;
        }
        mlsrv_TBOaudio_SetSpeakerMuteNotify(a, Checked(mlsrv_TBOaudio_get_SpeakerMute(a)) != 0 ? 0 : 1);
        Check();
    });
}

void TMLserverControl::SaveDefaults()
{
    auto a = Audio();
    Post([a] {
        mlsrv_TBOaudio_SaveDefaults(a);
        Check();
    });
}

mlsrv_TMLgenericDevice* TMLserverControl::ActiveDevice()
{
    auto central = Checked(mlsrv_TMLserverAdmin_get_CentralSources(admin));
    std::vector<mlsrv_TMLgenericDevice*> devices(static_cast<size_t>(Checked(mlsrv_TMLcentralSources_get_Devices(central, nullptr, 0))));
    Checked(mlsrv_TMLcentralSources_get_Devices(central, devices.data(), static_cast<int32_t>(devices.size())));
    for (auto device : devices)
        if (Checked(mlsrv_TMLgenericDevice_get_Active(device)) != 0)
            return device;
    return nullptr;
}

} // namespace MLsrvControl
