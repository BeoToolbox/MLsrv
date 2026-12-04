using System.Diagnostics;

namespace MLsrv;

// Original: unit MLgenDev. All methods run in the box thread. Received telegrams (tg) count from the destination byte,
// without checksum; L = tg.Length. The original often checks the length one too short or not at all and then reads
// past the end (stack contents); the rebuild reads 0 there (At).

/// <summary>
/// Original: unit MLgenDev, class TMLgenericDevice (method table 0x41d6bec, parent TMLServerBaseComponentWithState,
/// instance size 0xD4) – a source on the Master Link as seen by the PC. The sequences (states 1 SourceSelect,
/// 4 SourceControl, 6 HardStandby, 7 SoftStandby) run via the state stack; requests come via
/// TMLcentralSources (ActivateParentState → <see cref="ActivateInternalState"/>).
/// In the original the events are method pointers (one receiver, sender = device); names not confirmed in the original.
/// </summary>
public class TMLgenericDevice : TMLServerBaseComponentWithState
{
    /// <summary>Names of the triggers of a selection (field +0x67, table [0x421a8e8] = 0x421a624).</summary>
    public static readonly string[] ActivatorNames = ["Unknown", "IR", "Timer", "Application"];

    protected readonly TMLsystem system;    // +0x40
    private readonly TTimer lcsTimer;       // +0x44
    private bool audioReleasedBySoftStandby; // +0x48
    private bool videoReleasedBySoftStandby; // +0x49
    private byte softStandbyA, softStandbyB, softStandbyC, softStandbySource; // +0x4c, +0x4d, +0x4e, +0x4f
    private byte sourceControlKey;          // +0xd0
    private byte hardStandbyEvent, hardStandbyLink, hardStandbyLocal; // +0xd1, +0xd2, +0xd3
    private string friendlyName = "";

    /// <summary>VMT +0x80, 0x41d6e28 ("Create"). Owner omitted as TComponent; it must be TMLcentralSources.</summary>
    public TMLgenericDevice(TMLcentralSources? owner, TMLsystem? system)
    {
        if (system is null)
            throw new ArgumentException("TMLgenericDevice.MLsystem has not been assigned");
        Owner = owner ?? throw new ArgumentException("TMLgenericDevice: Owner is not of class TMLcentralSources");
        this.system = system;
        SoftStandbyAnswer = true;
        lcsTimer = new TTimer { Interval = 10000, Enabled = false, OnTimer = OnLcsTimer };
        Reset(false);
        InternetSwitch = system.InternetSwitch;
    }

    /// <summary>TComponent.Owner.</summary>
    public TMLcentralSources Owner { get; }

    /// <summary>Display name (field +0x50, confirmed "FriendlyName="). Rebuild: also TComponent.Name for the debug output.</summary>
    public string FriendlyName
    {
        get => friendlyName;
        protected set
        {
            friendlyName = value;
            Name = value;
        }
    }

    /// <summary>Source number (field +0x54); TMLlistenInDevice sets it anew, the admin for N.MUSIC/N.RADIO from the registry.</summary>
    public MlSource Source { get; set; }

    /// <summary>IR link byte (field +0x55), compared with IR byte 1: 1 audio, 0 video, 5 V.TAPE/V.DVD.</summary>
    public byte IrLink { get; protected set; }

    /// <summary>Beo4 source key (field +0x56), compared with IR byte 3; the admin sets it for N.MUSIC/N.RADIO.</summary>
    public byte Beo4Key { get; set; }

    /// <summary>Field +0x57, compared with IR byte 0 &amp; 0x7F. Meaning not confirmed (Assumption: device number).</summary>
    public byte IrByte0 { get; protected set; }

    /// <summary>Field +0x58, compared with IR byte 2. Meaning not confirmed.</summary>
    public byte IrByte2 { get; protected set; }

    /// <summary>Audio source (field +0x59): telegrams to the audio master 0xC1, otherwise to the video master 0xC0.</summary>
    public bool Audio { get; protected set; }

    /// <summary>Field +0x5a, always 1; only then does the admin send the program number on timer play (0x42111c8).</summary>
    public bool AcceptsNumber { get; protected set; }

    /// <summary>Activity (field +0x5b, 0x82 byte 13 or 0x87 byte 21).</summary>
    public byte StatusActivity { get; private set; }

    /// <summary>Program or track number (field +0x5c, 0x82 byte 12 or 0x87 byte 19).</summary>
    public byte StatusPosition { get; private set; }

    /// <summary>Digit last sent with <see cref="SendNumber"/> (field +0x5d); the admin sets the program number here.</summary>
    public byte LastDigit { get; set; }

    /// <summary>16-bit value (field +0x5e, byte 17 low, 18 high), 0xFFFF if the 0x82 telegram is too short.</summary>
    public ushort StatusMediaPosition { get; private set; }

    /// <summary>Type12 mode of the source selection, 1 or 2 (field +0x60).</summary>
    public byte Type12 { get; protected set; }

    /// <summary>Connection via the Master Link (field +0x61, 0x44 state 5 with byte 10 = 2); GetLinkBits bit 1.</summary>
    public bool ListenLink { get; private set; }

    /// <summary>Local connection (field +0x62, 0x44 state 5 with byte 10 = 1); GetLinkBits bit 0.</summary>
    public bool ListenLocal { get; private set; }

    /// <summary>Field +0x63 from 0x87 byte 25 (1 → off, 2–4 → on). Meaning not confirmed.</summary>
    public bool Field63 { get; private set; }

    /// <summary>Field +0x64 from 0x44 byte 10 or 0x87 byte 22. Meaning not confirmed.</summary>
    public bool Field64 { get; private set; }

    /// <summary>Field +0x65 from 0x44 state 5 byte 24. Meaning not confirmed.</summary>
    public byte Field65 { get; private set; }

    /// <summary>The device is running (field +0x66; 0x41d7ff0 reads it).</summary>
    public bool Active { get; protected set; }

    /// <summary>Trigger of the running selection (field +0x67), see <see cref="ActivatorNames"/>.</summary>
    public byte Activator { get; protected set; }

    /// <summary>Text from type 0x2C / payload 0x0006 (field +0x68).</summary>
    public string StatusText { get; private set; } = "";

    /// <summary>Field +0x6c: on 0x44 state 7 send the SoftStandby answer to the master (constructor: on).</summary>
    protected bool SoftStandbyAnswer { get; set; }

    /// <summary>Field +0x6d, SAT only: remember selection via IR with Type12 = 2 (+0x6e).</summary>
    protected bool RememberIrType2 { get; set; }

    /// <summary>Selected via IR with Type12 = 2 (field +0x6e, SAT only).</summary>
    public bool SelectedByIrType2 { get; private set; }

    /// <summary>Registry "InternetSwitch" (field +0x70).</summary>
    public int InternetSwitch { get; }

    /// <summary>Last network source 0x7A/0xA1 from 0x44 state 7 (field +0x4a).</summary>
    public byte LastNetSource { get; private set; }

    /// <summary>Rejection code from 0x44 state 9, byte 16 (field +0x4b).</summary>
    public byte RejectCode { get; private set; }

    /// <summary>Wait time for LINK_CONNECT_STATUS in ms (0x41d8c14 / 0x41d8c1c; admin: registry "TimeoutLCSmlDev").</summary>
    public int Timeout
    {
        get => lcsTimer.Interval;
        set => lcsTimer.Interval = value;
    }

    /// <summary>Now running or no longer running (event +0x78 → TMLcentralSources 0x41da014).</summary>
    public event Action<object>? OnActiveChange;

    /// <summary>Status changed (event +0x80 via <see cref="DoStatusChange"/>; receiver is the status handler of the Ml… source).</summary>
    public event Action<object>? OnStatusChange;

    /// <summary>Muted by the master (event +0x88: 1 on 0x44 state 7, 0 on state 5) → central +0x68.</summary>
    public event Action<object, bool>? OnMuteByMaster;

    /// <summary>Replaced by the master (event +0x90 on 0x44 state 7) → central +0x70.</summary>
    public event Action<object, bool>? OnReplaced;

    /// <summary>Standby or off (event +0x98) → central +0x78.</summary>
    public event Action<object>? OnStandby;

    /// <summary>Selected again via IR, was already running (event +0xa0) → central +0x80.</summary>
    public event Action<object>? OnReselected;

    /// <summary>HardStandby: key not obtained (event +0xa8) → central +0x88.</summary>
    public event Action<object>? OnHardStandbyFail;

    /// <summary>Connection kind changed, HardStandby only partial (event +0xb0) → central +0x90.</summary>
    public event Action<object>? OnConnectionChange;

    /// <summary>Network source replaced with InternetSwitch = 1 (event +0xb8, source) → central +0xa0.</summary>
    public event Action<object, byte>? OnNetSourceReplaced;

    /// <summary>Source selection rejected (event +0xc0, code +0x4b) → central +0x98.</summary>
    public event Action<object, byte>? OnSelectRejected;

    /// <summary>PRI_SYSTEM_STATUS received (event +0xc8) → central +0xa8.</summary>
    public event Action<object>? OnSystemStatus;

    /// <summary>
    /// VMT +0x88, 0x41d6ffc (name not confirmed in the original): clear state, running, connection and status, wait time
    /// off. With <paramref name="notify"/>: +0x78 if it was running, +0x38 if it was busy, status on every change.
    /// Not cleared: +0x48–+0x4f, +0x5d and +0xd0–+0xd3.
    /// </summary>
    public virtual void Reset(bool notify)
    {
        var wasActive = Active;
        var wasBusy = State != cStateIdle || SubState != cSubStateIdle;
        var changed = wasActive || wasBusy || StatusActivity != 0 || StatusPosition != 0 || StatusMediaPosition != 0
            || Type12 != 0 || ListenLink || ListenLocal || Field63 || Field64 || Field65 != 0 || StatusText != ""
            || SelectedByIrType2;
        State = cStateIdle;
        SubState = cSubStateIdle;
        Active = false;
        Activator = 0;
        ListenLink = false;
        ListenLocal = false;
        StatusActivity = 0;
        StatusPosition = 0;
        StatusMediaPosition = 0;
        Type12 = 0;
        Field63 = false;
        Field64 = false;
        Field65 = 0;
        StatusText = "";
        lcsTimer.Enabled = false;
        SelectedByIrType2 = false;
        if (!notify)
            return;
        if (wasActive)
            OnActiveChange?.Invoke(this);
        if (wasBusy)
            DoOnStateChange(this);
        if (changed)
            DoStatusChange();
    }

    /// <summary>VMT +0x54, 0x41d7104: wait time for LINK_CONNECT_STATUS runs exactly in state 1/substate 5.</summary>
    public override void SetState(byte state, byte subState)
    {
        lcsTimer.Enabled = state == cStateSourceSelect && subState == cSubStateWaitLCSresult;
        base.SetState(state, subState);
    }

    /// <summary>VMT +0x8c, 0x41d7138 ("ActivateInternalState", confirmed in the error text): take over request from the stack and start it.</summary>
    public virtual void ActivateInternalState(TStateRecord record)
    {
        if (IsBusy())
        {
            system.Warning(this, 0x30, "Illegal ActivateInternalState when busy");
            return;
        }
        switch (record.State)
        {
            case cStateSourceSelect:
                Type12 = record.P1;
                Activator = record.Activator;
                break;
            case cStateListenIn:
                Activator = record.Activator;
                break;
            case cStateSourceControl:
                sourceControlKey = record.P2;
                break;
            case cStateHardStandby:
                hardStandbyEvent = record.P3;
                hardStandbyLink = record.P4;
                hardStandbyLocal = record.P5;
                break;
        }
        SetState(record.State, cSubStateIdle);
        Trigger(cActionBegin, 0, 0, 0);
    }

    /// <summary>VMT +0x58, 0x41d7204 ("prStateMachineTrigger"); a = parameter (ecx), b/c = stack values.</summary>
    public override void Trigger(byte action, byte a, byte b, byte c)
    {
        base.Trigger(action, a, b, c);
        switch (State)
        {
            case cStateIdle:
                break;
            case cStateSourceSelect:
                prStateMachineSourceSelect(action);
                break;
            case cStateSourceControl:
                prStateMachineSourceControl(action);
                break;
            case cStateHardStandby:
                prStateMachineHardStandby(action);
                break;
            case cStateSoftStandby:
                prStateMachineSoftStandby();
                break;
            default:
                system.Warning(this, 0x31, "TMLgenericDevice.prStateMachineTrigger: Illegal State #" + State);
                SetState(cStateIdle, cSubStateIdle);
                system.StateStack.Next();
                break;
        }
    }

    // ---- Requests to the state stack ----

    /// <summary>
    /// VMT +0x9c, 0x41d7e48 ("TMLgenericDevice.Activate"): select the source, only if the device is not running. Type12
    /// from +0x60, otherwise audio 2, video 1 with LocalTVavailable (sys+0x25), otherwise 2.
    /// </summary>
    public virtual void Activate(byte activator)
    {
        Trace.WriteLine("TMLgenericDevice.Activate(" + ActivatorName(activator) + "). FriendlyName=" + FriendlyName);
        if (Active)
            return;
        var type12 = Type12;
        if (type12 == 0)
            type12 = (byte)(Audio ? 2 : system.LocalTVavailable ? 1 : 2);
        system.StateStack.Push(new TStateRecord(this, cStateSourceSelect) { Activator = activator, P1 = type12 });
    }

    /// <summary>0x41d7e04 (name not confirmed in the original): control key to the running source (state 4, SrcCtrCmd).</summary>
    public void SourceControl(byte key)
    {
        if (Active)
            system.StateStack.Push(new TStateRecord(this, cStateSourceControl) { P2 = key });
    }

    /// <summary>
    /// VMT +0xa0, 0x41d7f5c (name not confirmed in the original, state "HardStandby"): release the source, only if the
    /// device is running. <paramref name="p3"/> ≠ 0: afterwards event +0x98 if it no longer runs; <paramref name="p4"/>/<paramref name="p5"/>
    /// ≠ 0: release the connection via the link (+0x61) or local (+0x62).
    /// </summary>
    public virtual void HardStandby(byte p3, byte p4, byte p5)
    {
        if (Active)
            system.StateStack.Push(new TStateRecord(this, cStateHardStandby) { P3 = p3, P4 = p4, P5 = p5 });
    }

    /// <summary>VMT +0xa4, 0x41d7fb0 (name not confirmed in the original, state "SoftStandby"): sign off only this node, only if the device is running.</summary>
    public virtual void SoftStandby()
    {
        if (Active)
            system.StateStack.Push(new TStateRecord(this, cStateSoftStandby));
    }

    // Keys (names not confirmed in the original, meaning per Beo4 codes; Assumption). In the original the device classes
    // override them only with a call to the inherited method.

    /// <summary>VMT +0x68, 0x41d80ec: key 0x35.</summary>
    public virtual void Play() => SourceControl((byte)MLsrv.Beo4Key.Play);

    /// <summary>VMT +0x6c, 0x41d80f4: key 0x36.</summary>
    public virtual void Stop() => SourceControl((byte)MLsrv.Beo4Key.Stop);

    /// <summary>VMT +0x70, 0x41d810c: key 0x34.</summary>
    public virtual void Wind() => SourceControl((byte)MLsrv.Beo4Key.Wind);

    /// <summary>VMT +0x74, 0x41d8114: key 0x32.</summary>
    public virtual void Rewind() => SourceControl((byte)MLsrv.Beo4Key.Rewind);

    /// <summary>VMT +0x78, 0x41d80fc: key 0x1E.</summary>
    public virtual void StepUp() => SourceControl(0x1E);

    /// <summary>VMT +0x7c, 0x41d8104: key 0x1F.</summary>
    public virtual void StepDown() => SourceControl(0x1F);

    /// <summary>VMT +0x98, 0x41d811c: any key.</summary>
    public virtual void SendKey(byte key) => SourceControl(key);

    /// <summary>
    /// 0x41d7ff4 (name not confirmed in the original): number as digit keys. As in the original the tens digit checks the
    /// original number (≥ 10), not the remainder; the last digit is remembered in +0x5d.
    /// </summary>
    public void SendNumber(byte n)
    {
        var rest = n;
        if (n >= 100)
            SourceControl((byte)(n / 100));
        rest = (byte)(rest % 100);
        if (n >= 10)
            SourceControl((byte)(rest / 10));
        rest = (byte)(rest % 10);
        LastDigit = rest;
        SourceControl(rest);
    }

    /// <summary>0x41d8064 (name not confirmed in the original): bit 0 = local connection (+0x62), bit 1 = via the link (+0x61).</summary>
    public byte GetLinkBits() => (byte)((ListenLocal ? 1 : 0) | (ListenLink ? 2 : 0));

    /// <summary>
    /// 0x41d807c (name from "SetType12: Illegal Type 1/2 Mode"): remember the mode; if the device is running, re-select
    /// (briefly +0x66 = 0, Activate with the previous trigger). With a mode other than 1/2 CrashDump and FatalError, then continue.
    /// </summary>
    public void SetType12(byte mode)
    {
        if (mode is not (1 or 2))
        {
            system.CrashDump();
            TMLsystem.FatalError(this, "SetType12: Illegal Type 1/2 Mode");
        }
        Type12 = mode;
        if (!Active)
            return;
        Active = false;
        Activate(Activator);
        Active = true;
    }

    /// <summary>VMT +0x84, 0x41d8124 (name not confirmed in the original): event +0x80.</summary>
    public virtual void DoStatusChange() => OnStatusChange?.Invoke(this);

    // ---- Reception ----

    /// <summary>
    /// VMT +0x90, 0x41d7a84 (name not confirmed in the original): telegram distributor. Status 0x44/0x82/0x87, text
    /// 0x2C/0x0006 and STANDBY 0x10 of the own source; plus always the broadcast "standby to all" (0x80, payload 0x11).
    /// </summary>
    public virtual void TGprocess(byte[] tg)
    {
        var l = tg.Length;
        if (l >= 1 && system.AcceptAddr(tg[0], false, true) && l >= 3)
        {
            if (At(tg, 3) == (byte)MlTelegramType.Status && l >= 7)
            {
                switch (At(tg, 6) << 8 | At(tg, 7))
                {
                    case (int)MlPayload.LinkConnectStatus:
                        prLinkConnectStatus(tg);
                        break;
                    case (int)MlPayload.PriSystemStatus:
                        prPriSystemStatus(tg);
                        break;
                    case (int)MlPayload.SourceStatus:
                        if (l >= 9 && At(tg, 9) == 4)
                            prSourceStatus(tg);
                        break;
                }
            }
            else if (At(tg, 3) == (byte)MlTelegramType.InfSta && l >= 7)
            {
                if ((At(tg, 6) << 8 | At(tg, 7)) == (int)MlPayload.StatusText)
                    prStatusText(tg);
            }
            else if (At(tg, 3) == (byte)MlTelegramType.CommandA && l >= 10 && tg[6] == 0 && tg[7] == (byte)MlPayload.StandbySoft && tg[8] >= 1 && tg[9] == 4
                     && At(tg, 10) == (byte)Source && Active)
            {
                Reset(true);
                OnStandby?.Invoke(this);
            }
        }
        if (At(tg, 0) == (byte)MlNode.All && At(tg, 3) == (byte)MlTelegramType.CommandA && At(tg, 6) == 0 && At(tg, 7) == (byte)MlPayload.StandbyHard && At(tg, 9) == 1 && Active)
        {
            Reset(true);
            OnStandby?.Invoke(this);
        }
    }

    /// <summary>
    /// VMT +0x94, 0x41d7c34 ("TGIRprocess", confirmed: "TMLgenericDevice.TGIRprocess - toplevel!!!"): IR code
    /// (byte 0 format, 1 link, 2 unit, 3 key). The own Beo4 source key selects the source; with the device running,
    /// control keys and standby (0x0C).
    /// </summary>
    public virtual void TGIRprocess(byte[] ir, ref bool handled)
    {
        Trace.WriteLine("TMLgenericDevice.TGIRprocess - toplevel!!!");
        if ((ir[0] & 0x7F) == IrByte0 && ir[2] == IrByte2 && ir[3] == Beo4Key)
        {
            SelectedByIrType2 = false;
            if (!Audio && (ir[1] == 1 || system.SystemConfiguration == 6))
            {
                SetType12(2);
                if (RememberIrType2)
                    SelectedByIrType2 = true;
            }
            var wasActive = Active;
            Activate(1);
            if (wasActive)
                OnReselected?.Invoke(this);
            handled = true;
        }
        if (!Active)
            return;
        if ((ir[1] == IrLink || (!Audio && (GetLinkBits() & 2) != 0 && ir[1] == 1))
            && (ir[0] & 0x7F) == IrByte0 && ir[2] == IrByte2 && IsSourceControlKey(ir[3]))
        {
            SourceControl(ir[3]);
            handled = true;
        }
        if (ir[3] != (byte)MLsrv.Beo4Key.Standby)
            return;
        switch (ir[1])
        {
            case 0:
                if (!Audio)
                {
                    HardStandby(1, 1, 1);
                    handled = true;
                }
                break;
            case 1:
                if (Audio || (GetLinkBits() & 2) != 0)
                {
                    Trace.WriteLine("TMLgenericDevice.TGIRprocess - standby!!!");
                    HardStandby(1, 1, 1);
                    handled = true;
                }
                break;
            case 0x0F:
                Reset(true);
                OnStandby?.Invoke(this);
                break;
        }
    }

    /// <summary>0x41c943c (unit not determined, name not confirmed in the original): control keys that go to a running source (bit field 0x41c9450, only up to 0xDF).</summary>
    public static bool IsSourceControlKey(byte key) => key <= 0xDF && (SourceControlKeys[key >> 3] >> (key & 7) & 1) != 0;

    private static readonly byte[] SourceControlKeys = Convert.FromHexString("FF4F00C27F2FF4E4C00E00300000EFC30000000000000000FF1FFE03");

    // ---- Telegram builders ----

    /// <summary>
    /// Sender by SystemConfiguration (jump tables 0x41d8173, 0x41d827b, 0x41d8349, 0x41d84c5): 2 → 0xC0,
    /// 4–6/8 → 0xC1, 3/7 → own node; HardStandby with 1 → 0xC0. With 0/1 the original does not set the byte otherwise
    /// (stack contents, cannot be replicated); the rebuild then takes the own node. Name not confirmed in the original.
    /// </summary>
    protected byte SenderAddress(bool hardStandby) => system.SystemConfiguration switch
    {
        1 when hardStandby => (byte)MlNode.Vm,
        2 => (byte)MlNode.Vm,
        4 or 5 or 6 or 8 => (byte)MlNode.Am,
        _ => system.Node,
    };

    private byte MasterAddress => (byte)(Audio ? MlNode.Am : MlNode.Vm);

    /// <summary>
    /// Source selection (0x41d8144, name not confirmed in the original): <c>Z S 01 0B 00 00 00 45 07 01 m Q 00 02 x y 00</c>;
    /// m = 1/2, x y = 00 01 in mode 1, otherwise 01 00.
    /// </summary>
    public static byte[] SourceSelectTelegram(byte destination, byte sender, MlSource source, byte mode) =>
        MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.CommandB, 0x00, 0x00, 0x00, (byte)MlPayload.SourceRequest, 0x07, 0x01,
            (byte)(mode == 1 ? 0x01 : 0x02), (byte)source, 0x00, 0x02, (byte)(mode == 1 ? 0x00 : 0x01), (byte)(mode == 1 ? 0x01 : 0x00), 0x00]);

    /// <summary>Control key (0x41d824c, name not confirmed in the original): <c>Z S 01 0A 00 00 00 0D 02 01 Q T</c>.</summary>
    public static byte[] SourceControlTelegram(byte destination, byte sender, MlSource source, byte key) =>
        MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.CommandA, 0x00, 0x00, 0x00, (byte)MlPayload.Beo4Key, 0x02, 0x01, (byte)source, key]);

    /// <summary>STANDBY of this node only (0x41d8324, name not confirmed in the original): <c>Z S 01 0A 00 00 00 10 03 03 a b c</c>.</summary>
    public static byte[] SoftStandbyTelegram(byte destination, byte sender, byte a, byte b, byte c) =>
        MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.CommandA, 0x00, 0x00, 0x00, (byte)MlPayload.StandbySoft, 0x03, 0x03, a, b, c]);

    /// <summary>STANDBY releasing the connections (0x41d84a0, name not confirmed in the original): <c>Z S 01 0A 00 00 00 11 02 02 a b</c>.</summary>
    public static byte[] HardStandbyTelegram(byte destination, byte sender, bool link, bool local) =>
        MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.CommandA, 0x00, 0x00, 0x00, (byte)MlPayload.StandbyHard, 0x02, 0x02, (byte)(link ? 1 : 0), (byte)(local ? 1 : 0)]);

    // 0x41d8144.
    private void SendSourceSelect(byte mode) =>
        system.SendMl(SourceSelectTelegram(MasterAddress, SenderAddress(false), Source, mode));

    // 0x41d824c.
    private void SendSourceControl(byte key) =>
        system.SendMl(SourceControlTelegram(MasterAddress, SenderAddress(false), Source, key));

    // 0x41d8324: with arg, the bytes 14/15/16 remembered on replacement (network source: c = 01) back and set +0x48/+0x49
    // afterwards; otherwise with flag the fixed form audio 01 00 02 / video 00 01 03; otherwise a/b from the connections,
    // as far as not yet released via SoftStandby (then the lock is cleared), c = 01.
    private void SendSoftStandby(byte destination, bool flag, bool arg)
    {
        byte a, b, c;
        if (arg)
        {
            a = softStandbyA;
            b = softStandbyB;
            c = softStandbyC;
            if ((MlSource)softStandbySource is MlSource.NMusic or MlSource.NRadio)
                c = 0x01;
            audioReleasedBySoftStandby = softStandbyA == 1;
            videoReleasedBySoftStandby = softStandbyB == 1;
        }
        else if (flag)
            (a, b, c) = Audio ? ((byte)1, (byte)0, (byte)2) : ((byte)0, (byte)1, (byte)3);
        else
        {
            if (ListenLink && !audioReleasedBySoftStandby)
                a = 1;
            else
            {
                a = 0;
                audioReleasedBySoftStandby = false;
            }
            if (ListenLocal && !videoReleasedBySoftStandby)
                b = 1;
            else
            {
                b = 0;
                videoReleasedBySoftStandby = false;
            }
            c = 1;
        }
        system.SendMl(SoftStandbyTelegram(destination, SenderAddress(false), a, b, c));
    }

    // 0x41d84a0.
    private void SendHardStandby(byte destination, bool link, bool local) =>
        system.SendMl(HardStandbyTelegram(destination, SenderAddress(true), link, local));

    // ---- State machines ----

    /// <summary>
    /// 0x41d7454 ("prStateMachineSourceSelect"): key, master query by SystemConfiguration, source selection, then
    /// wait time for LINK_CONNECT_STATUS (timer +0x44). Success is reported by the 0x44 evaluation with trigger 9.
    /// </summary>
    protected void prStateMachineSourceSelect(byte action)
    {
        Trace.WriteLine("TMLgenericDevice.prStateMachineSourceSelect");
        switch (SubState)
        {
            case cSubStateIdle when action == cActionBegin:
                SetState(cStateSourceSelect, cSubStateKeyTransfer);
                system.FunctionKey.RequestKey(this);
                break;
            case cSubStateKeyTransfer when action == cActionKeyGranted:
                Trace.WriteLine("TMLgenericDevice.prStateMachineSourceSelect: cSubStateKeyTransfer: cActionKeyGranted");
                SetState(cStateSourceSelect, cSubStateMasterExist);
                switch (system.SystemConfiguration)
                {
                    case 1 or 2 or 3:
                        if (Audio)
                            system.MasterExist.QueryAM!.Query(this);
                        else
                            system.MasterExist.QueryVM!.Query(this);
                        break;
                    case 4 or 5 or 6 or 8:
                        SetState(cStateSourceSelect, cSubStateMasterExist);
                        system.MasterExist.QueryVM!.Query(this);
                        break;
                    default:
                        AMexist(true);
                        break;
                }
                break;
            case cSubStateKeyTransfer when action == cActionKeyDenied:
                SetState(cStateIdle, cSubStateIdle);
                system.StateStack.Next();
                DoStatusChange();
                break;
            case cSubStateMasterExist when action == cActionMasterExist:
                SetState(cStateSourceSelect, cSubStateWaitLCSresult);
                if (system.ForceType2connections)
                    Type12 = 2;
                SendSourceSelect(Type12);
                break;
            case cSubStateMasterExist when action == cActionMasterNoExist:
                system.Warning(this, 6, "Master does not exist");
                system.FunctionKey.ReleaseKey(this);
                SetState(cStateIdle, cSubStateIdle);
                system.StateStack.Next();
                break;
            case cSubStateWaitLCSresult:
                system.FunctionKey.ReleaseKey(this);
                switch (action)
                {
                    case cActionLCSSuccess:
                    case cActionLCSFail:
                        SetState(cStateIdle, cSubStateIdle);
                        system.StateStack.Next();
                        break;
                    case cActionLCSLocked:
                        // Who sends trigger 0x0A was not found in the original (0x41d75fb); rebuilt as read.
                        SetState(cStateIdle, cSubStateIdle);
                        Owner.ListenIn.ListenIn(Activator);
                        break;
                    case cActionRecordLock:
                        Reset(true);
                        system.StateStack.Next();
                        OnSelectRejected?.Invoke(this, RejectCode);
                        break;
                }
                break;
        }
    }

    // 0x41d7340 ("prStateMachineSourceControl"): key, telegram, release key. In substate 1 every trigger ends the
    // sequence; if the key is refused, the status afterwards.
    private void prStateMachineSourceControl(byte action)
    {
        Trace.WriteLine("TMLgenericDevice.prStateMachineSourceControl");
        switch (SubState)
        {
            case cSubStateIdle when action == cActionBegin:
                SetState(cStateSourceControl, cSubStateKeyTransfer);
                system.FunctionKey.RequestKey(this);
                break;
            case cSubStateKeyTransfer:
                if (action == cActionKeyGranted)
                {
                    Trace.WriteLine("TMLgenericDevice.prStateMachineSourceControl: cSubStateKeyTransfer: cActionKeyGranted");
                    SendSourceControl(sourceControlKey);
                    system.FunctionKey.ReleaseKey(this);
                }
                SetState(cStateIdle, cSubStateIdle);
                system.StateStack.Next();
                if (action == cActionKeyDenied)
                    DoStatusChange();
                break;
        }
    }

    // 0x41d7708 ("prStateMachineHardStandby"): master query before the key; then release the requested connections
    // (p4 link, p5 local). If a connection remains, the device keeps running (event +0xb0 on change).
    private void prStateMachineHardStandby(byte action)
    {
        Trace.WriteLine("TMLgenericDevice.prStateMachineHardStandby");
        switch (SubState)
        {
            case cSubStateIdle when action == cActionBegin:
                SetState(cStateHardStandby, cSubStateMasterExist);
                if (Audio)
                    system.MasterExist.QueryAM!.Query(this);
                else
                    system.MasterExist.QueryVM!.Query(this);
                break;
            case cSubStateMasterExist when action == cActionMasterExist:
                SetState(cStateHardStandby, cSubStateKeyTransfer);
                system.FunctionKey.RequestKey(this);
                break;
            case cSubStateMasterExist when action == cActionMasterNoExist:
                system.Warning(this, 0x0F, "Master to send Standby to does not exist");
                Reset(true);
                system.StateStack.Next();
                break;
            case cSubStateKeyTransfer when action == cActionKeyGranted:
            {
                Trace.WriteLine("TMLgenericDevice.prStateMachineHardStandby: cSubStateKeyTransfer: cActionKeyGranted");
                bool oldLink = ListenLink, oldLocal = ListenLocal;
                var link = ListenLink && hardStandbyLink != 0;
                var local = ListenLocal && hardStandbyLocal != 0;
                SendHardStandby(MasterAddress, link, local);
                system.FunctionKey.ReleaseKey(this);
                if (ListenLink && hardStandbyLink != 0)
                    ListenLink = false;
                if (ListenLocal && hardStandbyLocal != 0)
                    ListenLocal = false;
                if (!ListenLink && !ListenLocal)
                    Reset(true);
                else
                {
                    if (oldLink != ListenLink || oldLocal != ListenLocal)
                    {
                        OnConnectionChange?.Invoke(this);
                        DoStatusChange();
                    }
                    SetState(cStateIdle, cSubStateIdle);
                }
                if (!Active && hardStandbyEvent != 0)
                    OnStandby?.Invoke(this);
                system.StateStack.Next();
                break;
            }
            case cSubStateKeyTransfer when action == cActionKeyDenied:
                SetState(cStateIdle, cSubStateIdle);
                system.StateStack.Next();
                DoStatusChange();
                OnHardStandbyFail?.Invoke(this);
                break;
        }
    }

    // 0x41d79d4 (name not confirmed in the original): on every trigger, i.e. immediately at start: send without key and
    // master query, reset.
    private void prStateMachineSoftStandby()
    {
        SendSoftStandby(MasterAddress, false, false);
        Reset(true);
        system.StateStack.Next();
    }

    // 0x41d7a0c: no answer to the source selection; device not running, no status.
    private void OnLcsTimer()
    {
        lcsTimer.Enabled = false;
        system.Warning(this, 0x11, "Missing LINK_CONNECT_STATUS response");
        if (system.FunctionKey.LocalKeyOwner == this)
            system.FunctionKey.ReleaseKey(this);
        ResetState();
        system.StateStack.Next();
    }

    // ---- Evaluations (names not confirmed in the original) ----

    // 0x41d8588: LINK_CONNECT_STATUS. State (byte 9) 5 = connected, 7 = replaced, 9 = rejected.
    private void prLinkConnectStatus(byte[] tg)
    {
        if (!system.AcceptAddr(tg[0], false, false))
            return;
        var l = tg.Length;
        switch (At(tg, 9))
        {
            case (byte)LinkConnectState.Connected:
            {
                if (!((State == cStateSourceSelect && SubState == cSubStateWaitLCSresult) || Owner.MasterReplaced))
                    return;
                if (At(tg, 11) != (byte)Source)
                    return;
                Owner.MasterReplaced = false;
                var becomesActive = !Active;
                var connection = At(tg, 10);
                if (connection == 1)
                {
                    Field64 = true;
                    ListenLocal = true;
                }
                else if (connection == 2)
                {
                    ListenLink = true;
                    if (becomesActive)
                        Field64 = false;
                }
                if (connection is 1 or 2)
                    Field65 = l >= 24 ? At(tg, 24) : (byte)0;
                Active = true;
                if (Activator == 0)
                    Activator = Owner.GetActivator();
                OnMuteByMaster?.Invoke(this, false);
                OnActiveChange?.Invoke(this);
                DoStatusChange();
                Trigger(cActionLCSSuccess, 0, 0, 0);
                break;
            }
            case (byte)LinkConnectState.Replaced:
                if (At(tg, 11) != (byte)Source || !Active)
                    return;
                OnReplaced?.Invoke(this, true);
                OnMuteByMaster?.Invoke(this, true);
                if (SoftStandbyAnswer)
                {
                    softStandbyC = At(tg, 16);
                    softStandbyA = At(tg, 14);
                    softStandbyB = At(tg, 15);
                    softStandbySource = At(tg, 22);
                    SendSoftStandby(tg[1], true, true);
                    if ((MlSource)softStandbySource is MlSource.NMusic or MlSource.NRadio)
                    {
                        LastNetSource = softStandbySource;
                        if (InternetSwitch == 1)
                            OnNetSourceReplaced?.Invoke(this, softStandbySource);
                        else
                            OnMuteByMaster?.Invoke(this, false);
                    }
                }
                if (!(ListenLink && ListenLocal))
                    Reset(true);
                break;
            case (byte)LinkConnectState.Rejected:
                if (At(tg, 11) != (byte)Source)
                {
                    Trigger(cActionLCSFail, 0, 0, 0);
                    return;
                }
                switch (At(tg, 14) << 8 | At(tg, 15))
                {
                    case 0x10 or 0x17 or 0x20:
                        Trigger(cActionLCSFail, 0, 0, 0);
                        break;
                    case 0x30 or 0x40 or 0x50 or 0x60:
                        RejectCode = At(tg, 16);
                        Trigger(cActionRecordLock, 0, 0, 0);
                        break;
                }
                break;
        }
    }

    // 0x41d88e0: PRI_SYSTEM_STATUS of the own running source. The original assembles the text from byte 20 (PCnt − 11
    // characters) and discards it; here it is omitted.
    private void prPriSystemStatus(byte[] tg)
    {
        var l = tg.Length;
        if (!system.AcceptAddr(tg[0], false, false) || l < 11 || At(tg, 11) != (byte)Source || !Active)
            return;
        if (l >= 12)
            StatusPosition = At(tg, 12);
        if (l >= 13)
            StatusActivity = At(tg, 13);
        StatusMediaPosition = l >= 17 ? (ushort)(At(tg, 17) | At(tg, 18) << 8) : (ushort)0xFFFF;
        OnSystemStatus?.Invoke(this);
        DoStatusChange();
    }

    // 0x41d8a34: SOURCE_STATUS (0x87) subkind 4 of the own source, without checking whether the device is running.
    private void prSourceStatus(byte[] tg)
    {
        var l = tg.Length;
        if (!system.AcceptAddr(tg[0], false, true) || l < 10 || At(tg, 10) != (byte)Source)
            return;
        if (l >= 17)
            StatusMediaPosition = (ushort)(At(tg, 17) | At(tg, 18) << 8);
        if (l >= 19)
            StatusPosition = At(tg, 19);
        if (l >= 21)
            StatusActivity = At(tg, 21);
        if (l >= 22)
        {
            switch (At(tg, 22))
            {
                case 1:
                    Field64 = false;
                    break;
                case 2 or 3:
                    Field64 = true;
                    break;
            }
        }
        if (l >= 25)
        {
            switch (At(tg, 25))
            {
                case 1:
                    Field63 = false;
                    break;
                case 2 or 3 or 4:
                    Field63 = true;
                    break;
            }
        }
        DoStatusChange();
    }

    // 0x41d8b14: type 0x2C, payload 0x0006: text of the own source (source in byte 5).
    private void prStatusText(byte[] tg)
    {
        if (!system.AcceptAddr(tg[0], false, true) || At(tg, 5) != (byte)Source || At(tg, 8) < 5
            || At(tg, 11) is not (1 or 2) || At(tg, 10) is not (1 or 2 or 3))
            return;
        var chars = new char[At(tg, 8) - 5];
        for (var i = 0; i < chars.Length; i++)
            chars[i] = (char)At(tg, 15 + i);
        StatusText = new string(chars);
        DoStatusChange();
    }

    /// <summary>Byte <paramref name="i"/> of the telegram; 0 past the end (original: stack contents).</summary>
    protected static byte At(byte[] tg, int i) => i < tg.Length ? tg[i] : (byte)0;

    private static string ActivatorName(byte activator) => activator < ActivatorNames.Length ? ActivatorNames[activator] : "";
}

/// <summary>
/// Original: unit MLgenDev, class TMLlistenInDevice (method table 0x41d6d38, parent TMLgenericDevice, size 0xE0) –
/// searches for the source a master is currently distributing (LinkLog, then ActiveSource), turns itself into it and
/// selects it with the inherited SourceSelect. Lives in TMLcentralSources +0xb0, not in the device list.
/// </summary>
public sealed class TMLlistenInDevice : TMLgenericDevice
{
    // Created before the inherited Create in the original; here as a field initialiser so that Reset in the base constructor has it.
    private readonly TTimer activeSourceTimer = new() { Interval = 3000, Enabled = false }; // +0xd8
    private int attempt; // +0xdc

    /// <summary>
    /// VMT +0x80, 0x41d8c28. The original sets +0x6c = 0 before the inherited Create, which sets it back to 1; so it
    /// stays 1 (here not cleared at all).
    /// </summary>
    public TMLlistenInDevice(TMLcentralSources owner, TMLsystem system) : base(owner, system)
    {
        Source = (MlSource)0xFF;
        IrLink = 0xFF;
        Beo4Key = 0xFF;
        IrByte0 = 0xFF;
        IrByte2 = 0xFF;
        FriendlyName = "ListenIn";
        Audio = true;
        AcceptsNumber = true;
        RememberIrType2 = false;
        activeSourceTimer.OnTimer = OnActiveSourceTimer;
    }

    /// <summary>Wait time of the ActiveSource query in ms (0x41d9600 / 0x41d960c; admin: registry "TimeoutActiveSourceLogQuery").</summary>
    public int ActiveSourceTimeout
    {
        get => activeSourceTimer.Interval;
        set => activeSourceTimer.Interval = value;
    }

    /// <summary>VMT +0x88, 0x41d8d30.</summary>
    public override void Reset(bool notify)
    {
        activeSourceTimer.Enabled = false;
        base.Reset(notify);
    }

    /// <summary>VMT +0x54, 0x41d8e10: ActiveSource wait time runs exactly in state 3/substate 4.</summary>
    public override void SetState(byte state, byte subState)
    {
        activeSourceTimer.Enabled = state == cStateListenIn && subState == cSubStateActiveSourceLogQuery;
        base.SetState(state, subState);
    }

    /// <summary>VMT +0x90, 0x41d8e48: inherited distributor, then the ActiveSource answer (payload 0x0030).</summary>
    public override void TGprocess(byte[] tg)
    {
        base.TGprocess(tg);
        var l = tg.Length;
        if (l < 1 || !system.AcceptAddr(tg[0], false, false) || l < 3 || At(tg, 3) != (byte)MlTelegramType.Status || l < 7
            || (tg[6] << 8 | tg[7]) != (int)MlPayload.ActiveSourceLog || l < 9)
            return;
        switch (At(tg, 9))
        {
            case 4:
                Trigger(cActionActiveSourceLogReady, tg[1], 0, 0);
                break;
            case 6 when tg[8] >= 2:
                Trigger(cActionActiveSourceLogReady, tg[1], At(tg, 11), 0);
                break;
        }
    }

    /// <summary>VMT +0xac, 0x41d8f28 (name not confirmed in the original, state "ListenIn"): request state 3.</summary>
    public void ListenIn(byte activator) =>
        system.StateStack.Push(new TStateRecord(this, cStateListenIn) { Activator = activator });

    /// <summary>VMT +0x58, 0x41d9504 ("TMLlistenInDevice.prStateMachineTrigger"): state 1 inherited, 3 ListenIn.</summary>
    public override void Trigger(byte action, byte a, byte b, byte c)
    {
        switch (State)
        {
            case cStateIdle:
                break;
            case cStateSourceSelect:
                prStateMachineSourceSelect(action);
                break;
            case cStateListenIn:
                prStateMachineListenIn(action, a, b);
                break;
            default:
                system.Warning(this, 0x31, "TMLlistenInDevice.prStateMachineTrigger: Illegal State #" + State);
                SetState(cStateIdle, cSubStateIdle);
                system.StateStack.Next();
                break;
        }
    }

    /// <summary>
    /// ActiveSource query (0x41d8d50, name not confirmed in the original): <c>Z S 01 0B 00 00 00 30 00 02</c>. The original
    /// sends 14 bytes (high 0x0D), the last two are uninitialised stack; here 00 00.
    /// </summary>
    public static byte[] ActiveSourceTelegram(byte destination, byte sender) =>
        [.. MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.CommandB, 0x00, 0x00, 0x00, (byte)MlPayload.ActiveSourceLog, 0x00, 0x02]), 0x00, 0x00];

    // 0x41d8f04.
    private void OnActiveSourceTimer()
    {
        activeSourceTimer.Enabled = false;
        Trigger(cActionActiveSourceLogFail, 0, 0, 0);
    }

    // VMT +0xa8, 0x41d8f64 (name not confirmed in the original): find master (AM, with conf 3/7 also VM), ask LinkLog,
    // otherwise ask ActiveSource (attempt 1/2/3 in +0xdc); take over the found source and select it with Activate.
    private void prStateMachineListenIn(byte action, byte node, byte source)
    {
        var conf = system.SystemConfiguration;
        switch (SubState)
        {
            case cSubStateIdle when action == cActionBegin:
                attempt = 1;
                Source = (MlSource)0xFF;
                SetState(cStateListenIn, cSubStateMasterExist);
                system.MasterExist.QueryAM!.Query(this);
                break;
            case cSubStateMasterExist when action == cActionMasterExist:
                switch (attempt)
                {
                    case 1:
                        SetState(cStateListenIn, cSubStateLinkLogQuery);
                        system.AudioLinkLog.Query!.RequestLinkLog(this, node);
                        break;
                    case 2:
                        SetState(cStateListenIn, cSubStateActiveSourceLogQuery);
                        system.SendMl(ActiveSourceTelegram(node, SenderAddress(false)));
                        break;
                    case 3:
                        if (node == (byte)MlNode.Am)
                        {
                            Source = MlSource.ATuner1;
                            Audio = true;
                        }
                        else
                        {
                            Source = MlSource.VTuner1;
                            Audio = false;
                        }
                        Active = false;
                        Type12 = 2;
                        Activate(Activator);
                        Reset(false);
                        system.StateStack.Next();
                        break;
                }
                break;
            case cSubStateMasterExist when action == cActionMasterNoExist && attempt is 1 or 2 or 3:
                if (node == (byte)MlNode.Am)
                {
                    if (conf is 3 or 7)
                    {
                        SetState(cStateListenIn, cSubStateMasterExist);
                        system.MasterExist.QueryVM!.Query(this);
                    }
                    else
                    {
                        system.Warning(this, 0x14, "AM does not exist");
                        Reset(true);
                        system.StateStack.Next();
                    }
                }
                else if (attempt == 3)
                {
                    system.Warning(this, 0x14, "Neither AM nor VM exists");
                    Reset(true);
                    system.StateStack.Next();
                }
                else
                {
                    attempt++;
                    SetState(cStateListenIn, cSubStateMasterExist);
                    system.MasterExist.QueryAM!.Query(this);
                }
                break;
            case cSubStateLinkLogQuery when action == cActionLinkLogReady:
                if (source == 0)
                    NextMaster(node, 2, conf);
                else
                    Found(source, false);
                break;
            case cSubStateLinkLogQuery when action == cActionLinkLogFail:
                system.Warning(this, 0x12, "ListenIn LinkLog request failed");
                SetState(cStateIdle, cSubStateIdle);
                system.StateStack.Next();
                break;
            case cSubStateActiveSourceLogQuery when action == cActionActiveSourceLogReady:
                if (source == 0)
                    NextMaster(node, 3, conf);
                else
                    Found(source, true);
                break;
            case cSubStateActiveSourceLogQuery when action == cActionActiveSourceLogFail:
                system.Warning(this, 0x13, "ListenIn ActiveSourceLoig request failed");
                SetState(cStateIdle, cSubStateIdle);
                system.StateStack.Next();
                break;
        }
    }

    // No source reported: from the audio master with conf 3–8 on to the video master, otherwise next attempt at the AM.
    private void NextMaster(byte node, int nextAttempt, byte conf)
    {
        if (node == (byte)MlNode.Am && conf is >= 3 and <= 8)
        {
            SetState(State, cSubStateMasterExist);
            system.MasterExist.QueryVM!.Query(this);
            return;
        }
        attempt = nextAttempt;
        SetState(State, cSubStateMasterExist);
        system.MasterExist.QueryAM!.Query(this);
    }

    // Source found: take over (audio if > 0x6E), Type12 2 (after LinkLog only for video), select, reset.
    private void Found(byte source, bool alwaysType2)
    {
        Source = (MlSource)source;
        Audio = source > 0x6E;
        Active = false;
        if (alwaysType2 || !Audio)
            Type12 = 2;
        Activate(Activator);
        Reset(false);
        system.StateStack.Next();
    }
}
