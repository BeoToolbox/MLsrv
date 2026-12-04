using System.Collections.Concurrent;
using System.Diagnostics;

namespace MLsrv;

/// <summary>
/// Registry values for MLsrv (rebuild-specific; MLsrv.dll reads no Registry). At startup BeoIpcML loads all values of the
/// keys <see cref="BeoLinkPC"/> and <see cref="BeoLinkMedia"/> (HKCU); what the original writes to the Registry
/// is reported by <see cref="OnWriteInteger"/>, and BeoIpcML then writes it. As with TRegistry.ReadBool/WriteBool, values are
/// integers (Bool = 0/1).
/// </summary>
public sealed class TMLserverSettings
{
    /// <summary>HKCU key of BeoLink PC (in the original written sometimes "Beolink PC", sometimes "BeoLink PC"; the same key).</summary>
    public const string BeoLinkPC = @"SOFTWARE\Bang & Olufsen\BeoLink PC";

    /// <summary>HKCU key of the compatibility values.</summary>
    public const string BeoLinkMedia = @"Software\Bang & Olufsen\BeoLinkMedia";

    private readonly Dictionary<string, int> values = new(StringComparer.OrdinalIgnoreCase);

    /// <summary>Value written (key, name, value).</summary>
    public event Action<string, string, int>? OnWriteInteger;

    private static string Id(string key, string name) => key.TrimStart('\\') + "\\" + name;

    /// <summary>Take over a value from the Registry at startup (without event).</summary>
    public void Load(string key, string name, int value)
    {
        lock (values)
            values[Id(key, name)] = value;
    }

    /// <summary>TRegistry.ValueExists.</summary>
    public bool ValueExists(string key, string name)
    {
        lock (values)
            return values.ContainsKey(Id(key, name));
    }

    /// <summary>TRegistry.ReadInteger; as in the original, a missing value raises an exception.</summary>
    public int ReadInteger(string key, string name)
    {
        lock (values)
            return values.TryGetValue(Id(key, name), out var value) ? value : throw new InvalidOperationException($"Invalid data type for '{name}'");
    }

    /// <summary>TRegistry.WriteInteger.</summary>
    public void WriteInteger(string key, string name, int value)
    {
        Load(key, name, value);
        OnWriteInteger?.Invoke(key, name, value);
    }

    private readonly Dictionary<string, byte[]> binaries = new(StringComparer.OrdinalIgnoreCase);

    /// <summary>Binary value written (key, name, value).</summary>
    public event Action<string, string, byte[]>? OnWriteBinary;

    /// <summary>Take over a binary value from the Registry at startup (without event).</summary>
    public void Load(string key, string name, byte[] value)
    {
        lock (binaries)
            binaries[Id(key, name)] = (byte[])value.Clone();
    }

    /// <summary>TRegistry.ReadBinaryData; null if the value is missing.</summary>
    public byte[]? ReadBinary(string key, string name)
    {
        lock (binaries)
            return binaries.TryGetValue(Id(key, name), out var value) ? (byte[])value.Clone() : null;
    }

    /// <summary>TRegistry.WriteBinaryData.</summary>
    public void WriteBinary(string key, string name, byte[] value)
    {
        Load(key, name, value);
        OnWriteBinary?.Invoke(key, name, (byte[])value.Clone());
    }

    /// <summary>
    /// 0x41c7db4 (unit not determined, name not confirmed in the original): read integer; if the value is missing, write and return the default.
    /// </summary>
    public int RegReadInt(string key, string name, int defaultValue)
    {
        if (ValueExists(key, name))
            return ReadInteger(key, name);
        WriteInteger(key, name, defaultValue);
        return defaultValue;
    }

    /// <summary>
    /// 0x421077c (name not confirmed in the original): read value; if missing, with <paramref name="writeDefault"/> write the default (the current
    /// value of the target). Result is the value or the default.
    /// </summary>
    public int ReadTimeout(string name, int current, bool writeDefault)
    {
        if (ValueExists(BeoLinkPC, name))
            return ReadInteger(BeoLinkPC, name);
        if (writeDefault)
            WriteInteger(BeoLinkPC, name, current);
        return current;
    }
}

/// <summary>
/// Original: unit MLsrvAdm, class TMLserverAdmin (method table 0x420f288, parent TMLServerBaseComponentWithState,
/// size 0xE0) – owns post office, state stack, MLsystem, ML sources, PC sources, sound and PL messages,
/// wires their events, distributes IR and ML telegrams, switches the box audio (audio switch) and starts/stops via
/// PostOffice.Initialised (state +0x68).
/// Rebuild (approved deviation): everything runs in the box thread (<see cref="StartThread"/>); commands from other
/// threads come via <see cref="Post"/>. The timers (TTimer) also expire there and the box is read there.
/// </summary>
public sealed class TMLserverAdmin : TMLServerBaseComponentWithState, IDisposable
{
    /// <summary>Values of state +0x68. Names not confirmed in the original.</summary>
    public const byte cAdminStarting = 0, cAdminRunning = 1, cAdminStopping = 2, cAdminStopped = 3;

    private readonly BlockingCollection<Action> commands = new();
    private readonly TMLserverSettings registry;
    private Thread? thread;

    private readonly TTimer delayUnitialiseTimer;   // +0x5c
    private readonly TTimer stateTimer;             // +0x60
    private readonly TTimer keyReleaseTimer;        // +0x64
    private readonly List<object> activeSenders = []; // +0x70 "FlsSourceActivationSequence"
    private bool deselectingPc;                      // +0x74

    /// <summary>
    /// VMT +0x68, 0x420fa54 ("TMLserverAdmin.CreateInit finished!!"). Parameters as in the original (call 0x4214c60;
    /// values from MLsrvRegistrySettingsRead), plus the Registry values (<paramref name="registry"/>).
    /// </summary>
    public TMLserverAdmin(bool debug, bool debugAll, bool useUsb, bool useGrayBox, ushort delayInitialise, byte konst1,
        byte lastLegalAdr, bool localTVavailable, bool forceType2connections, byte systemConfiguration, byte internetSwitch,
        byte optionsProgramming, bool disablePCNavigator, bool fKeyBox, TMLserverSettings registry)
    {
        this.registry = registry;
        Name = "MLserverAdmin_";
        SetDebug(debug);
        SetDebugDetail(debugAll);
        RunState = cAdminStopped;

        PostOffice = new THWpostOffice(DebugEnabled, DebugDetail, useUsb, useGrayBox, delayInitialise, konst1, lastLegalAdr, systemConfiguration);
        PostOffice.OnDebug += ForwardDebug;                                 // 0x42103f0
        PostOffice.OptionsProgramming = optionsProgramming;

        StateStack = new TMLserverStateStack(PostOffice);
        StateStack.OnTimeout += _ => ResetState();                         // 0x42110f8
        StateStack.Enabled = true;
        StateStack.Register(this);

        MLsystem = new TMLsystem(DebugEnabled, PostOffice, StateStack, systemConfiguration, disablePCNavigator, fKeyBox, internetSwitch)
        {
            LocalTVavailable = localTVavailable,
            ForceType2connections = forceType2connections,
        };
        MLsystem.OnCrashDump += _ => OnCrashDump?.Invoke(this);             // 0x4211e48
        MLsystem.Standby.OnStateChange += StateChanged;                     // 0x4212424
        MLsystem.Standby.OnResult += ConnectionChanged;                     // 0x421242c

        BOaudio = new TBOaudio(MLsystem, registry);
        BOaudio.OnHeadphoneSwitch += () => OnHeadphoneSwitch?.Invoke(this); // 0x42123b8
        BOaudio.SetVersion(systemConfiguration is >= 4 and <= 8);

        // Original only for SystemConfiguration 1–8; TMLsystem already rejects other values.
        {
            DebugOut("Remedy 79568");
            CentralSources = new TMLcentralSources(internetSwitch, MLsystem);
            StateStack.Register(CentralSources);
            CentralSources.OnStateChange += StateChanged;                                   // +0x38 → 0x4212414
            CentralSources.OnActiveChange += SenderActiveChange;                            // +0x50 → 0x4211e68
            CentralSources.OnMuteByMaster += MuteByMasterChanged;                           // +0x68 → 0x42125b0
            CentralSources.OnReplaced += (_, value) => ReplacedByMaster = value;            // +0x70 → 0x42125d0
            if (systemConfiguration is not (4 or 6 or 7 or 8))
                CentralSources.OnStandby += DoOnStandby;                                    // +0x78 → 0x42125d4 (otherwise TPLmsgCtr)
            CentralSources.OnHardStandbyFail += _ => DeactivateAllLocallySelected();        // +0x88 → 0x42125f4
            CentralSources.OnConnectionChange += _ => UpdateAudio();                        // +0x90 → 0x421263c
            CentralSources.OnSelectRejected += (_, source) => ReactivateSource(source);     // +0x98 → 0x4212644
        }
        DebugOut("KLU D");
        // TPCsources.Create(Debug +0x24, MLsystem, LocalTVavailable, InternetSwitch); registered with the stack.
        PCsources = new TPCsources(DebugEnabled, MLsystem, localTVavailable, internetSwitch != 0, registry);
        StateStack.Register(PCsources);
        PCsources.OnStateChange += StateChanged;                                            // +0x38 → 0x421241c
        PCsources.OnDeviceChange += PcSenderChange;                                         // +0x50 → 0x42120ac
        PCsources.OnSelect += MuteByMasterChanged;                                          // +0x58 → 0x42125b0
        if (systemConfiguration is not (4 or 6 or 7 or 8))
            PCsources.OnDeactivatedByStandby += DoOnStandby;                                // +0x60 → 0x42125d4 (otherwise TPLmsgCtr)
        PCsources.OnKeyDenied += DeactivateOtherLocallySelected;                           // +0x78 → 0x42126a4
        DebugOut("KLU E");
        if (systemConfiguration is 4 or 6 or 7 or 8)
        {
            PLmsgCtr = new TPLmsgCtr(this, BOaudio, PCsources, CentralSources, registry);
            DebugOut("Do not send PL-data for BeoPort");
        }

        // N.MUSIC/N.RADIO: source number and Beo4 key from the Registry (missing → write default).
        var nMusic = (byte)registry.RegReadInt(TMLserverSettings.BeoLinkPC, "NMusicDefaultAddress", (byte)MlSource.NMusic);
        CentralSources.Nmusic.Source = (MlSource)nMusic;
        PCsources.Music.Source = nMusic;
        var nMusicLs = (byte)registry.RegReadInt(TMLserverSettings.BeoLinkPC, "NMusicDefaultLSAddress", (byte)Beo4Key.NMusic);
        CentralSources.Nmusic.Beo4Key = nMusicLs;
        PCsources.Music.LinkKey = nMusicLs;
        var nRadio = (byte)registry.RegReadInt(TMLserverSettings.BeoLinkPC, "NRadioDefaultAddress", (byte)MlSource.NRadio);
        CentralSources.Nradio.Source = (MlSource)nRadio;
        PCsources.Radio.Source = nRadio;
        var nRadioLs = (byte)registry.RegReadInt(TMLserverSettings.BeoLinkPC, "NRadioDefaultLSAddress", (byte)Beo4Key.NRadio);
        CentralSources.Nradio.Beo4Key = nRadioLs;
        PCsources.Radio.LinkKey = nRadioLs;

        PostOffice.OnConnectedChanged += _ => prPstOffConnectedChanged();       // +0x48 → 0x4211ad0
        PostOffice.OnInitChanged += _ => prPstOffInitChanged();                 // +0x28 → 0x4211c18
        PostOffice.OnMLstateChange += _ => { };                                 // +0x30 → 0x4211e44 (empty)
        PostOffice.OnReceiveTGML += (sender, data) => ReceiveTGML(sender, data, false); // +0x58 → 0x4211690
        PostOffice.OnReceiveTGIR += ReceiveTGIR;                                // +0x60 → 0x42116c0
        PostOffice.OnSound += BOaudio.SoundTelegram;                            // +0x68 → TBOaudio VMT +0x3c
        PostOffice.OnKey += MLsystem.FunctionKey.KeyResponse;                   // +0x70 → 0x41d3660

        delayUnitialiseTimer = new TTimer { Interval = 100, Enabled = false, OnTimer = tmrDelayUnitialiseTimer };
        stateTimer = new TTimer { Interval = 14000, Enabled = false, OnTimer = OnStateTimer };
        LoadTimeouts(true);
        // +0x6c AllocateHWnd(0x4210448): see WndProc.
        LoadCompatibility();
        keyReleaseTimer = new TTimer { Interval = 200, Enabled = false, OnTimer = OnKeyReleaseTimer };
        CompatibilityActiveSource = 0;
        AvMode = false;
        DebugOut("TMLserverAdmin.CreateInit finished!!");
    }

    // ---- Sub-objects (names not confirmed in the original) ----

    /// <summary>State stack (field +0x40).</summary>
    public TMLserverStateStack StateStack { get; }

    /// <summary>Post office (field +0x44).</summary>
    public THWpostOffice PostOffice { get; }

    /// <summary>Field +0x48.</summary>
    public TMLsystem MLsystem { get; }

    /// <summary>Field +0x4c (in the original only for SystemConfiguration 1–8, i.e. always).</summary>
    public TMLcentralSources CentralSources { get; }

    /// <summary>The PC devices (field +0x50).</summary>
    public TPCsources PCsources { get; }

    /// <summary>Field +0x54.</summary>
    public TBOaudio BOaudio { get; }

    /// <summary>Field +0x58, only for SystemConfiguration 4, 6, 7, 8.</summary>
    public TPLmsgCtr? PLmsgCtr { get; }

    // ---- Fields ----

    /// <summary>State (field +0x68): 0 starting, 1 running, 2 stopping, 3 stopped.</summary>
    public byte RunState { get; private set; }

    /// <summary>Muted by the master (field +0x69).</summary>
    public bool MutedByMaster { get; private set; }

    /// <summary>Field +0x6a from TMLcentralSources +0x70 (meaning not confirmed; only set).</summary>
    public bool ReplacedByMaster { get; private set; }

    /// <summary>Active senders in order of activation (field +0x70, "FlsSourceActivationSequence").</summary>
    public IReadOnlyList<object> FlsSourceActivationSequence => activeSenders;

    /// <summary>PlayTimer active (field +0x75; TSystem sets it).</summary>
    public bool PlayTimer { get; set; }

    /// <summary>Registry "CompatabilityEnabled" (field +0x78).</summary>
    public int CompatabilityEnabled { get; private set; }

    /// <summary>Registry "CompatabilityAssociation" (field +0x7c).</summary>
    public int CompatabilityAssociation { get; private set; }

    /// <summary>Registry "BeoLinkMediaEnabled" (field +0x80).</summary>
    public int BeoLinkMediaEnabled { get; private set; }

    /// <summary>Active source in compatibility mode (field +0x84, "IR ActiveSource=").</summary>
    public int CompatibilityActiveSource { get; private set; }

    /// <summary>Registry "VideoMasterOption" (field +0x88).</summary>
    public int VideoMasterOption { get; private set; }

    /// <summary>AV mode detected (field +0x8c).</summary>
    public bool AvMode { get; private set; }

    // ---- Events (names not confirmed in the original) ----

    /// <summary>Started (event +0x90; main form 0x42160f0 prAdminStarted).</summary>
    public event Action<object>? OnStarted;

    /// <summary>Stopped (event +0x98; main form 0x42161fc prAdminStopped).</summary>
    public event Action<object>? OnStopped;

    /// <summary>Before IR processing (event +0xa0, sender).</summary>
    public event Action<object>? OnBeforeIR;

    /// <summary>Before ML processing (event +0xa8, sender).</summary>
    public event Action<object>? OnBeforeML;

    /// <summary>IR hook (event +0xb0: sender, hex text; result true = handled).</summary>
    public Func<object, string, bool>? IRHook { get; set; }

    /// <summary>ML hook (event +0xb8: sender, hex text; result true = handled).</summary>
    public Func<object, string, bool>? MLHook { get; set; }

    /// <summary>Forwarding of MLsystem event +0x28 CrashDump (event +0xc0).</summary>
    public event Action<object>? OnCrashDump;

    /// <summary>Forwarding of headphone jack (event +0xc8).</summary>
    public event Action<object>? OnHeadphoneSwitch;

    /// <summary>Forwarding of state change (event +0xd0, sender = triggering object).</summary>
    public event Action<object>? OnSubStateChange;

    /// <summary>Forwarding of TMLcentralSources +0x78 (Standby) (event +0xd8).</summary>
    public event Action<object>? OnStandby;

    /// <summary>Exception in a command of the box thread. Rebuild-specific (VCL displays it in the original).</summary>
    public event Action<Exception>? OnThreadException;

    // ---- Debug ----

    /// <summary>VMT +0x30, 0x4210398: also post office, TPCsources and TMLcentralSources.</summary>
    public override void SetDebug(bool value)
    {
        base.SetDebug(value);
        PostOffice?.SetDebug(DebugEnabled);
        PCsources?.SetDebug(DebugEnabled);
        CentralSources?.SetDebug(DebugEnabled);
    }

    /// <summary>VMT +0x34, 0x42103d0: also post office.</summary>
    public override void SetDebugDetail(bool value)
    {
        base.SetDebugDetail(value);
        PostOffice?.SetDebugAll(value);
    }

    private void DebugAll(string text)
    {
        if (DebugDetail)
            DebugOut(text);
    }

    // ---- Box thread (rebuild-specific) ----

    /// <summary>Start the box thread. Rebuild-specific.</summary>
    public void StartThread()
    {
        thread = new Thread(Run) { IsBackground = true, Name = "MLserverAdmin" };
        thread.Start();
    }

    /// <summary>Put a command into the box queue; callable from any thread. Rebuild-specific.</summary>
    public void Post(Action command) => commands.Add(command);

    /// <summary>
    /// A call must go through the box thread: the thread is already running and the caller is a different one.
    /// Before StartThread there is only one thread (as in the original). Rebuild-specific.
    /// </summary>
    public bool InvokeRequired => thread is not null && Thread.CurrentThread != thread;

    /// <summary>End the thread, then like destructor 0x421029c free the post office (close the box).</summary>
    public void Dispose()
    {
        commands.CompleteAdding();
        thread?.Join();
        PostOffice.Destroy();
    }

    private void Run()
    {
        while (!commands.IsCompleted)
            ProcessMessages(50);
    }

    // Process commands, timers and box once; wait at most maxWait ms (Application.ProcessMessages).
    private void ProcessMessages(int maxWait)
    {
        try
        {
            while (commands.TryTake(out var command))
                command();
            var now = Environment.TickCount64;
            TTimer.ProcessTimers(now);
            var wait = (int)(TTimer.NextDue is { } due ? Math.Clamp(due - now, 1, maxWait) : maxWait);
            if (PostOffice.Connected)
                PostOffice.USBproxy.Poll(wait);
            else if (commands.TryTake(out var next, wait))
                next();
        }
        catch (InvalidOperationException) when (commands.IsCompleted)
        {
        }
        catch (Exception ex)
        {
            Trace.WriteLine("TMLserverAdmin: " + ex);
            OnThreadException?.Invoke(ex);
        }
    }

    // ---- Start/Stop ----

    /// <summary>
    /// VMT +0x6c, 0x421290c ("Start BEGIN/END"): stopped → initialize post office (then OnStarted via
    /// prPstOffInitChanged) or already initialized → running, OnStarted. While stopping, exception.
    /// </summary>
    public void Start()
    {
        DebugAll("Start BEGIN");
        switch (RunState)
        {
            case cAdminStopping:
                throw new InvalidOperationException("MLserverAdmin.Start: Can not Start while Stopping");
            case cAdminStopped:
                if (!PostOffice.Initialised)
                {
                    RunState = cAdminStarting;
                    DebugAll("Start: Setting PostOffice.Initialised");
                    try
                    {
                        PostOffice.SetInitialised(true);
                    }
                    catch
                    {
                        RunState = cAdminStopped;
                        throw;
                    }
                }
                else
                {
                    RunState = cAdminRunning;
                    OnStarted?.Invoke(this);
                }
                break;
        }
        DebugAll("Start END");
    }

    /// <summary>
    /// VMT +0x70, 0x4212a9c ("Stop BEGIN/END"): running → write back LastLegalAdr, reset devices, request 9
    /// (ShutDown) to the stack; shutdown chain via <see cref="ActivateParentState"/> → DelayUnitialise → post office.
    /// </summary>
    public void Stop()
    {
        DebugAll("Stop BEGIN");
        switch (RunState)
        {
            case cAdminStarting:
                if (PostOffice.Initialised)
                {
                    RunState = cAdminStopping;
                    DebugAll("Stop: Reseting PostOffice.Initialised");
                    try
                    {
                        PostOffice.SetInitialised(false);
                    }
                    catch
                    {
                    }
                }
                else
                {
                    DebugAll("Stop: Generating Stopped Event(1)");
                    RunState = cAdminStopped;
                    OnStopped?.Invoke(this);
                }
                break;
            case cAdminRunning:
                if (PostOffice.Initialised && PostOffice.GetNodeAddress() != 0)
                    registry.WriteInteger(TMLserverSettings.BeoLinkPC, "LastLegalAdr", PostOffice.GetNodeAddress());
                try
                {
                    RunState = cAdminStopping;
                    CentralSources.BoxReset();
                    PCsources.AllStandby();
                    DebugAll("Stop: Pushing Shutdown element onto state stack");
                    MLsystem.StateStack.Push(new TStateRecord(this, cStateShutDown));
                }
                catch
                {
                    RunState = cAdminRunning;
                    throw;
                }
                break;
            case cAdminStopped:
                DebugAll("Stop: Generating Stopped Event(2)");
                OnStopped?.Invoke(this);
                break;
        }
        DebugAll("Stop END");
    }

    /// <summary>VMT +0x64, 0x421106c ("ActivateParentState"): request 9 → devices back, audio off, STP/Device, stack off, DelayUnitialise.</summary>
    public override void ActivateParentState(TStateRecord record)
    {
        if (record.Component != this || record.State != cStateShutDown)
            return;
        ResetState();
        BOaudio.Uninitialize();
        PostOffice.LogOffFromHardware();
        StateStack.Enabled = false;
        DebugOut("ActivateParentState: Starting tmrDelayUnitialiseTimer");
        delayUnitialiseTimer.Enabled = true;
    }

    // 0x4212714 "tmrDelayUnitialiseTimer".
    private void tmrDelayUnitialiseTimer()
    {
        DebugAll("tmrDelayUnitialiseTimer BEGIN");
        delayUnitialiseTimer.Enabled = false;
        if (PostOffice.Initialised)
        {
            DebugAll("tmrDelayUnitialiseTimer: Reseting PostOffice.Initialised");
            try
            {
                PostOffice.SetInitialised(false);
            }
            catch
            {
            }
        }
        else
        {
            DebugAll("tmrDelayUnitialiseTimer: Generating Stopped Event");
            RunState = cAdminStopped;
            OnStopped?.Invoke(this);
        }
        DebugAll("tmrDelayUnitialiseTimer END");
    }

    // 0x42128bc: watchdog of the state machine.
    private void OnStateTimer()
    {
        stateTimer.Enabled = false;
        MLsystem.Warning(this, 0x32, "State Machine has Timed-out");
        ResetState();
    }

    /// <summary>0x4212e74/0x4212e7c: DelayUnitialise in ms.</summary>
    public int DelayUnitialise { get => delayUnitialiseTimer.Interval; set => delayUnitialiseTimer.Interval = value; }

    /// <summary>0x4212e88/0x4212e90: watchdog time of the state machine in ms (Registry "TimeoutState").</summary>
    public int TimeoutState { get => stateTimer.Interval; set => stateTimer.Interval = value; }

    // 0x4211ad0 "prPstOffConnectedChanged".
    private void prPstOffConnectedChanged()
    {
        DebugAll("prPstOffConnectedChanged BEGIN");
        if (!PostOffice.Connected)
        {
            DebugAll("prPstOffConnectedChanged: Disconnected");
            if (RunState == cAdminRunning)
                ResetState();
            else if (RunState == cAdminStopping)
            {
                RunState = cAdminStopped;
                DebugAll("prPstOffConnectedChanged: Generating Stopped Event");
                OnStopped?.Invoke(this);
            }
        }
        DebugAll("prPstOffConnectedChanged END");
    }

    // 0x4211c18 "prPstOffInitChanged".
    private void prPstOffInitChanged()
    {
        DebugAll("prPstOffInitChanged BEGIN");
        if (MLsystem.SystemConfiguration is 1 or 4 or 5 or 6 or 7)
            MLsystem.AutoClock?.SetEnabled(PostOffice.Initialised);
        if (PostOffice.Initialised)
        {
            if (RunState == cAdminRunning)
            {
                DebugAll("prPstOffInitChanged: USB Hardware issued device reset?");
                CentralSources.BoxReset();
                PCsources.AllStandby();
            }
            if (PostOffice.UseUSB)
                BOaudio.Initialize();
            if (RunState == cAdminStarting)
            {
                RunState = cAdminRunning;
                OnStarted?.Invoke(this);
            }
            registry.WriteInteger(TMLserverSettings.BeoLinkPC, "BLHWVersion", PostOffice.USBproxy.BLHWVersion);
            registry.WriteInteger(TMLserverSettings.BeoLinkPC, "FirmSWver", PostOffice.USBproxy.FirmSWver);
        }
        else if (RunState == cAdminRunning)
        {
            DebugAll("prPstOffInitChanged: Surprise-removal?");
            ResetState();
            CentralSources.BoxReset();
            PCsources.AllStandby();
        }
        DebugAll("prPstOffInitChanged END");
    }

    // ---- State ----

    /// <summary>
    /// VMT +0x5c, 0x4210f5c (name not confirmed in the original; stack watchdog 0x42110f8, watchdog +0x60): clear stack, reset busy
    /// object, all local key holders return the key.
    /// </summary>
    public override void ResetState()
    {
        StateStack.Clear();
        GetBusyObject()?.ResetState();
        while (MLsystem.FunctionKey.LocalKeyOwner is { } owner)
            MLsystem.FunctionKey.ReleaseKey(owner);
    }

    /// <summary>VMT +0x60, 0x4210f94 (name not confirmed in the original): PC sources, ML sources or Standby busy.</summary>
    public override bool IsBusy() => PCsources.IsBusy() || CentralSources.IsBusy() || MLsystem.Standby.IsBusy();

    /// <summary>0x4210fd0 (name not confirmed in the original): busy PC distributor, otherwise ML device, otherwise Standby.</summary>
    public TMLServerBaseComponentWithState? GetBusyObject() =>
        PCsources.BusyHandler() ?? (TMLServerBaseComponentWithState?)CentralSources.GetBusyDevice()
        ?? (MLsystem.Standby.IsBusy() ? MLsystem.Standby : null);

    /// <summary>0x4211010 (name not confirmed in the original): state of the busy object, otherwise 0 (TPLmsgCtr).</summary>
    public byte GetBusyState()
    {
        if (PCsources.IsBusy())
            return PCsources.BusyState();
        if (CentralSources is { } central && central.IsBusy())
            return central.GetBusyState();
        if (MLsystem.Standby.IsBusy())
            return MLsystem.Standby.State;
        return 0;
    }

    // 0x42123d8 (via 0x4212414, 0x421241c, 0x4212424): restart watchdog, on while busy; event +0xd0.
    private void StateChanged(object sender)
    {
        stateTimer.Enabled = false;
        stateTimer.Enabled = IsBusy();
        OnSubStateChange?.Invoke(sender);
    }

    // ---- Registry ----

    /// <summary>
    /// VMT +0x78, 0x42107d0 (name not confirmed in the original): time values from the Registry; create missing ones with the current value if
    /// <paramref name="writeDefaults"/>.
    /// </summary>
    public void LoadTimeouts(bool writeDefaults)
    {
        int Read(string name, int current) => registry.ReadTimeout(name, current, writeDefaults);

        DelayUnitialise = Read("DelayUnitialise", DelayUnitialise);
        TimeoutState = Read("TimeoutState", TimeoutState);
        StateStack.Timeout = Read("TimeoutProgressStack", StateStack.Timeout);
        if (PostOffice.UseUSB)
        {
            var proxy = PostOffice.USBproxy;
            proxy.InitialiseTimeout = Read("TimeoutInitialiseUSB", proxy.InitialiseTimeout);
            proxy.TxBufFreeTimeout = Read("TimeoutBLactiveTxBufFreeUSB", proxy.TxBufFreeTimeout);
            proxy.TGinterByteTimeout = (ushort)Read("TimeoutTGinterByteUSB", proxy.TGinterByteTimeout);
            proxy.FlashResultTimeout = (ushort)Read("TimeoutFlashResult", proxy.FlashResultTimeout);
            proxy.InfUnsuspendDelay = Read("DelayInfUnsuspend", proxy.InfUnsuspendDelay);
        }
        BOaudio.AdjustTimeout = Read("TimeoutSoundAdjustOpenedAudio", BOaudio.AdjustTimeout);
        BOaudio.DisplayTimeout = Read("DelayDisplayBlankAudio", BOaudio.DisplayTimeout);
        MLsystem.FunctionKey.Timeout = Read("TimeoutResponseKey", MLsystem.FunctionKey.Timeout);
        if (MLsystem.MasterExist.QueryAM is { } queryAM)
            queryAM.Timeout = Read("TimeoutResponseMEQ", queryAM.Timeout);
        if (MLsystem.MasterExist.QueryVM is { } queryVM)
            queryVM.Timeout = Read("TimeoutResponseMEQ", queryVM.Timeout);
        if (MLsystem.AudioLinkLog.Query is { } logQuery)
            logQuery.Timeout = Read("TimeoutResponseLogQuery", logQuery.Timeout);
        foreach (var master in (TPCMLmaster?[])[PCsources.AudioMaster, PCsources.VideoMaster])
        {
            if (master is null)
                continue;
            master.TimeoutUpdSrcUsers = Read("TimeoutUpdSrcUsersMaster", master.TimeoutUpdSrcUsers);
            master.TimeoutDisconListeners = Read("TimeoutDisconListenersMaster", master.TimeoutDisconListeners);
        }
        if (CentralSources is { } central)
        {
            foreach (var device in central.Devices)
                device.Timeout = Read("TimeoutLCSmlDev", device.Timeout);
            central.ListenIn.ActiveSourceTimeout = Read("TimeoutActiveSourceLogQuery", central.ListenIn.ActiveSourceTimeout);
        }
    }

    /// <summary>
    /// 0x4213c80 (name not confirmed in the original): compatibility values (missing → write default). Also TSystem
    /// OnScreenConfigUpdated 0x4207cf4 (interface group system).
    /// </summary>
    public void LoadCompatibility()
    {
        CompatabilityEnabled = registry.RegReadInt(TMLserverSettings.BeoLinkMedia, "CompatabilityEnabled", 0);
        CompatabilityAssociation = registry.RegReadInt(TMLserverSettings.BeoLinkMedia, "CompatabilityAssociation", 0x16);
        BeoLinkMediaEnabled = registry.RegReadInt(TMLserverSettings.BeoLinkMedia, "BeoLinkMediaEnabled", 0);
        VideoMasterOption = registry.RegReadInt(TMLserverSettings.BeoLinkMedia, "VideoMasterOption", 0);
    }

    /// <summary>0x4213bf8 (name not confirmed in the original): compatibility mode only with BeoLinkMediaEnabled = 1, otherwise 0.</summary>
    public void SetCompatabilityEnabled(int value)
    {
        if (BeoLinkMediaEnabled == 1)
        {
            registry.WriteInteger(TMLserverSettings.BeoLinkMedia, "CompatabilityEnabled", value);
            CompatabilityEnabled = value;
        }
        else
        {
            registry.WriteInteger(TMLserverSettings.BeoLinkMedia, "CompatabilityEnabled", 0);
            CompatabilityEnabled = 0;
        }
    }

    // ---- Window messages ----

    /// <summary>
    /// 0x4210448 (WndProc of window +0x6c): WM_QUERYENDSESSION (0x11) switches off the ML sources and waits 1 s;
    /// WM_POWERBROADCAST (0x218) refuses Suspend/Standby while something is running. Result null = DefWindowProc.
    /// Rebuild: MLsrv has no window; the caller passes the messages in on the box thread.
    /// </summary>
    public nint? WndProc(uint message, nint wParam)
    {
        switch (message)
        {
            case 0x11:
                DebugOut("WM_QUERYENDSESSION");
                CentralSources.AllHardStandby();
                var end = Environment.TickCount64 + 1000;
                while (Environment.TickCount64 < end)
                    ProcessMessages((int)Math.Max(1, end - Environment.TickCount64));
                return 1;
            case 0x218:
                DebugOut("WM_POWERBROADCAST");
                switch (wParam)
                {
                    case 0 or 1:
                        var source = PCsources.SourceOfLocallySelected();
                        if (PCsources.AnyDistributing || (source != 0 && source != (byte)MlSource.VPc1) || CentralSources.GetActiveSource() != 0)
                        {
                            DebugOut("DENY SUSPEND/STANDBY");
                            return 0x424D5144;
                        }
                        if (source == (byte)MlSource.VPc1)
                        {
                            DebugOut("Deactivate PcPC");
                            PCsources.Sound.DeactivateLocallySelected(true);
                        }
                        DebugOut("ALLOW SUSPEND/STANDBY");
                        return 1;
                    case 2 or 3 or 4 or 5 or 6 or 7 or 8:
                        return 0;
                }
                return null;
        }
        return null;
    }

    // ---- ML reception ----

    /// <summary>VMT +0x80, 0x4210e5c ("PokeReceiveTGML"): ML telegram as hex text, as if it had been received.</summary>
    public void PokeReceiveTGML(string text)
    {
        if (HexTextToBytes(text, 0x12C) is not { } data)
            throw new FormatException("MLserverAdmin.PokeReceiveTGML: Syntax Error");
        ReceiveTGML(this, data, true);
    }

    // 0x4211568 (name not confirmed in the original): ML hook (only from the post office), event +0xa8, then the core.
    private void ReceiveTGML(object sender, byte[] data, bool poked)
    {
        var handled = false;
        if (!poked && MLHook is { } hook)
            handled = hook(this, HexText(data));
        if (handled)
            return;
        OnBeforeML?.Invoke(sender);
        ReceiveTGMLcore(data);
    }

    // 0x42111c8 (name not confirmed in the original): PlayTimer commands (payload 0x3C), then to MLsystem, ML sources, PC sources, sound.
    private void ReceiveTGMLcore(byte[] d)
    {
        var n = d.Length;
        if (PlayTimer && n >= 10 && MLsystem.AcceptAddr(d[0], true, false) && d[3] == (byte)MlTelegramType.CommandA && d[6] == 0 && d[7] == (byte)MlPayload.PlayTimer)
        {
            switch (d[9])
            {
                case 2:
                    if (d[8] < 4)
                        break;
                    TimerPlay(d);
                    break;
                case 8:
                    CentralSources.ResetAll();
                    foreach (var pc in PCsources.Devices.ToArray())
                        pc.DeactivateLocallySelected(true);
                    break;
                case 0x0F:
                    AnswerProgramStatus(d[1]);
                    break;
            }
        }
        MLsystem.TGprocess(d);
        CentralSources.TGprocess(d);
        PCsources.TGprocess(d);
        BOaudio.TGprocess(d);
    }

    // Branch d9 = 2 of 0x42111c8: start device d13 (d12 = 1, program d14) or stop it (d12 = 2).
    private void TimerPlay(byte[] d)
    {
        var source = At(d, 13);
        var pc = PCsources.FindBySource(source);
        var ml = pc is null ? CentralSources.FindBySource(source) : null;
        if (pc is null && ml is null)
        {
            MLsystem.Warning(this, 0x34, "Unknown Device 0x" + source.ToString("X2") + "to Timer_Play: Prog_Stop/Start");
            return;
        }
        Trace.WriteLine("Great! Device was found");
        switch (At(d, 12))
        {
            case 1:
                var number = (byte)(d[8] >= 5 && At(d, 14) is > 0 and < 0xFF ? At(d, 14) : 0);
                if (ml is not null)
                {
                    if (ml.FriendlyName == "DVD" && number > 0)
                        number = 1;
                    ml.LastDigit = number;
                    ml.Activate(2);
                    if (ml.AcceptsNumber && number > 0)
                        ml.SendNumber(number);
                }
                else
                {
                    // Program number into device field +0x4a, select; with position takeover (+0x42) also the position.
                    pc!.PositionStore = number;
                    pc.ActivateLocallySelected(2);
                    if (pc.PositionFromConnect && number > 0)
                        pc.SetPosition(number);
                }
                break;
            case 2:
                if (ml is not null)
                    ml.HardStandby(1, 1, 1);
                else
                    pc!.DeactivateLocallySelected(true);
                break;
        }
    }

    /// <summary>
    /// 0x4211100 (name not confirmed in the original): answer program status <c>Z S 01 14 00 00 00 3C 01 0F S</c>; sender
    /// 0xC1 for SystemConfiguration 1, 4, 5, 6, 8, 0xC0 for 2, otherwise the own node.
    /// </summary>
    public void AnswerProgramStatus(byte destination)
    {
        var sender = MLsystem.SystemConfiguration switch
        {
            1 or 4 or 5 or 6 or 8 => (byte)MlNode.Am,
            2 => (byte)MlNode.Vm,
            _ => MLsystem.Node,
        };
        MLsystem.SendMl(ProgramStatusTelegram(destination, sender));
    }

    /// <summary>Telegram of <see cref="AnswerProgramStatus"/>. Name not confirmed in the original.</summary>
    public static byte[] ProgramStatusTelegram(byte destination, byte sender) =>
        MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, (byte)MlPayload.PlayTimer, 0x01, 0x0F, sender]);

    // ---- IR reception ----

    /// <summary>VMT +0x7c, 0x4210d74 ("PokeReceiveTGIR"): IR code as hex text (exactly 4 bytes).</summary>
    public void PokeReceiveTGIR(string text)
    {
        if (HexTextToBytes(text, 4) is not { Length: 4 } ir)
            throw new FormatException("MLserverAdmin.PokeReceiveTGIR: Syntax Error");
        ReceiveTGIR(this, ir);
    }

    /// <summary>
    /// 0x42116c0 (name not confirmed in the original; post office +0x60): IR code (format, link, unit, key). Compatibility mode →
    /// HandleServiceSolution; otherwise only when running: hook, event +0xa0, sound menu, volume key wakes the most recently
    /// distributing source or ListenIn, MLsystem, then to the most recently activated sender or PC and ML sources.
    /// </summary>
    public void ReceiveTGIR(object sender, byte[] ir)
    {
        if (CompatabilityEnabled != 0 || MLsystem.SystemConfiguration == 8)
        {
            HandleServiceSolution(ir);
            return;
        }
        if (RunState != cAdminRunning)
            return;
        if (IRHook is { } hook && hook(this, HexText(ir)))
            return;
        OnBeforeIR?.Invoke(sender);
        BOaudio.TGIRprocess(ir);
        if (BOaudio.IsAdjusting() && (ir[0] & 0x7F) < 2 && ir[3] is 0x1E or 0x1F or 0x32 or 0x34 or (>= 0x70 and <= 0x73))
            return;
        if (ir[0] == 0 && ir[3] is (byte)Beo4Key.Mute or 0x60 or 0x64 && !PCsources.AnyLocallySelected && !MLsystem.StateStack.IsBusy()
            && MLsystem.SystemConfiguration is not (>= 4 and <= 7))
        {
            var distributing = PCsources.SourceOfDistributing();
            if (distributing != 0)
                PCsources.FindBySource(distributing)?.ActivateLocallySelected(1);
            else if (MLsystem.SystemConfiguration == 1)
                PCsources.Sound.ActivateLocallySelected(1);
            else if (CentralSources is { } central && central.GetActiveSource() == 0)
                central.ListenIn.ListenIn(1);
        }
        MLsystem.IRprocess(ir);
        Trace.WriteLine("MLsvAdmin - IR is passed to others!!!");
        var handled = false;
        if (TMLgenericDevice.IsSourceControlKey(ir[3]) || ir[3] == (byte)Beo4Key.Standby)
        {
            Trace.WriteLine("IR-bug 1");
            Trace.WriteLine("FlsSourceActivationSequence.Count: " + activeSenders.Count);
            for (var k = 0; k < activeSenders.Count && !handled; k++)
            {
                Trace.WriteLine("IR-bug 2a");
                // As in the original, always the last element.
                var last = activeSenders[^1];
                if (last is TPCgenericDevice)
                {
                    PCsources.IRprocess(ir, ref handled);
                    Trace.WriteLine("IR-bug 2");
                }
                if (!handled && CentralSources is { } central && last is TMLgenericDevice)
                {
                    central.IRprocess(ir, ref handled);
                    Trace.WriteLine("IR-bug 3");
                }
            }
        }
        else
        {
            Trace.WriteLine("IR-bug 4");
            PCsources.IRprocess(ir, ref handled);
            if (!handled)
            {
                Trace.WriteLine("IR-bug 5");
                CentralSources.IRprocess(ir, ref handled);
            }
        }
    }

    // ---- Events of the sources ----

    // 0x4211e68 "Sender has just gone Active/UN-Active".
    private void SenderActiveChange(object sender)
    {
        var device = (TMLgenericDevice)sender;
        if (device.Active)
        {
            DebugOut("Sender has just gone Active");
            activeSenders.Add(device);
            foreach (var pc in PCsources.Devices.ToArray())
            {
                if (device.ListenLink && pc.LocallySelected)
                    pc.DeactivateLocallySelected(false);
                if (!device.ListenLocal)
                    continue;
                if (pc.LocallySelected && pc.Distributing)
                {
                    deselectingPc = true;
                    try
                    {
                        pc.DeactivateLocallySelected(false);
                    }
                    finally
                    {
                        deselectingPc = false;
                    }
                    PCsources.ShutdownDistributingDevice(pc.Source);
                }
                else
                {
                    if (pc.LocallySelected)
                        pc.DeactivateLocallySelected(false);
                    if (pc.Distributing)
                        PCsources.ShutdownDistributingDevice(pc.Source);
                }
            }
        }
        else
        {
            DebugOut("Sender has just gone UN-Active");
            activeSenders.Remove(device);
        }
        UpdateAudio();
    }

    // 0x42120ac: Navigator excluded. PC device active → into the list (except when deselecting) and sign off all running
    // ML devices via SoftStandby, then select the device locally again; otherwise out of the list; then the audio switch.
    private void PcSenderChange(TPCgenericDevice device)
    {
        if (device.Name == "NAVIGATOR")
            return;
        if (device.IsActive)
        {
            if (!deselectingPc)
            {
                activeSenders.Add(device);
                if (CentralSources is { } central)
                {
                    foreach (var ml in central.Devices)
                    {
                        if (ml.Active)
                        {
                            ml.SoftStandby();
                            device.ActivateLocallySelected(0);
                        }
                    }
                }
            }
        }
        else
            activeSenders.Remove(device);
        UpdateAudio();
    }

    /// <summary>
    /// Audio switch for the box audio (0x4212170, name not confirmed in the original): if the N.MUSIC or N.RADIO device runs on the Master Link,
    /// everything stays as it is. Otherwise, depending on the running ML device and locally selected or distributing PC devices, audio
    /// on/off, SoundSw (4 = Master Link, 1 = PC input), speakers and headphones.
    /// </summary>
    public void UpdateAudio()
    {
        if (CentralSources is { } c && (c.Nmusic.Active || c.Nradio.Active))
            return;
        if (!PostOffice.UseUSB || MutedByMaster)
            return;

        var audio = BOaudio;
        var ml = CentralSources is { } central && central.GetActiveSource() != 0;
        var linkBits = ml ? CentralSources!.GetLinkBits() : 0;
        var listenLocal = ml && (linkBits & 1) != 0;
        var listenLink = ml && (linkBits & 2) != 0;
        var distributing = PCsources.AnyDistributing;
        if (PCsources.Navigator is { Distributing: true })
            distributing = false;
        if (PCsources.Music.Distributing || PCsources.Radio.Distributing)
            distributing = true;
        var locallySelected = PCsources.AnyLocallySelected;

        if (!(locallySelected || ml))
        {
            if (!audio.SpeakerMute)
                audio.SetSpeakerMute(true);
            if (audio.PowerLinkPower)
                audio.SetPowerLinkPower(false);
            if (!audio.HeadphoneMute)
                audio.SetHeadphoneMute(true);
        }

        if (!(distributing || ml || locallySelected))
        {
            if (audio.SoundActive)
            {
                audio.SetSoundSw(0, 0, 0, 1);
                audio.SetSoundActive(false);
            }
            return;
        }

        var justActivated = false;
        if (!audio.SoundActive)
        {
            audio.SetSoundActive(true);
            audio.LoadDefaults();
            justActivated = true;
        }

        byte source = (byte)SoundSwSource.Off;
        if (listenLink)
            source = (byte)SoundSwSource.MasterLink;
        else if (locallySelected || listenLocal)
            source = (byte)SoundSwSource.PcInput;

        var force = justActivated || (source != (byte)SoundSwSource.Off && audio.SoundSwSource == (byte)SoundSwSource.Off);
        var distribute = (byte)(distributing ? 1 : 0);
        if (force || audio.SoundSwSource != source || audio.SoundSwDistribute != distribute || audio.SoundSwMute != 0)
            audio.SetSoundSw(source, distribute, audio.SoundSwData, 0);

        if (force && (ml || locallySelected))
        {
            if (audio.HeadphonePlugged)
                audio.SetHeadphoneMute(false);
            else
            {
                audio.SetPowerLinkPower(true);
                audio.SetSpeakerMute(false);
            }
        }
    }

    /// <summary>
    /// 0x421242c (name not confirmed in the original; Standby result): successful → reset ML sources, deselect PC devices,
    /// release LinkLog and stop distributing; otherwise report the status of the running devices.
    /// </summary>
    private void ConnectionChanged(object sender, bool success)
    {
        if (success)
        {
            CentralSources.ResetAll();
            PCsources.AudioMaster?.StopAll();
            PCsources.VideoMaster?.StopAll();
            PCsources.SLhandler?.StopAll();
            foreach (var pc in PCsources.Devices.ToArray())
            {
                if (pc.LocallySelected)
                    pc.DeactivateLocallySelected(true);
            }
            if (MLsystem.SystemConfiguration is 1 or 2 or 4 or 5 or 6 or 7)
            {
                if (MLsystem.AudioLinkLog.Serve is { Active: true } serve)
                    serve.Deactivate(0, 0);
                foreach (var pc in PCsources.Devices.ToArray())
                    pc.SetDistributingKeepActivator(false);
            }
        }
        else
        {
            if (CentralSources is { } central)
            {
                foreach (var ml in central.Devices)
                {
                    if (ml.Active)
                        ml.DoStatusChange();
                }
            }
            foreach (var pc in PCsources.Devices.ToArray())
            {
                if (pc.IsActive)
                    pc.DoStatus();
            }
        }
    }

    // 0x42125b0 (TMLcentralSources +0x68, TPCsources +0x58): MuteByMaster, on 0 then the audio switch.
    private void MuteByMasterChanged(object sender, bool mute)
    {
        MuteByMaster(mute);
        if (!mute)
            UpdateAudio();
    }

    /// <summary>VMT +0x74, 0x4212e34 (name not confirmed in the original): flag; with USB mute speakers (if powered) and headphones (if plugged in).</summary>
    public void MuteByMaster(bool mute)
    {
        MutedByMaster = mute;
        if (!PostOffice.UseUSB)
            return;
        if (BOaudio.PowerLinkPower && BOaudio.SpeakerMute != mute)
            BOaudio.SetSpeakerMute(mute);
        if (BOaudio.HeadphonePlugged && BOaudio.HeadphoneMute != mute)
            BOaudio.SetHeadphoneMute(mute);
    }

    // 0x42125d4.
    private void DoOnStandby(object sender) => OnStandby?.Invoke(this);

    // 0x42125f4: deselect all locally selected PC devices.
    private void DeactivateAllLocallySelected()
    {
        foreach (var pc in PCsources.Devices.ToArray())
        {
            if (pc.LocallySelected)
                pc.DeactivateLocallySelected(false);
        }
    }

    // 0x42126a4 (TPCsources +0x78, key refused on switch-off): deselect all other locally selected PC devices except
    // the PC audio (0x47).
    private void DeactivateOtherLocallySelected(TPCgenericDevice device)
    {
        foreach (var pc in PCsources.Devices.ToArray())
        {
            if (pc != device && pc.LocallySelected && pc.Source != (byte)MlSource.VPc1)
                pc.DeactivateLocallySelected(false);
        }
    }

    // 0x4212644: reselect the ML device of this source (trigger 3).
    private void ReactivateSource(byte source)
    {
        if (CentralSources.Devices.FirstOrDefault(d => (byte)d.Source == source) is { } device)
            device.Activate(3);
    }

    // ---- Compatibility mode ----

    /// <summary>
    /// 0x4212e9c ("HandleServiceSolution()"): IR in compatibility mode as ML telegrams to ourselves (PokeReceiveTGML,
    /// nothing to the box): start key → Navigator START; then depending on the active source STANDBY or keys to V_PC1 (0x47).
    /// </summary>
    public void HandleServiceSolution(byte[] ir)
    {
        byte format = ir[0], addr = ir[1], unit = ir[2], cmd = ir[3];
        if (DebugDetail)
        {
            DebugOut("HandleServiceSolution()");
            DebugOut(format + " FORMAT");
            DebugOut(unit + " UNIT");
            DebugOut(addr + " ADDR");
            DebugOut(cmd + " CMD");
        }
        if (CompatibilityStartKey(CompatabilityAssociation, ir) != 0)
        {
            CompatibilityActiveSource = CompatabilityAssociation;
            PokeReceiveTGML(HexText([0xC2, (byte)MlNode.Vm, 0x01, (byte)MlTelegramType.CommandB, (byte)MlSource.VPc1, 0x00, 0x00, 0x6C, 0x0B, 0x01, 0x00, 0x00, 0x00, 0x00, 0x02, 0x01, 0x02, 0x03, 0x02, 0x00, 0x04]));
            DebugAll("IR poke Navigator START");
            AvMode = false;
        }
        else if (CompatibilityActiveSource != 0 && !DetectAvMode(VideoMasterOption, ir))
        {
            if (IsOtherSourceKey(VideoMasterOption, ir))
            {
                PokeReceiveTGML(HexText(NavigatorStandby));
                CompatibilityActiveSource = 0;
                DebugAll("IR Another Device is activated - please poke navigator standby");
            }
            else if (IsStandbyKey(VideoMasterOption, ir))
            {
                PokeReceiveTGML(HexText(NavigatorStandby));
                CompatibilityActiveSource = 0;
                DebugAll("IR A STANDBY is received - please poke navigator standby");
                AvMode = false;
            }
            else if (!(VideoMasterOption == 1 && addr == 1) && !AvMode)
            {
                if (cmd is 0x1E or 0x1F or (byte)Beo4Key.Rewind or (byte)Beo4Key.Wind or (byte)Beo4Key.Play or (byte)Beo4Key.Stop or 0x75 or (byte)Beo4Key.Yellow or (byte)Beo4Key.Green or (byte)Beo4Key.Blue or (byte)Beo4Key.Red)
                {
                    PokeReceiveTGML(HexText(KeyTelegram(cmd)));
                    PokeReceiveTGML(HexText(KeyTelegram(0x7E)));
                    DebugAll("IR SourceControl STPEUP/DW, WIND/REWIND received");
                }
                else if (cmd is (>= 0x70 and <= 0x73) or (>= 0x76 and <= 0x79))
                {
                    PokeReceiveTGML(HexText(KeyTelegram(cmd)));
                    StartKeyReleaseTimer(0xB4);
                    DebugAll("IR SourceControl C_STPEUP/DW, C_WIND/REWIND received");
                }
                else if (cmd != 0x58 && cmd is not (>= 0x75 and <= 0x79))
                {
                    PokeReceiveTGML(HexText(KeyTelegram(cmd)));
                    DebugAll("IR SourceControl ordinary received");
                }
            }
        }
        if (format == 0 && addr == 0x0F && cmd == (byte)Beo4Key.Standby)
        {
            PokeReceiveTGML(HexText(NavigatorStandby));
            CompatibilityActiveSource = 0;
            DebugAll("IR A ALL_STANDBY is received - please poke navigator standby");
        }
        DebugAll("IR ActiveSource=: " + CompatibilityActiveSource);
    }

    private static readonly byte[] NavigatorStandby = [0xC2, (byte)MlNode.Vm, 0x01, (byte)MlTelegramType.CommandA, (byte)MlSource.VPc1, 0x00, 0x00, (byte)MlPayload.StandbyHard, 0x04, 0x02, 0x00, 0x00, 0x02, 0x02];

    private static byte[] KeyTelegram(byte cmd) => [0xC2, (byte)MlNode.Vm, 0x01, (byte)MlTelegramType.CommandA, (byte)MlSource.VPc1, 0x00, 0x00, (byte)MlPayload.Beo4Key, 0x05, 0x01, 0x47, cmd, 0x02, 0x01, 0x02];

    // 0x4213858 (name not confirmed in the original): start key of the assigned source; result is the assignment, otherwise 0.
    private int CompatibilityStartKey(int association, byte[] ir)
    {
        switch (association)
        {
            case 0x14:
                return ir[0] == 0 && ir[1] == 5 && ir[3] == (byte)Beo4Key.VTape ? 0x14 : 0;
            case 0x16:
                return ir[0] == 1 && ir[2] == 1 && ir[1] == 5 && ir[3] == (byte)Beo4Key.VTape ? 0x16 : 0;
            case 0x32:
                return ir[0] == 0 && ir[1] == 0 && ir[3] == (byte)Beo4Key.VAux ? 0x32 : 0;
            case 0x47:
                return ir[0] == 0 && ir[1] == 0 && ir[3] == 0x8B ? 0x47 : 0;
            default:
                DebugAll("Error in Compability mode - IR dispatch");
                return 0;
        }
    }

    // 0x421393c (name not confirmed in the original): key of another source per VideoMasterOption.
    private static bool IsOtherSourceKey(int option, byte[] ir)
    {
        byte f = ir[0], a = ir[1], u = ir[2], c = ir[3];
        if (option < 2)
        {
            if (f == 0 && a == 0)
                return c is (>= 0x80 and <= 0x87) or 0x89 or (byte)Beo4Key.Sat or (byte)Beo4Key.DoorCam;
            if (f == 1 && u == 1 && c == (byte)Beo4Key.VTape)
                return true;
            return a == 5 && c == (byte)Beo4Key.VTape;
        }
        if (option == 2)
        {
            if (f != 0)
                return f == 1 && u == 1 && c == (byte)Beo4Key.VTape;
            return a switch
            {
                0 => c is (byte)Beo4Key.Tv or (>= 0x82 and <= 0x87) or 0x89 or (byte)Beo4Key.Sat or (byte)Beo4Key.DoorCam,
                1 => c is (byte)Beo4Key.Tv or (byte)Beo4Key.Radio or (>= 0x83 and <= 0x8A) or (byte)Beo4Key.DoorCam or (>= 0x91 and <= 0x94) or 0x97,
                5 => c == (byte)Beo4Key.VTape,
                _ => false,
            };
        }
        return false;
    }

    // 0x4213a40 (name not confirmed in the original): AV mode (link 0, key 0x81, 0x91–0x94, 0x97 for VideoMasterOption ≤ 2).
    private bool DetectAvMode(int option, byte[] ir)
    {
        if (option > 2 || ir[1] != 0 || ir[3] is not ((byte)Beo4Key.Radio or (>= 0x91 and <= 0x94) or 0x97))
            return false;
        AvMode = true;
        DebugAll("AV-mode detected....!");
        return true;
    }

    // 0x4213ae0 (name not confirmed in the original): Standby key 0x0C with allowed link (bit field 0x4213b38 for VideoMasterOption < 2).
    private static bool IsStandbyKey(int option, byte[] ir)
    {
        byte a = ir[1], c = ir[3];
        if (option < 2)
            return a <= 0x0F && (0xB7B5 >> a & 1) != 0 && c == (byte)Beo4Key.Standby;
        if (option == 2)
            return a is not (>= 0x18 and <= 0x1E) && c == (byte)Beo4Key.Standby;
        return false;
    }

    // 0x4213bd0 (name not confirmed in the original).
    private void StartKeyReleaseTimer(int interval)
    {
        keyReleaseTimer.Enabled = false;
        keyReleaseTimer.Interval = interval;
        keyReleaseTimer.Enabled = true;
    }

    // 0x4213b3c: simulate key release.
    private void OnKeyReleaseTimer()
    {
        keyReleaseTimer.Enabled = false;
        PokeReceiveTGML("C2 C0 01 0A 47 00 00 0D 05 01 47 7E 02 01 02");
        DebugAll("Simulate Timeout on Keyrelease CMD");
    }

    // ---- Helpers ----

    /// <summary>Bytes as hex text "XX XX …" (IntToHex(b, 2) with spaces). Name not confirmed in the original.</summary>
    public static string HexText(byte[] bytes) => string.Join(" ", bytes.Select(b => b.ToString("X2")));

    /// <summary>
    /// 0x41c946c (unit not determined, name not confirmed in the original): hex text to bytes, two characters each from position 1, 4, 7 … up to
    /// ";" or end of text; at most <paramref name="max"/> bytes, but never more than 99. Invalid pair → null.
    /// </summary>
    public static byte[]? HexTextToBytes(string text, int max)
    {
        if (max > 0x63)
            max = 0x63;
        List<byte> bytes = [];
        for (var i = 0; i < text.Length && bytes.Count < max; i += 3)
        {
            if (text[i] == ';')
                break;
            var pair = text.Substring(i, Math.Min(2, text.Length - i));
            if (!int.TryParse(pair, System.Globalization.NumberStyles.AllowHexSpecifier, null, out var value) || value is < 0 or > 0xFF)
                return null;
            bytes.Add((byte)value);
        }
        return [.. bytes];
    }

    private static byte At(byte[] d, int i) => i < d.Length ? d[i] : (byte)0;
}
