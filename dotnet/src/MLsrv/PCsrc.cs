using System.Diagnostics;

namespace MLsrv;

// Original: unit PCsrc. All methods run in the box thread. Received telegrams (tg) count from the destination byte,
// without checksum; where the original reads without sufficient length checks, the rebuild reads 0 (At). Requests to
// the state stack are 20-byte records from GetMem in the original; fields the original does not set (stack contents) are 0 here.

/// <summary>
/// Original: unit PCsrc, class TPCsources (method table 0x41dd298, parent TMLServerBaseComponentWithState, size 0xBC) –
/// creates the PC devices and, depending on SystemConfiguration, the distributors TPCMLmaster (audio master 0xC1, video
/// master 0xC0) and TPCSLhandler (0xC2), distributes telegrams and IR to them, executes their requests from the state
/// stack and reports the devices' events (sender = device) to the admin. Names not confirmed in the original, except
/// ShutdownDistributingDevice ("TPCsources.ShutdownDistributingDevice called") and prLocallySelectedChange.
/// </summary>
public sealed class TPCsources : TMLServerBaseComponentWithState
{
    private readonly TMLsystem system;                       // +0x40
    private readonly bool withSl;                            // +0x44
    private readonly List<TPCgenericDevice> devices = [];    // +0x48

    /// <summary>
    /// VMT +0x68, 0x41dd55c (Create(AOwner, Debug, System, MitTV, MitSL)); the admin passes Debug (+0x24), MLsystem,
    /// LocalTVavailable and InternetSwitch. Owner omitted (the admin owns the object); <paramref name="registry"/> is
    /// rebuild-specific (registry access of the devices and of TPCSLhandler).
    /// </summary>
    public TPCsources(bool debug, TMLsystem? system, bool localTvAvailable, bool withSl, TMLserverSettings registry)
    {
        SetDebug(debug);
        this.system = system ?? throw new ArgumentException("TPCsources.MLsystem has not been assigned");
        this.withSl = withSl;
        Sound = Add(new TPCsoundDevice(system, registry));
        Cd = Add(new TPCcdDevice(system, registry));
        if (localTvAvailable)
            Tv = Add(new TPCtvDevice(system, registry));
        Music = Add(new TPCmusicDevice(system, registry));
        Radio = Add(new TPCradioDevice(system, registry));
        if (system.SystemConfiguration is >= 4 and <= 8)
            Dvd = Add(new TPCdvdDevice(system, registry));
        if (!system.DisablePCNavigator)
        {
            Navigator = Add(new TPCnavigatorDevice(system, registry));
            Trace.WriteLine("PCnavigatorDevice IS CREATED");
        }
        else
            Trace.WriteLine("PCnavigatorDevice IS NOT CREATED");
        Photo = Add(new TPCPhotoDevice(system, registry));
        Web = Add(new TPCWebDevice(system, registry));
        Video = Add(new TPCVideoDevice(system, registry));
        foreach (var device in devices)
        {
            device.OnDistributingChange += OnDistributingChange;          // +0x68 → 0x41de75c
            device.OnLocallySelectedChange += prLocallySelectedChange;    // +0x70 → 0x41de890
            device.OnReselect += d => OnReselect?.Invoke(d);              // +0x80 → 0x41deafc
            device.OnNavigatorActivate += d => OnReactivateFromML?.Invoke(d); // +0x88 → 0x41deb10
            device.OnSelect += (d, value) => OnSelect?.Invoke(d, value);  // +0xa0 → 0x41deb24
            device.OnDeactivatedByStandby += d => OnDeactivatedByStandby?.Invoke(d); // +0xa8 → 0x41deb38
        }
        DebugOut("** SystemConfiguration:=" + system.SystemConfiguration);
        SetDebug(debug);

        // Jump table 0x41dd857 (mode > 8 like 0).
        switch (system.SystemConfiguration)
        {
            case 1:
                AudioMaster = new TPCMLmaster(this, DebugEnabled, system, (byte)MlNode.Am);
                AddTo(AudioMaster, Cd);
                if (withSl)
                {
                    AddTo(AudioMaster, Music);
                    AddTo(AudioMaster, Radio);
                    DebugOut("We now create the SL-Nmusic and SL-Nradio!");
                }
                else
                    DebugOut("We do not create the SL-Nmusic and SL-Nradio!");
                VideoMaster = new TPCMLmaster(this, DebugEnabled, system, (byte)MlNode.Vm);
                AddTo(VideoMaster, Sound);
                AddTo(VideoMaster, Tv);
                AddTo(VideoMaster, Dvd);
                break;
            case 2:
                VideoMaster = new TPCMLmaster(this, DebugEnabled, system, (byte)MlNode.Vm);
                AddTo(VideoMaster, Sound);
                AddTo(VideoMaster, Tv);
                AddTo(VideoMaster, Dvd);
                SLhandler = new TPCSLhandler(this, system, registry);
                AddTo(SLhandler, Music);
                AddTo(SLhandler, Radio);
                AddTo(SLhandler, Navigator);
                break;
            case 3:
                SLhandler = new TPCSLhandler(this, system, registry);
                if (withSl)
                {
                    AddTo(SLhandler, Music);
                    AddTo(SLhandler, Radio);
                    DebugOut("We now create the SL-Nmusic and SL-Nradio!");
                }
                else
                    DebugOut("We do not create the SL-Nmusic and SL-Nradio!");
                break;
            case 4 or 5 or 6 or 8:
                AudioMaster = new TPCMLmaster(this, DebugEnabled, system, (byte)MlNode.Am);
                AddTo(AudioMaster, Music);
                AddTo(AudioMaster, Radio);
                SLhandler = new TPCSLhandler(this, system, registry);
                AddTo(SLhandler, Navigator);
                ChangeCd();
                break;
            case 7:
                SLhandler = new TPCSLhandler(this, system, registry);
                AddTo(SLhandler, Music);
                AddTo(SLhandler, Radio);
                AddTo(SLhandler, Navigator);
                ChangeCd();
                break;
        }

        if (AudioMaster is { } am)
        {
            am.OnStateChange += DoOnStateChange;                    // +0x38 → 0x41de748
            am.OnKeyDenied += d => OnKeyDenied?.Invoke(d);          // +0x60 → 0x41deb4c
        }
        if (VideoMaster is { } vm)
        {
            vm.OnStateChange += DoOnStateChange;
            vm.OnKeyDenied += d => OnKeyDenied?.Invoke(d);
        }
        if (SLhandler is { } sl)
        {
            sl.OnStateChange += DoOnStateChange;
            sl.OnKeyDenied += d => OnKeyDenied?.Invoke(d);          // +0x58 → 0x41deb4c
        }
    }

    // CD with SystemConfiguration 4–8: source 0x8E, key 0x7A.
    private void ChangeCd()
    {
        Cd.Source = 0x8E;
        Cd.LinkKey = 0x7A;
    }

    private static void AddTo(TPCMLmaster master, TPCgenericDevice? device)
    {
        if (device is not null)
            master.AddDevice(device);
    }

    private static void AddTo(TPCSLhandler handler, TPCgenericDevice? device)
    {
        if (device is not null)
            handler.AddDevice(device);
    }

    private T Add<T>(T device) where T : TPCgenericDevice
    {
        devices.Add(device);
        return device;
    }

    /// <summary>
    /// Registry "SystemConfiguration" (TMLsystem +0x24). Rebuild-specific shortcut for the IPC units; TPCsources itself
    /// reads it via the system.
    /// </summary>
    public int SystemConfiguration => system.SystemConfiguration;

    /// <summary>Field +0x44 MitSL (interface group system: TSystem.Connected reads it for Option[2]).</summary>
    public bool WithSl => withSl;

    // ---- Devices and distributors (fields +0x88 … +0xb8, names not confirmed in the original) ----

    /// <summary>TPCMLmaster for the audio master 0xC1 (field +0x88).</summary>
    public TPCMLmaster? AudioMaster { get; }

    /// <summary>TPCMLmaster for the video master 0xC0 (field +0x8c).</summary>
    public TPCMLmaster? VideoMaster { get; }

    /// <summary>TPCSLhandler for 0xC2 (field +0x90).</summary>
    public TPCSLhandler? SLhandler { get; }

    public TPCsoundDevice Sound { get; }        // +0x94

    public TPCcdDevice Cd { get; }              // +0x98

    public TPCtvDevice? Tv { get; }             // +0x9c

    public TPCmusicDevice Music { get; }        // +0xa0

    public TPCradioDevice Radio { get; }        // +0xa4

    public TPCdvdDevice? Dvd { get; }           // +0xa8

    public TPCnavigatorDevice? Navigator { get; } // +0xac

    public TPCPhotoDevice Photo { get; }        // +0xb0

    public TPCWebDevice Web { get; }            // +0xb4

    public TPCVideoDevice Video { get; }        // +0xb8

    /// <summary>All devices in the original's order (list +0x48).</summary>
    public IReadOnlyList<TPCgenericDevice> Devices => devices;

    // ---- Events (names not confirmed in the original) ----

    /// <summary>Device selected/deselected or distributing changed (event +0x50; admin 0x42120ac).</summary>
    public event Action<TPCgenericDevice>? OnDeviceChange;

    /// <summary>Forwarding of device event +0xa0 (event +0x58; admin 0x42125b0 MuteByMaster).</summary>
    public event Action<TPCgenericDevice, bool>? OnSelect;

    /// <summary>Forwarding of device event +0xa8 (event +0x60; admin 0x42125d4, with TPLmsgCtr 0x420e3a8).</summary>
    public event Action<TPCgenericDevice>? OnDeactivatedByStandby;

    /// <summary>Forwarding of device event +0x80 (event +0x68; TSystem 0x4209b50).</summary>
    public event Action<TPCgenericDevice>? OnReselect;

    /// <summary>ReactivateFromML: device event +0x88, TPCMLmaster, TPCSLhandler (event +0x70; TSystem 0x4209b48).</summary>
    public event Action<TPCgenericDevice>? OnReactivateFromML;

    /// <summary>Key refused on shutdown (event +0x78, from TPCMLmaster +0x60 / TPCSLhandler +0x58; admin 0x42126a4).</summary>
    public event Action<TPCgenericDevice>? OnKeyDenied;

    /// <summary>After event +0x50 (event +0x80; TPLmsgCtr 0x420e394).</summary>
    public event Action<TPCgenericDevice>? OnAfterDeviceChange;

    /// <summary>Event +0x70 has a receiver (in the original "method pointer assigned"). Rebuild-specific.</summary>
    internal bool HasReactivateFromML => OnReactivateFromML is not null;

    internal void DoReactivateFromML(TPCgenericDevice device) => OnReactivateFromML?.Invoke(device);

    internal void DoKeyDenied(TPCgenericDevice device) => OnKeyDenied?.Invoke(device);

    // ---- State ----

    /// <summary>VMT +0x5c, 0x41ddf80: reset the busy distributor.</summary>
    public override void ResetState() => BusyHandler()?.ResetState();

    /// <summary>VMT +0x60, 0x41ddf90: a distributor is busy.</summary>
    public override bool IsBusy() => BusyHandler() is not null;

    /// <summary>0x41ddfa4 (name not confirmed in the original): first busy one of audio master, video master, SL, otherwise null.</summary>
    public TMLServerBaseComponentWithState? BusyHandler()
    {
        if (AudioMaster is { } am && am.IsBusy())
            return am;
        if (VideoMaster is { } vm && vm.IsBusy())
            return vm;
        if (SLhandler is { } sl && sl.IsBusy())
            return sl;
        return null;
    }

    /// <summary>0x41de008 (name not confirmed in the original): state of the busy distributor, otherwise 0 (admin 0x4211026).</summary>
    public byte BusyState() => BusyHandler()?.State ?? 0;

    /// <summary>VMT +0x64, 0x41debf0: execute request for TPCMLmaster (+0x88) or TPCSLhandler (+0x74).</summary>
    public override void ActivateParentState(TStateRecord record)
    {
        if (record.Component is TPCMLmaster master)
            master.ActivateInternalState(record.State, record.P1, record.Activator, record.P2, record.P3);
        else if (record.Component is TPCSLhandler handler)
            handler.ActivateInternalState(record.State);
    }

    // ---- Queries ----

    /// <summary>0x41de074 (name not confirmed in the original): a device is distributing.</summary>
    public bool AnyDistributing => devices.Any(d => d.Distributing);

    /// <summary>0x41de0a8 (name not confirmed in the original): a device is locally selected.</summary>
    public bool AnyLocallySelected => devices.Any(d => d.LocallySelected);

    /// <summary>0x41de0dc (name not confirmed in the original): source of the first locally selected device, otherwise 0.</summary>
    public byte SourceOfLocallySelected() => devices.FirstOrDefault(d => d.LocallySelected)?.Source ?? 0;

    /// <summary>0x41de11c (name not confirmed in the original): source of the first distributing device, otherwise 0.</summary>
    public byte SourceOfDistributing() => devices.FirstOrDefault(d => d.Distributing)?.Source ?? 0;

    /// <summary>VMT +0x7c, 0x41deb60 (name not confirmed in the original): first device with this name (CompareStr), otherwise null.</summary>
    public TPCgenericDevice? FindByName(string name) => devices.FirstOrDefault(d => string.CompareOrdinal(d.Name, name) == 0);

    /// <summary>VMT +0x80, 0x41debac (name not confirmed in the original): first device with this source, otherwise null.</summary>
    public TPCgenericDevice? FindBySource(byte source) => devices.FirstOrDefault(d => d.Source == source);

    // ---- Telegrams and IR ----

    /// <summary>0x41de15c (name not confirmed in the original): STANDBY(SIGNAL_TERMINATED) (0x10, byte 9 = 4) to a listener.</summary>
    public void SendStandbyTerminated(byte destination, byte sender, byte source) =>
        system.SendMl(StandbyTerminatedTelegram(destination, sender, source));

    /// <summary>Telegram of <see cref="SendStandbyTerminated"/> (13 bytes). Name not confirmed in the original.</summary>
    public static byte[] StandbyTerminatedTelegram(byte destination, byte sender, byte source) =>
        MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.CommandA, 0x00, 0x00, 0x00, (byte)MlPayload.StandbySoft, 0x01, 0x04, source]);

    /// <summary>
    /// VMT +0x6c, 0x41de1cc (name not confirmed in the original): "standby to all" (0x80, 0x11, byte 9 = 1) deselects all
    /// devices; then SL, audio master, video master and every device.
    /// </summary>
    public void TGprocess(byte[] tg)
    {
        if (At(tg, 0) == (byte)MlNode.All && At(tg, 3) == (byte)MlTelegramType.CommandA && At(tg, 6) == 0 && At(tg, 7) == (byte)MlPayload.StandbyHard && At(tg, 9) == 1)
        {
            foreach (var device in devices.ToArray())
                device.DeactivateLocallySelected(true);
        }
        SLhandler?.TGprocess(tg);
        AudioMaster?.TGprocess(tg);
        VideoMaster?.TGprocess(tg);
        foreach (var device in devices.ToArray())
            device.TGprocess(tg);
    }

    /// <summary>
    /// VMT +0x70, 0x41de2c8 (name not confirmed in the original): standby key to all (link 0x0F) deselects all devices;
    /// then SL, audio master, video master and every device (the devices set <paramref name="handled"/>).
    /// </summary>
    public void IRprocess(byte[] ir, ref bool handled)
    {
        if (ir[1] == 0x0F && ir[3] == (byte)Beo4Key.Standby)
        {
            foreach (var device in devices.ToArray())
                device.DeactivateLocallySelected(true);
        }
        SLhandler?.IRprocess(ir);
        AudioMaster?.IRprocess(ir);
        VideoMaster?.IRprocess(ir);
        foreach (var device in devices.ToArray())
            device.IRprocess(ir, ref handled);
    }

    /// <summary>
    /// VMT +0x74, 0x41de370 (name not confirmed in the original; admin on stop and reset/removal of the box): deselect all
    /// devices, shut down SL and both masters (request 9 ShutDown).
    /// </summary>
    public void AllStandby()
    {
        foreach (var device in devices.ToArray())
            device.DeactivateLocallySelected(true);
        SLhandler?.Shutdown();
        AudioMaster?.Shutdown();
        VideoMaster?.Shutdown();
    }

    /// <summary>
    /// VMT +0x78, 0x41de3d0 ("TPCsources.ShutdownDistributingDevice called"): end distributing of the device with this
    /// source via the responsible master or SL (request 9 ShutDown).
    /// </summary>
    public void ShutdownDistributingDevice(byte source)
    {
        DebugOut("TPCsources.ShutdownDistributingDevice called");
        var device = FindBySource(source);
        if (device is not { Distributing: true })
        {
            system.Warning(this, 0x36, "ShutdownDistributingDevice: Device 0x" + source.ToString("X2") + " is not distributing");
            return;
        }
        TMLServerBaseComponentWithState? handler = null;
        if (AudioMaster is { } am && am.Administers(source))
        {
            handler = am;
            DebugOut("PCMLaudioMaster is in charge for terminating distr.");
        }
        else if (VideoMaster is { } vm && vm.Administers(source))
        {
            handler = vm;
            DebugOut("PCMLvideoMaster is in charge for terminating distr.");
        }
        else if (SLhandler is { } sl && sl.Administers(source))
        {
            handler = sl;
            DebugOut("PCSLhandler is in charge for terminating distr.");
        }
        else
            system.Warning(this, 0x36, "ShutdownDistributingDevice: Distributor of 0x" + source.ToString("X2") + " not found");
        if (handler is null)
            return;
        system.StateStack.Push(new TStateRecord(handler, cStateShutDown));
        DebugOut("cStateShutDown is pop-ed on state-machine stack!");
    }

    // ---- Device events ----

    // 0x41de75c: if the device is now distributing, other locally selected devices are deselected and this one is locally
    // selected (not for the navigator; N.RADIO, N.MUSIC and PHOTO stay). Then +0x50 and +0x80.
    private void OnDistributingChange(TPCgenericDevice device)
    {
        if (device.Distributing)
        {
            foreach (var other in devices.ToArray())
            {
                if (other == device || !other.LocallySelected || device.Name == "NAVIGATOR"
                    || other.Name is "N.RADIO" or "N.MUSIC" or "PHOTO")
                    continue;
                device.ActivateLocallySelected(0);
                other.DeactivateLocallySelected(false);
            }
        }
        OnDeviceChange?.Invoke(device);
        OnAfterDeviceChange?.Invoke(device);
    }

    // 0x41de890 "TPCsources.prLocallySelectedChange-KLU": if a device is locally selected, all others are deselected.
    // If another one is distributing (not the navigator), distribution is switched over via the master of the new device
    // (request SourceSelect) or ended (except N.MUSIC/N.RADIO among each other). Then +0x50 and +0x80.
    private void prLocallySelectedChange(TPCgenericDevice device)
    {
        Trace.WriteLine("TPCsources.prLocallySelectedChange-KLU");
        if (device.LocallySelected)
        {
            foreach (var other in devices.ToArray())
            {
                if (other == device)
                    continue;
                if (other.LocallySelected)
                    other.DeactivateLocallySelected(false);
                if (!other.Distributing || other.Name == "NAVIGATOR")
                    continue;
                var source = device.Source;
                TPCMLmaster? master = null;
                if (AudioMaster is { } am && am.Administers(source))
                    master = am;
                else if (VideoMaster is { } vm && vm.Administers(source))
                    master = vm;
                if (master is not null)
                {
                    var listeners = system.AudioLinkLog.Serve?.Listeners;
                    system.StateStack.Push(new TStateRecord(master, cStateSourceSelect)
                    {
                        Activator = 0,
                        P1 = listeners is { Count: > 0 } ? (byte)listeners[0] : (byte)0,
                        P2 = source,
                    });
                }
                else if (!(device.Name == "N.MUSIC" && other.Name == "N.RADIO") && !(device.Name == "N.RADIO" && other.Name == "N.MUSIC"))
                    ShutdownDistributingDevice(other.Source);
            }
        }
        OnDeviceChange?.Invoke(device);
        OnAfterDeviceChange?.Invoke(device);
    }

    /// <summary>
    /// 0x41c9938 (unit not determined, name not confirmed in the original): ML source name for messages, e.g. "A_CD1 ", otherwise " ".
    /// </summary>
    public static string SourceName(byte source) => source switch
    {
        (byte)MlSource.Ma => "MA ",
        (byte)MlSource.NonConfSub => "NON_CONF_SUB ",
        (byte)MlSource.VTuner => "V_TUNER ",
        (byte)MlSource.VTuner1 => "V_TUNER1 ",
        (byte)MlSource.VTape => "V_TAPE ",
        (byte)MlSource.VTape1 => "V_TAPE1 ",
        (byte)MlSource.VTape2 => "V_TAPE2 ",
        (byte)MlSource.VSat => "V_SAT ",
        (byte)MlSource.VSat1 => "V_SAT1 ",
        (byte)MlSource.VCd => "V_CD ",
        (byte)MlSource.VCd1 => "V_CD1 ",
        (byte)MlSource.VCd2 => "V_CD2 ",
        (byte)MlSource.VAux => "V_AUX ",
        (byte)MlSource.VAux1 => "V_AUX1 ",
        (byte)MlSource.VCamera => "V_CAMERA ",
        (byte)MlSource.VCamcorder => "V_CAMCORDER ",
        (byte)MlSource.VDoorCamera => "V_DOORCAMERA ",
        (byte)MlSource.VPc => "V_PC ",
        (byte)MlSource.VPc1 => "V_PC1 ",
        (byte)MlSource.ATuner => "A_TUNER ",
        (byte)MlSource.ATuner1 => "A_TUNER1 ",
        (byte)MlSource.ATape => "A_TAPE ",
        (byte)MlSource.ATape1 => "A_TAPE1 ",
        (byte)MlSource.NMusic => "N_MUSIC ",
        (byte)MlSource.ACd => "A_CD ",
        (byte)MlSource.ACd1 => "A_CD1 ",
        (byte)MlSource.AAux => "A_AUX ",
        (byte)MlSource.AAux1 => "A_AUX1 ",
        (byte)MlSource.APhono => "A_PHONO ",
        (byte)MlSource.NRadio => "N_RADIO ",
        (byte)MlSource.SubAll => "SUB_ALL ",
        _ => " ",
    };

    internal static byte At(byte[] d, int i) => i < d.Length ? d[i] : (byte)0;

    internal static byte Sum(byte[] t, int count)
    {
        byte sum = 0;
        for (var i = 0; i < count; i++)
            sum += t[i];
        return sum;
    }
}

/// <summary>
/// Original: unit PCsrc, class TPCMLmaster (method table 0x41dd398, parent TMLServerBaseComponentWithState, size 0x68) –
/// the PC as a source on the Master Link for the audio master (0xC1) or video master (0xC0): answers LINK_CONNECT_COMMAND
/// with source selection via the own or a foreign link log, ends distributing (SourceUnselect, HardStandby,
/// AllStandby, ShutDown). The sequences run via the state stack.
/// </summary>
public sealed class TPCMLmaster : TMLServerBaseComponentWithState
{
    private readonly TMLsystem system;                      // +0x40
    private readonly TTimer usuTimer;                       // +0x44
    private readonly TTimer disconnectTimer;                // +0x48
    private readonly TPCsources sources;                    // +0x4c
    private readonly List<TPCgenericDevice> devices = [];   // +0x58
    private byte requester;         // +0x51 (0xFE = "fake")
    private byte activator;         // +0x52
    private byte selectSource;      // +0x53
    private byte unselectSource;    // +0x54
    private byte extra;             // +0x55
    private byte listenerIndex;     // +0x56

    /// <summary>
    /// VMT +0x68, 0x41dec44 (Create(AOwner, Debug, System, node)): only 0xC0 or 0xC1. TComponent.Create is not
    /// called. Timers UPDATE_SOURCE_USERS 600 ms and listener disconnect 2000 ms, both off.
    /// </summary>
    public TPCMLmaster(TPCsources owner, bool debug, TMLsystem system, byte node)
    {
        if (node is not ((byte)MlNode.Vm or (byte)MlNode.Am))
            throw new ArgumentException("TPCMLmaster: Illegal Master Address");
        sources = owner;
        SetDebug(debug);
        Node = node;
        this.system = system;
        ActiveSourceDefault = (byte)MlSource.NMusic;
        ActiveSourceDefaultForce = true;
        usuTimer = new TTimer { Interval = 600, Enabled = false, OnTimer = OnUsuTimer };
        disconnectTimer = new TTimer { Interval = 2000, Enabled = false, OnTimer = OnDisconnectTimer };
    }

    /// <summary>Own node 0xC0/0xC1 (field +0x50).</summary>
    public byte Node { get; }

    /// <summary>Registry "ActiveSourceDefault" (field +0x5c; BeoIpcML sets it after creating the admin).</summary>
    public byte ActiveSourceDefault { get; set; }

    /// <summary>Registry "ActiveSourceDefaultForce" (field +0x5d): link log answer always with <see cref="ActiveSourceDefault"/>.</summary>
    public bool ActiveSourceDefaultForce { get; set; }

    /// <summary>Managed devices (list +0x58).</summary>
    public IReadOnlyList<TPCgenericDevice> Devices => devices;

    /// <summary>Key refused on shutdown (event +0x60, sender = device; TPCsources 0x41deb4c).</summary>
    public event Action<TPCgenericDevice>? OnKeyDenied;

    /// <summary>0x41e17a0 / 0x41e17a8: wait time for UPDATE_SOURCE_USERS in ms (registry "TimeoutUpdSrcUsersMaster").</summary>
    public int TimeoutUpdSrcUsers { get => usuTimer.Interval; set => usuTimer.Interval = value; }

    /// <summary>0x41e17b4 / 0x41e17bc: wait time when signing off the listeners in ms (registry "TimeoutDisconListenersMaster").</summary>
    public int TimeoutDisconListeners { get => disconnectTimer.Interval; set => disconnectTimer.Interval = value; }

    /// <summary>VMT +0x54, 0x41dedb0: timer +0x44 on exactly in (1, 6), +0x48 exactly in (2, 7); then base.</summary>
    public override void SetState(byte state, byte subState)
    {
        usuTimer.Enabled = state == cStateSourceSelect && subState == cSubStateWaitUpdSrcUsers;
        disconnectTimer.Enabled = state == cStateSourceUnselect && subState == cSubStateDisconnectListeners;
        base.SetState(state, subState);
    }

    /// <summary>VMT +0x80, 0x41dedfc (name not confirmed in the original): a managed device has this source.</summary>
    public bool Administers(byte source) => devices.Any(d => d.Source == source);

    /// <summary>
    /// 0x41dee2c ("fnBOdevToPCdevInst"): managed device of this source. If missing, CrashDump and FatalError; the original
    /// then accesses nil (access violation), the rebuild returns null.
    /// </summary>
    private TPCgenericDevice FindDevice(byte source)
    {
        if (devices.FirstOrDefault(d => d.Source == source) is { } device)
            return device;
        system.CrashDump();
        TMLsystem.FatalError(this, "fnBOdevToPCdevInst: We don't administer Device 0x" + source.ToString("X2"));
        return null!;
    }

    /// <summary>VMT +0x78, 0x41def20 (name not confirmed in the original): add device; it then sends as this master to the listeners.</summary>
    public void AddDevice(TPCgenericDevice device)
    {
        if (devices.Contains(device))
            return;
        devices.Add(device);
        device.StatusToRequesterOnly = false;
        device.MasterNode = Node;
    }

    /// <summary>
    /// VMT +0x7c, 0x41def4c (name not confirmed in the original; admin on successful standby): end distributing devices and
    /// report "free" (source status kind 1), deselect all devices.
    /// </summary>
    public void StopAll()
    {
        foreach (var device in devices.ToArray())
        {
            if (device.Distributing)
            {
                device.SetDistributingKeepActivator(false);
                device.SendSourceStatus(1, 0, 1, 1, 0);
            }
            device.DeactivateLocallySelected(true);
        }
    }

    /// <summary>VMT +0x6c, 0x41df774 ("Fake_Link_Connect_Command"): SourceSelect without requester (0xFE) for own devices.</summary>
    public void Fake_Link_Connect_Command(byte source)
    {
        DebugOut("** Fake_Link_Connect_Command(" + source.ToString("X2") + ")");
        if (Administers(source))
        {
            system.StateStack.Push(new TStateRecord(this, cStateSourceSelect) { P1 = 0xFE, Activator = 0, P2 = source, P3 = 0 });
            DebugOut("** Fake SourceSelect placed on stack");
        }
        else
            DebugOut("** Fake_Link_Connect_Command: Failed (Not our device)");
    }

    /// <summary>VMT +0x74, 0x41e0128 (name not confirmed in the original): standby key to all (link 0x0F) → request 8 AllStandby.</summary>
    public void IRprocess(byte[] ir)
    {
        if ((ir[0] & 0x7F) < 2 && ir[1] == 0x0F && ir[3] == (byte)Beo4Key.Standby)
            system.StateStack.Push(new TStateRecord(this, cStateAllStandby));
    }

    /// <summary>VMT +0x84, 0x41e1770 (name not confirmed in the original): request 9 ShutDown.</summary>
    public void Shutdown() => system.StateStack.Push(new TStateRecord(this, cStateShutDown));

    /// <summary>
    /// VMT +0x88, 0x41e0174 (name not confirmed in the original, "ActivateInternalState"): start request from the stack
    /// (state, requester, trigger, source, extra).
    /// </summary>
    public void ActivateInternalState(byte state, byte requester, byte activator, byte source, byte extra)
    {
        if (IsBusy())
        {
            system.Warning(this, 0x30, "Illegal ActivateInternalState when busy");
            return;
        }
        this.requester = requester;
        if (state == cStateSourceSelect)
        {
            DebugOut("ActivateInternalState: cStateSourceSelect!");
            selectSource = source;
            this.activator = activator;
        }
        else if (state == cStateSourceUnselect)
            unselectSource = source;
        this.extra = extra;
        SetState(state, cSubStateIdle);
        Trigger(cActionBegin, 0, 0, 0);
    }

    /// <summary>VMT +0x58, 0x41e13f8 (name not confirmed in the original): step of the state machine by state.</summary>
    public override void Trigger(byte action, byte a, byte b, byte c) => StateMachineTrigger(action, a, b, c, null);

    // Like Trigger; with trigger 12 (USU Success) the original passes the listener list as P4 (pointer), here list.
    private void StateMachineTrigger(byte action, byte a, byte b, byte c, List<int>? list)
    {
        base.Trigger(action, a, b, c);
        switch (State)
        {
            case cStateIdle:
                break;
            case cStateSourceSelect:
                prStateMachineSourceSelect(action, b, c, list);
                break;
            case cStateSourceUnselect:
                prStateMachineSourceUnselect(action);
                break;
            case cStateHardStandby:
                HardStandbyStep();
                break;
            case cStateAllStandby:
                if (system.AudioLinkLog.Serve is { Active: true } serve)
                    serve.Deactivate(0, 0);
                StopAll();
                ResetState();
                system.StateStack.Next();
                break;
            case cStateShutDown:
                prStateMachineShutdown(action);
                break;
            default:
                system.Warning(this, 0x31, "TPCMLmaster.StateMachineTrigger: Illegal State #" + State);
                break;
        }
    }

    // State 6 (any trigger): remove the requester from the own link log; if it was the only one, end distributing.
    private void HardStandbyStep()
    {
        var serve = system.AudioLinkLog.Serve!;
        if (serve.Active)
        {
            if (serve.Listeners.Contains(requester))
            {
                if (serve.Listeners.Count == 1)
                    FindDevice(serve.Source).SetDistributingKeepActivator(false);
                serve.RemoveListener(requester);
            }
            else
                system.Warning(this, 0x16, "Sender of Hard Standby (0x" + requester.ToString("X2") + ") is not one of the Listeners recorded in Link Log");
        }
        else
            system.Warning(this, 0x17, "Hard Standby received from 0x" + requester.ToString("X2") + " but our Link Log is not Active");
        ResetState();
        system.StateStack.Next();
    }

    // 0x41e025c "prStateMachineSourceSelect".
    private void prStateMachineSourceSelect(byte action, byte p4, byte p5, List<int>? list)
    {
        var serve = system.AudioLinkLog.Serve!;
        var conf = system.SystemConfiguration;
        switch (SubState)
        {
            case cSubStateIdle when action == cActionBegin:
                DebugOut("** prStateMachineSourceSelect(cActionBeginProcess)");
                if (conf == 1 || serve.Active)
                {
                    DebugOut("** We administer link log ourselves!");
                    if (serve.Suspended)
                    {
                        if (requester != 0xFE)
                            serve.AddListener(requester);
                        else
                            DebugOut("** Dropped adding fake listener to our Link Log");
                        FindDevice(selectSource).SetDistributing(true, activator);
                        serve.Unsuspend(selectSource);
                        var device = FindDevice(selectSource);
                        device.SendSourceStatus(0, 0, 1, 1, 0);
                        SendLcsToListeners(selectSource, (byte)LinkConnectState.Connected);
                        SendPriToListeners(FindDevice(selectSource));
                        ResetState();
                        system.StateStack.Next();
                    }
                    else if (serve.Active && serve.Source != selectSource)
                    {
                        // First deselect the old source (request SourceUnselect at the responsible master), then select anew.
                        var r = requester;
                        var q = selectSource;
                        ResetState();
                        var nextEvent = FindDevice(selectSource).Audio ? (byte)2 : (byte)3;
                        var old = serve.Source;
                        TPCMLmaster? master = null;
                        if (sources.AudioMaster is { } am && am.Administers(old))
                            master = am;
                        else if (sources.VideoMaster is { } vm && vm.Administers(old))
                            master = vm;
                        if (master is not null)
                            system.StateStack.Push(new TStateRecord(master, cStateSourceUnselect) { P1 = Node, P2 = old, P3 = nextEvent });
                        else
                            system.Warning(this, 0x0A, "No ML Master found to unselect Source 0x" + old.ToString("X2"));
                        // The original does not set the trigger (+5) here (GetMem contents); here 0.
                        system.StateStack.Push(new TStateRecord(this, cStateSourceSelect) { P1 = r, P2 = q, P3 = 0 });
                    }
                    else
                    {
                        SetState(State, cSubStateLinkLogQuery);
                        Trigger(cActionLinkLogReady, Node, serve.Source, (byte)(serve.RecordLock ? 1 : 0));
                    }
                }
                else
                {
                    DebugOut("** Link log possibly on external master!");
                    switch (conf)
                    {
                        case 2:
                            SetState(State, cSubStateMasterExist);
                            system.MasterExist.QueryAM?.Query(this);
                            break;
                        case >= 4 and <= 7:
                            DebugOut("** Ask for VM Exist (since we want to query its Link log)!");
                            SetState(State, cSubStateMasterExist);
                            system.MasterExist.QueryVM?.Query(this);
                            break;
                        // Mode 0, 3, 8: nothing (the sequence hangs, as in the original).
                    }
                }
                break;
            case cSubStateMasterExist:
                if (action == cActionMasterExist)
                {
                    SetState(State, cSubStateLinkLogQuery);
                    if (conf is >= 4 and <= 7)
                    {
                        DebugOut("** Request LinkLog from VM!");
                        system.AudioLinkLog.Query?.RequestLinkLog(this, (byte)MlNode.Vm);
                    }
                    else
                    {
                        DebugOut("** Request LinkLog from AM!");
                        system.AudioLinkLog.Query?.RequestLinkLog(this, (byte)MlNode.Am);
                    }
                }
                else if (action == cActionMasterNoExist)
                {
                    DebugOut("** Master does not exist!");
                    system.Warning(this, 8, "AM or VM does not exist. PC should be in Configuration I?");
                    SetState(State, cSubStateLinkLogQuery);
                    Trigger(cActionLinkLogReady, 0, 0, 0);
                }
                break;
            case cSubStateLinkLogQuery:
                if (action == cActionLinkLogReady)
                    LinkLogReadyStep(serve, p4, p5);
                else if (action == cActionLinkLogFail)
                {
                    ResetState();
                    system.Warning(this, 7, "Link Log not received when attempting Source Select of " + TPCsources.SourceName(selectSource));
                    system.StateStack.Next();
                }
                break;
            case cSubStateWaitUpdSrcUsers:
                if (action == cActionUSUSuccess)
                    UsuSuccessStep(serve, list ?? []);
                else if (action == cActionUSUFail)
                {
                    system.Warning(this, 9, "UPDATE_SOURCE_USERS telegram NOT received when disconnecting listener during Source Select of "
                        + TPCsources.SourceName(selectSource));
                    ResetState();
                    system.StateStack.Next();
                }
                break;
        }
    }

    // Substate 3, trigger 5: P4 = source in the foreign link log, P5 = RecordLock.
    private void LinkLogReadyStep(TAudioLinkLogServe serve, byte source, byte recordLock)
    {
        if (source == 0)
        {
            // No foreign link log: create own one with the requester and distribute.
            List<int> listeners = [requester];
            serve.Activate(FindDevice(selectSource).Source, false, listeners);
            var device = FindDevice(selectSource);
            device.SetDistributing(true, activator);
            device.SendSourceStatus(0, 0, 1, 1, 0);
            SendLcsToListeners(selectSource, (byte)LinkConnectState.Connected);
            SendPriToListeners(FindDevice(selectSource));
            ResetState();
            system.StateStack.Next();
        }
        else if (recordLock == 0)
        {
            if (serve.Active)
            {
                if (requester != 0xFE)
                {
                    serve.AddListener(requester);
                    SendLinkConnectStatus(requester, selectSource, (byte)LinkConnectState.Connected, 0, 0);
                    FindDevice(selectSource).SendPriSystemStatus(requester);
                }
                else
                    DebugOut("** Dropped adding to LinkLog and sending LINK_CONNECT_STATUS/CONNECTED_SIGNAL to fake listener");
                if (sources.HasReactivateFromML)
                {
                    var device = FindDevice(selectSource);
                    if (activator == 2)
                    {
                        device.SetActivator(2);
                        DebugOut("Timer Activated source triggers a ReactivateFromML-event");
                    }
                    else
                        device.SetActivator(0);
                    sources.DoReactivateFromML(FindDevice(serve.Source));
                }
                ResetState();
                system.StateStack.Next();
            }
            else
            {
                // Foreign source in the link log: sign off there and wait for UPDATE_SOURCE_USERS.
                SetState(State, cSubStateWaitUpdSrcUsers);
                var nextEvent = FindDevice(selectSource).Audio ? (byte)2 : (byte)3;
                prTGtrxDisconnectSource(source, nextEvent, selectSource);
            }
        }
        else
        {
            // RecordLock: recording in progress, reject selection.
            if (requester != 0xFE)
                SendLinkConnectStatus(requester, selectSource, (byte)LinkConnectState.Rejected, 0, 0x0060);
            ResetState();
            system.StateStack.Next();
        }
    }

    // Substate 6, trigger 12: listener list from UPDATE_SOURCE_USERS without the masters, plus requester, own link log.
    private void UsuSuccessStep(TAudioLinkLogServe serve, List<int> list)
    {
        var removed = false;
        var conf = system.SystemConfiguration;
        if (conf is 2 or (>= 4 and <= 7))
        {
            // As in the original the index is incremented even after deleting (the following entry is skipped).
            for (var i = 0; i < list.Count; i++)
            {
                if ((conf == 2 && (byte)list[i] == (byte)MlNode.Vm) || (conf is 2 or (>= 4 and <= 7) && (byte)list[i] == (byte)MlNode.Am))
                {
                    list.RemoveAt(i);
                    removed = true;
                }
            }
        }
        if (requester != 0xFE)
        {
            if (!list.Contains(requester))
                list.Add(requester);
        }
        else
            DebugOut("** Dropped adding fake listener to LinkLog (2)");
        serve.Activate(selectSource, false, list);
        var device = FindDevice(selectSource);
        device.SetDistributing(true, activator);
        if (removed)
            device.ActivateLocallySelected(0);
        device.SendSourceStatus(0, 0, 1, 1, 0);
        SendLcsToListeners(selectSource, (byte)LinkConnectState.Connected);
        SendPriToListeners(FindDevice(selectSource));
        ResetState();
        system.StateStack.Next();
    }

    // 0x41e0db0 "prStateMachineSourceUnselect": sign off listeners one after another with LINK_CONNECT_STATUS(DISCONNECTED),
    // then suspend or sign off the link log and end distributing.
    private void prStateMachineSourceUnselect(byte action)
    {
        var serve = system.AudioLinkLog.Serve!;
        switch (SubState)
        {
            case cSubStateIdle when action == cActionBegin:
                if (serve.Active)
                {
                    listenerIndex = 0;
                    SetState(State, cSubStateDisconnectListeners);
                    Trigger(cActionDisconnectNext, 0, 0, 0);
                }
                else
                {
                    system.Warning(this, 0x0C, "Source Unselect of " + TPCsources.SourceName(unselectSource) + " since Link Log is inactive");
                    ResetState();
                    system.StateStack.Next();
                }
                break;
            case cSubStateDisconnectListeners when action == cActionDisconnectNext:
                if (listenerIndex < serve.Listeners.Count)
                {
                    SendLinkConnectStatus((byte)serve.Listeners[listenerIndex], serve.Source, (byte)LinkConnectState.Replaced, extra, 0);
                    listenerIndex++;
                }
                else
                {
                    if (system.SystemConfiguration == 1 || requester == Node)
                        serve.Suspend();
                    else
                        serve.Deactivate(requester, Node);
                    sources.FindBySource(unselectSource)!.SetDistributingKeepActivator(false);
                    ResetState();
                    system.StateStack.Next();
                }
                break;
            case cSubStateDisconnectListeners when action == cActionDisconnectFail:
                system.Warning(this, 0x0B, "Listener Disconnect failed during Source Unselect of " + TPCsources.SourceName(unselectSource)
                    + " due to missing SOFT STANDBY response to LINK_CONNECT_STATUS(DISCONNECTED_SIGNAL).");
                SetState(State, cSubStateIdle);
                SetState(State, cSubStateDisconnectListeners);
                Trigger(cActionDisconnectNext, 0, 0, 0);
                break;
        }
    }

    // 0x41e108c "TPCMLmaster.prStateMachineShutdown": with key send STANDBY(SIGNAL_TERMINATED) to all listeners, clear
    // link log, end distributing and report "free".
    private void prStateMachineShutdown(byte action)
    {
        DebugOut("TPCMLmaster.prStateMachineShutdown");
        var serve = system.AudioLinkLog.Serve!;
        switch (SubState)
        {
            case cSubStateIdle when action == cActionBegin:
                if (serve.Active && Administers(serve.Source))
                {
                    SetState(State, cSubStateKeyTransfer);
                    system.FunctionKey.RequestKey(this);
                }
                else
                {
                    ResetState();
                    system.StateStack.Next();
                }
                break;
            case cSubStateKeyTransfer:
                if (action == cActionKeyGranted)
                {
                    DebugOut("Key Granted (1)");
                    if (serve.Active)
                    {
                        DebugOut("Sending STANDBY(SIGNAL_TERMINATED) to " + serve.Listeners.Count + " listeners");
                        var listeners = serve.Listeners.ToArray();
                        for (var i = 0; i < listeners.Length; i++)
                        {
                            DebugOut(i.ToString());
                            sources.SendStandbyTerminated((byte)listeners[i], Node, serve.Source);
                        }
                        var source = serve.Source;
                        DebugOut("Clear Link Log");
                        serve.Deactivate(0, 0);
                        var device = FindDevice(source);
                        if (device.Distributing)
                        {
                            DebugOut("Stop Distributing");
                            device.SetDistributingKeepActivator(false);
                            DebugOut("Transmit SOURCE_SYSTEM_STATUS to ALL_SOURCE_USERS");
                            device.SendSourceStatus(1, 0, 1, 1, 0);
                        }
                    }
                    DebugOut("ReleaseKey");
                    system.FunctionKey.ReleaseKey(this);
                }
                ResetState();
                system.StateStack.Next();
                if (action == cActionKeyDenied && serve.Source != 0)
                {
                    var device = FindDevice(serve.Source);
                    device.DoStatus();
                    if (OnKeyDenied is { } handler)
                        handler(FindDevice(serve.Source));
                }
                break;
        }
    }

    private void OnUsuTimer()
    {
        // 0x41e1730.
        usuTimer.Enabled = false;
        Trigger(cActionUSUFail, 0, 0, 0);
    }

    private void OnDisconnectTimer()
    {
        // 0x41e1750.
        disconnectTimer.Enabled = false;
        Trigger(cActionDisconnectFail, 0, 0, 0);
    }

    // ---- Telegrams ----

    /// <summary>0x41defbc "prTGtrxLINK_CONNECT_STATUS": connection status (0x44) to <paramref name="destination"/>.</summary>
    public void SendLinkConnectStatus(byte destination, byte source, byte type, byte p5, ushort p6)
    {
        var telegram = LinkConnectStatusTelegram(destination, Node, source, type, p5, p6);
        if (telegram is null)
        {
            system.CrashDump();
            TMLsystem.FatalError(this, "prTGtrxLINK_CONNECT_STATUS: Invalid ConnectType");
            telegram = LinkConnectStatusTelegram(destination, Node, source, type, p5, p6, baseOnly: true)!;
        }
        system.SendMl(telegram);
    }

    /// <summary>
    /// Telegram of <see cref="SendLinkConnectStatus"/>. Type 5 (CONNECTED) for video sources 26 bytes, otherwise 20; type 7
    /// (DISCONNECTED) 20 bytes; type 9 (REJECTED) 18 bytes with reason <paramref name="p6"/>. Other type: null (the original
    /// then sends the reason field). Name not confirmed in the original.
    /// </summary>
    public static byte[]? LinkConnectStatusTelegram(byte destination, byte sender, byte source, byte type, byte p5, ushort p6,
        bool baseOnly = false)
    {
        byte[] t = [destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, (byte)MlPayload.LinkConnectStatus, 0x08, type, 0x02, source, 0x00, 0x02, 0x01, 0x00, p5,
            0x00, 0x00, 0x00];
        if (!baseOnly)
        {
            switch (type)
            {
                case (byte)LinkConnectState.Connected when (MlSource)source is MlSource.VTuner1 or MlSource.VTape1 or MlSource.VSat1 or MlSource.VCd1 or MlSource.VAux1 or MlSource.VCamera or MlSource.VCamcorder or MlSource.VDoorCamera or MlSource.VPc1:
                    Array.Resize(ref t, 0x1A);
                    t[8] = 0x0E;
                    t[0x0E] = 1;
                    t[0x0F] = 0;
                    t[0x10] = 0;
                    t[0x11] = 0;
                    t[0x12] = 0;
                    t[0x13] = 0;
                    t[0x14] = 2;
                    t[0x15] = 0;
                    t[0x16] = 0;
                    t[0x17] = 0;
                    break;
                case (byte)LinkConnectState.Connected:
                    break;
                case (byte)LinkConnectState.Replaced:
                    t[8] = 0x08;
                    t[0x0E] = 1;
                    t[0x0F] = 0;
                    t[0x10] = p5;
                    t[0x11] = 0;
                    break;
                case (byte)LinkConnectState.Rejected:
                    Array.Resize(ref t, 0x12);
                    t[8] = 0x06;
                    t[0x0E] = (byte)(p6 >> 8);
                    t[0x0F] = (byte)p6;
                    break;
                default:
                    return null;
            }
        }
        t[^2] = TPCsources.Sum(t, t.Length - 2);
        t[^1] = 0;
        return t;
    }

    /// <summary>0x41df290 (name not confirmed in the original): LINK_CONNECT_STATUS to every listener of the own link log.</summary>
    private void SendLcsToListeners(byte source, byte type)
    {
        foreach (var listener in system.AudioLinkLog.Serve!.Listeners.ToArray())
            SendLinkConnectStatus((byte)listener, source, type, 0, 0);
    }

    /// <summary>0x41df2e4 (name not confirmed in the original): system status of the device to every listener.</summary>
    private void SendPriToListeners(TPCgenericDevice device)
    {
        foreach (var listener in system.AudioLinkLog.Serve!.Listeners.ToArray())
            device.SendPriSystemStatus((byte)listener);
    }

    /// <summary>
    /// 0x41df33c "prTGtrxDisconnectSource" ("** Transmitting LINK_CONNECT_COMMAND / DISCONNECT_SIGNAL"): sign off the source
    /// at the master of the foreign link log.
    /// </summary>
    private void prTGtrxDisconnectSource(byte source, byte nextEvent, byte p)
    {
        DebugOut("** Transmitting LINK_CONNECT_COMMAND / DISCONNECT_SIGNAL");
        var telegram = DisconnectSourceTelegram(system.SystemConfiguration, Node, source, nextEvent, p);
        if (nextEvent is not (2 or 3))
        {
            system.CrashDump();
            TMLsystem.FatalError(this, "prTGtrxDisconnectSource: Invalid NextEvent");
        }
        system.SendMl(telegram);
    }

    /// <summary>
    /// Telegram of prTGtrxDisconnectSource (name not confirmed in the original): LINK_CONNECT_COMMAND (0x44, byte 9 = 3) to
    /// 0xC1 (mode 2, 3, 7), 0xC0 (4, 5, 6, 8) or 0x00. NextEvent 2: 20 bytes, 3: 25 bytes with source <paramref name="p"/>;
    /// otherwise 19 bytes (as in the original, then too with checksum at byte 17).
    /// </summary>
    public static byte[] DisconnectSourceTelegram(int systemConfiguration, byte sender, byte source, byte nextEvent, byte p)
    {
        byte destination = systemConfiguration switch
        {
            2 or 3 or 7 => (byte)MlNode.Am,
            4 or 5 or 6 or 8 => (byte)MlNode.Vm,
            _ => 0x00,
        };
        byte[] t = [destination, sender, 0x01, (byte)MlTelegramType.CommandB, 0x00, 0x00, 0x00, (byte)MlPayload.LinkConnectStatus, 0x08, (byte)LinkConnectState.Disconnect, 0x02, source, 0x00, 0x02, 0x01, 0x00,
            nextEvent, 0x00, 0x00];
        switch (nextEvent)
        {
            case 2:
                Array.Resize(ref t, 0x14);
                t[8] = 0x08;
                t[0x11] = 0;
                break;
            case 3:
                Array.Resize(ref t, 0x19);
                t[8] = 0x0D;
                t[0x11] = 1;
                t[0x12] = 0;
                t[0x13] = 0;
                t[0x14] = 0;
                t[0x15] = 2;
                t[0x16] = p;
                break;
        }
        t[^2] = TPCsources.Sum(t, t.Length - 2);
        t[^1] = 0;
        return t;
    }

    /// <summary>0x41df614 (name not confirmed in the original): answer to the link log query (payload 0x30), without source 12 bytes.</summary>
    private void SendLinkLogAnswer(byte destination, byte source) =>
        system.SendMl(LinkLogAnswerTelegram(destination, Node, source));

    /// <summary>Telegram of 0x41df614. Name not confirmed in the original.</summary>
    public static byte[] LinkLogAnswerTelegram(byte destination, byte sender, byte source) =>
        source == 0
            ? MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, (byte)MlPayload.ActiveSourceLog, 0x00, 0x04])
            : MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, (byte)MlPayload.ActiveSourceLog, 0x02, 0x06, 0x08, source]);

    /// <summary>Answer to RECORD_COMMAND: RECORDING_IMPOSSIBLE (0x24, byte 13 = 0x20). Name not confirmed in the original.</summary>
    public static byte[] RecordingImpossibleTelegram(byte destination, byte sender, byte a, byte b) =>
        MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, 0x24, 0x04, 0x04, 0x01, a, b, 0x20]);

    /// <summary>VMT +0x70, 0x41df8ec (name not confirmed in the original): telegrams to this master.</summary>
    public void TGprocess(byte[] tg)
    {
        var l = tg.Length;
        if (DebugEnabled)
            DebugOut("** TPCMLmaster. Processing received TG: " + string.Join(" ", tg.Select(b => b.ToString("X2"))));
        var stack = system.StateStack;
        // Standby to all.
        if (At(tg, 0) == (byte)MlNode.All && At(tg, 3) == (byte)MlTelegramType.CommandA && At(tg, 6) == 0 && At(tg, 7) == (byte)MlPayload.StandbyHard && At(tg, 9) == 1)
            stack.Push(new TStateRecord(this, cStateAllStandby) { P1 = At(tg, 1) });
        if (At(tg, 0) != Node)
            return;
        // HARD STANDBY of a listener.
        if (l >= 10 && tg[3] == (byte)MlTelegramType.CommandA && tg[6] == 0 && tg[7] == (byte)MlPayload.StandbyHard && tg[8] >= 1 && tg[9] == 2 && At(tg, 10) == 1)
            stack.Push(new TStateRecord(this, cStateHardStandby) { P1 = tg[1] });
        // RECORD_COMMAND.
        if (l >= 11 && tg[3] == (byte)MlTelegramType.CommandB && tg[6] == 0 && tg[7] == 0x25 && tg[8] >= 2 && tg[9] == 1)
        {
            if (DebugEnabled)
                DebugOut("RECORD_COMMAND_1 received. Replying RECORDING_IMPOSSIBLE");
            system.SendMl(RecordingImpossibleTelegram(tg[1], Node, At(tg, 11), At(tg, 12)));
        }
        // LINK_CONNECT_COMMAND.
        if (l >= 11 && tg[3] == (byte)MlTelegramType.CommandB && tg[6] == 0 && tg[7] == (byte)MlPayload.SourceRequest && tg[8] >= 2 && tg[9] == 1)
        {
            DebugOut("** LINK_CONNECT_COMMAND received");
            var source = At(tg, 11);
            if (Administers(source))
            {
                DebugOut("** We administer device to distribute");
                if (devices.FirstOrDefault(d => d.Source == source) is { } device)
                    device.LinkConnectSender = tg[1];
                byte recordActivator = 0;
                var position = At(tg, 12);
                if (position is not (0 or 0xFF) || At(tg, 18) == 0x0C)
                {
                    recordActivator = 2;
                    Trace.WriteLine("pStackElement^.Activator := cDevActTimer");
                    if (sources.FindBySource(source) is { } pc)
                    {
                        pc.PositionStore = position;
                        Trace.WriteLine("Update PositionStore with: " + position);
                    }
                    else
                        Trace.WriteLine("During updatating PostionStore - no device found!");
                }
                stack.Push(new TStateRecord(this, cStateSourceSelect) { P1 = tg[1], Activator = recordActivator, P2 = source, P3 = 0 });
                DebugOut("** SourceSelect placed on stack");
            }
            else
            {
                DebugOut("** We dont administer device to distribute");
                SendLinkConnectStatus(tg[1], source, (byte)LinkConnectState.Rejected, 0, 0x0020);
            }
        }
        // LINK_CONNECT_COMMAND / DISCONNECT of an own device.
        if (l >= 11 && tg[3] == (byte)MlTelegramType.CommandB && tg[6] == 0 && tg[7] == (byte)MlPayload.LinkConnectStatus && tg[8] >= 2 && tg[9] == (byte)LinkConnectState.Disconnect && Administers(At(tg, 11)))
        {
            FindDevice(tg[11]).SetDistributingKeepActivator(false);
            stack.Push(new TStateRecord(this, cStateSourceUnselect) { P1 = tg[1], P2 = tg[11], P3 = At(tg, 16) });
        }
        // UPDATE_SOURCE_USERS (Assumption based on the trigger name) during selection.
        if (State == cStateSourceSelect && SubState == cSubStateWaitUpdSrcUsers && l >= 11 && tg[3] == (byte)MlTelegramType.CommandA && tg[6] == 0
            && tg[7] == 0x1C && tg[8] >= 2 && tg[9] == 1 && tg[10] == 1)
        {
            List<int> list = [];
            for (var i = 11; i <= 11 + tg[8] - 2; i++)
                list.Add(At(tg, i));
            StateMachineTrigger(cActionUSUSuccess, tg[10], 0, 0, list);
        }
        // STANDBY (0x10/0x11, byte 9 = 3) of a listener.
        if (l >= 12 && tg[3] == (byte)MlTelegramType.CommandA && tg[6] == 0 && (MlPayload)tg[7] is MlPayload.StandbySoft or MlPayload.StandbyHard && tg[8] >= 1 && tg[9] == 3 && tg[10] == 1)
        {
            if (State == cStateSourceUnselect && SubState == cSubStateDisconnectListeners)
            {
                if (tg[12] == 1 && system.AudioLinkLog.Serve is { Active: true } serve)
                    serve.RemoveListener(tg[1]);
                Trigger(cActionDisconnectNext, 0, 0, 0);
            }
            else if (tg[12] == 1)
                stack.Push(new TStateRecord(this, cStateHardStandby) { P1 = tg[1] });
        }
        // Link log query to this master.
        if (l >= 10 && tg[3] == (byte)MlTelegramType.CommandB && tg[6] == 0 && tg[7] == (byte)MlPayload.ActiveSourceLog && tg[9] == 2)
        {
            var conf = system.SystemConfiguration;
            if (conf == 2)
                SendLinkLogAnswer(tg[1], 0);
            else if (conf is >= 4 and <= 6)
            {
                var q = sources.SourceOfLocallySelected();
                SendLinkLogAnswer(tg[1], Administers(q) ? q : (byte)0);
            }
            else
            {
                byte q;
                if (ActiveSourceDefaultForce)
                    q = ActiveSourceDefault;
                else
                {
                    q = sources.SourceOfLocallySelected();
                    if (q == 0)
                        q = ActiveSourceDefault;
                }
                SendLinkLogAnswer(tg[1], Administers(q) ? q : (byte)0);
            }
        }
    }

    private static byte At(byte[] d, int i) => TPCsources.At(d, i);
}

/// <summary>
/// Original: unit PCsrc, class TPCSLhandler (method table 0x41dd4a0, parent TMLServerBaseComponentWithState, size 0x60) –
/// the PC as a source for SOURCE_CONNECT_COMMAND to node 0xC2 (Assumption: "Source Link"): N.MUSIC, N.RADIO,
/// navigator. Distributes without its own link log; status goes to the requester.
/// </summary>
public sealed class TPCSLhandler : TMLServerBaseComponentWithState
{
    private readonly TMLsystem system;                      // +0x48
    private readonly TPCsources sources;                    // +0x4c
    private readonly TMLserverSettings registry;
    private readonly List<TPCgenericDevice> devices = [];   // +0x54

    /// <summary>
    /// VMT +0x68, 0x41e17c8 (Create(AOwner, System)): node 0xC2; PictureFormat and KeepAspectRatio from the registry
    /// (0x41e26ec). No TComponent.Create, no SetDebug. <paramref name="registry"/> is rebuild-specific.
    /// </summary>
    public TPCSLhandler(TPCsources owner, TMLsystem system, TMLserverSettings registry)
    {
        sources = owner;
        this.system = system;
        this.registry = registry;
        Node = 0xC2;
        ReadScreenSettings();
    }

    /// <summary>Field +0x50, always 0xC2.</summary>
    public byte Node { get; }

    /// <summary>Registry "PictureFormat" (field +0x40, default 1).</summary>
    public int PictureFormat { get; private set; }

    /// <summary>Registry "KeepAspectRatio" (field +0x44, default 1).</summary>
    public int KeepAspectRatio { get; private set; }

    /// <summary>Managed devices (list +0x54).</summary>
    public IReadOnlyList<TPCgenericDevice> Devices => devices;

    /// <summary>Key refused on shutdown (event +0x58, sender = device; TPCsources 0x41deb4c).</summary>
    public event Action<TPCgenericDevice>? OnKeyDenied;

    /// <summary>
    /// 0x41e26ec (name not confirmed in the original; also TSystem 0x4207d0a): HKCU Software\Bang &amp; Olufsen\BeoLinkMedia
    /// "PictureFormat" and "KeepAspectRatio" (0x41c7db4, missing → write 1).
    /// </summary>
    public void ReadScreenSettings()
    {
        PictureFormat = registry.RegReadInt(TMLserverSettings.BeoLinkMedia, "PictureFormat", 1);
        KeepAspectRatio = registry.RegReadInt(TMLserverSettings.BeoLinkMedia, "KeepAspectRatio", 1);
    }

    /// <summary>VMT +0x84, 0x41e1854 (name not confirmed in the original): a managed device has this source ("Childtest: n").</summary>
    public bool Administers(byte source)
    {
        for (var i = 0; i < devices.Count; i++)
        {
            Trace.WriteLine("Childtest: " + i);
            if (devices[i].Source == source)
                return true;
        }
        return false;
    }

    /// <summary>0x41e190c ("fnBOdevToPCdevInst"): managed device; if missing, FatalError and null (original: access violation).</summary>
    private TPCgenericDevice FindDevice(byte source)
    {
        if (devices.FirstOrDefault(d => d.Source == source) is { } device)
            return device;
        system.CrashDump();
        TMLsystem.FatalError(this, "fnBOdevToPCdevInst: Device 0x" + source.ToString("X2") + " is not administered by us");
        return null!;
    }

    /// <summary>VMT +0x7c, 0x41e1a18 (name not confirmed in the original): add device; it sends as 0xC2 only to the requester.</summary>
    public void AddDevice(TPCgenericDevice device)
    {
        if (devices.Contains(device))
            return;
        devices.Add(device);
        device.StatusToRequesterOnly = true;
        device.MasterNode = 0xC2;
    }

    /// <summary>VMT +0x80, 0x41e1acc (name not confirmed in the original): like TPCMLmaster.StopAll.</summary>
    public void StopAll()
    {
        foreach (var device in devices.ToArray())
        {
            if (device.Distributing)
            {
                device.SetDistributingKeepActivator(false);
                device.SendSourceStatus(1, 0, 1, 1, 0);
            }
            device.DeactivateLocallySelected(true);
        }
    }

    /// <summary>
    /// 0x41e1a44 (name not confirmed in the original): standby message (0x10, byte 9 = 5) to the requester, only with registry
    /// "TXStandbyOnClose" = 1 (0x41e2770, default 0).
    /// </summary>
    private void SendStandbyOnClose(byte destination, byte source)
    {
        if (registry.RegReadInt(TMLserverSettings.BeoLinkPC, "TXStandbyOnClose", 0) != 1)
            return;
        system.SendMl(MasterLinkTelegram.Finish([destination, 0xC2, 0x01, (byte)MlTelegramType.Status, 0x00, source, 0x00, (byte)MlPayload.StandbySoft, 0x01, 0x05, 0x02]));
    }

    /// <summary>0x41e1b28 (name not confirmed in the original): SOURCE_CONNECT_STATUS (0x6C, byte 9 = 8), 13 bytes.</summary>
    public static byte[] SourceConnectStatusTelegram(byte destination, byte source, byte p) =>
        MasterLinkTelegram.Finish([destination, 0xC2, 0x01, (byte)MlTelegramType.Status, 0x00, source, 0x00, 0x6C, 0x01, 0x08, p]);

    /// <summary>0x41e1b9c (name not confirmed in the original): SOURCE_CONNECT_STATUS with signal type, 14 bytes (P2, P3 unused).</summary>
    public static byte[] SourceConnectStatusTelegram(byte destination, byte source, byte p1, byte p4) =>
        MasterLinkTelegram.Finish([destination, 0xC2, 0x01, (byte)MlTelegramType.Status, 0x00, source, 0x00, 0x6C, 0x02, 0x08, p1, p4]);

    /// <summary>0x41e2160 (name not confirmed in the original): source of the first distributing own device, otherwise 0.</summary>
    public byte SourceOfDistributing() => devices.FirstOrDefault(d => d.Distributing)?.Source ?? 0;

    /// <summary>
    /// 0x41e24ec (name not confirmed in the original): picture format for the code of the connect telegram (byte 17) and
    /// PictureFormat; Keep = KeepAspectRatio.
    /// </summary>
    public void ScreenFormat(byte code, out byte format, out byte keep)
    {
        keep = (byte)KeepAspectRatio;
        format = code switch
        {
            0 or 1 or 2 or 4 or 5 or 6 => (byte)(PictureFormat == 2 ? 4 : 2),
            3 => (byte)(PictureFormat is 0 or 1 ? 2 : 4),
            _ => 2,
        };
    }

    /// <summary>VMT +0x6c, 0x41e1c14 (name not confirmed in the original): standby to all, STANDBY to 0xC2, SOURCE_CONNECT_COMMAND.</summary>
    public void TGprocess(byte[] tg)
    {
        if (At(tg, 0) == (byte)MlNode.All && At(tg, 3) == (byte)MlTelegramType.CommandA && At(tg, 6) == 0 && At(tg, 7) == (byte)MlPayload.StandbyHard && At(tg, 9) == 1)
            StopAll();
        if (At(tg, 0) == Node && At(tg, 2) == 1 && At(tg, 3) == (byte)MlTelegramType.CommandA && At(tg, 5) == 0 && At(tg, 6) == 0 && At(tg, 7) == (byte)MlPayload.StandbySoft
            && At(tg, 8) == 0 && At(tg, 9) == 3 && Administers(At(tg, 4)))
            FindDevice(tg[4]).SetDistributingKeepActivator(false);
        if (At(tg, 0) != Node || At(tg, 3) != (byte)MlTelegramType.CommandB || At(tg, 6) != 0 || At(tg, 7) != 0x6C || At(tg, 9) != 1 || !Administers(At(tg, 4)))
            return;
        var source = tg[4];
        var device = FindDevice(source);
        if (tg[8] < 0x0B)
        {
            var was = device.Distributing;
            device.Requester = tg[1];
            var timerPlay = false;
            var position = At(tg, 12);
            if (device.PositionFromConnect && position is not (0 or 0xFF))
            {
                device.SetPosition(position);
                device.PositionStore = position;
                timerPlay = true;
            }
            var timer = At(tg, 18) == 0x0C || timerPlay;
            if (timer)
            {
                Trace.WriteLine("SL-ACTIVATION TIMER-PLAY");
                device.SetDistributing(true, 2);
            }
            else
            {
                Trace.WriteLine("SL-ACTIVATION WE DONT KNOW");
                device.SetDistributing(true, 0);
            }
            if (was && sources.HasReactivateFromML)
            {
                device.SetActivator(timer ? (byte)2 : (byte)0);
                sources.DoReactivateFromML(device);
            }
            system.SendMl(SourceConnectStatusTelegram(device.Requester, source, 1));
            device.SendSourceStatus(0, 0, 1, 1, 0);
            device.SendPriSystemStatus(device.Requester);
            device.SlNavigatorValue = 0;
            device.ScreenFormat = 0;
            device.WantedSignal = 0xFF;
        }
        else
        {
            var connectType = At(tg, 20);
            if (connectType == 4)
            {
                ScreenFormat(At(tg, 17), out var format, out var keep);
                byte signal, mode;
                if (tg[8] >= 0x10)
                {
                    signal = TPCgenericDevice.WantedSignalType(registry, At(tg, 25));
                    if (device.WantedSignal == signal)
                    {
                        mode = 1;
                        device.WantedSignalChanged = 0;
                    }
                    else
                    {
                        device.WantedSignal = signal;
                        mode = 3;
                        device.WantedSignalChanged = 1;
                    }
                }
                else
                {
                    signal = 0xFF;
                    mode = 1;
                    device.WantedSignal = 0xFF;
                    device.WantedSignalChanged = 0xFF;
                }
                var was = device.Distributing;
                device.Requester = tg[1];
                device.SlNavigatorValue = At(tg, 16);
                device.ScreenFormat = format;
                device.SetDistributingKeepActivator(true);
                if (was && sources.HasReactivateFromML)
                    sources.DoReactivateFromML(device);
                device.SetNavState(At(tg, 16));
                system.SendMl(SourceConnectStatusTelegram(device.Requester, source, 1, signal));
                device.SendSourceStatus(0, format, keep, mode, device.GetSpeakerMode());
                Trace.WriteLine("NU HAR VI SENDT DET AKTELELL TELEGRAM !!!!1");
                device.SendPriSystemStatus(device.Requester);
                var position = At(tg, 12);
                if (device.PositionFromConnect && position is not (0 or 0xFF))
                    device.SetPosition(position);
            }
            if (connectType == 2)
            {
                byte format = 0; // In this branch the original does not compute ScreenFormat (stack contents).
                Trace.WriteLine("RX:SL_CONNECT_COMMAND: SlConnectType=" + connectType + ",ScreenFormat=" + format + " received");
                Trace.WriteLine("THIS IS NOT IMPLEMENTED YET");
            }
        }
    }

    /// <summary>VMT +0x70, 0x41e2118 (name not confirmed in the original): standby key to all → request 8 AllStandby.</summary>
    public void IRprocess(byte[] ir)
    {
        if ((ir[0] & 0x7F) == 0 && ir[1] == 0x0F && ir[3] == (byte)Beo4Key.Standby)
            system.StateStack.Push(new TStateRecord(this, cStateAllStandby));
    }

    /// <summary>VMT +0x74, 0x41e21d0 (name not confirmed in the original): start request from the stack.</summary>
    public void ActivateInternalState(byte state)
    {
        if (IsBusy())
        {
            system.Warning(this, 0x30, "Illegal ActivateInternalState when busy");
            return;
        }
        SetState(state, cSubStateIdle);
        Trigger(cActionBegin, 0, 0, 0);
    }

    /// <summary>VMT +0x78, 0x41e21a0 (name not confirmed in the original): request 9 ShutDown.</summary>
    public void Shutdown() => system.StateStack.Push(new TStateRecord(this, cStateShutDown));

    /// <summary>
    /// VMT +0x58, 0x41e2244 ("TPCSLhandler.prStateMachineTrigger"): states 8 and 9 – with key report the end to the
    /// requester (with "TXStandbyOnClose") and end distributing.
    /// </summary>
    public override void Trigger(byte action, byte a, byte b, byte c)
    {
        DebugOut("TPCSLhandler.prStateMachineTrigger");
        if (State == cStateIdle)
            return;
        if (State is not (cStateAllStandby or cStateShutDown))
        {
            system.Warning(this, 0x31, "TPCSLhandler.StateMachineTrigger: Illegal State #" + State);
            return;
        }
        switch (SubState)
        {
            case cSubStateIdle when action == cActionBegin:
                if (SourceOfDistributing() != 0)
                {
                    SetState(State, cSubStateKeyTransfer);
                    system.FunctionKey.RequestKey(this);
                }
                else
                {
                    ResetState();
                    system.StateStack.Next();
                }
                break;
            case cSubStateKeyTransfer:
                byte source = 0;
                if (action == cActionKeyGranted)
                {
                    Trace.WriteLine("PCSLHandler: prStateMachineTrigger(cSubStateKeyTransfer: cActionKeyGranted)");
                    source = SourceOfDistributing();
                    if (source != 0)
                    {
                        Trace.WriteLine("PCSLHandler: DistributingSource=" + source);
                        SendStandbyOnClose(FindDevice(source).Requester, SourceOfDistributing());
                        FindDevice(source).SetDistributingKeepActivator(false);
                    }
                    system.FunctionKey.ReleaseKey(this);
                }
                ResetState();
                system.StateStack.Next();
                if (action == cActionKeyDenied)
                {
                    source = SourceOfDistributing();
                    if (source != 0)
                    {
                        FindDevice(source).DoStatus();
                        OnKeyDenied?.Invoke(FindDevice(source));
                    }
                }
                break;
        }
    }

    private static byte At(byte[] d, int i) => TPCsources.At(d, i);
}
