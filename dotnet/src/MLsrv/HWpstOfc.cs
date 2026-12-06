using LibUsbDotNet;
using LibUsbDotNet.Main;
using LibUsbDotNet.WinUsb;

namespace MLsrv;

// Original: unit HWpstOfc (0x41cab48–0x41d0fb0). All methods run in the box thread of the host (TMLserverControl in MLsrvControl).
// Internally the original works with ordinals (tables 0x421a784 service, 0x421a7a8 object); the rebuild uses
// the codes directly (UsbService/UsbObject), the result on the wire is the same.
// Not rebuilt: TRS232MLproxy (0x41c8f50–0x41c9434, gray box on the COM port): it does not use the COM port itself
// but the Windows 9x VXD driver \\.\VML_L2D.VXD (unit 0x41c84d0, DeviceIoControl, fnVXDBOconfig). On Windows NT
// the original always takes USB (see the constructor of THWpostOffice) and never creates it; a VXD does not exist
// there. Never reached on NT therefore: L2 error 0x41c9028 ("L2 Communication failure: "), Create 0x41c90cc,
// Destroy 0x41c9174, window procedure 0x41c91a8, VMT +0x10 0x41c92ec, transmit 0x41c9314, 0x41c9404, and the RS232
// handlers of THWpostOffice 0x41cb9dc / 0x41cbaac.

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
        // 0x41cb4a5/0x41cb52e: +0x20 = useUsb, but GetVersionEx with dwPlatformId = VER_PLATFORM_WIN32_NT (2, 0x41cb533)
        // sets it to 1. Only with +0x20 = 0 (Windows 9x) the original takes the RS232 branch 0x41cb60d (TRS232MLproxy.Create
        // 0x41c90cc with the handlers 0x41cb95c, 0x41cb9dc "RS232 ML Error 0x" and 0x41cbaac receive); on NT it jumps over
        // it (0x41cb608). The rebuild runs only on NT-type systems (or Linux/macOS, without the VXD as well): always USB.
        _ = useUsb;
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

    /// <summary>
    /// Destructor 0x41cb804 ("Destroy BEGIN/END"): close the box and free the USB proxy, swallow errors
    /// (the RS232 part of the original does not apply, see the unit comment).
    /// </summary>
    public override void Destroy()
    {
        if (DebugAll)
            DWriteLn("Destroy BEGIN");
        try
        {
            USBproxy.SetConnected(false);
            USBproxy.Destroy();
        }
        catch
        {
        }
        base.Destroy();
        if (DebugAll)
            DWriteLn("Destroy END");
    }

    /// <summary>
    /// VMT +0x2c, 0x41cb9b4 (name not confirmed in the original; MlipcSystem 0x4208540): Randomize, then error
    /// simulation for flashing: <paramref name="flashFileErrors"/> → TBLactiveFlash +0x1fc,
    /// <paramref name="flashErrors"/> → TUSBMLproxy +0x80 (0 = off, otherwise Random(n) per step, 0 and 1 simulate an error).
    /// </summary>
    public void SimulateErrors(int flashFileErrors, int flashErrors)
    {
        // Randomize: Random.Shared is seeded already.
        if (USBproxy is not null)
        {
            USBproxy.simulateFlashErrors = flashErrors;
            USBproxy.Flash.simulateFileErrors = flashFileErrors;
        }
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
    internal readonly THWpostOffice postOffice;     // +0x34 (TBLactiveFlash reports through it)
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
    private readonly TTimer flashTimer;             // +0x2c
    internal bool flashActive;                      // +0x55 (TBLactiveFlash reads it)
    private bool flashStopSent;                     // +0x56
    private bool flashExtended;                     // +0x5c: FlashExtended blocks instead of single bytes
    private readonly int flashBlockSize;            // +0x60: bytes per FlashExtended telegram
    private bool flashBytePending;                  // +0x64: byte of the next block already read
    private ushort flashPendingAddress;             // +0x66
    private byte flashPendingData;                  // +0x68
    private uint flashStartTick, flashLastTick;     // +0x6c, +0x70
    private int flashCount;                         // +0x74: bytes flashed
    private bool suspended, connectedBeforeSuspend; // +0x7c, +0x7d
    private bool ignoreTransmits;                   // +0x7f
    internal int simulateFlashErrors;               // +0x80 (THWpostOffice.SimulateErrors)

    /// <summary>Hook +0xb0 (TBLactiveFlash 0x41d0554): next byte; finished/error/address/data are var parameters.</summary>
    internal delegate void FlashNextByteHandler(object sender, ref bool finished, ref bool error, ref ushort address, ref byte data);

    /// <summary>Hook +0xc0 (TBLactiveFlash 0x41d09d8): all bytes flashed; <paramref name="cancel"/> preset to true, false = activate.</summary>
    internal delegate void FlashEndHandler(object sender, int count, ref bool cancel);

    internal FlashNextByteHandler? OnFlashNextByte;  // +0xb0
    internal Action<object, byte>? OnFlashError;     // +0xb8 (TBLactiveFlash 0x41d0930)
    internal FlashEndHandler? OnFlashEnd;            // +0xc0

    /// <summary>Texts of the flash error codes (table [0x421a8bc] = 0x421a604).</summary>
    internal static readonly string[] FlashErrorNames =
        ["None", "Byte Flash Error", "Illegal Flash Error", "Byte Flash Timeout", "USB Device disconnected",
         "Required event handler not defined", "Syntax Error in HEX file", "Checksum Error in Hex file"];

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
        flashBlockSize = 0x14;
        WDM = new TMLServerWDM();
        WDM.SetDebug(debug);
        WDM.SetDebugAll(debugAll);
        WDM.OnDebug += ForwardDebug;
        WDM.OnDeviceChange += prDeviceChange;
        WDM.OnReceive += prReceiveFromWDM;
        Flash = new TBLactiveFlash(this);
        Flash.SetDebug(Debug);
        Flash.SetDebug(DebugAll); // as in the original (0x41cd198): SetDebug a second time, not SetDebugAll
        Flash.OnDebug += ForwardDebug;
        startDelayTimer = new TTimer { Interval = delayInitialise, Enabled = false, OnTimer = tmrStartDelay };
        initTimeoutTimer = new TTimer { Interval = 12000, Enabled = false, OnTimer = tmrInitTimeout };
        txBufFreeTimer = new TTimer { Interval = 6000, Enabled = false, OnTimer = tmrTxBufFree };
        flashTimer = new TTimer { Enabled = false, Interval = 1000, OnTimer = tmrFlash };
        unsuspendTimer = new TTimer { Interval = 2000, Enabled = false, OnTimer = tmrInfUnsuspend };
        MLstate = 0;
        NodeAddress = 0xFF;
        if (DebugAll)
            DWriteLn("CreateInit END");
    }

    /// <summary>Field +0x18: driver access.</summary>
    public TMLServerWDM WDM { get; }

    /// <summary>Field +0x1c: flashing the box firmware from an Intel HEX file.</summary>
    public TBLactiveFlash Flash { get; }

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

    /// <summary>Field +0x5a: wait time for the flash answer in ms (registry "TimeoutFlashResult").</summary>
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

    /// <summary>Event +0xc8: the box acknowledged STP/Flash (or the acknowledgement was simulated after a timeout). Name not confirmed in the original.</summary>
    public event Action<object>? OnFlashStopAck;

    /// <summary>VMT +0x00, 0x41cd4c0.</summary>
    public override void SetDebug(bool value)
    {
        base.SetDebug(value);
        WDM?.SetDebug(value);
        Flash?.SetDebug(value);
    }

    /// <summary>VMT +0x04, 0x41cd4ec.</summary>
    public override void SetDebugAll(bool value)
    {
        base.SetDebugAll(value);
        WDM?.SetDebugAll(value);
        Flash?.SetDebugAll(value);
    }

    /// <summary>
    /// Destructor 0x41cd3b4 ("Destroy BEGIN/END"): free the flash object and the timers, detach and free the
    /// driver access, release the queues (DeallocateHWnd: MLsrv has no window).
    /// </summary>
    public override void Destroy()
    {
        if (DebugAll)
            DWriteLn("Destroy BEGIN");
        Flash.Destroy();
        flashTimer.Enabled = false;
        txBufFreeTimer.Enabled = false;
        initTimeoutTimer.Enabled = false;
        startDelayTimer.Enabled = false;
        unsuspendTimer.Enabled = false;
        WDM.OnReceive -= prReceiveFromWDM;
        WDM.OnDeviceChange -= prDeviceChange;
        WDM.Destroy();
        txQueue.Clear();
        rxBuffer.Clear();
        if (DebugAll)
            DWriteLn("Destroy END");
        base.Destroy();
    }

    // Frame 60, length, service|object, data, 61: part of TransmitRaw (0x41cf888), not a procedure of its own.
    internal static byte[] Frame(byte serviceObject, byte[] data) => [TBLActiveTG.Start, (byte)(data.Length + 1), serviceObject, .. data, TBLActiveTG.End];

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
            flashTimer.Enabled = false;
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
            flashTimer.Enabled = false;
            FlashError(4);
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
                ReceiveFlash(t);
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

    // 0x41ce2bc (name not confirmed in the original): answer of the box to STR/WR Flash (byte 3: 0 OK, 1 byte
    // flash error), during flashing send the next byte (Flash) or block (FlashExtended).
    private void ReceiveFlash(byte[] t)
    {
        var result = t[3];
        if (flashActive)
        {
            flashTimer.Enabled = false;
            if (simulateFlashErrors > 0)
            {
                switch (Random.Shared.Next(simulateFlashErrors))
                {
                    case 0:
                        DWriteLn("** SIMULATING FLASH ERROR (#0)");
                        result = 1;
                        break;
                    case 1:
                        DWriteLn("** SIMULATING FLASH ERROR (#1)");
                        result = 2;
                        break;
                }
            }
            switch (result)
            {
                case 0:
                    if (OnFlashNextByte is not { } next)
                    {
                        postOffice.Warning(this, 0x25, "OnFlashNextByte is not defined");
                        flashActive = false;
                        FlashError(5);
                    }
                    else if (flashExtended)
                    {
                        var buffer = new byte[flashBlockSize + 2];
                        var finished = false;
                        var error = false;
                        ushort address = 0;
                        byte data = 0;
                        if (flashBytePending)
                        {
                            address = flashPendingAddress;
                            data = flashPendingData;
                            finished = false;
                        }
                        else
                        {
                            finished = true;
                            next(this, ref finished, ref error, ref address, ref data);
                        }
                        if (!finished)
                        {
                            flashBytePending = false;
                            var last = address;
                            var n = 1;
                            buffer[0] = (byte)(address >> 8);
                            buffer[1] = (byte)address;
                            buffer[2] = data;
                            while (!finished && flashBlockSize > n)
                            {
                                finished = true;
                                error = false;
                                next(this, ref finished, ref error, ref address, ref data);
                                if (!finished && address == last + 1)
                                {
                                    buffer[n + 2] = data;
                                    n++;
                                    last = address;
                                }
                                else if (!finished)
                                {
                                    finished = true;
                                    flashBytePending = true;
                                    flashPendingAddress = address;
                                    flashPendingData = data;
                                }
                            }
                            if (finished && error)
                                FlashStop(false);
                            else
                            {
                                Transmit(UsbService.Wr, UsbObject.FlashExtended, buffer[..(n + 2)]);
                                flashCount += n;
                                flashTimer.Interval = FlashResultTimeout;
                                flashTimer.Enabled = true;
                            }
                        }
                        else
                            FlashEnd(error);
                    }
                    else
                    {
                        var finished = true;
                        var error = false;
                        ushort address = 0;
                        byte data = 0;
                        next(this, ref finished, ref error, ref address, ref data);
                        if (finished)
                            FlashEnd(error);
                        else
                        {
                            Transmit(UsbService.Wr, UsbObject.Flash, (byte)(address >> 8), (byte)address, data);
                            flashCount++;
                            flashTimer.Interval = FlashResultTimeout;
                            flashTimer.Enabled = true;
                        }
                    }
                    break;
                case 1:
                    flashActive = false;
                    if (OnFlashError is not null)
                        FlashError(1);
                    else
                        postOffice.Warning(this, 0x25, "OnFlashError is not defined");
                    break;
                default:
                    postOffice.Warning(this, 0x1d, "Bad Flash-Object value: " + result.ToString("X2"));
                    flashActive = false;
                    FlashError(2);
                    break;
            }
        }
        else if (flashStopSent)
        {
            if (DebugAll)
                DWriteLn("Ignoring all transmits from now on");
            ignoreTransmits = true;
            FlashStopAck();
        }
        else if ((uint)Environment.TickCount - flashLastTick > 500)
            postOffice.Warning(this, 0x1d, "Unexpected Flash Object received");

        // End of the data (same code in both branches of the original): error → stop without STP/Flash; otherwise
        // ask the receiver of +0xc0 (preset: cancel), cancel → without STP/Flash, activate → STP/Flash.
        void FlashEnd(bool error)
        {
            if (error)
                FlashStop(false);
            else if (OnFlashEnd is not null)
            {
                var cancel = true;
                DoOnFlashEnd(flashCount, ref cancel);
                FlashStop(!cancel);
            }
            else
                FlashStop(false);
        }
    }

    /// <summary>
    /// VMT +0x2c, 0x41cfafc ("FlashStart BEGIN/END"): STR/Flash to the box, then the box asks for the bytes
    /// (<see cref="ReceiveFlash"/>); 11 s for the first answer. Called by <see cref="TBLactiveFlash.FlashHex"/>.
    /// </summary>
    internal void FlashStart(bool extended)
    {
        if (DebugAll)
            DWriteLn("FlashStart BEGIN");
        if (OnFlashNextByte is null || OnFlashError is null)
            throw new InvalidOperationException("FlashStart: OnFlashNextByte and OnFlashError have not been assigned");
        if (!flashActive)
        {
            flashActive = true;
            flashStopSent = false;
            flashBytePending = false;
            flashExtended = extended;
            flashCount = 0;
            try
            {
                if (Debug)
                    DWriteLn("FLASH: START");
                Transmit(UsbService.Str, UsbObject.Flash);
                flashTimer.Interval = 11000;
                flashTimer.Enabled = true;
                flashStartTick = (uint)Environment.TickCount;
                flashLastTick = flashStartTick;
            }
            catch
            {
                flashActive = false;
                flashTimer.Enabled = false;
                throw;
            }
        }
        else
            postOffice.Warning(this, 0x25, "FlashStart: Flashing is already active");
        if (DebugAll)
            DWriteLn("FlashStart END");
    }

    /// <summary>
    /// VMT +0x30, 0x41cfd0c ("FlashStop BEGIN/END"): end flashing; with <paramref name="sendStop"/> STP/Flash to the
    /// box (activates the new program) and wait 100 ms for the acknowledgement.
    /// </summary>
    internal void FlashStop(bool sendStop)
    {
        if (DebugAll)
            DWriteLn("FlashStop BEGIN");
        flashTimer.Enabled = false;
        if (flashActive)
        {
            if (Debug)
                DWriteLn("FLASH: STOP");
            try
            {
                if (sendStop)
                {
                    Transmit(UsbService.Stp, UsbObject.Flash);
                    flashTimer.Interval = 100;
                    flashTimer.Enabled = true;
                    flashStopSent = true;
                }
            }
            finally
            {
                flashActive = false;
                flashLastTick = (uint)Environment.TickCount;
            }
        }
        else
            postOffice.Warning(this, 0x25, "FlashStop: Flashing is not active");
        if (DebugAll)
            DWriteLn("FlashStop END");
    }

    // VMT +0x10, 0x41cfe6c: "ERROR: " + text, then hook +0xb8.
    private void FlashError(byte code)
    {
        DWriteLn("ERROR: " + FlashErrorNames[code]);
        OnFlashError?.Invoke(this, code);
    }

    // VMT +0x14, 0x41cfef8.
    private void DoOnFlashEnd(int count, ref bool cancel)
    {
        if (DebugAll)
            DWriteLn("DoOnFlashEnd");
        OnFlashEnd?.Invoke(this, count, ref cancel);
    }

    // VMT +0x18, 0x41cff4c.
    private void FlashStopAck()
    {
        flashTimer.Enabled = false;
        flashStopSent = false;
        OnFlashStopAck?.Invoke(this);
    }

    // 0x41cff88: no answer of the box in time.
    private void tmrFlash()
    {
        flashTimer.Enabled = false;
        flashActive = false;
        if (flashStopSent)
        {
            postOffice.Warning(this, 0x25, "FlashStop ACK not received. Simulating it instead.");
            FlashStopAck();
        }
        else
        {
            postOffice.Warning(this, 0x25, "Flash byte Write response TIMEOUT");
            FlashError(3);
        }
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
/// Original: unit HWpstOfc, class TBLactiveFlash (method table 0x41cb098, base TMLServerBaseObject) – flashes the
/// firmware of the box from an Intel HEX file: reads the file line by line and hands the bytes to the USB proxy
/// (hooks +0xb0/+0xb8/+0xc0 of <see cref="TUSBMLproxy"/>). Created by the USB proxy (field +0x1c).
/// Event and method names not confirmed in the original, except where a debug text names them.
/// </summary>
public sealed class TBLactiveFlash : TMLServerBaseObject
{
    private readonly TUSBMLproxy usbProxy;  // +0x218
    private string fileName = "";           // +0x18
    private ushort baseAddress;             // +0x1c: added to the record address
    private StreamReader? file;             // +0x20 TextFile (null = fmClosed)
    private string line = "";               // +0x1ec
    private int lineNo;                     // +0x1f0
    private int recordAddress;              // +0x1f4
    private int recordCount;                // +0x1f8
    internal int simulateFileErrors;        // +0x1fc (THWpostOffice.SimulateErrors)

    /// <summary>VMT +0x1c, 0x41d0068 ("CreateInit BEGIN/END").</summary>
    internal TBLactiveFlash(TUSBMLproxy usbProxy)
    {
        Name = "BLactiveFlash_";
        if (DebugAll)
            DWriteLn("CreateInit BEGIN");
        this.usbProxy = usbProxy ?? throw new InvalidOperationException("CreateInit: USBMLproxy is nil");
        usbProxy.OnFlashEnd = prFlashEnd;
        if (DebugAll)
            DWriteLn("CreateInit END");
    }

    /// <summary>Event +0x200: progress text (sender, text).</summary>
    public event Action<object, string>? OnMessage;

    /// <summary>Event +0x208: flash error (sender, code; texts <c>TUSBMLproxy</c> table 0x421a604).</summary>
    public event Action<object, byte>? OnError;

    /// <summary>
    /// Hook +0x210: all data flashed (sender, number of bytes). The original passes a var parameter preset to 1;
    /// the result is its new value: true = cancel, false = activate the new program in the box (STP/Flash).
    /// Without a receiver the flash counts as cancelled.
    /// </summary>
    public Func<object, int, bool>? OnFlashEnd { get; set; }

    /// <summary>Destructor 0x41d0180 ("Destroy").</summary>
    public override void Destroy()
    {
        if (DebugAll)
            DWriteLn("Destroy");
        base.Destroy();
    }

    /// <summary>
    /// VMT +0x20, 0x41d0d3c ("FlashHex"): flash the Intel HEX file <paramref name="fileName"/>; the addresses of the
    /// file are moved by <paramref name="baseAddress"/>. <paramref name="extended"/>: FlashExtended blocks of 20 bytes
    /// instead of single bytes.
    /// </summary>
    public void FlashHex(string fileName, ushort baseAddress, bool extended)
    {
        if (!usbProxy.flashActive)
        {
            if (File.Exists(fileName))
            {
                if (DebugAll)
                    DWriteLn("FlashHex(): Version=" + GetFileVersion(fileName) + ", File=" + fileName);
                this.fileName = fileName;
                this.baseAddress = baseAddress;
                line = "";
                lineNo = 0;
                file?.Dispose();
                file = new StreamReader(fileName, System.Text.Encoding.Latin1);
                usbProxy.OnFlashNextByte = GetNextByte;
                usbProxy.OnFlashError = prFlashError;
                usbProxy.FlashStart(extended);
            }
            else
                usbProxy.postOffice.Warning(this, 0x25, "FlashHex: Hex file does not exist");
        }
        else
        {
            DWriteLn("FlashHex: Flashing is already Active");
            usbProxy.postOffice.Warning(this, 0x25, "");
        }
    }

    /// <summary>VMT +0x24, 0x41d0f0c: cancel a running flash (without STP/Flash).</summary>
    public void FlashCancel()
    {
        if (usbProxy.flashActive)
        {
            usbProxy.FlashStop(false);
            DebugOut("Flash has been cancelled");
        }
    }

    // VMT +0x10, 0x41d01c8.
    private void DebugOut(string text)
    {
        if (DebugAll)
            DWriteLn(text);
        OnMessage?.Invoke(this, text);
    }

    // VMT +0x14, 0x41d01fc.
    private void Error(byte code)
    {
        DWriteLn("ERROR: " + TUSBMLproxy.FlashErrorNames[code]);
        OnError?.Invoke(this, code);
    }

    // VMT +0x18, 0x41d0288.
    private void DoFlashEnd(int count, ref bool cancel)
    {
        if (OnFlashEnd is { } handler)
            cancel = handler(this, count);
    }

    // 0x41d02a8: check the Intel HEX record in line (":" count address type data checksum); afterwards line holds
    // only the data hex. Fields +0x1f8 count, +0x1f4 address.
    private void ParseLine(out bool formatError, out bool checksumError)
    {
        formatError = true;
        checksumError = false;
        byte sum = 0;
        if (line.Length == 0 || line[0] != ':')
            return;
        line = Delete(line, 1, 1);
        recordCount = StrToIntDef("$" + Copy(line, 1, 2), -1);
        if (recordCount < 0)
            return;
        sum += (byte)recordCount;
        line = Delete(line, 1, 2);
        recordAddress = StrToIntDef("$" + Copy(line, 1, 4), -1);
        if (recordAddress < 0)
            return;
        sum += (byte)((ushort)recordAddress >> 8);
        sum += (byte)recordAddress;
        line = Delete(line, 1, 4);
        var type = StrToIntDef(Copy(line, 1, 2), -1); // without "$" as in the original
        if ((uint)type >= 2)
            return;
        sum += (byte)type;
        line = Delete(line, 1, 2);
        if (line.Length != (recordCount + 1) * 2)
            return;
        var checksum = StrToIntDef("$" + Copy(line, recordCount * 2 + 1, 2), -1);
        if (checksum < 0)
            return;
        sum += (byte)checksum;
        line = Delete(line, line.Length, 1);
        line = Delete(line, line.Length, 1);
        var value = 0;
        for (var i = 1; i <= recordCount && value >= 0; i++)
        {
            value = StrToIntDef("$" + Copy(line, (i - 1) * 2 + 1, 2), -1);
            sum += (byte)value;
        }
        if (value < 0)
            return;
        formatError = false;
        if (sum != 0)
            checksumError = true;
    }

    // 0x41d0554 (hook +0xb0 of the USB proxy): next byte of the file; at the end finished, on a bad line error.
    private void GetNextByte(object sender, ref bool finished, ref bool error, ref ushort address, ref byte data)
    {
        if (line != "")
        {
            data = (byte)Convert.ToInt32(Copy(line, 1, 2), 16);
            line = Delete(line, 1, 2);
            address = (ushort)(recordAddress + baseAddress);
            recordAddress++;
            finished = false;
            return;
        }
        while (file is not null && !file.EndOfStream && line == "")
        {
            line = file.ReadLine() ?? "";
            lineNo++;
            line = line.Trim();
            if (line != "" && line[0] != ':')
                line = "";
        }
        if (line != "")
        {
            var original = line;
            ParseLine(out var formatError, out var checksumError);
            if (simulateFileErrors > 0)
            {
                switch (Random.Shared.Next(simulateFileErrors))
                {
                    case 0:
                        DWriteLn("** SIMULATING FLASH FILE ERROR (#0)");
                        formatError = true;
                        break;
                    case 1:
                        DWriteLn("** SIMULATING FLASH FILE ERROR (#1)");
                        checksumError = true;
                        break;
                }
            }
            if (!formatError && !checksumError)
            {
                DebugOut("Line #" + lineNo + ": Flashing \"" + line + "\"");
                GetNextByte(sender, ref finished, ref error, ref address, ref data);
                return;
            }
            var text = formatError
                ? "Syntax Error in HEX file: \"" + original + "\""
                : "Checksum Error in HEX file: \"" + original + "\"";
            DebugOut(text);
            usbProxy.postOffice.Warning(this, 0x25, text);
            CloseFile();
            finished = true;
            address = 0;
            data = 0;
            error = true;
            Error(formatError ? (byte)6 : (byte)7);
        }
        else
        {
            finished = true;
            address = 0;
            data = 0;
            error = false;
            CloseFile();
        }
    }

    // 0x41d0930 (hook +0xb8 of the USB proxy).
    private void prFlashError(object sender, byte code)
    {
        DWriteLn("prFlashError(" + code + ")");
        CloseFile();
        Error(code);
    }

    // 0x41d09d8 (hook +0xc0 of the USB proxy): ask the receiver of +0x210 whether to activate the new program.
    private void prFlashEnd(object sender, int count, ref bool cancel)
    {
        if (DebugAll)
            DWriteLn("prFlashEnd BEGIN");
        DebugOut("All data flashed");
        if (OnFlashEnd is not null)
        {
            cancel = true;
            DoFlashEnd(count, ref cancel);
            DebugOut(cancel ? "Flash has been cancelled" : "Activating new program in USB device");
        }
        else
            DebugOut("Flash has been cancelled");
        if (DebugAll)
            DWriteLn("prFlashEnd END");
    }

    // 0x41d0b0c: version from the first line "Vmmnn..." of the file: "mm.nn" (Str with width 2), otherwise "00.00 (undefined)".
    private static string GetFileVersion(string fileName)
    {
        var result = "";
        if (File.Exists(fileName))
        {
            using var reader = new StreamReader(fileName, System.Text.Encoding.Latin1);
            while (!reader.EndOfStream && result == "")
            {
                var s = (reader.ReadLine() ?? "").Trim();
                if (s.Length >= 5 && char.ToUpperInvariant(s[0]) == 'V')
                    result = StrToIntDef(Copy(s, 2, 2), 0).ToString().PadLeft(2) + "." + StrToIntDef(Copy(s, 4, 2), 0).ToString().PadLeft(2);
            }
        }
        if (result == "")
            result = "00.00 (undefined)";
        return result;
    }

    private void CloseFile()
    {
        file?.Dispose();
        file = null;
    }

    // RTL: Copy and Delete with 1-based index, StrToIntDef with "$" for hex.
    private static string Copy(string s, int index, int count)
    {
        if (index < 1)
            index = 1;
        if (index > s.Length)
            return "";
        return s.Substring(index - 1, Math.Min(count, s.Length - index + 1));
    }

    private static string Delete(string s, int index, int count) =>
        index < 1 || index > s.Length ? s : s.Remove(index - 1, Math.Min(count, s.Length - index + 1));

    private static int StrToIntDef(string s, int def) =>
        s.StartsWith('$')
            ? int.TryParse(s.AsSpan(1), System.Globalization.NumberStyles.AllowHexSpecifier, null, out var hex) ? hex : def
            : int.TryParse(s, System.Globalization.NumberStyles.AllowLeadingSign, null, out var dec) ? dec : def;
}

/// <summary>
/// Original: class TMLServerWDM (method table 0x41c5f10, base TMLServerBaseObject; unit not determined) – access
/// to the box driver with read thread. Deviation (for technical reasons): the original talks to the driver
/// beopcusb.sys, the rebuild to WinUSB or libusb (LibUsbDotNet); the read thread is replaced by <see cref="Poll"/> in
/// the box thread of the host (see TUSBMLproxy.Poll). Only the interface used by TUSBMLproxy is rebuilt.
/// Agreed replacement (docs/Architektur.md): every procedure of the original class and of its read thread
/// TMLServerWDMReadThread is assigned to the member that replaces it (see the member comments).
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

    /// <summary>
    /// VMT +0x0c, 0x41c6614 (Create): Name "MLServerWDM___". Replaced: the read thread (TMLServerWDMReadThread.Create
    /// 0x41c632c, GlobalAlloc read buffer) and the critical section of Transmit are not needed (see <see cref="Poll"/>).
    /// </summary>
    public TMLServerWDM()
    {
        Name = "MLServerWDM___";
    }

    /// <summary>
    /// Destructor 0x41c66c0 ("Destroy BEGIN/END"): SetConnected(false), then free the read thread (+0x18) and the
    /// critical section (+0x4c), inherited 0x41c5bd4. Replaced: the rebuild has neither; "INTERNAL ERROR: Destroy while
    /// InTransmit" cannot occur because <see cref="Write"/> is synchronous.
    /// </summary>
    public override void Destroy()
    {
        if (DebugAll)
            DWriteLn("Destroy BEGIN");
        SetConnected(false);
        if (DebugAll)
            DWriteLn("Destroy END");
        base.Destroy();
    }

    /// <summary>Field +0x2c.</summary>
    public bool Connected => device is not null;

    /// <summary>Event +0x58: bytes read.</summary>
    public event Action<object, byte[]>? OnReceive;

    /// <summary>Event +0x60: device opened/closed or removed.</summary>
    public event Action<object>? OnDeviceChange;

    /// <summary>
    /// VMT +0x18, 0x41c6b60 ("Connect BEGIN", CreateFile on "\PIPE00"/"\PIPE01"): open or close the device. Replaces also
    /// 0x41c6404 (no new handle while the read thread runs), 0x41c64f4 (start the read thread, "Must define FileHandle
    /// before Thread Resume") and 0x41c6274 (exception class EMLServerWDM; here InvalidOperationException).
    /// Assumption: without a device there is an exception ("USB Device not found").
    /// </summary>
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

    /// <summary>
    /// VMT +0x28, 0x41c7554 ("Transmit BEGIN", WriteFile with overlapped wait): 0 = written, otherwise error code. Replaces
    /// also VMT +0x20, 0x41c6ae0 ("Not Connected to USB Device": here -1) and 0x41c71d4 ("Reconnect" after a failed
    /// WriteFile; here the error code goes to the caller).
    /// </summary>
    public int Write(byte[] data)
    {
        if (writer is null)
            return -1;
        var error = writer.Write(data, 1000, out var written);
        return error == ErrorCode.None && written == data.Length ? 0 : error == ErrorCode.None ? -1 : (int)error;
    }

    /// <summary>
    /// Read one USB packet (at most 9 bytes) and report it; on a read error the device counts as removed. Agreed
    /// addition; replaces the read thread: Execute 0x41c6550 (ReadFileEx, SleepEx), thread VMT 0x41c648c and 0x41c64e0,
    /// the completion callback 0x41c5f5c, the access checks of the receive buffer 0x41c646c / 0x41c647c / 0x41c63b0,
    /// fetching the received bytes 0x41c67b4, VMT +0x10, 0x41c73f0 ("Receive BEGIN"), the read error 0x41c68a4
    /// ("ReadError: 0x…", "Forcing Disconnect") and VMT +0x24, 0x41c73d8 (forced disconnect).
    /// </summary>
    internal void Poll(int timeoutMs)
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

    /// <summary>Replaces VMT +0x14, 0x41c6b24 (CloseHandle of the pipes) and the destructor of the read thread 0x41c6374.</summary>
    private void Close()
    {
        reader = null;
        writer = null;
        device?.Close();
        device = null;
        UsbDevice.Exit();
    }

    /// <summary>Replaces VMT +0x1c, 0x41c69a4 (device path via SetupDiGetClassDevs / SetupDiGetDeviceInterfaceDetail).</summary>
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
internal sealed record TBLActiveTG(UsbService Service, UsbObject Object, byte[] Data)
{
    public const byte Start = 0x60;
    public const byte End = 0x61;
}
