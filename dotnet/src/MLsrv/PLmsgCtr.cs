namespace MLsrv;

/// <summary>
/// Original: unit PLmsgCtr, class TPLmsgCtr (method table 0x420e054, parent TComponent, size 0x48) – sends
/// volume (message A) and source state (message B) as WR/PLLinkData (FA) to the box. Only created with
/// SystemConfiguration 4, 6, 7, 8. Sending goes through the admin's post office (admin +0x44).
/// Method names not confirmed in the original.
/// </summary>
public sealed class TPLmsgCtr
{
    // Table 0x421a83c: 0x28 + 2·v for v = 0..90; beyond that the original reads unrelated data (here as in the image).
    private static readonly byte[] VolumeTable = Convert.FromHexString(
        "282A2C2E30323436383A3C3E40424446484A4C4E50525456585A5C5E60626466686A6C6E70727476787A7C7E80828486888A8C8E90929496989A9C9EA0A2A4A6A8AAACAEB0B2B4B6B8BABCBEC0C2C4C6C8CACCCED0D2D4D6D8DADC906CA721048CD721049CD72104A4D72104A0D7210460A7210464DC210418902104CC93210404A6210474A72104C891");

    private readonly TMLserverAdmin admin;          // Owner
    private readonly TBOaudio audio;                // +0x24
    private readonly TPCsources pcSources;          // +0x28
    private readonly TMLcentralSources? central;    // +0x2c
    private readonly List<byte> message = [];       // +0x30
    private int plAddress;                          // +0x34
    private byte activity;                          // +0x38
    private byte position;                          // +0x39
    private readonly TTimer timer;                  // +0x3c
    private byte bitCount;                          // +0x40
    private byte stateB = 2;                        // +0x41
    private byte stateA = 2;                        // +0x42

    /// <summary>
    /// VMT +0x50, 0x420e0e8 (Create(AOwner, TBOaudio, TPCsources, TMLcentralSources)): timer 340 ms, events from
    /// TMLcentralSources (+0xa8 → B and A, +0x78 → B), TPCsources and TBOaudio (+0x58 → A), registry "StaticPLAdr".
    /// The events +0x78 of TMLcentralSources and +0x60 of TPCsources are method pointers and replace the admin's
    /// receiver there (0x42125d4); the admin therefore wires it only when there is no TPLmsgCtr.
    /// </summary>
    public TPLmsgCtr(TMLserverAdmin owner, TBOaudio audio, TPCsources pcSources, TMLcentralSources? central, TMLserverSettings registry)
    {
        admin = owner;
        this.audio = audio;
        this.pcSources = pcSources;
        this.central = central;
        this.registry = registry;
        timer = new TTimer { Interval = 0x154, Enabled = false, OnTimer = OnTimer };
        if (central is not null)
        {
            central.OnSystemStatus += SourceAndVolume;
            central.OnStandby += SourceOnly;
        }
        pcSources.OnAfterDeviceChange += SourceAndVolume;       // TPCsources +0x80 → 0x420e394
        pcSources.OnDeactivatedByStandby += SourceOnly;         // TPCsources +0x60 → 0x420e3a8
        audio.OnSpeakerVolume += VolumeOnly;
        StaticPLAdr = registry.RegReadInt(TMLserverSettings.BeoLinkPC, "StaticPLAdr", 0);
    }

    /// <summary>
    /// Destructor 0x420e21c: free the timer (+0x3c).
    /// </summary>
    public void Destroy()
    {
        timer.Enabled = false;
    }

    private readonly TMLserverSettings registry;

    /// <summary>Registry "StaticPLAdr" (field +0x44).</summary>
    public int StaticPLAdr { get; private set; }

    /// <summary>The most recently built message (field +0x30). Name not confirmed in the original.</summary>
    public IReadOnlyList<byte> Message => message;

    /// <summary>VMT +0x30, 0x420e474: append <paramref name="count"/> bits of <paramref name="value"/>, most significant first.</summary>
    public void AddBits(byte value, byte count)
    {
        for (var i = 0; i < count; i++)
        {
            var bit = bitCount & 7;
            if (bit == 0)
                message.Add(0);
            var mask = (byte)(0x80 >> bit);
            if ((value >> (count - 1 - i) & 1) != 0)
                message[^1] |= mask;
            else
                message[^1] &= (byte)~mask;
            bitCount++;
        }
    }

    /// <summary>VMT +0x34, 0x420e24c.</summary>
    public void Clear()
    {
        message.Clear();
        bitCount = 0;
    }

    /// <summary>0x420e264: volume for PL (table 0x421a83c).</summary>
    public static byte VolToPL(byte volume) => VolumeTable[volume];

    /// <summary>0x420e270: Beo4 source key → PL address; registry "StaticPLAdr" ≠ 0 takes precedence (re-read every time).</summary>
    public byte LsToPLAdr(byte key)
    {
        StaticPLAdr = registry.RegReadInt(TMLserverSettings.BeoLinkPC, "StaticPLAdr", 0);
        if (StaticPLAdr != 0)
            return (byte)StaticPLAdr;
        return key switch
        {
            (byte)Beo4Key.Tv => 0x00,
            (byte)Beo4Key.Radio => 0x01,
            (byte)Beo4Key.VAux => 0x02,
            (byte)Beo4Key.AAux => 0x03,
            (byte)Beo4Key.VTape => 0x05,
            (byte)Beo4Key.Dvd => 0x06,
            (byte)Beo4Key.Sat => 0x0A,
            (byte)Beo4Key.DoorCam => 0x07,
            (byte)Beo4Key.ATape => 0x11,
            (byte)Beo4Key.Cd => 0x12,
            (byte)Beo4Key.NRadio => 0x13,
            (byte)Beo4Key.NMusic => 0x14,
            _ => 0x01,
        };
    }

    /// <summary>0x420e370: activity 1 → 3, 2 → 0, 3 → 1, 4 → 2, otherwise 0.</summary>
    public static byte ActivityMap(byte value) => value switch
    {
        1 => 3,
        3 => 1,
        4 => 2,
        _ => 0,
    };

    /// <summary>
    /// VMT +0x38, 0x420e54c: locally selected PC device, otherwise running ML device: PL address, activity, position.
    /// For the PC device the original reads the same offsets as for the ML device: +0x5b (top byte of the navigator state
    /// +0x58, i.e. 0) and +0x5c (navigator value of the SL).
    /// </summary>
    public void CollectSourceState()
    {
        byte a = 0, b = 0, c = 0;
        var pcSource = pcSources.SourceOfLocallySelected();
        if (pcSource != 0)
        {
            var device = pcSources.FindBySource(pcSource)!;
            a = LsToPLAdr(device.LinkKey);
            b = ActivityMap((byte)(device.NavigatorState >> 24));
            c = device.SlNavigatorValue;
        }
        if (central is not null && central.GetActiveSource() != 0 && pcSource == 0)
        {
            var device = central.FindBySource(central.GetActiveSource())!;
            a = LsToPLAdr(device.Beo4Key);
            b = ActivityMap(device.StatusActivity);
            c = device.StatusPosition;
        }
        plAddress = a;
        activity = b;
        position = c;
    }

    /// <summary>VMT +0x3c, 0x420e6ec: message A <c>30 D0 65</c>, with SystemConfiguration 4–8 plus <c>(80|m·10) VV vv</c>.</summary>
    public void BuildVolumeMsg() => BuildVolume(null);

    private void BuildVolume(byte? value)
    {
        AddBits(0x30, 8);
        AddBits(0xD0, 8);
        AddBits(6, 4);
        AddBits(5, 4);
        if (admin.MLsystem.SystemConfiguration is < 4 or > 8)
            return;
        AddBits(4, 3);
        var mute = audio.SpeakerMute;
        var v = mute ? (byte)0xFF : value ?? (byte)audio.Volume;
        AddBits((byte)(mute ? 1 : 0), 1);
        AddBits(0, 4);
        AddBits(v == 0xFF ? (byte)0 : VolToPL(v), 8);
        AddBits(v, 8);
    }

    /// <summary>
    /// VMT +0x40, 0x420e7ac: message B <c>38 F0 (a·8) 40 (b·10|f·2) c</c>; f = 1 for busy state 5–9 or when
    /// neither a PC nor an ML device is running.
    /// </summary>
    public void BuildSourceMsg()
    {
        AddBits(0x38, 8);
        AddBits(0xF0, 8);
        AddBits((byte)(plAddress << 3), 8);
        AddBits(4, 4);
        AddBits(0, 2);
        AddBits(0, 3);
        AddBits(0, 1);
        AddBits(activity, 2);
        AddBits(0, 2);
        var busy = admin.GetBusyState();
        var free = busy is >= 5 and <= 9
            || (pcSources.Devices.FirstOrDefault(d => d.LocallySelected) is null && central?.GetActiveSource() is null or 0);
        AddBits((byte)(free ? 1 : 0), 1);
        AddBits(0, 1);
        AddBits(position, 8);
    }

    // VMT +0x44, 0x420e3b8.
    private void OnTimer()
    {
        timer.Enabled = false;
        if (stateB == 0)
            stateB = 2;
        if (stateA == 0)
            stateA = 2;
        if (stateB == 1)
        {
            stateB = 0;
            Clear();
            CollectSourceState();
            BuildSourceMsg();
            Send();
            timer.Enabled = true;
        }
        if (stateA == 1)
        {
            stateA = 0;
            Clear();
            BuildVolumeMsg();
            Send();
            timer.Enabled = true;
        }
    }

    /// <summary>
    /// VMT +0x48, 0x420e688: send or queue message B. As in the original it checks the state of A (+0x42); a
    /// queued request therefore leads to message A in the timer, +0x41 never becomes 1.
    /// </summary>
    public void TriggerSource()
    {
        switch (stateA)
        {
            case 0:
                stateA = 1;
                break;
            case 2:
                stateA = 0;
                Clear();
                CollectSourceState();
                BuildSourceMsg();
                Send();
                timer.Enabled = true;
                break;
        }
    }

    /// <summary>VMT +0x4c, 0x420e62c: send or queue message A.</summary>
    public void TriggerVolume()
    {
        switch (stateA)
        {
            case 0:
                stateA = 1;
                break;
            case 2:
                stateA = 0;
                Clear();
                BuildVolumeMsg();
                Send();
                timer.Enabled = true;
                break;
        }
    }

    // 0x420e394.
    private void SourceAndVolume(object sender)
    {
        TriggerSource();
        TriggerVolume();
    }

    // 0x420e3a8.
    private void SourceOnly(object sender) => TriggerSource();

    // 0x420e3b0.
    private void VolumeOnly(object sender) => TriggerVolume();

    /// <summary>0x420e8c0 (name not confirmed in the original; test form): send message A with this volume immediately (only with config 4–8).</summary>
    public void SendVolume(byte volume)
    {
        Clear();
        BuildVolume(volume);
        if (admin.MLsystem.SystemConfiguration is >= 4 and <= 8)
            Send();
    }

    /// <summary>0x420e874 (name not confirmed in the original; test form "We have now disabled PL-TX forever"): detach events.</summary>
    public void Unhook()
    {
        if (central is not null)
        {
            central.OnSystemStatus -= SourceAndVolume;
            central.OnStandby -= SourceOnly;
        }
        audio.OnSpeakerVolume -= VolumeOnly;
    }

    // WR/PLLinkData via the admin's post office.
    private void Send() => admin.PostOffice.Transmit(UsbService.Wr, UsbObject.PlLinkData, [.. message]);
}
