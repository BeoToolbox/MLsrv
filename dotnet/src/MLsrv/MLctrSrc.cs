namespace MLsrv;

/// <summary>
/// Original: unit MLctrSrc, class TMLcentralSources (method table 0x41d969c, parent TMLServerBaseComponentWithState,
/// size 0xE8) – creates the devices of the Master Link sources and the ListenIn device, distributes telegrams and IR to
/// them, passes on requests of the state stack and reports their events (sender = device) to the admin.
/// Names of methods, properties and events not confirmed in the original.
/// </summary>
public sealed class TMLcentralSources : TMLServerBaseComponentWithState
{
    private readonly TMLsystem system;          // +0x40
    private readonly List<TMLgenericDevice> devices = []; // +0x48

    // Field +0x4d blocks signing off the other devices (0x41da027); it is written neither in the unit nor in the
    // admin (Assumption: always 0).
    private readonly bool keepOthers = false;

    /// <summary>
    /// VMT +0x68, 0x41d9764 (Owner omitted; the admin owns the object). <paramref name="internetSwitch"/> is the
    /// admin's parameter (registry "InternetSwitch", field +0x4c, not read in the unit). Video devices exist with
    /// every SystemConfiguration except 2.
    /// </summary>
    public TMLcentralSources(byte internetSwitch, TMLsystem? system)
    {
        this.system = system ?? throw new ArgumentException("TMLcentralSources.MLsystem has not been assigned");
        InternetSwitch = internetSwitch;
        Radio = Add(new TMLradioDevice(this, system));
        Cd = Add(new TMLcdDevice(this, system));
        Atape = Add(new TMLatapeDevice(this, system));
        Aaux = Add(new TMLaauxDevice(this, system));
        Nradio = Add(new TMLnradioDevice(this, system));
        Nmusic = Add(new TMLnmusicDevice(this, system));
        if (system.SystemConfiguration is 1 or (>= 3 and <= 8))
        {
            Tv = Add(new TMLtvDevice(this, system));
            Vtape = Add(new TMLvtapeDevice(this, system));
            Vtape2 = Add(new TMLvtape2Device(this, system));
            Vaux = Add(new TMLvauxDevice(this, system));
            Sat = Add(new TMLsatDevice(this, system));
            Dvd = Add(new TMLdvdDevice(this, system));
            DoorCamera = Add(new TMLdoorCameraDevice(this, system));
        }
        ListenIn = new TMLlistenInDevice(this, system);
        foreach (var device in devices)
        {
            device.OnActiveChange += DeviceActiveChange;
            device.OnMuteByMaster += DeviceMuteByMaster;
            device.OnReplaced += DeviceReplaced;
            device.OnStateChange += DeviceStateChange;
            device.OnStandby += DeviceStandby;
            device.OnReselected += DeviceReselected;
            device.OnHardStandbyFail += DeviceHardStandbyFail;
            device.OnConnectionChange += DeviceConnectionChange;
            device.OnSelectRejected += DeviceSelectRejected;
            device.OnNetSourceReplaced += DeviceNetSourceReplaced;
            device.OnSystemStatus += DeviceSystemStatus;
        }
        ListenIn.OnStateChange += DeviceStateChange;
    }

    /// <summary>
    /// Destructor 0x41d9b6c: free ListenIn (+0xb0), the devices +0xb4 … +0xe4 and the device list (+0x48).
    /// </summary>
    public void Destroy()
    {
        ListenIn.Destroy();
        Radio.Destroy();
        Cd.Destroy();
        Atape.Destroy();
        Tv?.Destroy();
        Vtape?.Destroy();
        Vtape2?.Destroy();
        Vaux?.Destroy();
        Sat?.Destroy();
        Nradio.Destroy();
        Nmusic.Destroy();
        Dvd?.Destroy();
        Aaux.Destroy();
        DoorCamera?.Destroy();
        devices.Clear();
    }

    // Devices (fields +0xb4 … +0xe4); the video devices are null with SystemConfiguration 2.

    public TMLradioDevice Radio { get; }            // +0xb4

    public TMLcdDevice Cd { get; }                  // +0xb8

    public TMLatapeDevice Atape { get; }            // +0xbc

    public TMLtvDevice? Tv { get; }                 // +0xc0

    public TMLvtapeDevice? Vtape { get; }           // +0xc4

    public TMLvtape2Device? Vtape2 { get; }         // +0xc8

    public TMLvauxDevice? Vaux { get; }             // +0xcc

    public TMLsatDevice? Sat { get; }               // +0xd0

    public TMLnradioDevice Nradio { get; }          // +0xd4

    public TMLnmusicDevice Nmusic { get; }          // +0xd8

    public TMLdvdDevice? Dvd { get; }               // +0xdc

    public TMLaauxDevice Aaux { get; }              // +0xe0

    public TMLdoorCameraDevice? DoorCamera { get; } // +0xe4

    /// <summary>Field +0xb0, not in the device list.</summary>
    public TMLlistenInDevice ListenIn { get; }

    /// <summary>Device list (field +0x48): Radio, CD, ATape, AAux, NRadio, NMusic, [TV, VTape, VTape2, VAux, SAT, DVD, DoorCam].</summary>
    public IReadOnlyList<TMLgenericDevice> Devices => devices;

    /// <summary>Field +0x4c (constructor parameter).</summary>
    public byte InternetSwitch { get; }

    /// <summary>Field +0x44: byte 21/22 from the video LINK_CONNECT_STATUS (read by TMlTv, 0x41fb857).</summary>
    public ushort VideoLinkStatus { get; private set; }

    /// <summary>
    /// Field +0x4e: the master has replaced (0x44 state 7, at least 22 bytes); allows a device 0x44 state 5 without
    /// its own selection. The device then clears it.
    /// </summary>
    public bool MasterReplaced { get; internal set; }

    /// <summary>
    /// Rebuild-specific, not in the original: true = as the original (replacement 0x44 state 7 only from 22 bytes).
    /// false = also accept shorter replacements (from 10 bytes) while an ML source is running, so that the link room
    /// follows a source change at the master.
    /// </summary>
    public bool OriginalCompatibility { get; set; }

    /// <summary>Device is now running or no longer running (event +0x50, sender = device; admin 0x4211e68).</summary>
    public event Action<object>? OnActiveChange;

    /// <summary>Afterwards with the active source (event +0x58, sender = device).</summary>
    public event Action<object, byte>? OnActiveSourceChange;

    /// <summary><see cref="VideoLinkStatus"/> new (event +0x60, sender = self).</summary>
    public event Action<object, ushort>? OnVideoLinkStatus;

    /// <summary>Relay of device event +0x88 (event +0x68; admin 0x42125b0).</summary>
    public event Action<object, bool>? OnMuteByMaster;

    /// <summary>Relay of +0x90 (event +0x70; admin 0x42125d0).</summary>
    public event Action<object, bool>? OnReplaced;

    /// <summary>Relay of +0x98, also from <see cref="ResetAll"/> with sender = self (event +0x78).</summary>
    public event Action<object>? OnStandby;

    /// <summary>Relay of +0xa0 (event +0x80).</summary>
    public event Action<object>? OnReselected;

    /// <summary>Relay of +0xa8 (event +0x88; admin 0x42125f4).</summary>
    public event Action<object>? OnHardStandbyFail;

    /// <summary>Relay of +0xb0 (event +0x90; admin 0x421263c).</summary>
    public event Action<object>? OnConnectionChange;

    /// <summary>Relay of +0xc0 (event +0x98; admin 0x4212644).</summary>
    public event Action<object, byte>? OnSelectRejected;

    /// <summary>Relay of +0xb8 (event +0xa0).</summary>
    public event Action<object, byte>? OnNetSourceReplaced;

    /// <summary>Relay of +0xc8 (event +0xa8).</summary>
    public event Action<object>? OnSystemStatus;

    /// <summary>VMT +0x5c, 0x41d9ca8: reset the state of the busy device.</summary>
    public override void ResetState() => GetBusyDevice()?.ResetState();

    /// <summary>VMT +0x60, 0x41d9cb8: ListenIn or a device of the list is busy.</summary>
    public override bool IsBusy() => ListenIn.IsBusy() || devices.Any(d => d.IsBusy());

    /// <summary>VMT +0x64, 0x41da278: pass a request for a device on to it.</summary>
    public override void ActivateParentState(TStateRecord record)
    {
        if (record.Component is TMLgenericDevice device)
            device.ActivateInternalState(record);
    }

    /// <summary>VMT +0x6c, 0x41d9da0: first device with this FriendlyName (CompareStr), otherwise null.</summary>
    public TMLgenericDevice? FindByName(string name) => devices.FirstOrDefault(d => string.CompareOrdinal(d.FriendlyName, name) == 0);

    /// <summary>VMT +0x70, 0x41d9dec: first device with this source, otherwise null.</summary>
    public TMLgenericDevice? FindBySource(byte source) => devices.FirstOrDefault(d => (byte)d.Source == source);

    /// <summary>
    /// VMT +0x74, 0x41d9e30: telegram distributor. Video LINK_CONNECT_STATUS → +0x44; IR_SIMUL_LOW → IR to all;
    /// 0x44 state 7 → <see cref="MasterReplaced"/>; then ListenIn and every device.
    /// </summary>
    public void TGprocess(byte[] tg)
    {
        var l = tg.Length;
        if (l >= 21 && system.AcceptAddr(tg[0], false, true) && tg[3] == (byte)MlTelegramType.Status && tg[6] == 0
            && tg[7] == (byte)MlPayload.LinkConnectStatus && tg[9] == (byte)LinkConnectState.Connected && tg[10] == 1
            && (MlSource)tg[11] is MlSource.VTuner1 or MlSource.VTape1 or MlSource.VSat1 or MlSource.VCd1
            && tg[15] == 1 && tg[16] == 2)
        {
            // The original reads byte 22 past the end when L = 21/22; here 0.
            VideoLinkStatus = (ushort)(tg[21] << 8 | (l > 22 ? tg[22] : 0));
            OnVideoLinkStatus?.Invoke(this, VideoLinkStatus);
        }
        if (l >= 10 && system.AcceptAddr(tg[0], false, false) && tg[3] == (byte)MlTelegramType.CommandA && tg[6] == 0
            && tg[7] == (byte)MlPayload.IrSimulLow && tg[8] >= 5 && tg[9] == 2)
        {
            // The original reads byte 13/14 without a length check; here 0 past the end.
            byte[] ir = [tg[10], l > 11 ? tg[11] : (byte)0, l > 13 ? tg[13] : (byte)0, l > 14 ? tg[14] : (byte)0];
            var handled = false;
            IRprocess(ir, ref handled);
        }
        if ((l >= 22 || (!OriginalCompatibility && l >= 10 && GetActiveSource() != 0))
            && system.AcceptAddr(tg[0], false, false) && tg[3] == (byte)MlTelegramType.Status && tg[6] == 0
            && tg[7] == (byte)MlPayload.LinkConnectStatus && tg[9] == (byte)LinkConnectState.Replaced)
            MasterReplaced = true;
        ListenIn.TGprocess(tg);
        foreach (var device in devices.ToArray())
            device.TGprocess(tg);
    }

    /// <summary>VMT +0x78, 0x41d9fd0: IR code to every device of the list (VMT +0x94 TGIRprocess).</summary>
    public void IRprocess(byte[] ir, ref bool handled)
    {
        foreach (var device in devices.ToArray())
            device.TGIRprocess(ir, ref handled);
    }

    /// <summary>VMT +0x7c, 0x41da1f0: calls <see cref="AllHardStandby"/> (admin: reset or removal of the box, 0x4211c18).</summary>
    public void BoxReset() => AllHardStandby();

    /// <summary>VMT +0x80, 0x41da200: every device HardStandby(1, 1, 1).</summary>
    public void AllHardStandby()
    {
        foreach (var device in devices.ToArray())
            device.HardStandby(1, 1, 1);
    }

    /// <summary>VMT +0x84, 0x41da238: reset every device (with notification), then event +0x78 with sender = self.</summary>
    public void ResetAll()
    {
        foreach (var device in devices.ToArray())
            device.Reset(true);
        OnStandby?.Invoke(this);
    }

    /// <summary>0x41d9cec: source of the first running device of the list, otherwise 0.</summary>
    public byte GetActiveSource() => devices.FirstOrDefault(d => d.Active) is { } device ? (byte)device.Source : (byte)0;

    /// <summary>
    /// 0x41d9d2c: trigger of the first running device with trigger ≠ 0; if a running device has none and ListenIn runs
    /// with the same source, its trigger.
    /// </summary>
    public byte GetActivator()
    {
        byte activator = 0;
        for (var i = 0; i < devices.Count && activator == 0; i++)
        {
            var device = devices[i];
            if (!device.Active)
                continue;
            activator = device.Activator;
            if (activator == 0 && ListenIn.Active && device.Source == ListenIn.Source)
                activator = ListenIn.Activator;
        }
        return activator;
    }

    /// <summary>0x41da164: ListenIn if its state ≠ 0; otherwise first device with state ≠ 0; otherwise null.</summary>
    public TMLgenericDevice? GetBusyDevice() =>
        ListenIn.State != cStateIdle ? ListenIn : devices.FirstOrDefault(d => d.State != cStateIdle);

    /// <summary>0x41da1ac: state of the busy device, otherwise 0.</summary>
    public byte GetBusyState() => GetBusyDevice()?.State ?? 0;

    /// <summary>0x41da1bc: OR of the connection bits of all devices of the list.</summary>
    public byte GetLinkBits() => (byte)devices.Aggregate(0, (bits, d) => bits | d.GetLinkBits());

    private T Add<T>(T device) where T : TMLgenericDevice
    {
        devices.Add(device);
        return device;
    }

    // Relays of the device events (method pointers set in the constructor 0x41d99e3 … 0x41d9b06): if the event of the
    // central is assigned, call it with the sender of the device and its argument.

    /// <summary>0x41da0c0: device event +0x88 → event +0x68.</summary>
    private void DeviceMuteByMaster(object sender, bool value) => OnMuteByMaster?.Invoke(sender, value);

    /// <summary>0x41da0d4: device event +0x90 → event +0x70.</summary>
    private void DeviceReplaced(object sender, bool value) => OnReplaced?.Invoke(sender, value);

    /// <summary>0x41da104: device event +0x38 (also of ListenIn) → event +0x38.</summary>
    private void DeviceStateChange(object sender) => DoOnStateChange(sender);

    /// <summary>0x41da118: device event +0x98 → event +0x78.</summary>
    private void DeviceStandby(object sender) => OnStandby?.Invoke(sender);

    /// <summary>0x41da0a4: device event +0xa0 → event +0x80.</summary>
    private void DeviceReselected(object sender) => OnReselected?.Invoke(sender);

    /// <summary>0x41da12c: device event +0xa8 → event +0x88.</summary>
    private void DeviceHardStandbyFail(object sender) => OnHardStandbyFail?.Invoke(sender);

    /// <summary>0x41da148: device event +0xb0 → event +0x90.</summary>
    private void DeviceConnectionChange(object sender) => OnConnectionChange?.Invoke(sender);

    /// <summary>0x41da0e8: device event +0xc0 → event +0x98.</summary>
    private void DeviceSelectRejected(object sender, byte code) => OnSelectRejected?.Invoke(sender, code);

    /// <summary>0x41da2b8: device event +0xb8 → event +0xa0.</summary>
    private void DeviceNetSourceReplaced(object sender, byte source) => OnNetSourceReplaced?.Invoke(sender, source);

    /// <summary>0x41da2d4: device event +0xc8 → event +0xa8.</summary>
    private void DeviceSystemStatus(object sender) => OnSystemStatus?.Invoke(sender);

    // 0x41da014 (device event +0x78): if the device is now running, all other running devices with a different source
    // are signed off at the master via SoftStandby (except +0x4d); then +0x50 and +0x58 with the active source.
    private void DeviceActiveChange(object sender)
    {
        var device = (TMLgenericDevice)sender;
        if (device.Active && !keepOthers)
        {
            foreach (var other in devices.ToArray())
            {
                if (other.Source != device.Source && other.Active)
                    other.SoftStandby();
            }
        }
        OnActiveChange?.Invoke(device);
        OnActiveSourceChange?.Invoke(device, GetActiveSource());
    }
}
