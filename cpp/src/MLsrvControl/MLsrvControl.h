// C++ port of MLsrvControl.cs.
#pragma once

#include "mlsrv.h"

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <exception>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace MLsrvControl {

/// <summary>
/// High-level control of the BeoPort on top of MLsrv: every command makes the calls the BeoIpc layer of the original
/// BeoIpcML makes for the same BeoPlayer command. This class owns the box thread, which drives MLsrv as the message loop
/// of BeoIpcML does (timers, reading the box); commands are posted to it, events arrive from it. Not covered: SystemConfiguration 5 and 7 (the original sends volume and mute as IR to the master there)
/// and the ListenIn case of "MuteSpeaker".
/// C++ port: MLsrvControl uses MLsrv only through its C interface (mlsrv.h, library mlsrv), so no C++ crosses the
/// library boundary. The class is not exported; the C interface (mlsrvcontrol.h) is its public face.
/// </summary>
class TMLserverControl final
{
public:
    /// <summary>Admin with the start values of BeoIpcML (MLsrvRegistrySettingsRead defaults).</summary>
    TMLserverControl(mlsrv_TMLserverSettings* settings, uint8_t systemConfiguration = 3);

    /// <summary>
    /// Use an admin the caller created (not started yet). Starts the box thread.
    /// C++ port: the caller keeps ownership and frees it with mlsrv_TMLserverAdmin_Destroy after this object.
    /// </summary>
    explicit TMLserverControl(mlsrv_TMLserverAdmin* admin);

    /// <summary>C# Dispose. C++ port: also frees an admin this object created.</summary>
    ~TMLserverControl();

    TMLserverControl(const TMLserverControl&) = delete;
    TMLserverControl& operator=(const TMLserverControl&) = delete;

    /// <summary>The low-level server, for everything this class does not offer.</summary>
    mlsrv_TMLserverAdmin* Admin() { return admin; }

    bool Connected();

    /// <summary>Master Link source number of the running source, 0 = none.</summary>
    uint8_t ActiveSource();

    /// <summary>Position (program, track) the running source reported; 0xFF = unknown.</summary>
    uint8_t Position();

    int Volume();
    int Bass();
    int Treble();
    int Balance();
    bool Loudness();
    bool Muted();

    /// <summary>The PC plays through the local input.</summary>
    bool LocalSelected();

    // C++ port: one handler per event (set before Connect); C# allows several.
    std::function<void(bool)> ConnectedChanged;

    /// <summary>Running source changed: source number (0 = none) and its position.</summary>
    std::function<void(uint8_t, int)> SourceChanged;

    std::function<void()> SoundChanged;
    std::function<void(int, const std::string&)> Warning;

    /// <summary>Every telegram to ("TX") and from ("RX") the box.</summary>
    std::function<void(const std::string&, const std::vector<uint8_t>&)> Telegram;

    /// <summary>Exception in a command of the box thread (VCL displays it in the original).</summary>
    std::function<void(const std::exception&)> ThreadException;

    /// <summary>Put a command into the box queue; callable from any thread. For low-level calls on Admin.</summary>
    void Post(std::function<void()> command);

    /// <summary>A call must go through the box thread: the caller is a different thread.</summary>
    bool InvokeRequired() const;

    /// <summary>
    /// Start the server; true once the box is connected, false after <paramref name="timeout"/>.
    /// C++ port: synchronous (C#: async Task&lt;bool&gt;).
    /// </summary>
    bool Connect(std::chrono::milliseconds timeout);

    /// <summary>Stop the server (at most 400 ms as BeoIpcML), end the box thread and close the box.</summary>
    void Disconnect();

    /// <summary>Disconnect; without Connect only end the box thread.</summary>
    void Dispose();

    /// <summary>BeoPlayer "Open" of a source: Activate(3). False if the source does not exist with this SystemConfiguration.</summary>
    bool Play(uint8_t source);

    /// <summary>Program or track number to the running source: SendNumber.</summary>
    void Number(uint8_t number);

    /// <summary>Beo4 key to the running source: SendKey.</summary>
    void Key(uint8_t key);

    /// <summary>BeoPlayer "Close" of the running source: HardStandby(1, 1, 1).</summary>
    void Standby();

    /// <summary>BeoPlayer "AllStandby": switches off every device on the Master Link.</summary>
    void AllStandby();

    /// <summary>Local PC input on or off (PcPc): ActivateLocallySelected(3) / DeactivateLocallySelected(true).</summary>
    void Local(bool on);

    /// <summary>"VolumeUp": not above 0x48 (SystemConfiguration 1 to 3) or 0x5A; unmutes the speakers.</summary>
    void VolumeUp();

    /// <summary>"VolumeDown": unmutes the speakers.</summary>
    void VolumeDown();

    void BassUp();
    void BassDown();
    void TrebleUp();
    void TrebleDown();
    void BalanceLeft();
    void BalanceRight();

    void SetLoudness(bool on);

    /// <summary>"MuteSpeaker": with headphones plugged it switches PowerLink instead, otherwise it toggles the speaker mute.</summary>
    void Mute();

    /// <summary>Store the sound values as start values (TBOaudio.SaveDefaults; the BeoIpc layer of the original has no call for it).</summary>
    void SaveDefaults();

private:
    static constexpr uint8_t UserActivator = 3;

    void Wire();
    void Unwire();

    void EndThread();
    void Run();

    // Process commands, timers and box once; wait at most maxWait ms (Application.ProcessMessages).
    void ProcessMessages(int maxWait);

    // C++ port: BlockingCollection<Action> (Add, TryTake, IsCompleted, IsAddingCompleted, CompleteAdding).
    bool TryTake(std::function<void()>& command, int timeoutMs);
    bool IsCompleted();

    // Events of mlsrv (callbacks of mlsrv.h, context this).
    static void OnConnectedChanged(void* context, mlsrv_Object* sender);
    static void OnActiveSourceChange(void* context, mlsrv_Object* sender, uint8_t source);
    static void OnSound(void* context);
    static void OnWarning(void* context, mlsrv_Object* sender, int32_t code, const char* text);
    static void OnTelegram(void* context, const char* direction, const uint8_t* data, int32_t length);
    static void OnStopped(void* context, mlsrv_Object* sender);

    /// <summary>C#: admin.CentralSources.Devices.FirstOrDefault(d =&gt; d.Active).</summary>
    mlsrv_TMLgenericDevice* ActiveDevice();

    mlsrv_TBOaudio* Audio();

    mlsrv_TMLserverAdmin* admin;
    bool ownsAdmin;
    bool started = false;

    std::mutex commandsLock;
    std::condition_variable commandsChanged;
    std::deque<std::function<void()>> commands;
    bool addingCompleted = false;
    std::thread thread;

    // C++ port: signals of Connect (C#: SemaphoreSlim) and Disconnect (C#: ManualResetEventSlim).
    std::mutex signalLock;
    std::condition_variable signalChanged;
    bool connectedSet = false;
    bool stoppedSet = false;
};

} // namespace MLsrvControl
