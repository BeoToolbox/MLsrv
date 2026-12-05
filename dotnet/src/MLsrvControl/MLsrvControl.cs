using System.Collections.Concurrent;
using System.Diagnostics;
using MLsrv;

namespace MLsrvControl;

/// <summary>
/// High-level control of the BeoPort on top of MLsrv: every command makes the calls the BeoIpc layer of the original
/// BeoIpcML makes for the same BeoPlayer command. This class owns the box thread, which drives MLsrv as the message loop
/// of BeoIpcML does (timers, reading the box); commands are posted to it, events arrive from it. Not covered: SystemConfiguration 5 and 7 (the original sends volume and mute as IR to the master there)
/// and the ListenIn case of "MuteSpeaker".
/// </summary>
public sealed class TMLserverControl : IDisposable
{
    private const byte UserActivator = 3;

    private readonly TMLserverAdmin admin;
    private readonly BlockingCollection<Action> commands = new();
    private readonly Thread thread;
    private bool started;

    /// <summary>Admin with the start values of BeoIpcML (MLsrvRegistrySettingsRead defaults).</summary>
    public TMLserverControl(TMLserverSettings settings, byte systemConfiguration = 3)
        : this(new TMLserverAdmin(false, false, true, true, 500, 1, 0x29, true, false, systemConfiguration, 1, 0, false, true, settings))
    {
    }

    /// <summary>Use an admin the caller created (not started yet). Starts the box thread.</summary>
    public TMLserverControl(TMLserverAdmin admin)
    {
        this.admin = admin;
        admin.PostOffice.OnConnectedChanged += _ => ConnectedChanged?.Invoke(Connected);
        admin.CentralSources.OnActiveSourceChange += (_, source) =>
            SourceChanged?.Invoke(source, admin.CentralSources.FindBySource(source)?.StatusPosition ?? 0);
        admin.BOaudio.OnSound += () => SoundChanged?.Invoke();
        admin.PostOffice.OnWarning += (_, code, text) => Warning?.Invoke(code, text);
        admin.PostOffice.USBproxy.Telegram += (direction, bytes) => Telegram?.Invoke(direction, bytes);
        thread = new Thread(Run) { IsBackground = true, Name = "MLserverAdmin" };
        thread.Start();
    }

    /// <summary>The low-level server, for everything this class does not offer.</summary>
    public TMLserverAdmin Admin => admin;

    public bool Connected => admin.PostOffice.Connected;

    /// <summary>Master Link source number of the running source, 0 = none.</summary>
    public byte ActiveSource => admin.CentralSources.GetActiveSource();

    /// <summary>Position (program, track) the running source reported; 0xFF = unknown.</summary>
    public byte Position => ActiveDevice()?.StatusPosition ?? 0;

    public int Volume => admin.BOaudio.Volume;
    public int Bass => admin.BOaudio.Bass;
    public int Treble => admin.BOaudio.Treble;
    public int Balance => admin.BOaudio.Balance;
    public bool Loudness => admin.BOaudio.Loudness;
    public bool Muted => admin.BOaudio.SpeakerMute;

    /// <summary>The PC plays through the local input.</summary>
    public bool LocalSelected => admin.PCsources.Sound.LocallySelected;

    public event Action<bool>? ConnectedChanged;

    /// <summary>Running source changed: source number (0 = none) and its position.</summary>
    public event Action<byte, int>? SourceChanged;

    public event Action? SoundChanged;
    public event Action<int, string>? Warning;

    /// <summary>Every telegram to ("TX") and from ("RX") the box.</summary>
    public event Action<string, byte[]>? Telegram;

    /// <summary>Exception in a command of the box thread (VCL displays it in the original).</summary>
    public event Action<Exception>? ThreadException;

    /// <summary>Put a command into the box queue; callable from any thread. For low-level calls on <see cref="Admin"/>.</summary>
    public void Post(Action command) => commands.Add(command);

    /// <summary>A call must go through the box thread: the caller is a different thread.</summary>
    public bool InvokeRequired => Thread.CurrentThread != thread;

    /// <summary>Start the server; true once the box is connected, false after <paramref name="timeout"/>.</summary>
    public async Task<bool> Connect(TimeSpan timeout)
    {
        using var connected = new SemaphoreSlim(0);
        void Changed(object _)
        {
            if (admin.PostOffice.Connected)
                connected.Release();
        }
        admin.PostOffice.OnConnectedChanged += Changed;
        try
        {
            if (!started)
            {
                started = true;
                Post(admin.Start);
            }
            return Connected || await connected.WaitAsync(timeout);
        }
        finally
        {
            admin.PostOffice.OnConnectedChanged -= Changed;
        }
    }

    /// <summary>Stop the server (at most 400 ms as BeoIpcML), end the box thread and close the box.</summary>
    public void Disconnect()
    {
        if (!started)
            return;
        started = false;
        using var stopped = new ManualResetEventSlim();
        admin.OnStopped += _ => stopped.Set();
        Post(admin.Stop);
        stopped.Wait(400);
        EndThread();
        admin.Dispose();
    }

    /// <summary>Disconnect; without Connect only end the box thread.</summary>
    public void Dispose()
    {
        Disconnect();
        EndThread();
    }

    private void EndThread()
    {
        if (commands.IsAddingCompleted)
            return;
        commands.CompleteAdding();
        thread.Join();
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
            if (admin.PostOffice.Connected)
                admin.PostOffice.USBproxy.Poll(wait);
            else if (commands.TryTake(out var next, wait))
                next();
        }
        catch (InvalidOperationException) when (commands.IsCompleted)
        {
        }
        catch (Exception ex)
        {
            Trace.WriteLine("TMLserverControl: " + ex);
            ThreadException?.Invoke(ex);
        }
    }

    /// <summary>BeoPlayer "Open" of a source: Activate(3). False if the source does not exist with this SystemConfiguration.</summary>
    public bool Play(byte source)
    {
        if (admin.CentralSources.FindBySource(source) is not { } device)
            return false;
        Post(() => device.Activate(UserActivator));
        return true;
    }

    /// <summary>Program or track number to the running source: SendNumber.</summary>
    public void Number(byte number) => Post(() => ActiveDevice()?.SendNumber(number));

    /// <summary>Beo4 key to the running source: SendKey.</summary>
    public void Key(byte key) => Post(() => ActiveDevice()?.SendKey(key));

    /// <summary>BeoPlayer "Close" of the running source: HardStandby(1, 1, 1).</summary>
    public void Standby() => Post(() => ActiveDevice()?.HardStandby(1, 1, 1));

    /// <summary>BeoPlayer "AllStandby": switches off every device on the Master Link.</summary>
    public void AllStandby() => Post(admin.MLsystem.Standby.AllStandby);

    /// <summary>Local PC input on or off (PcPc): ActivateLocallySelected(3) / DeactivateLocallySelected(true).</summary>
    public void Local(bool on) => Post(() =>
    {
        if (on)
            admin.PCsources.Sound.ActivateLocallySelected(UserActivator);
        else
            admin.PCsources.Sound.DeactivateLocallySelected(true);
    });

    /// <summary>"VolumeUp": not above 0x48 (SystemConfiguration 1 to 3) or 0x5A; unmutes the speakers.</summary>
    public void VolumeUp() => Post(() =>
    {
        var a = admin.BOaudio;
        if (a.Volume == (admin.MLsystem.SystemConfiguration is 1 or 2 or 3 ? 0x48 : 0x5A))
            return;
        a.VolumeUp();
        if (a.SpeakerMute)
            a.SetSpeakerMute(false);
    });

    /// <summary>"VolumeDown": unmutes the speakers.</summary>
    public void VolumeDown() => Post(() =>
    {
        var a = admin.BOaudio;
        a.VolumeDn();
        if (a.SpeakerMute)
            a.SetSpeakerMute(false);
    });

    public void BassUp() => Post(() => admin.BOaudio.BassChange((byte)(admin.BOaudio.Bass + 1)));
    public void BassDown() => Post(() => admin.BOaudio.BassChange((byte)(admin.BOaudio.Bass - 1)));
    public void TrebleUp() => Post(() => admin.BOaudio.TrebleChange((byte)(admin.BOaudio.Treble + 1)));
    public void TrebleDown() => Post(() => admin.BOaudio.TrebleChange((byte)(admin.BOaudio.Treble - 1)));
    public void BalanceLeft() => Post(() => admin.BOaudio.BalanceChange((byte)(admin.BOaudio.Balance - 1)));
    public void BalanceRight() => Post(() => admin.BOaudio.BalanceChange((byte)(admin.BOaudio.Balance + 1)));

    public void SetLoudness(bool on) => Post(() => admin.BOaudio.LoudnessChange(on));

    /// <summary>"MuteSpeaker": with headphones plugged it switches PowerLink instead, otherwise it toggles the speaker mute.</summary>
    public void Mute() => Post(() =>
    {
        var a = admin.BOaudio;
        if (a.HeadphonePlugged)
        {
            a.SetPowerLinkPower(!a.PowerLinkPower);
            if (a.PowerLinkPower && a.SpeakerMute)
                a.SetSpeakerMuteNotify(false);
            return;
        }
        a.SetSpeakerMuteNotify(!a.SpeakerMute);
    });

    /// <summary>Store the sound values as start values (TBOaudio.SaveDefaults; the BeoIpc layer of the original has no call for it).</summary>
    public void SaveDefaults() => Post(admin.BOaudio.SaveDefaults);

    private TMLgenericDevice? ActiveDevice() => admin.CentralSources.Devices.FirstOrDefault(d => d.Active);
}
