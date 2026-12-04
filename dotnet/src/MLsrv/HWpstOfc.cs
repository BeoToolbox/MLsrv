using LibUsbDotNet;
using LibUsbDotNet.Main;
using LibUsbDotNet.WinUsb;

namespace MLsrv;

// Original: unit HWpstOfc (0x41cab48–0x41d0fb0). All methods run in the box thread (see TMLserverAdmin).
// Internally the original works with ordinals (tables 0x421a784 service, 0x421a7a8 object); the rebuild uses
// the codes directly (UsbService/UsbObject), the result on the wire is the same.
// Not rebuilt: TBLactiveFlash (flashing the box firmware, 0x41d0068 ff.) and TRS232MLproxy (gray box on the
// COM port via the VXD driver fnVXDBOconfig): on Windows NT the original always takes USB (0x41cb4f9), a
// VXD does not exist there.

/// <summary>
/// Original: unit HWpstOfc, class THWpostOffice (method table 0x41caf54, base TMLServerBaseObject) – post office
/// between the components and the box: sending (Transmit), distributing the received telegrams to events,
/// initialisation via the USB proxy.
/// Event names not confirmed in the original (except Warning: "WARNING: ").
/// </summary>
public sealed class THWpostOffice : TMLServerBaseObject
{
    /// <summary>
    /// VMT +0x10, 0x41cb478 ("CreateInit BEGIN/END"). As in the original, <paramref name="useUsb"/> is always 1 on
    /// Windows NT (0x41cb4f9); <paramref name="useGrayBox"/> only affects the gray box (RS232, not rebuilt).
    /// </summary>
    public THWpostOffice(bool debug, bool debugAll, bool useUsb, bool useGrayBox, ushort delayInitialise, byte konst1,
        byte lastLegalAdr, byte systemConfiguration)
    {
        SetDebug(debug);
        SetDebugAll(debugAll);
        SystemConfiguration = systemConfiguration;
        Name = "HWpostOffice__";
        if (DebugAll)
            DWriteLn("CreateInit BEGIN");
        SendDebugOnConnect = true;
        _ = useUsb; // GetVersionEx: NT → USB
        UseUSB = true;
        UseGrayBox = useGrayBox;
        LastLegalAdr = lastLegalAdr;
        USBproxy = new TUSBMLproxy(this, Debug, DebugAll, delayInitialise, konst1, lastLegalAdr, systemConfiguration);
        USBproxy.OnDebug += ForwardDebug;
        USBproxy.OnInitChange += _ => { DoOnChange(); OnInitChanged?.Invoke(this); };          // 0x41cbc38
        USBproxy.OnMLstateChange += _ => { DoOnChange(); OnMLstateChange?.Invoke(this); };     // 0x41cbc5c
        USBproxy.OnNodeAdrChange += _ => { DoOnChange(); OnNodeAdrChange?.Invoke(this); };     // 0x41cbc80
        USBproxy.OnConnectedChange += prUSBconnectedChange;
        USBproxy.OnReceive += prUSBreceive;
        if (DebugAll)
            DWriteLn("CreateInit END");
    }

    /// <summary>Field +0x1c: the USB proxy (always present, see constructor).</summary>
    public TUSBMLproxy USBproxy { get; }

    /// <summary>Field +0x20, registry "UseUSB" (always on under NT).</summary>
    public bool UseUSB { get; }

    /// <summary>Field +0x21, registry "UseGrayBox" (RS232 only).</summary>
    public bool UseGrayBox { get; }

    /// <summary>Field +0x22: node address without USB (registry "LastLegalAdr").</summary>
    public byte LastLegalAdr { get; }

    /// <summary>
    /// Field +0x23, set by the admin (registry "OptionsProgramming", 0/1/2): 1 discards all IR telegrams, 2 lets only
    /// IR with byte 0 = 0x80 through, 0 only the others.
    /// </summary>
    public byte OptionsProgramming { get; set; }

    /// <summary>Field +0x24: SystemConfiguration (IR and ML special paths with 4–7).</summary>
    public byte SystemConfiguration { get; }

    /// <summary>Field +0x25 (initially 1): on connect WR/Debug to the box (TSystem sets it again, 0x420472d).</summary>
    public bool SendDebugOnConnect { get; set; }

    /// <summary>Event +0x28: initialisation changed (admin 0x4211c18 prPstOffInitChanged).</summary>
    public event Action<object>? OnInitChanged;

    /// <summary>Event +0x30: ML state (MLstatus byte 3) changed (admin 0x4211e44, empty).</summary>
    public event Action<object>? OnMLstateChange;

    /// <summary>Event +0x38: node address changed (not assigned in the original).</summary>
    public event Action<object>? OnNodeAdrChange;

    /// <summary>Event +0x40: IR option programming; never raised (0x41cce20 always returns false). TSystem 0x420deb4.</summary>
    public event Action<object>? OnIRoptionsProgramming;

    /// <summary>Event +0x48: USB connected/disconnected (admin 0x4211ad0 prPstOffConnectedChanged).</summary>
    public event Action<object>? OnConnectedChanged;

    /// <summary>Event +0x50: before each of the events +0x28/+0x30/+0x38/+0x48 (main form 0x4216250).</summary>
    public event Action<object>? OnChange;

    /// <summary>Event +0x58: ML telegram (payload without frame; admin 0x4211690).</summary>
    public event Action<object, byte[]>? OnReceiveTGML;

    /// <summary>Event +0x60: IR code, 4 bytes format, link, unit, key (admin 0x42116c0).</summary>
    public event Action<object, byte[]>? OnReceiveTGIR;

    /// <summary>Event +0x68: Sound, HeadPhoneSwitch, UserSound with payload (TBOaudio VMT +0x3c).</summary>
    public event Action<object, UsbObject, byte[]>? OnSound;

    /// <summary>Event +0x70: answer to RD/Key, granted or refused (TFunctionKey 0x41d3660).</summary>
    public event Action<object, bool>? OnKey;

    /// <summary>Event +0x78: PowerLink reported, value = (byte 0 = 0) (TSystem 0x420dfa4).</summary>
    public event Action<object, bool>? OnPowerLink;

    /// <summary>Event +0x80: Regs or Debug received (main form 0x42175d0).</summary>
    public event Action<object, UsbObject, byte[]>? OnRegsDebug;

    /// <summary>Event +0x88: DeviceID (not assigned in the original).</summary>
    public event Action<object, uint>? OnDeviceID;

    /// <summary>Event +0x90: FanStatus (byte 0 CPU temperature, byte 1 fan; TSystem 0x420db74).</summary>
    public event Action<object, byte[]>? OnFanStatus;

    /// <summary>Event +0x98: warning (sender, code, text).</summary>
    public event Action<object, int, string>? OnWarning;

    /// <summary>Every telegram passed to <see cref="TransmitRaw"/>, in the USB frame. Rebuild-specific (for tests).</summary>
    public event Action<byte[]>? OnTransmit;

    /// <summary>0x41ccbc8: initialised (USB proxy +0x54, "INITIALISING: READY").</summary>
    public bool Initialised => USBproxy.Initialised;

    /// <summary>0x41ccdc8: box connected.</summary>
    public bool Connected => USBproxy.Connected;

    /// <summary>0x41cce04 (name not confirmed in the original): node address reported by the box (proxy +0x50, 0xFF unknown).</summary>
    public byte GetNodeAddress() => UseUSB ? USBproxy.NodeAddress : LastLegalAdr;

    /// <summary>VMT +0x00, 0x41cb900.</summary>
    public override void SetDebug(bool value)
    {
        base.SetDebug(value);
        USBproxy?.SetDebug(value);
    }

    /// <summary>VMT +0x04, 0x41cb92c.</summary>
    public override void SetDebugAll(bool value)
    {
        base.SetDebugAll(value);
        USBproxy?.SetDebugAll(value);
    }

    /// <summary>VMT +0x14, 0x41cc7bc (name not confirmed in the original): byte 2 (service|object) and data to the USB proxy.</summary>
    public void TransmitRaw(byte serviceObject, byte[] data)
    {
        OnTransmit?.Invoke(TUSBMLproxy.Frame(serviceObject, data));
        USBproxy.TransmitRaw(serviceObject, data);
    }

    /// <summary>VMT +0x18, 0x41cc91c (name not confirmed in the original).</summary>
    public void Transmit(UsbService service, UsbObject obj, params byte[] data) => TransmitRaw((byte)((byte)service | (byte)obj), data);

    /// <summary>VMT +0x1c, 0x41cc988 ("TransmitBLActiveTGasText"): send hex text (at most 300 bytes).</summary>
    public void TransmitBLActiveTGasText(byte serviceObject, string text)
    {
        if (TMLserverAdmin.HexTextToBytes(text, 300) is not { } bytes)
            throw new FormatException("THWpostOffice.TransmitBLActiveTGasText: Syntax Error");
        TransmitRaw(serviceObject, bytes);
    }

    /// <summary>VMT +0x20, 0x41ccac8 (name not confirmed in the original): ML telegram as hex text (WR/ML).</summary>
    public void TransmitMLasText(string text) => TransmitBLActiveTGasText((byte)((byte)UsbService.Wr | (byte)UsbObject.Ml), text);

    /// <summary>VMT +0x24, 0x41ccae4 ("LOG OFF FROM HARDWARE"): STP/Device.</summary>
    public void LogOffFromHardware()
    {
        DWriteLn("LOG OFF FROM HARDWARE");
        Transmit(UsbService.Stp, UsbObject.Device);
    }

    /// <summary>VMT +0x28, 0x41ccb30: debug "WARNING: " + text, then event +0x98.</summary>
    public void Warning(object sender, int code, string text)
    {
        DWriteLn("WARNING: " + text);
        OnWarning?.Invoke(sender, code, text);
    }

    /// <summary>
    /// 0x41ccbf8 ("SetInitialised("): on → open the box (if needed) or start initialisation; off → reset initialisation
    /// and close the box.
    /// </summary>
    public void SetInitialised(bool value)
    {
        DWriteLn("SetInitialised(" + (value ? 1 : 0) + ")");
        var proxy = USBproxy;
        if (value)
        {
            if (proxy.Connected)
            {
                if (!proxy.Initialised && !proxy.Initialising)
                    proxy.SetInitialised(true);
            }
            else
            {
                if (DebugAll)
                    DWriteLn("SetInitialised: Setting FUSBMLproxy.Connected = True");
                proxy.SetConnected(true);
            }
        }
        else
        {
            if (proxy.Initialised || proxy.Initialising)
                proxy.SetInitialised(false);
            if (proxy.Connected)
                proxy.SetConnected(false);
        }
    }

    /// <summary>Destructor 0x41cb804 ("Destroy BEGIN/END"): close the box, swallow errors.</summary>
    public void Destroy()
    {
        if (DebugAll)
            DWriteLn("Destroy BEGIN");
        try
        {
            USBproxy.SetConnected(false);
        }
        catch
        {
        }
        if (DebugAll)
            DWriteLn("Destroy END");
    }

    // 0x41cbca4 "prUSBconnectedChange".
    private void prUSBconnectedChange(object sender)
    {
        DWriteLn("prUSBconnectedChange: Connected=" + (USBproxy.Connected ? 1 : 0));
        if (USBproxy.Connected && SendDebugOnConnect)
        {
            if (DebugAll)
                DWriteLn("prUSBconnectedChange: Transmitting cUPsrvWR,cUPobjDebug telegram to BLActive");
            USBproxy.Transmit(UsbService.Wr, UsbObject.Debug);
        }
        DoOnChange();
        OnConnectedChanged?.Invoke(this);
    }

    private void DoOnChange() => OnChange?.Invoke(this);

    // 0x41cbdec (name not confirmed in the original): distribute received payload per object to the events.
    private void prUSBreceive(object sender, UsbObject obj, byte[] d)
    {
        var n = d.Length;
        switch (obj)
        {
            case UsbObject.Ml:
                ReceiveMl(d);
                break;
            case UsbObject.Ir:
                ReceiveIr(d);
                break;
            case UsbObject.Sound or UsbObject.HeadPhoneSwitch or UsbObject.UserSound:
                OnSound?.Invoke(this, obj, d);
                break;
            case UsbObject.Key:
                var value = n > 0 ? d[0] : (byte)0;
                DWriteLn(value switch { 1 => "KEY: GRANT", 2 => "KEY: DENY", _ => "KEY: BAD VALUE" });
                if (value == 1)
                    OnKey?.Invoke(this, true);
                else if (value == 2)
                    OnKey?.Invoke(this, false);
                else
                    Warning(this, 0x2a, "Bad Key-object value: " + value.ToString("X2"));
                break;
            case UsbObject.Regs or UsbObject.Debug:
                OnRegsDebug?.Invoke(this, obj, d);
                break;
            case UsbObject.DeviceId:
                if (n >= 4)
                {
                    var id = (uint)(d[0] << 24 | d[1] << 16 | d[2] << 8 | d[3]);
                    DWriteLn("DeviceID=0x" + id.ToString("X8"));
                    OnDeviceID?.Invoke(this, id);
                }
                else
                    Warning(this, 0x2b, "Illegal size of DeviceID Telegram (" + n + ")");
                break;
            case UsbObject.PowerLink:
                OnPowerLink?.Invoke(this, n > 0 && d[0] == 0);
                break;
            case UsbObject.FanStatus:
                if (n >= 2)
                {
                    DWriteLn("FanStatus received (CPUTemp=" + d[0] + ", FanSpeed=" + d[1] + ")");
                    OnFanStatus?.Invoke(this, d);
                }
                else
                    Warning(this, 0x2b, "Illegal size of FanStatus Telegram (" + n + ")");
                break;
        }
    }

    // ML branch of 0x41cbdec: minimum length 10, protocol 1; with SystemConfiguration 4–7 IR_SIMUL_LOW reaches us
    // as IR (0x41cbebe). The original only checks n ≥ 10 and reads up to byte 14; beyond that the rebuild reads 0.
    private void ReceiveMl(byte[] d)
    {
        var n = d.Length;
        if (n <= 9)
        {
            Warning(this, 0x2a, "Illegal ML Telegram length: " + n);
            return;
        }
        if (d[2] != 1)
        {
            Warning(this, 0x2a, "Illegal ML Protocol: 0x" + d[2].ToString("X2"));
            return;
        }
        var pass = true;
        if (SystemConfiguration is >= 4 and <= 7)
        {
            byte[] ir = [d[10], At(d, 11), 0, At(d, 14)];
            if (d[3] == (byte)MlTelegramType.CommandA && d[6] == 0 && d[7] == (byte)MlPayload.IrSimulLow && d[8] >= 5 && d[9] == 2)
            {
                OnReceiveTGIR?.Invoke(this, ir);
                pass = false;
            }
            else if (d[3] == (byte)MlTelegramType.Test && d[6] == 0 && d[7] == 0x5C && d[8] >= 5 && d[9] == 2)
            {
                if (OnReceiveTGIR is { } handler)
                {
                    handler(this, ir);
                    pass = false;
                }
                // Meaning of the answer not confirmed.
                Transmit(UsbService.Wr, UsbObject.Ml, (byte)MlNode.ProductionTest, 0xFA, 0x01, (byte)MlTelegramType.Test, 0x00, 0x00, 0x00, 0x5E, 0x00, 0x01);
            }
        }
        if (pass)
            OnReceiveTGML?.Invoke(this, d);
    }

    // IR branch of 0x41cbdec: pack, check protocol, filter by OptionsProgramming and SystemConfiguration.
    private void ReceiveIr(byte[] d)
    {
        var n = d.Length;
        var firmware = USBproxy.FirmSWver;
        if (n < (firmware >= 0x28 ? 4 : 3))
        {
            Warning(this, 0x2b, "Illegal size of IR Telegram (" + n + ")");
            return;
        }
        var ir = new byte[4];
        ir[0] = d[0];
        ir[1] = d[1];
        if (firmware >= 0x28)
        {
            ir[2] = (d[0] & 0x7F) == 0 ? (byte)0 : d[2];
            ir[3] = d[3];
        }
        else
        {
            ir[2] = (byte)((d[0] & 0x7F) == 0 ? 0 : 1);
            ir[3] = d[2];
        }
        if (IRoptionsProgramming(ir[1], ir[3]))
            OnIRoptionsProgramming?.Invoke(this);
        if ((d[0] & 7) >= 2)
        {
            Warning(this, 0x2c, "Illegal IR Protocol (" + d[0].ToString("X2") + ")");
            return;
        }
        var ignore = true;
        if (OptionsProgramming != 1 && SystemConfiguration is not (5 or 7) && (OptionsProgramming == 2) == (d[0] == 0x80))
        {
            switch (SystemConfiguration)
            {
                case 4:
                    if ((ir[1] == 1 || (ir[1] == 0x0F && ir[3] == (byte)Beo4Key.Standby)) && !IgnoreIr(4, ir[1], ir[3]))
                    {
                        OnReceiveTGIR?.Invoke(this, ir);
                        System.Diagnostics.Trace.WriteLine("IR-reception THWpostOffice  - passed to FReceiveTGIR");
                        ignore = false;
                    }
                    break;
                case 6:
                    if (!IgnoreIr(6, ir[1], ir[3]))
                    {
                        OnReceiveTGIR?.Invoke(this, ir);
                        ignore = false;
                    }
                    break;
                default:
                    OnReceiveTGIR?.Invoke(this, ir);
                    ignore = false;
                    break;
            }
        }
        if (ignore && Debug)
            DWriteLn("IR: IGNORING TELEGRAM");
    }

    // 0x41cc6f8 (name not confirmed in the original): discard IR per configuration? Set Q: Assumption Beo4 video source keys.
    private static bool IgnoreIr(int conf, byte link, byte key)
    {
        var q = key is (byte)Beo4Key.Tv or (byte)Beo4Key.VAux or (byte)Beo4Key.VTape or (byte)Beo4Key.Dvd or 0x87 or (byte)Beo4Key.Sat;
        if (conf == 4)
            return q;
        if (link is 0 or 5 || (link == 1 && q))
        {
            System.Diagnostics.Trace.WriteLine("Yes - video src/cmd in SysConf-6");
            return true;
        }
        System.Diagnostics.Trace.WriteLine("No - video src/cmd in SysConf-6");
        return false;
    }

    // 0x41cce20 ("WARNING - optionprogramming has been disabled operated from IR"): always returns false; the dead code
    // after it (registry OptionsProgramming/SystemConfiguration via IR) is never executed.
    private bool IRoptionsProgramming(byte link, byte key)
    {
        if (DebugAll)
            DWriteLn("WARNING - optionprogramming has been disabled operated from IR");
        return false;
    }

    private static byte At(byte[] d, int i) => i < d.Length ? d[i] : (byte)0;
}

/// <summary>
/// Original: unit HWpstOfc, class TUSBMLproxy (method table 0x41caff4, base TMLServerBaseObject) – the
/// BeoPort box ("BeoLink PC 2") on USB: initialisation (start delay, STR/ML, RD/Versions, firmware check,
/// WR/Option), send queue for WR/ML with flow control (TxBufFree from MLstatus), byte-wise reception.
/// Method names not confirmed in the original, except where a debug text names them.
/// </summary>
public sealed class TUSBMLproxy : TMLServerBaseObject
{
    private readonly THWpostOffice postOffice;      // +0x34
    private readonly TTimer startDelayTimer;        // +0x20
    private readonly TTimer initTimeoutTimer;       // +0x24
    private readonly TTimer txBufFreeTimer;         // +0x28
    private readonly TTimer unsuspendTimer;         // +0x30
    private readonly List<byte> rxBuffer = [];      // +0x38/+0x3c
    private uint rxLastTick;                        // +0x40
    private readonly List<byte[]> txQueue = [];     // +0x44
    private readonly byte konst1;                   // +0x48
    private byte nodeAdr;                           // +0x49
    private bool mlStartSent, mlStopSent;           // +0x52, +0x53
    private bool flashActive, flashStopSent;        // +0x55, +0x56 (flashing not rebuilt, stay off)
    private bool suspended, connectedBeforeSuspend; // +0x7c, +0x7d
    private bool ignoreTransmits;                   // +0x7f

    /// <summary>VMT +0x1c, 0x41cd0a0 ("CreateInit BEGIN/END").</summary>
    internal TUSBMLproxy(THWpostOffice postOffice, bool debug, bool debugAll, ushort delayInitialise, byte konst1,
        byte lastLegalAdr, byte systemConfiguration)
    {
        SetDebug(debug);
        SetDebugAll(debugAll);
        if (DebugAll)
            DWriteLn("CreateInit BEGIN");
        Name = "USBMLproxy____";
        this.postOffice = postOffice ?? throw new ArgumentException("TUSBMLproxy: PostOffice is nil");
        this.konst1 = konst1;
        nodeAdr = lastLegalAdr;
        SystemConfiguration = systemConfiguration;
        TGinterByteTimeout = 600;
        FlashResultTimeout = 500;
        WDM = new TMLServerWDM();
        WDM.SetDebug(debug);
        WDM.SetDebugAll(debugAll);
        WDM.OnDebug += ForwardDebug;
        WDM.OnDeviceChange += prDeviceChange;
        WDM.OnReceive += prReceiveFromWDM;
        startDelayTimer = new TTimer { Interval = delayInitialise, Enabled = false, OnTimer = tmrStartDelay };
        initTimeoutTimer = new TTimer { Interval = 12000, Enabled = false, OnTimer = tmrInitTimeout };
        txBufFreeTimer = new TTimer { Interval = 6000, Enabled = false, OnTimer = tmrTxBufFree };
        unsuspendTimer = new TTimer { Interval = 2000, Enabled = false, OnTimer = tmrInfUnsuspend };
        MLstate = 0;
        NodeAddress = 0xFF;
        if (DebugAll)
            DWriteLn("CreateInit END");
    }

    /// <summary>Field +0x18: driver access.</summary>
    public TMLServerWDM WDM { get; }

    /// <summary>Field +0x4a: firmware of the box (Versions byte 3/4; registry "FirmSWver").</summary>
    public ushort FirmSWver { get; private set; }

    /// <summary>Field +0x4c: Versions byte 5 (meaning not confirmed).</summary>
    public byte VersionByte5 { get; private set; }

    /// <summary>Field +0x4d: hardware of the box (Versions byte 6; registry "BLHWVersion").</summary>
    public byte BLHWVersion { get; private set; }

    /// <summary>Field +0x4e: ML state (MLstatus byte 3).</summary>
    public byte MLstate { get; private set; }

    /// <summary>Field +0x4f: the box can accept a WR/ML (MLstatus byte 4).</summary>
    public bool TxBufFree { get; private set; }

    /// <summary>Field +0x50: node address (MLstatus byte 5), 0xFF unknown.</summary>
    public byte NodeAddress { get; private set; }

    /// <summary>Field +0x51: initialisation running.</summary>
    public bool Initialising { get; private set; }

    /// <summary>Field +0x54: initialised ("INITIALISING: READY").</summary>
    public bool Initialised { get; private set; }

    /// <summary>Field +0x58: maximum gap between two bytes of a telegram in ms (registry "TimeoutTGinterByteUSB").</summary>
    public ushort TGinterByteTimeout { get; set; }

    /// <summary>Field +0x5a: wait time for the flash answer in ms (registry "TimeoutFlashResult"; flashing not rebuilt).</summary>
    public ushort FlashResultTimeout { get; set; }

    /// <summary>Field +0x7e: SystemConfiguration (WR/Option).</summary>
    public byte SystemConfiguration { get; }

    /// <summary>0x41cd7bc/0x41cd7c4: init timeout in ms (registry "TimeoutInitialiseUSB").</summary>
    public int InitialiseTimeout { get => initTimeoutTimer.Interval; set => initTimeoutTimer.Interval = value; }

    /// <summary>0x41cd7d0/0x41cd7d8: wait time for TxBufFree in ms (registry "TimeoutBLactiveTxBufFreeUSB").</summary>
    public int TxBufFreeTimeout { get => txBufFreeTimer.Interval; set => txBufFreeTimer.Interval = value; }

    /// <summary>0x41cd7e4/0x41cd7ec: delay after wake-up in ms (registry "DelayInfUnsuspend").</summary>
    public int InfUnsuspendDelay { get => unsuspendTimer.Interval; set => unsuspendTimer.Interval = value; }

    /// <summary>0x41cd7f8: box connected (WDM +0x2c).</summary>
    public bool Connected => WDM.Connected;

    /// <summary>Event +0x88: Initialised or Initialising changed.</summary>
    public event Action<object>? OnInitChange;

    /// <summary>Event +0x90.</summary>
    public event Action<object>? OnMLstateChange;

    /// <summary>Event +0x98.</summary>
    public event Action<object>? OnNodeAdrChange;

    /// <summary>Event +0xa0.</summary>
    public event Action<object>? OnConnectedChange;

    /// <summary>Event +0xa8: received payload (without frame) with object.</summary>
    public event Action<object, UsbObject, byte[]>? OnReceive;

    /// <summary>
    /// Sent ("TX") and received ("RX") telegrams in the USB frame. Rebuild-specific; corresponds to the debug lines
    /// "TX: "/"RX: " of the original.
    /// </summary>
    public event Action<string, byte[]>? Telegram;

    /// <summary>VMT +0x00, 0x41cd4c0.</summary>
    public override void SetDebug(bool value)
    {
        base.SetDebug(value);
        WDM?.SetDebug(value);
    }

    /// <summary>VMT +0x04, 0x41cd4ec.</summary>
    public override void SetDebugAll(bool value)
    {
        base.SetDebugAll(value);
        WDM?.SetDebugAll(value);
    }

    /// <summary>Frame 60, length, service|object, data, 61 (0x41cf888). Name not confirmed in the original.</summary>
    public static byte[] Frame(byte serviceObject, byte[] data) => [TBLActiveTG.Start, (byte)(data.Length + 1), serviceObject, .. data, TBLActiveTG.End];

    /// <summary>VMT +0x24, 0x41cf888: WR/ML into the queue, everything else immediately to the box.</summary>
    public void TransmitRaw(byte serviceObject, byte[] data)
    {
        var frame = Frame(serviceObject, data);
        if (serviceObject == ((byte)UsbService.Wr | (byte)UsbObject.Ml))
        {
            txQueue.Add(frame);
            SendNextML();
        }
        else
            WritePipe(frame);
    }

    /// <summary>VMT +0x28, 0x41cf9d8.</summary>
    public void Transmit(UsbService service, UsbObject obj, params byte[] data) => TransmitRaw((byte)((byte)service | (byte)obj), data);

    /// <summary>VMT +0x20, 0x41cf848 (name not confirmed in the original): as if the telegram came from the box.</summary>
    public void SimulateReceive(byte[] frame) => ReceiveTelegram([.. frame]);

    /// <summary>VMT +0x34, 0x41cff78 (name not confirmed in the original): RD/DeviceID.</summary>
    public void RequestDeviceID() => Transmit(UsbService.Rd, UsbObject.DeviceId);

    /// <summary>0x41cd800 ("SetConnected("): open or close the box.</summary>
    public void SetConnected(bool value)
    {
        if (value == Connected)
            return;
        DWriteLn("SetConnected(" + (value ? 1 : 0) + ")");
        ignoreTransmits = false;
        WDM.SetConnected(value);
    }

    /// <summary>0x41cd8b0 (name not confirmed in the original): start initialisation (after DelayInitialise) or reset everything.</summary>
    public void SetInitialised(bool value)
    {
        var oldInitialised = Initialised;
        var oldInitialising = Initialising;
        if (value)
        {
            if (!Initialised && !Initialising)
            {
                DWriteLn("INITIALISING: START DELAY");
                Initialising = true;
                startDelayTimer.Enabled = true;
            }
        }
        else
        {
            DWriteLn("INITIALISED: FALSE");
            Initialising = false;
            Initialised = false;
            mlStartSent = false;
            mlStopSent = false;
            MLstate = 0;
            TxBufFree = false;
            NodeAddress = 0xFF;
            startDelayTimer.Enabled = false;
            initTimeoutTimer.Enabled = false;
            txQueue.Clear();
            txBufFreeTimer.Enabled = false;
            flashActive = false;
            flashStopSent = false;
        }
        if (oldInitialised != Initialised || oldInitialising != Initialising)
            OnInitChange?.Invoke(this);
    }

    /// <summary>
    /// Window +0x78, 0x41cd574: WM_QUERYENDSESSION (0x11) and WM_POWERBROADCAST (0x218). Result null = DefWindowProc.
    /// Rebuild: the caller must pass on the window messages (MLsrv has no window).
    /// </summary>
    public nint? WndProc(uint message, nint wParam)
    {
        switch (message)
        {
            case 0x11:
                DWriteLn("WM_QUERYENDSESSION");
                if (Connected)
                {
                    DWriteLn("Sending PL-standby");
                    Transmit(UsbService.Wr, UsbObject.PowerLink, 0x00);
                }
                return 1;
            case 0x218:
                switch (wParam)
                {
                    case 0 or 1:
                        DWriteLn("WM_POWERBROADCAST: QuerySuspend");
                        return 1;
                    case 2 or 3:
                        DWriteLn("WM_POWERBROADCAST: Query Failed");
                        return 0;
                    case 4 or 5:
                        DWriteLn("WM_POWERBROADCAST: Suspend");
                        connectedBeforeSuspend = Connected;
                        suspended = true;
                        return 0;
                    case 6 or 7 or 8:
                        DWriteLn("WM_POWERBROADCAST: Resume");
                        if (connectedBeforeSuspend)
                        {
                            connectedBeforeSuspend = false;
                            DWriteLn("RECONNECT: After Suspend");
                            SetConnected(true);
                        }
                        suspended = false;
                        return 0;
                }
                return null;
        }
        return null;
    }

    /// <summary>Read the box (up to <paramref name="timeoutMs"/>). Rebuild-specific: replaces the read thread of TMLServerWDM.</summary>
    public void Poll(int timeoutMs) => WDM.Poll(timeoutMs);

    // 0x41cd9c8: start delay elapsed → STR/ML.
    private void tmrStartDelay()
    {
        startDelayTimer.Enabled = false;
        DWriteLn("INITIALISING: ML START");
        Transmit(UsbService.Str, UsbObject.Ml, nodeAdr, (byte)(konst1 != 0 ? 0x00 : 0xFF));
        mlStartSent = true;
        initTimeoutTimer.Enabled = true;
    }

    // 0x41cda40.
    private void tmrInitTimeout()
    {
        initTimeoutTimer.Enabled = false;
        postOffice.Warning(this, 0x1b, "USB Initialisation Timeout");
        SetInitialised(false);
    }

    // 0x41cda90: no release from the box → STP/ML and re-initialise.
    private void tmrTxBufFree()
    {
        txBufFreeTimer.Enabled = false;
        DWriteLn("TIMEOUT ON TX_BUF_FREE");
        SetInitialised(false);
        Initialising = true;
        OnInitChange?.Invoke(this);
        DWriteLn("RE-INITIALISE WITH ML STOP");
        Transmit(UsbService.Stp, UsbObject.Ml, nodeAdr, (byte)(konst1 != 0 ? 0xFF : 0x00));
        mlStopSent = true;
        initTimeoutTimer.Enabled = true;
        postOffice.Warning(this, 0x24, "No TGMLtxBufFree received. Resetting.");
    }

    // 0x41d0040.
    private void tmrInfUnsuspend()
    {
        unsuspendTimer.Enabled = false;
        if (Connected)
            Transmit(UsbService.Str, UsbObject.PowerState);
    }

    // 0x41cdba4 "prDeviceChange" (WDM +0x60).
    private void prDeviceChange(object sender)
    {
        DWriteLn(Connected ? "CONNECT: TRUE" : "CONNECT: FALSE");
        ignoreTransmits = false;
        if (!Connected && flashActive)
        {
            if (DebugAll)
                DWriteLn("prDeviceChange: Premature flashing end");
            flashActive = false;
            flashStopSent = false;
        }
        if (suspended)
        {
            if (DebugAll)
                DWriteLn("prDeviceChange: System gone into suspend mode");
            if (Connected)
                unsuspendTimer.Enabled = true;
            return;
        }
        if (DebugAll)
            DWriteLn("prDeviceChange: Passing ConnectedChange event on");
        OnConnectedChange?.Invoke(this);
        if (Connected)
        {
            if (DebugAll)
                DWriteLn("prDeviceChange: Setting Initialised TRUE (starts init process)");
            SetInitialised(true);
        }
        else
        {
            if (DebugAll)
                DWriteLn("prDeviceChange: Setting Initialised FALSE");
            SetInitialised(false);
        }
    }

    // 0x41cddfc "prReceiveFromWDM": assemble bytes one by one into telegrams.
    private void prReceiveFromWDM(object sender, byte[] data)
    {
        if (DebugAll)
            DWriteLn("prReceiveFromWDM BEGIN");
        foreach (var b in data)
        {
            var t = (uint)Environment.TickCount;
            if (rxBuffer.Count > 0 && t - rxLastTick > TGinterByteTimeout)
            {
                postOffice.Warning(this, 0x1d, "Telegram timed out (Space = " + (t - rxLastTick) + " mS)");
                DWriteLn("RX DISCARD: " + Hex(rxBuffer));
                rxBuffer.Clear();
            }
            rxLastTick = t;
            var bad = false;
            switch (rxBuffer.Count)
            {
                case 0:
                    if (b == TBLActiveTG.Start)
                        rxBuffer.Add(b);
                    else
                    {
                        postOffice.Warning(this, 0x1d, "Illegal Telegram Start Character: 0x" + b.ToString("X2"));
                        bad = true;
                    }
                    break;
                case 1:
                    if (b >= 2)
                        rxBuffer.Add(b);
                    else
                    {
                        postOffice.Warning(this, 0x1d, "Illegal Telegram Size: " + b);
                        bad = true;
                    }
                    break;
                default:
                    if (rxBuffer.Count == rxBuffer[1] + 2)
                    {
                        if (b == TBLActiveTG.End)
                        {
                            rxBuffer.Add(b);
                            var frame = rxBuffer.ToArray();
                            rxBuffer.Clear();
                            rxLastTick = 0;
                            ReceiveTelegram(frame);
                        }
                        else
                        {
                            postOffice.Warning(this, 0x1d, "Illegal Telegram Stop Character: 0x" + b.ToString("X2"));
                            bad = true;
                        }
                    }
                    else
                        rxBuffer.Add(b);
                    break;
            }
            if (bad)
            {
                if (Debug)
                {
                    rxBuffer.Add(b);
                    DWriteLn("RX DISCARD: " + Hex(rxBuffer));
                }
                rxBuffer.Clear();
                rxLastTick = 0;
            }
        }
        if (DebugAll)
            DWriteLn("prReceiveFromWDM END");
    }

    // 0x41cec54 (name not confirmed in the original): check frame and distribute.
    private void ReceiveTelegram(byte[] t)
    {
        var n = t.Length;
        Telegram?.Invoke("RX", t);
        DWriteLn("RX: " + FormatTelegram(t));
        if (n < 5)
        {
            postOffice.Warning(this, 0x1d, "Bad USB Telegram Size: " + n);
            return;
        }
        if (t[0] != TBLActiveTG.Start || t[n - 1] != TBLActiveTG.End)
        {
            postOffice.Warning(this, 0x1d, "Bad USB Telegram Header: 0x" + t[0].ToString("X2") + "/0x" + t[n - 1].ToString("X2"));
            return;
        }
        if (t[1] != n - 3)
        {
            postOffice.Warning(this, 0x1d, "Bad USB Telegram Data Size: " + t[1]);
            return;
        }
        var service = (UsbService)(t[2] & 0xE0);
        if (service is not (UsbService.Inf or UsbService.Rds))
        {
            postOffice.Warning(this, 0x1d, "Bad Telegram Service: 0x" + ((byte)service).ToString("X2"));
            return;
        }
        var obj = (UsbObject)(t[2] & 0x1F);
        if (!Enum.IsDefined(obj))
        {
            postOffice.Warning(this, 0x1d, "Bad Telegram Object: 0x" + ((byte)obj).ToString("X2"));
            return;
        }
        if (!Initialised && obj is not (UsbObject.MlStatus or UsbObject.Versions))
        {
            DWriteLn("RX: IGNORING last Telegram");
            return;
        }
        switch (obj)
        {
            case UsbObject.Ml or UsbObject.Ir or UsbObject.Sound or UsbObject.Key or UsbObject.HeadPhoneSwitch or UsbObject.Regs
                or UsbObject.PowerLink or UsbObject.Debug or UsbObject.DeviceId or UsbObject.FanStatus or UsbObject.UserSound:
                OnReceive?.Invoke(this, obj, t[3..^1]);
                break;
            case UsbObject.MlStatus:
                ReceiveMLstatus(t);
                break;
            case UsbObject.Device:
                if (t[3] == 0)
                {
                    postOffice.Warning(this, 0x1c, "USB Device has reset itself");
                    SetInitialised(false);
                    SetInitialised(true);
                }
                else
                    postOffice.Warning(this, 0x1d, "Illegal Device State: " + t[3].ToString("X2"));
                break;
            case UsbObject.Versions:
                ReceiveVersions(t);
                break;
            case UsbObject.Flash:
                ReceiveFlash();
                break;
            default:
                // The original outputs the ordinal, not the code (table 0x421a7a8).
                postOffice.Warning(this, 0x1d, "Illegal Telegram Object 0x" + Array.IndexOf(ObjectCodes, (byte)obj).ToString("X2"));
                break;
        }
    }

    /// <summary>Object codes in ordinal order (table 0x421a7a8).</summary>
    internal static readonly byte[] ObjectCodes =
        [(byte)UsbObject.Ml, (byte)UsbObject.MlStatus, (byte)UsbObject.Ir, (byte)UsbObject.Sound, (byte)UsbObject.Key, (byte)UsbObject.SoundSw, (byte)UsbObject.HeadPhoneSwitch, (byte)UsbObject.HeadPhoneMute, (byte)UsbObject.Device, (byte)UsbObject.Regs, (byte)UsbObject.Versions, (byte)UsbObject.PowerLink, (byte)UsbObject.Volume, (byte)UsbObject.Bass, (byte)UsbObject.Treble, (byte)UsbObject.Balance, (byte)UsbObject.Loudness, (byte)UsbObject.Flash, (byte)UsbObject.FlashExtended, (byte)UsbObject.Debug, (byte)UsbObject.DeviceId, (byte)UsbObject.PowerState, (byte)UsbObject.Option, (byte)UsbObject.FanControl, (byte)UsbObject.PlLinkData, (byte)UsbObject.FanStatus, (byte)UsbObject.UserSound];

    // 0x41ce864 (name not confirmed in the original).
    private void ReceiveMLstatus(byte[] t)
    {
        var n = t.Length;
        if (n < 7)
        {
            postOffice.Warning(this, 0x1d, "Bad ML-Status Telegram Size: " + n);
            return;
        }
        var stateChanged = t[3] != MLstate;
        var adrChanged = t[5] != NodeAddress;
        MLstate = t[3];
        TxBufFree = t[4] != 0;
        NodeAddress = t[5];
        if (NodeAddress != 0xFF)
        {
            if (NodeAddress is < 1 or > 0x7F)
            {
                postOffice.Warning(this, 0x1e, "Illegal Node address: 0x" + NodeAddress.ToString("X2"));
                NodeAddress = nodeAdr;
                DWriteLn("BAD NODE ADR: USING 0x" + NodeAddress.ToString("X2"));
            }
            nodeAdr = NodeAddress;
        }
        if (Initialised && TxBufFree)
        {
            txBufFreeTimer.Enabled = false;
            SendNextML();
        }
        if (Initialising && (mlStartSent || mlStopSent) && MLstate == 1)
        {
            DWriteLn("INITIALISING: GET VERSION");
            FirmSWver = 0;
            VersionByte5 = 0;
            BLHWVersion = 0;
            Transmit(UsbService.Rd, UsbObject.Versions);
        }
        if (stateChanged)
            OnMLstateChange?.Invoke(this);
        if (adrChanged)
            OnNodeAdrChange?.Invoke(this);
        switch (MLstate)
        {
            case 0 or 1:
                break;
            case 2:
                postOffice.Warning(this, 0x1f, "ML-ERROR: ADR_CONFIG_IMPOSS");
                break;
            case 4:
                postOffice.Warning(this, 0x20, "ML-ERROR: LINK_TIED_DOWN");
                break;
            case 6:
                postOffice.Warning(this, 0x21, "ML-ERROR: LINK_TIED_UP");
                break;
            case 8:
                postOffice.Warning(this, 0x22, "ML-ERROR: CD_32");
                break;
            default:
                postOffice.Warning(this, 0x23, "ML-ERROR: Unknown: 0x" + MLstate.ToString("X2"));
                break;
        }
    }

    // Versions branch of 0x41cec54 (0x41cef8c ff.): remember firmware/hardware, check firmware, WR/Option, READY.
    private void ReceiveVersions(byte[] t)
    {
        var n = t.Length;
        if (n >= 8)
        {
            FirmSWver = (ushort)(t[3] << 8 | t[4]);
            VersionByte5 = t[5];
            BLHWVersion = t[6];
        }
        else if (n >= 6)
        {
            FirmSWver = 9;
            VersionByte5 = 0;
            BLHWVersion = 1;
        }
        else
        {
            postOffice.Warning(this, 0x1d, "Bad Version Telegram Size: " + n);
            return;
        }
        if (FirmSWver < 0x30)
            postOffice.Warning(this, 0x1a, "BeoLink-Active firmware version is too low (" + FirmSWver.ToString("X4") + ")");
        if (!(Initialising && (mlStartSent || mlStopSent)))
            return;
        if (FirmSWver >= 0x75)
        {
            DWriteLn("INITIALISING: TRANSMIT OPTION");
            if (OptionData(SystemConfiguration) is { } option)
                Transmit(UsbService.Wr, UsbObject.Option, option);
        }
        else
            DWriteLn("INITIALISING: TRANSMIT OPTION (Dropped)");
        Initialising = false;
        mlStartSent = false;
        mlStopSent = false;
        Initialised = true;
        TxBufFree = true;
        initTimeoutTimer.Enabled = false;
        DWriteLn("INITIALISING: READY");
        OnInitChange?.Invoke(this);
    }

    /// <summary>
    /// Payload of WR/Option (receive filter of the box) per SystemConfiguration (jump table 0x41cf09f); 0 and above 8
    /// without option. Name not confirmed in the original.
    /// </summary>
    public static byte[]? OptionData(int systemConfiguration) => systemConfiguration switch
    {
        1 => [0x02, 0xC0, 0xC1, 0x80],
        2 => [0x01, 0xC0, 0x80, 0x83],
        3 => [0x00, 0x82, 0x80, 0x83],
        4 => [0x10, 0xC1, 0x80, 0x83, 0x04],
        5 => [0x10, 0xC1, 0x80, 0x83, 0x05],
        6 => [0x10, 0xC1, 0x80, 0x83, 0x06],
        7 => [0x10, 0x80, 0x80, 0x83, 0x07],
        8 => [0x10, 0xC1, 0x80, 0x83, 0x08],
        _ => null,
    };

    // 0x41ce2bc, branch without flashing in progress (TBLactiveFlash is not rebuilt, +0x55 stays off).
    private void ReceiveFlash()
    {
        if (flashActive)
            return;
        if (flashStopSent)
        {
            DWriteLn("Ignoring all transmits from now on");
            ignoreTransmits = true;
            flashStopSent = false;
        }
        else if ((uint)Environment.TickCount - 0 > 500) // +0x70 (last flash tick) stays 0 without flashing
            postOffice.Warning(this, 0x1d, "Unexpected Flash Object received");
    }

    // 0x41cfa48 (name not confirmed in the original): send the next WR/ML when the box is free.
    private void SendNextML()
    {
        if (txQueue.Count == 0 || !TxBufFree)
            return;
        var frame = txQueue[0];
        TxBufFree = false;
        WritePipe(frame);
        txQueue.RemoveAt(0);
        txBufFreeTimer.Enabled = true;
    }

    // 0x41cf560 (name not confirmed in the original).
    private void WritePipe(byte[] frame)
    {
        if (!WDM.Connected)
        {
            DWriteLn("TX FAIL(2): " + FormatTelegram(frame));
            postOffice.Warning(this, 0x18, "Not connected to USB device");
            return;
        }
        if (ignoreTransmits)
        {
            DWriteLn("TX: IGNORING " + FormatTelegram(frame));
            return;
        }
        DWriteLn("TX: " + FormatTelegram(frame));
        try
        {
            Telegram?.Invoke("TX", frame);
            if (WDM.Write(frame) == 0)
                DWriteLn("X-TRA USB-TX: OK");
            else
            {
                DWriteLn("X-TRA USB-TX: Re-transmit again");
                WDM.Write(frame);
            }
        }
        catch (Exception)
        {
            DWriteLn("TX FAIL(1): " + FormatTelegram(frame));
            postOffice.Warning(this, 0x19, "Transmit failed while seemingly connected to USB device");
        }
    }

    /// <summary>
    /// 0x41cb0ec (name not confirmed in the original): telegram as text for "RX: "/"TX: ". Assumption: the names of tables
    /// 0x421a78c and 0x421a7c4 match the names of the enums; the ML text of 0x41c9f44 (other unit) is hex here.
    /// </summary>
    public static string FormatTelegram(byte[] t)
    {
        var n = t.Length;
        string text;
        if (n < 4)
            text = "Bad USB Telegram Size";
        else if (t[0] != TBLActiveTG.Start || t[n - 1] != TBLActiveTG.End)
            text = "Bad USB Telegram Header";
        else if (t[1] != n - 3)
            text = "Bad USB Telegram Data Size";
        else if (!Enum.IsDefined((UsbService)(t[2] & 0xE0)))
            text = "Bad Telegram Service";
        else if (!Enum.IsDefined((UsbObject)(t[2] & 0x1F)))
            text = "Bad Telegram Object";
        else
            text = $"{(UsbService)(t[2] & 0xE0)} {(UsbObject)(t[2] & 0x1F)}({Hex(t[3..^1])})";
        return text + " [Raw " + Hex(t) + "]";
    }

    private static string Hex(IEnumerable<byte> bytes) => string.Join(" ", bytes.Select(b => b.ToString("X2")));
}

/// <summary>
/// Original: class TMLServerWDM (method table 0x41c5f10, base TMLServerBaseObject; unit not determined) – access
/// to the box driver with read thread. Deviation (for technical reasons): the original talks to the driver
/// beopcusb.sys, the rebuild to WinUSB or libusb (LibUsbDotNet); the read thread is replaced by <see cref="Poll"/> in
/// the box thread. Only the interface used by TUSBMLproxy is rebuilt.
/// </summary>
public sealed class TMLServerWDM : TMLServerBaseObject
{
    public const int VendorId = 0x0CD4;
    public const int ProductId = 0x0101;
    private const int MaxPacketSize = 9;

    // GUID_DEVINTERFACE_USB_DEVICE: with the generic Windows "WinUsb Device" driver
    // the box has no interface GUID of its own through which LibUsbDotNet would find it.
    private static readonly Guid UsbDeviceInterface = new("a5dcbf10-6530-11d2-901f-00c04fb951ed");

    private UsbDevice? device;
    private UsbEndpointReader? reader;
    private UsbEndpointWriter? writer;

    /// <summary>Field +0x2c.</summary>
    public bool Connected => device is not null;

    /// <summary>Event +0x58: bytes read.</summary>
    public event Action<object, byte[]>? OnReceive;

    /// <summary>Event +0x60: device opened/closed or removed.</summary>
    public event Action<object>? OnDeviceChange;

    /// <summary>VMT +0x18: open or close the device. Assumption: without a device there is an exception ("USB Device not found").</summary>
    public void SetConnected(bool value)
    {
        if (value == Connected)
            return;
        if (value)
        {
            device = (OperatingSystem.IsWindows() ? OpenWinUsb() : null)
                ?? UsbDevice.OpenUsbDevice(new UsbDeviceFinder(VendorId, ProductId))
                ?? throw new InvalidOperationException("USB Device not found");
            writer = device.OpenEndpointWriter(WriteEndpointID.Ep01, EndpointType.Interrupt);
            reader = device.OpenEndpointReader(ReadEndpointID.Ep01, MaxPacketSize, EndpointType.Interrupt);
        }
        else
            Close();
        OnDeviceChange?.Invoke(this);
    }

    /// <summary>VMT +0x28: 0 = written, otherwise error code.</summary>
    public int Write(byte[] data)
    {
        if (writer is null)
            return -1;
        var error = writer.Write(data, 1000, out var written);
        return error == ErrorCode.None && written == data.Length ? 0 : error == ErrorCode.None ? -1 : (int)error;
    }

    /// <summary>Read one USB packet (at most 9 bytes) and report it; on a read error the device counts as removed. Rebuild-specific.</summary>
    public void Poll(int timeoutMs)
    {
        if (reader is null)
            return;
        var buffer = new byte[MaxPacketSize];
        var error = reader.Read(buffer, timeoutMs, out var read);
        if (error != ErrorCode.None && error != ErrorCode.IoTimedOut)
        {
            DWriteLn("USB read error: " + error);
            Close();
            OnDeviceChange?.Invoke(this);
            return;
        }
        if (read > 0)
            OnReceive?.Invoke(this, buffer[..read]);
    }

    private void Close()
    {
        reader = null;
        writer = null;
        device?.Close();
        device = null;
        UsbDevice.Exit();
    }

    private static UsbDevice? OpenWinUsb()
    {
        WinUsbDevice.GetDevicePathList(UsbDeviceInterface, out var paths);
        var path = paths.FirstOrDefault(p =>
            p.Contains($"vid_{VendorId:x4}&pid_{ProductId:x4}", StringComparison.OrdinalIgnoreCase));
        return path != null && WinUsbDevice.Open(path, out var device) ? device : null;
    }
}

/// <summary>
/// USB telegram of the BeoPort box: 0x60, length, service|object, payload, 0x61 (original: frame code
/// in the same unit, 0x41cb0ec and 0x41cec54). The type name is derived from the debug text
/// "TransmitBLActiveTGasText", not confirmed as a type in the original.
/// The length byte is total length − 3.
/// </summary>
public sealed record TBLActiveTG(UsbService Service, UsbObject Object, byte[] Data)
{
    public const byte Start = 0x60;
    public const byte End = 0x61;

    public byte[] ToBytes()
    {
        if (Data.Length > 254)
            throw new InvalidOperationException($"Nutzdaten zu lang: {Data.Length}");

        var bytes = new byte[Data.Length + 4];
        bytes[0] = Start;
        bytes[1] = (byte)(Data.Length + 1);
        bytes[2] = (byte)((byte)Service | (byte)Object);
        Data.CopyTo(bytes, 3);
        bytes[^1] = End;
        return bytes;
    }

    public static TBLActiveTG Parse(ReadOnlySpan<byte> bytes)
    {
        if (bytes.Length < 4)
            throw new FormatException($"Bad USB Telegram Size: {bytes.Length}");
        if (bytes[0] != Start || bytes[^1] != End)
            throw new FormatException($"Bad USB Telegram Header: 0x{bytes[0]:X2}/0x{bytes[^1]:X2}");
        if (bytes[1] != bytes.Length - 3)
            throw new FormatException($"Bad USB Telegram Data Size: {bytes[1]}");

        var service = (UsbService)(bytes[2] & 0xE0);
        if (!Enum.IsDefined(service))
            throw new FormatException($"Bad Telegram Service: 0x{(byte)service:X2}");

        var obj = (UsbObject)(bytes[2] & 0x1F);
        if (!Enum.IsDefined(obj))
            throw new FormatException($"Bad Telegram Object: 0x{(byte)obj:X2}");

        return new TBLActiveTG(service, obj, bytes[3..^1].ToArray());
    }
}
