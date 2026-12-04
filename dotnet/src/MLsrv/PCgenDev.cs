using System.Diagnostics;

namespace MLsrv;

// Original: unit PCgenDev. All methods run in the box thread. Received telegrams (tg) count from the destination byte,
// without checksum. Without sufficient length checks the original also reads past the end (stack contents); the
// rebuild reads 0 there (At). Sending is always PostOffice.Transmit(WR, ML) (THWpostOffice +0x18, dl = 5, cl = 0).

/// <summary>
/// Original: unit PCgenDev, class TPCgenericDevice (method table 0x41da394, parent TMLServerBaseComponent, size 0xB0)
/// – a source of the PC (PC, CD, N.MUSIC, N.RADIO …) as seen by the Master Link: locally selected (audio from the PC
/// input to the box's speakers) and/or distributed into the network (via TPCMLmaster or TPCSLhandler). In the original
/// the events are method pointers (one receiver, sender = device). Names not confirmed in the original, except
/// ActivateLocallySelected ("TPCgenericDevice.ActivateLocallySelected") and SetDistributing ("SetDistributing").
/// </summary>
public class TPCgenericDevice : TMLServerBaseComponent
{
    /// <summary>The system (field +0x30).</summary>
    protected readonly TMLsystem system;
    private readonly TMLserverSettings registry;

    /// <summary>
    /// VMT +0x5c, 0x41da478 (Create(AOwner, System)). TComponent.Create is not called in the original, the owner stays
    /// unused. <paramref name="registry"/> is rebuild-specific (0x41c7db4 in <see cref="GetMenuName"/>).
    /// In the original the parameters are set by the constructors of unit PCsysDev after the call.
    /// </summary>
    protected TPCgenericDevice(TMLsystem system, TMLserverSettings registry, byte source, byte linkId, byte linkKey,
        bool irAlways, string name, bool audio, bool sendTextStatus, bool autoDeblank, bool positionFromConnect)
    {
        this.system = system;
        this.registry = registry;
        State = 0;
        Position = 0;
        TimeValue = 0;
        DisplayText = "";
        TextLength = 0x0C;
        TextTwice = true;
        // Parameters from PCsysDev (+0x37/+0x38 are 0 for all devices).
        Source = source;
        LinkId = linkId;
        LinkKey = linkKey;
        IrAlways = irAlways;
        Name = name;
        Audio = audio;
        SendTextStatus = sendTextStatus;
        AutoDeblank = autoDeblank;
        PositionFromConnect = positionFromConnect;
    }

    // ---- Fields ----

    /// <summary>ML source number (field +0x34); the admin sets it for N.MUSIC/N.RADIO from the registry, TPCsources for CD.</summary>
    public byte Source { get; set; }

    /// <summary>Beo4 address for SimulLow and IR: 0 video, 1 audio, 0xFF none (field +0x35).</summary>
    public byte LinkId { get; }

    /// <summary>Beo4 key code of the source (field +0x36); the admin sets it for N.MUSIC/N.RADIO, TPCsources for CD.</summary>
    public byte LinkKey { get; set; }

    /// <summary>Comparison value IR byte 0 &amp; 0x7F (field +0x37, 0 everywhere).</summary>
    public byte IrByte0 { get; }

    /// <summary>Comparison value IR byte 2 (field +0x38, 0 everywhere).</summary>
    public byte IrByte2 { get; }

    /// <summary>Evaluate IR also outside SystemConfiguration 1/2/6 (field +0x39).</summary>
    public bool IrAlways { get; }

    /// <summary>Send text status (0x2C/0x06) when setting the display text (field +0x3a).</summary>
    public bool SendTextStatus { get; }

    /// <summary>On Activate/Deactivate report event +0xa0 with 0 itself (field +0x3b; Assumption: "Deblank" without proxy).</summary>
    public bool AutoDeblank { get; }

    /// <summary>Own sender in telegrams = node of the master/SL (0xC0, 0xC1, 0xC2), otherwise 0 (field +0x40).</summary>
    public byte MasterNode { get; internal set; }

    /// <summary>Audio device (field +0x41): 0x82 byte 9 = 1, otherwise 2; standby address 1.</summary>
    public bool Audio { get; }

    /// <summary>Take the position from the connect telegram (field +0x42).</summary>
    public bool PositionFromConnect { get; }

    /// <summary>Send status only to <see cref="Requester"/> (SL), otherwise to the listeners of the link log (field +0x43).</summary>
    public bool StatusToRequesterOnly { get; internal set; }

    /// <summary>Destination node for status, for the SL the requester (field +0x44).</summary>
    public byte Requester { get; internal set; }

    /// <summary>The device distributes its audio into the network (field +0x45).</summary>
    public bool Distributing { get; private set; }

    /// <summary>The device is locally selected (field +0x46).</summary>
    public bool LocallySelected { get; private set; }

    /// <summary>Who selected the device: 0 Unknown, 1 IR, 2 Timer, 3 Application (field +0x47).</summary>
    public byte Activator { get; private set; }

    /// <summary>State for status: 2 active, 6 free (field +0x48).</summary>
    public byte State { get; private set; }

    /// <summary>Position or track (field +0x49).</summary>
    public byte Position { get; private set; }

    /// <summary>Previous position, "PositionStore" (field +0x4a); on timer play the admin sets the program number here.</summary>
    public byte PositionStore { get; set; }

    /// <summary>Time value for status (field +0x4c, only ever set to 0 in these units).</summary>
    public ushort TimeValue { get; private set; }

    /// <summary>Display text (field +0x50).</summary>
    public string DisplayText { get; private set; }

    /// <summary>Fixed text length, 0 = free, at most 32 (field +0x54).</summary>
    public byte TextLength { get; set; }

    /// <summary>Send text twice, the second with byte 11 = 2 (field +0x55).</summary>
    public bool TextTwice { get; set; }

    /// <summary>Navigator state 0–3 (field +0x58, DWord).</summary>
    public int NavigatorState { get; private set; }

    /// <summary>SL: navigator value from the connect telegram, byte 16 (field +0x5c).</summary>
    public byte SlNavigatorValue { get; internal set; }

    /// <summary>SL: ScreenFormat (field +0x5d).</summary>
    public byte ScreenFormat { get; internal set; }

    /// <summary>SL: WantedSignalType (field +0x5e).</summary>
    public byte WantedSignal { get; internal set; }

    /// <summary>SL: WantedSignalType changed (field +0x5f).</summary>
    public byte WantedSignalChanged { get; internal set; }

    /// <summary>Node that sent LINK_CONNECT_COMMAND (field +0x61); N.MUSIC/N.RADIO proxy V+0x108 reads and clears it.</summary>
    public byte LinkConnectSender { get; set; }

    /// <summary>Field +0x64, read by <see cref="GetMenuName"/>; set by the N.MUSIC/N.RADIO proxies (0x41ff084 ff.).</summary>
    public string MenuNameKey { get; set; } = "";

    /// <summary>Locally selected or distributed (0x41da568).</summary>
    public bool IsActive => Distributing || LocallySelected;

    // ---- Events ----

    /// <summary>Distributing changed (event +0x68; TPCsources 0x41de75c).</summary>
    public event Action<TPCgenericDevice>? OnDistributingChange;

    /// <summary>Locally selected changed (event +0x70; TPCsources 0x41de890).</summary>
    public event Action<TPCgenericDevice>? OnLocallySelectedChange;

    /// <summary>New state (event +0x78, from <see cref="UpdateState"/>; receiver not found).</summary>
    public event Action<TPCgenericDevice>? OnStateChange;

    /// <summary>Source key while the device is already locally selected (event +0x80; TPCsources 0x41deafc).</summary>
    public event Action<TPCgenericDevice>? OnReselect;

    /// <summary>Navigator active again (event +0x88; TPCsources 0x41deb10).</summary>
    public event Action<TPCgenericDevice>? OnNavigatorActivate;

    /// <summary>Status (event +0x90, from <see cref="DoStatus"/>; Assumption: proxy 0x41f48d8).</summary>
    public event Action<TPCgenericDevice>? OnStatus;

    /// <summary>Control key (event +0x98: sender, cl, P4 key, P5, P6; Assumption: proxy 0x41f678c).</summary>
    public event Action<TPCgenericDevice, byte, byte, byte, byte>? OnKey;

    /// <summary>Audio muted during selection (true) or released (false) (event +0xa0; TPCsources 0x41deb24).</summary>
    public event Action<TPCgenericDevice, bool>? OnSelect;

    /// <summary>Deselected by standby (event +0xa8; TPCsources 0x41deb38).</summary>
    public event Action<TPCgenericDevice>? OnDeactivatedByStandby;

    // ---- Virtual methods ----

    /// <summary>
    /// VMT +0x54, 0x41da4f8 (name not confirmed in the original): active → state 2, time 0, text = name; otherwise state 6,
    /// position, time, text and requester cleared; then event +0x78.
    /// </summary>
    public void UpdateState()
    {
        if (IsActive)
        {
            State = 2;
            TimeValue = 0;
            DisplayText = Name;
        }
        else
        {
            State = 6;
            Position = 0;
            TimeValue = 0;
            DisplayText = "";
            Requester = 0;
        }
        OnStateChange?.Invoke(this);
    }

    /// <summary>
    /// VMT +0x58, 0x41db998 (name not confirmed in the original): only while distributing, source status (kind
    /// <paramref name="kind"/>, 0, 1, 1, 0) and system status to the requester (SL) or to all listeners of the own link log.
    /// </summary>
    public void BroadcastStatus(byte kind)
    {
        if (!Distributing)
            return;
        SendSourceStatus(kind, 0, 1, 1, 0);
        if (StatusToRequesterOnly)
            SendPriSystemStatus(Requester);
        else if (system.AudioLinkLog.Serve is { } serve)
        {
            foreach (var listener in serve.Listeners.ToArray())
                SendPriSystemStatus((byte)listener);
        }
    }

    /// <summary>VMT +0x60, 0x41da548 (name not confirmed in the original): event +0x90.</summary>
    public void DoStatus() => OnStatus?.Invoke(this);

    /// <summary>
    /// VMT +0x64, 0x41daacc (name not confirmed in the original): control keys via the link (0x0D), HARD STANDBY from the
    /// master (0x11), STANDBY-SOFT from the audio master (0x10).
    /// </summary>
    public void TGprocess(byte[] tg)
    {
        var l = tg.Length;
        if (l >= 11 && tg[0] == MasterNode && tg[3] == (byte)MlTelegramType.CommandA && tg[6] == 0 && tg[7] == (byte)MlPayload.Beo4Key && tg[8] >= 2 && tg[9] == 1
            && IsActive && Distributing && OnKey is { } onKey)
        {
            if (tg[5] == 0 && tg[4] == 0 && tg[10] == Source)
            {
                if (tg[8] == 2)
                    onKey(this, 0, At(tg, 11), 0, 0);
                else
                    onKey(this, 0, At(tg, 11), 0, At(tg, 12));
            }
            else if (IsAlias(Name, tg[4]) && tg[8] >= 5)
                onKey(this, 0, At(tg, 11), At(tg, 14), At(tg, 12));
            else if (IsAlias(Name, tg[4]) && tg[8] < 5)
                onKey(this, 0, At(tg, 11), 0, 0);
        }
        if (l >= 9 && tg[0] == MasterNode && tg[1] is 0xC0 or 0xC1 or 0xC2 && tg[3] == (byte)MlTelegramType.CommandA && tg[4] == Source && tg[6] == 0
            && tg[7] == (byte)MlPayload.StandbyHard && tg[9] == 2)
        {
            Trace.WriteLine("** HARD STANDBY receive from Master!");
            if (tg[4] == (byte)MlSource.VPc1)
            {
                Trace.WriteLine("STANDBY on Navigator was received");
                NavStateEvent(At(tg, 13));
                if (NavigatorState == 0)
                {
                    SetDistributingKeepActivator(false);
                    WantedSignal = 0xFF;
                    Trace.WriteLine("HARD STANDBY on Navigator was performed");
                    SetSpeakerMode(0);
                }
            }
            else
            {
                Trace.WriteLine("** Stopping Distribution");
                SetDistributingKeepActivator(false);
            }
        }
        // No length check in the original.
        if (At(tg, 1) == (byte)MlNode.Am && At(tg, 2) == 1 && At(tg, 3) == (byte)MlTelegramType.CommandA && At(tg, 4) == Source && At(tg, 5) == 0 && At(tg, 6) == 0
            && At(tg, 7) == (byte)MlPayload.StandbySoft && At(tg, 8) == 0 && At(tg, 9) == 3)
        {
            Trace.WriteLine("STANDBY-SOFT_SOUREC received");
            SetDistributingKeepActivator(false);
        }
    }

    /// <summary>
    /// VMT +0x68, 0x41dadd8 (name not confirmed in the original): IR code (format, link, unit, key). Only with
    /// SystemConfiguration 1, 2 (video device), 6 (audio device) or <see cref="IrAlways"/>: source key → select locally
    /// (already selected → event +0x80); locally selected: control key → event +0x98, standby key of own link kind → deselect.
    /// </summary>
    public void IRprocess(byte[] ir, ref bool handled)
    {
        var conf = system.SystemConfiguration;
        if (!(conf == 1 || (conf == 2 && !Audio) || (conf == 6 && Audio) || IrAlways))
            return;
        if ((ir[0] & 0x7F) == IrByte0 && ir[2] == IrByte2 && ir[3] == LinkKey && !(!Audio && (ir[0] & 0x80) != 0 && conf == 3))
        {
            var was = LocallySelected;
            ActivateLocallySelected(1);
            if (was)
                OnReselect?.Invoke(this);
            handled = true;
        }
        if (!LocallySelected)
            return;
        if (ir[1] == LinkId && (ir[0] & 0x7F) == IrByte0 && ir[2] == IrByte2 && TMLgenericDevice.IsSourceControlKey(ir[3]))
        {
            OnKey?.Invoke(this, 1, ir[3], 0, 0);
            handled = true;
        }
        if (ir[3] != (byte)Beo4Key.Standby)
            return;
        switch (ir[1])
        {
            case 0 when !Audio:
                DeactivateLocallySelected(true);
                handled = true;
                break;
            case 1 when Audio:
                DeactivateLocallySelected(true);
                handled = true;
                break;
        }
    }

    /// <summary>VMT +0x6c, 0x41daf08 (name not confirmed in the original): system status (0x82) to <paramref name="destination"/>.</summary>
    public void SendPriSystemStatus(byte destination) =>
        system.SendMl(PriSystemStatusTelegram(destination, MasterNode, Audio, Source, Position, State, TimeValue));

    /// <summary>Telegram of <see cref="SendPriSystemStatus"/> (22 bytes). Name not confirmed in the original.</summary>
    public static byte[] PriSystemStatusTelegram(byte destination, byte sender, bool audio, byte source, byte position,
        byte state, ushort time) =>
        MasterLinkTelegram.Finish([destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, (byte)MlPayload.PriSystemStatus, 0x0A, (byte)(audio ? 1 : 2), 0x06,
            source, position, state, 0x00, 0x00, 0x00, (byte)(time >> 8), (byte)time, 0x01]);

    /// <summary>
    /// VMT +0x70, 0x41dafc4 (name not confirmed in the original): SOURCE_STATUS (0x87, subtype 4) to ALL_SOURCE_USERS (0x83).
    /// Kind 0: 43 bytes, kind 1: 38 bytes "free", kind 2: 38 bytes with mask 0x0028; other kind: 43 bytes header only, no checksum.
    /// </summary>
    public void SendSourceStatus(byte kind, byte a, byte p4, byte p5, byte p6) =>
        system.SendMl(SourceStatusTelegram(kind, a, p4, p5, p6));

    /// <summary>Telegram of <see cref="SendSourceStatus"/>. Name not confirmed in the original.</summary>
    public byte[] SourceStatusTelegram(byte kind, byte a, byte p4, byte p5, byte p6)
    {
        var t = new byte[0x2B];
        t[0] = (byte)MlNode.AllSourceUsers;
        t[1] = MasterNode;
        t[2] = 0x01;
        t[3] = (byte)MlTelegramType.Status;
        t[4] = 0x00;
        t[5] = Source;
        t[6] = 0x00;
        t[7] = (byte)MlPayload.SourceStatus;
        t[8] = 0x1A;
        t[9] = 0x04;
        t[10] = Source;
        // Mask 0x1FBE or 0x0028: bytes 12/13 from 0x4191b68 (Assumption: HiWord, i.e. 0).
        switch (kind)
        {
            case 0:
                t[8] = 0x1F;
                t[0x0B] = 1;
                t[0x0E] = 0x1F;
                t[0x0F] = 0xBE;
                t[0x10] = 1;
                StatusBody(t);
                t[0x17] = a;
                t[0x18] = 3;
                t[0x19] = p5;
                t[0x1A] = 1;
                t[0x1B] = 1;
                t[0x1C] = 3;
                t[0x1D] = 0;
                t[0x1E] = 2;
                t[0x22] = a;
                t[0x23] = p4;
                t[0x28] = p6;
                t[0x29] = Sum(t, 0x29);
                t[0x2A] = 0;
                return t;
            case 1:
                Array.Resize(ref t, 0x26);
                t[0x0B] = 1;
                t[0x0E] = 0x1F;
                t[0x0F] = 0xBE;
                t[0x10] = 1;
                for (var i = 0x11; i <= 0x14; i++)
                    t[i] = 0xFF;
                t[0x15] = 6;
                for (var i = 0x16; i <= 0x1E; i++)
                    t[i] = 0xFF;
                t[0x22] = a;
                t[0x23] = p4;
                t[0x24] = Sum(t, 0x24);
                t[0x25] = 0;
                return t;
            case 2:
                Array.Resize(ref t, 0x26);
                t[0x0B] = 1;
                t[0x0E] = 0x00;
                t[0x0F] = 0x28;
                t[0x10] = 1;
                StatusBody(t);
                t[0x17] = a;
                t[0x18] = 3;
                t[0x19] = 1;
                t[0x1A] = 1;
                t[0x1B] = 1;
                t[0x1C] = 3;
                t[0x1D] = 0;
                t[0x1E] = 2;
                t[0x22] = a;
                t[0x23] = p4;
                t[0x24] = Sum(t, 0x24);
                t[0x25] = 0;
                return t;
            default:
                return t;
        }
    }

    // Common part of kinds 0 and 2: time, position, state, audio or navigator state.
    private void StatusBody(byte[] t)
    {
        t[0x11] = (byte)(TimeValue >> 8);
        t[0x12] = (byte)TimeValue;
        t[0x13] = Position;
        t[0x14] = 0xFF;
        t[0x15] = State;
        t[0x16] = (byte)(Audio ? 1 : 2);
        if (Source == (byte)MlSource.VPc1)
        {
            if (NavigatorState == 1)
                t[0x16] = 1;
            if (NavigatorState == 2)
                t[0x16] = 2;
            if (NavigatorState == 3)
                t[0x16] = 3;
        }
    }

    /// <summary>
    /// VMT +0x74, 0x41db520 (name not confirmed in the original): display text (0x2C/0x06) to 0x83; with
    /// <see cref="TextTwice"/> a second time with byte 11 = 2.
    /// </summary>
    public void SendAsciiStatus()
    {
        var (first, second) = AsciiStatusTelegrams();
        system.SendMl(first);
        if (second is not null)
            system.SendMl(second);
    }

    /// <summary>Telegrams of <see cref="SendAsciiStatus"/>. Name not confirmed in the original.</summary>
    public (byte[] First, byte[]? Second) AsciiStatusTelegrams()
    {
        string text;
        int n;
        if (TextLength == 0)
        {
            text = DisplayText.Length > 0x20 ? DisplayText[..0x20] : DisplayText;
            n = text.Length;
        }
        else
        {
            n = TextLength;
            text = DisplayText.Length > n ? DisplayText[..n] : DisplayText + new string(' ', n - DisplayText.Length);
        }
        var t = new byte[n + 0x11];
        t[0] = (byte)MlNode.AllSourceUsers;
        t[1] = MasterNode;
        t[2] = 0x01;
        t[3] = (byte)MlTelegramType.InfSta;
        t[4] = 0x00;
        t[5] = Source;
        t[6] = 0x00;
        t[7] = (byte)MlPayload.StatusText;
        t[8] = (byte)(n + 5);
        t[9] = 0x00;
        t[0x0A] = 0x03;
        t[0x0B] = 0x01;
        t[0x0C] = 0x01;
        t[0x0D] = 0x00;
        t[0x0E] = 0x00;
        for (var i = 0; i < n; i++)
            t[0x0F + i] = (byte)text[i];
        t[n + 0x0F] = Sum(t, n + 0x0F);
        t[n + 0x10] = 0;
        if (!TextTwice)
            return (t, null);
        var second = (byte[])t.Clone();
        second[0x0B] = 2;
        second[n + 0x0F] = (byte)(second[n + 0x0F] + 1);
        return (t, second);
    }

    /// <summary>
    /// VMT +0x78, 0x41da7a8 ("TPCgenericDevice.ActivateLocallySelected"): only if not locally selected. With
    /// SystemConfiguration 5 and 7 nothing is selected, instead IR_SIMUL_LOW is sent to the video master; otherwise event
    /// +0xa0 (muted), locally selected, event +0x70, state, status, with <see cref="AutoDeblank"/> event +0xa0 (released).
    /// </summary>
    public void ActivateLocallySelected(byte activator)
    {
        if (LocallySelected)
            return;
        if (system.SystemConfiguration is 5 or 7)
        {
            system.SendIRsimul((byte)MlNode.Vm, (byte)MlNode.Am, LinkId, LinkKey, false);
            Trace.WriteLine("TPCgenericDevice.ActivateLocallySelected - TransmitSimulLowTg");
            return;
        }
        var was = IsActive;
        Trace.WriteLine("TPCgenericDevice.ActivateLocallySelected - THE REST!!!!");
        OnSelect?.Invoke(this, true);
        LocallySelected = true;
        Activator = activator;
        OnLocallySelectedChange?.Invoke(this);
        if (was != IsActive)
            UpdateState();
        DoStatus();
        if (AutoDeblank)
            OnSelect?.Invoke(this, false);
    }

    /// <summary>
    /// VMT +0x7c, 0x41da8e4 (name not confirmed in the original): only if locally selected. Deselect; if the device was
    /// active and without <see cref="AutoDeblank"/>, event +0xa0 (released), event +0x70, state, status; with
    /// <paramref name="byStandby"/> event +0xa8.
    /// </summary>
    public void DeactivateLocallySelected(bool byStandby)
    {
        if (!LocallySelected)
            return;
        var was = IsActive;
        LocallySelected = false;
        Activator = 0;
        if (was && !AutoDeblank)
            OnSelect?.Invoke(this, false);
        OnLocallySelectedChange?.Invoke(this);
        if (was != IsActive)
            UpdateState();
        DoStatus();
        if (byStandby)
            OnDeactivatedByStandby?.Invoke(this);
    }

    /// <summary>
    /// VMT +0x80, 0x41da974 (name not confirmed in the original, proxy slot +0xd0): active → event +0xa0 (released);
    /// otherwise warning 0x35 "Unnecessary Deblanking".
    /// </summary>
    public void Deblank()
    {
        if (LocallySelected || Distributing)
            OnSelect?.Invoke(this, false);
        else
            system.Warning(this, 0x35, "Unnecessary Deblanking");
    }

    // ---- Non-virtual methods ----

    /// <summary>0x41da57c (name not confirmed in the original): <see cref="SetDistributing"/> with the previous trigger.</summary>
    public void SetDistributingKeepActivator(bool value) => SetDistributing(value, Activator);

    /// <summary>
    /// 0x41da588 ("SetDistributing"): only on a change: set value and trigger, event +0x68, state if the activity
    /// changed, status.
    /// </summary>
    public void SetDistributing(bool value, byte activator)
    {
        Trace.WriteLine($"{GetType().Name}.SetDistributing: AfDistributing: {(value ? 1 : 0)}");
        if (value == Distributing)
            return;
        var was = IsActive;
        Distributing = value;
        Activator = activator;
        Trace.WriteLine("TimerHunt3: " + activator);
        OnDistributingChange?.Invoke(this);
        if (was != IsActive)
            UpdateState();
        DoStatus();
    }

    /// <summary>0x41da708 (name not confirmed in the original): set trigger ("Update Activator e.g for TimerPlay: ").</summary>
    public void SetActivator(byte activator)
    {
        Activator = activator;
        Trace.WriteLine("Update Activator e.g for TimerPlay: " + activator);
    }

    /// <summary>
    /// 0x41da9d4 (name not confirmed in the original, proxy slot +0xd4): remember old position; on a new position
    /// distribute status (<see cref="BroadcastStatus"/> kind 2) and event +0x90.
    /// </summary>
    public void SetPosition(byte position)
    {
        PositionStore = Position;
        if (position == Position)
            return;
        Position = position;
        BroadcastStatus(2);
        DoStatus();
    }

    /// <summary>0x41da9f8 (name not confirmed in the original): set display text; send it with <see cref="SendTextStatus"/> while distributing.</summary>
    public void SetDisplayText(string text)
    {
        DisplayText = text;
        if (!SendTextStatus || !Distributing)
            return;
        SendAsciiStatus();
        DoStatus();
    }

    /// <summary>0x41daa60 (name not confirmed in the original): fixed text; turns off sending twice.</summary>
    public void SendStaticText(byte[] header, string text)
    {
        TextTwice = false;
        system.SendMl(StaticTextTelegram(header, text));
    }

    /// <summary>
    /// Telegram of 0x41db7ac (name not confirmed in the original): 0x2C/0x0B to 0x83 with 12-byte header
    /// (<paramref name="header"/>, record with 12 bytes and text) and at most 23 characters. As in the original without
    /// checksum and trailing 00 (Assumption: bug in the original).
    /// </summary>
    public byte[] StaticTextTelegram(byte[] header, string text)
    {
        if (text.Length > 0x17)
            text = text[..0x17];
        var n = text.Length;
        var t = new byte[n + 0x18];
        t[0] = (byte)MlNode.AllSourceUsers;
        t[1] = MasterNode;
        t[2] = 0x01;
        t[3] = (byte)MlTelegramType.InfSta;
        t[4] = 0x00;
        t[5] = Source;
        t[6] = 0x00;
        t[7] = 0x0B;
        t[8] = (byte)(n + 0x0E);
        t[9] = 0x00;
        for (var i = 0; i < 6; i++)
            t[0x0A + i] = At(header, i);
        t[0x10] = 0;
        t[0x11] = 0;
        for (var i = 0; i < 6; i++)
            t[0x12 + i] = At(header, 6 + i);
        for (var i = 0; i < n; i++)
            t[0x18 + i] = (byte)text[i];
        return t;
    }

    /// <summary>0x41db9fc (name not confirmed in the original): navigator state from the connect telegram.</summary>
    public void SetNavState(int value)
    {
        switch (NavigatorState)
        {
            case 0:
                NavigatorState = value;
                break;
            case 1 when value is 3 or 2:
                NavigatorState = 2;
                break;
            case 3 when value == 1:
                NavigatorState = 2;
                break;
        }
        Trace.WriteLine("Navigator State=" + NavigatorState);
    }

    /// <summary>0x41dbabc (name not confirmed in the original): navigator event; 0xFF resets; change to 1/3 reports +0x88.</summary>
    public void NavStateEvent(int value)
    {
        if (value == 2)
            NavigatorState = 0;
        else
        {
            switch (NavigatorState)
            {
                case 1:
                    if (value == 1)
                        NavigatorState = 0;
                    break;
                case 2:
                    if (value == 1)
                    {
                        NavigatorState = 3;
                        OnNavigatorActivate?.Invoke(this);
                    }
                    if (value == 2)
                        NavigatorState = 0;
                    if (value == 3)
                    {
                        NavigatorState = 1;
                        OnNavigatorActivate?.Invoke(this);
                    }
                    break;
                case 3:
                    if (value == 3)
                        NavigatorState = 0;
                    break;
            }
        }
        if (value == 0xFF)
            NavigatorState = 0;
        Trace.WriteLine("Navigator State=" + NavigatorState);
    }

    /// <summary>0x41dbbd8 (name not confirmed in the original).</summary>
    public int GetNavState() => NavigatorState;

    /// <summary>0x41dbbdc (name not confirmed in the original): navigator status (0x10) to the video master, then reset the state.</summary>
    public void SendNavigatorStatus()
    {
        system.SendMl(MasterLinkTelegram.Finish([(byte)MlNode.Vm, MasterNode, 0x01, (byte)MlTelegramType.Status, 0x00, (byte)MlSource.VPc1, 0x00, 0x10, 0x05, 0x05, 0x02, 0x00,
            0x01, 0x01, (byte)NavigatorState]));
        NavStateEvent(0xFF);
    }

    /// <summary>0x41dbc64 (name not confirmed in the original): source matches the name ("NAVIGATOR" 0x47, "N.MUSIC" 0x7A, "N.RADIO" 0xA1).</summary>
    public static bool IsAlias(string name, byte source) =>
        (name == "NAVIGATOR" && source == (byte)MlSource.VPc1) || (name == "N.MUSIC" && source == (byte)MlSource.NMusic) || (name == "N.RADIO" && source == (byte)MlSource.NRadio);

    /// <summary>SpeakerMode (field +0x60).</summary>
    public byte SpeakerMode { get; private set; }

    /// <summary>0x41dbd28 (name not confirmed in the original, "NU SKRIVER VI SPEAKERMODE: ").</summary>
    public void SetSpeakerMode(byte value)
    {
        SpeakerMode = value;
        Trace.WriteLine("NU SKRIVER VI SPEAKERMODE: " + value);
    }

    /// <summary>0x41dbdb8 (name not confirmed in the original, "NU LÆSER VI SPEAKERMODE: ").</summary>
    public byte GetSpeakerMode()
    {
        Trace.WriteLine("NU LÆSER VI SPEAKERMODE: " + SpeakerMode);
        return SpeakerMode;
    }

    /// <summary>
    /// 0x41dbe4c (name not confirmed in the original): menu name according to field +0x64 and the registry addresses of
    /// N.MUSIC/N.RADIO (0x41c7db4, missing → write 0). Without +0x64 set the result is " ".
    /// </summary>
    public string GetMenuName()
    {
        const string key = @"Software\Bang & Olufsen\Beolink PC";
        if (MenuNameKey == "N.MUSIC")
        {
            return registry.RegReadInt(key, "NMusicDefaultAddress", 0) switch
            {
                (byte)MlSource.ATape1 => "A.MEM",
                (byte)MlSource.NMusic => "N.MUSIC",
                (byte)MlSource.ACd1 => "CD",
                _ => "N.MUSIC",
            };
        }
        if (MenuNameKey == "N.RADIO")
        {
            return registry.RegReadInt(key, "NRadioDefaultAddress", 0) switch
            {
                (byte)MlSource.ATuner1 => "RADIO",
                (byte)MlSource.NRadio => "N.RADIO",
                _ => "N.RADIO",
            };
        }
        return " ";
    }

    /// <summary>
    /// 0x41dc07c (name not confirmed in the original): byte <paramref name="index"/> of the binary value HKCU\Software\Bang
    /// &amp; Olufsen\BeoLinkMedia "WantedSignalType" (6 bytes); if missing, write the default (0x41dc188) and re-read; else 1.
    /// Rebuild: from <paramref name="registry"/> (MLsrv reads no values itself). An index above 5 is read by the original
    /// past the field (stack); here 1 applies then.
    /// </summary>
    public static byte WantedSignalType(TMLserverSettings registry, byte index)
    {
        const byte result = 1;
        var data = registry.ReadBinary(TMLserverSettings.BeoLinkMedia, "WantedSignalType");
        if (data is not { Length: 6 })
        {
            // 0x41dc188 (name not confirmed in the original): default 01 01 02 01 04 01, then read again.
            registry.WriteBinary(TMLserverSettings.BeoLinkMedia, "WantedSignalType", [1, 1, 2, 1, 4, 1]);
            data = registry.ReadBinary(TMLserverSettings.BeoLinkMedia, "WantedSignalType");
        }
        return data is { Length: 6 } && index < 6 ? data[index] : result;
    }

    private static byte At(byte[] d, int i) => i < d.Length ? d[i] : (byte)0;

    private static byte Sum(byte[] t, int count)
    {
        byte sum = 0;
        for (var i = 0; i < count; i++)
            sum += t[i];
        return sum;
    }
}
