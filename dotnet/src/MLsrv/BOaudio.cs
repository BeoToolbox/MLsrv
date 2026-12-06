using System.Diagnostics;

namespace MLsrv;

/// <summary>
/// Original: unit BOaudio, class TBOaudio (method table 0x41e68c4, parent TComponent, size 0xA0) – sound and
/// speakers of the box: setter methods (send only while the box audio +0x76 is active), evaluation of the sound telegrams,
/// remote control (mute, volume, sound menu with display text). All methods run in the box thread.
/// Method names not confirmed in the original, except TGIRprocess and Initialize; the setter methods are named like the
/// IPC commands that trigger them in the original.
/// Not rebuilt: TOnMixerSystem (+0x28, Windows mixer of another unit; the constructor only calls Enumerate,
/// otherwise it is unused in the unit) – not possible platform-independently.
/// </summary>
public sealed class TBOaudio
{
    private const string Key = TMLserverSettings.BeoLinkPC;

    private readonly TMLsystem system;              // +0x24
    private readonly TMLserverSettings registry;    // +0x78 (Registry key "\SOFTWARE\Bang & Olufsen\BeoLink PC")
    private readonly TTimer adjustTimer;            // +0x7c
    private readonly TTimer displayTimer;           // +0x80
    private uint lastVolumeTick;                    // +0x8c
    private readonly uint minVolumeInterval;        // +0x90
    private readonly uint fastVolumeInterval;       // +0x94

    /// <summary>VMT +0x30, 0x41e698c (Create(AOwner, MLsystem); Owner dropped).</summary>
    public TBOaudio(TMLsystem? system, TMLserverSettings registry)
    {
        this.system = system ?? throw new ArgumentException("TBOaudio.Create: Illegal MLsystem");
        SetVersion(false);
        BalanceMin = -7;
        BalanceMax = 7;
        BassMin = -7;
        BassMax = 7;
        TrebleMin = -7;
        TrebleMax = 7;
        minVolumeInterval = 20;
        fastVolumeInterval = 150;
        adjustTimer = new TTimer { Interval = 25000, Enabled = false, OnTimer = OnAdjustTimer };
        displayTimer = new TTimer { Interval = 10000, Enabled = false, OnTimer = OnDisplayTimer };
        this.registry = registry;
        // OpenKey(create): create missing start values.
        if (!registry.ValueExists(Key, "DefaultVolume"))
            registry.WriteInteger(Key, "DefaultVolume", 20);
        if (!registry.ValueExists(Key, "DefaultBalance"))
            registry.WriteInteger(Key, "DefaultBalance", 0);
        if (!registry.ValueExists(Key, "DefaultBass"))
            registry.WriteInteger(Key, "DefaultBass", 0);
        if (!registry.ValueExists(Key, "DefaultTreble"))
            registry.WriteInteger(Key, "DefaultTreble", 0);
        if (!registry.ValueExists(Key, "DefaultLoudness"))
            registry.WriteInteger(Key, "DefaultLoudness", 0);
        MixerMuteTime = registry.RegReadInt(Key, "MixerMuteTime", 2000);
        MixerPriority = registry.RegReadInt(Key, "MixerPriority", 100);
    }

    /// <summary>
    /// Destructor 0x41e6cf4: free the adjust timer (+0x7c), the display timer (+0x80) and the registry (+0x78; here the
    /// host's TMLserverSettings, which stays).
    /// </summary>
    public void Destroy()
    {
        adjustTimer.Enabled = false;
        displayTimer.Enabled = false;
    }

    // ---- Fields ----

    /// <summary>Volume raw (field +0x60, start 0).</summary>
    public int Volume { get; private set; }

    /// <summary>Field +0x61.</summary>
    public int Balance { get; private set; }

    /// <summary>Field +0x62.</summary>
    public int Bass { get; private set; }

    /// <summary>Field +0x63.</summary>
    public int Treble { get; private set; }

    /// <summary>Field +0x64 (bit 7 of INF/Sound).</summary>
    public bool Loudness { get; private set; }

    /// <summary>Value ranges (fields +0x65 to +0x6c), set by <see cref="SetVersion"/>.</summary>
    public byte VolumeMin { get; private set; }

    public byte VolumeMax { get; private set; }

    public sbyte BalanceMin { get; private set; }

    public sbyte BalanceMax { get; private set; }

    public sbyte BassMin { get; private set; }

    public sbyte BassMax { get; private set; }

    public sbyte TrebleMin { get; private set; }

    public sbyte TrebleMax { get; private set; }

    /// <summary>
    /// Field +0x6d: last sound report was UserSound or "Vol --" was displayed (TSystem reads it and clears it in
    /// UpdateSound 0x4206aa0; interface group system).
    /// </summary>
    public bool UserSound { get; set; }

    /// <summary>Last set SoundSw, bytes 0 to 3 (fields +0x6e to +0x71).</summary>
    public byte SoundSwSource { get; private set; }

    public byte SoundSwDistribute { get; private set; }

    public byte SoundSwData { get; private set; }

    public byte SoundSwMute { get; private set; }

    /// <summary>Headphones are plugged into the box (field +0x72).</summary>
    public bool HeadphonePlugged { get; private set; }

    /// <summary>The headphones are muted (field +0x73).</summary>
    public bool HeadphoneMute { get; private set; }

    /// <summary>Speaker power supply on (field +0x74, debug text "FfPowerLinkPower").</summary>
    public bool PowerLinkPower { get; private set; }

    /// <summary>The speakers are muted (field +0x75).</summary>
    public bool SpeakerMute { get; private set; }

    /// <summary>The box audio is active (field +0x76, Device 00).</summary>
    public bool SoundActive { get; private set; }

    /// <summary>Variant (field +0x77): large range and fast volume step; Admin for SystemConfiguration 4–8.</summary>
    public bool Version { get; private set; }

    /// <summary>Active adjustment mode of the sound menu (field +0x84, IR key 0x44/0x48/0x4D/0x4E/0x4F), 0 = none.</summary>
    public byte AdjustMode { get; private set; }

    /// <summary>Display text (field +0x88): "Vol 20", "Vol --", "Stored".</summary>
    public string DisplayText { get; private set; } = "";

    /// <summary>Registry "MixerMuteTime" (field +0x98), otherwise unused in the unit.</summary>
    public int MixerMuteTime { get; }

    /// <summary>Registry "MixerPriority" (field +0x9c), otherwise unused in the unit.</summary>
    public int MixerPriority { get; }

    /// <summary>0x41e80f4/0x41e80fc: duration of the adjustment mode in ms (Registry "TimeoutSoundAdjustOpenedAudio").</summary>
    public int AdjustTimeout { get => adjustTimer.Interval; set => adjustTimer.Interval = value; }

    /// <summary>0x41e8108/0x41e8114: display duration in ms (Registry "DelayDisplayBlankAudio").</summary>
    public int DisplayTimeout { get => displayTimer.Interval; set => displayTimer.Interval = value; }

    // ---- Events (method pointers, Sender = Self) ----

    /// <summary>Headphone jack changed (event +0x30; Admin 0x42123b8).</summary>
    public event Action? OnHeadphoneSwitch;

    /// <summary>Sound or state changed (event +0x38 via 0x41e6d48; TSystem UpdateSound 0x420a764).</summary>
    public event Action? OnSound;

    /// <summary>Speaker mute changed via IR or +0x80 (event +0x40: Sender, Mute; TSystem 0x42075e0).</summary>
    public event Action<object, bool>? OnSpeakerMute;

    /// <summary>Headphone mute changed via IR or +0x84 (event +0x48; not wired in the original).</summary>
    public event Action<object, bool>? OnHeadphoneMuteChange;

    /// <summary>Volume changed (event +0x50, INF/Sound; TSystem 0x420a728).</summary>
    public event Action<object>? OnVolume;

    /// <summary>Speakers or volume changed (event +0x58; TPLmsgCtr 0x420e3b0).</summary>
    public event Action<object>? OnSpeakerVolume;

    // ---- Helpers ----

    // 0x41e6d48 (name not confirmed in the original).
    private void DoChanged() => OnSound?.Invoke();

    private void Send(UsbObject obj, params byte[] data) => system.PostOffice.Transmit(UsbService.Wr, obj, data);

    private ushort Firmware => system.PostOffice.USBproxy.FirmSWver;

    /// <summary>
    /// 0x41e6d5c (name not confirmed in the original): set variant. With variant volume 0–90, balance ±9, bass and treble ±6;
    /// without 0–72 and all ±7.
    /// </summary>
    public void SetVersion(bool version)
    {
        Version = version;
        if (version)
        {
            VolumeMin = 0;
            VolumeMax = 0x5A;
            BalanceMin = -9;
            BalanceMax = 9;
            BassMin = -6;
            BassMax = 6;
            TrebleMin = -6;
            TrebleMax = 6;
        }
        else
        {
            VolumeMin = 0;
            VolumeMax = 0x48;
            BalanceMin = -7;
            BalanceMax = 7;
            BassMin = -7;
            BassMax = 7;
            TrebleMin = -7;
            TrebleMax = 7;
        }
    }

    /// <summary>0x41e6da8 (name not confirmed in the original): sound menu open.</summary>
    public bool IsAdjusting() => AdjustMode != 0;

    /// <summary>0x41e6db4 (name not confirmed in the original): set display text; not empty and no sound menu → clear after DisplayTimeout.</summary>
    public void SetDisplayText(string text)
    {
        if (text == DisplayText)
            return;
        DisplayText = text;
        displayTimer.Enabled = false;
        if (text != "" && !IsAdjusting())
            displayTimer.Enabled = true;
        DoChanged();
    }

    // 0x41e6e48: clear display text.
    private void OnDisplayTimer()
    {
        displayTimer.Enabled = false;
        DisplayText = "";
        DoChanged();
    }

    // 0x41e6e6c: close sound menu.
    private void OnAdjustTimer()
    {
        adjustTimer.Enabled = false;
        AdjustMode = 0;
        SetDisplayText("");
        DoChanged();
    }

    // 0x41e6e94 (name not confirmed in the original): unmute speakers or headphones before a volume change.
    private void UnmuteBeforeVolume()
    {
        if (PowerLinkPower && SpeakerMute)
        {
            SetSpeakerMute(false);
            OnSpeakerMute?.Invoke(this, SpeakerMute);
            OnSpeakerVolume?.Invoke(this);
        }
        if (HeadphonePlugged && HeadphoneMute)
        {
            SetHeadphoneMute(false);
            OnHeadphoneMuteChange?.Invoke(this, HeadphoneMute);
        }
    }

    // ---- Reception ----

    /// <summary>
    /// VMT +0x34, 0x41e6ef8 (name not confirmed in the original): treat an ML telegram to us with IR_SIMUL_LOW (payload 0x20)
    /// like the remote control. The original only checks length 10 and reads up to byte 14; beyond that the rebuild reads 0.
    /// </summary>
    public void TGprocess(byte[] tg)
    {
        if (tg.Length == 0 || !system.AcceptAddr(tg[0], false, false))
            return;
        if (tg.Length >= 10 && tg[3] == (byte)MlTelegramType.CommandA && tg[6] == 0 && tg[7] == (byte)MlPayload.IrSimulLow && tg[8] >= 5 && tg[9] == 2)
            TGIRprocess([tg[10], At(tg, 11), At(tg, 13), At(tg, 14)]);
    }

    /// <summary>
    /// VMT +0x38, 0x41e6f88 ("TBOaudio.TGIRprocess - toplevel"): IR code (format, link, unit, key). Volume
    /// (0x60/0x64), sound menu (0x44 …, then 0x32/0x34/0x70/0x71 balance, 0x1E/0x1F/0x72/0x73 value, 0x0B store,
    /// 0x58/0x7F close), otherwise mute (0x0D). Meaning of the key codes not confirmed (Assumption: Beo4).
    /// </summary>
    public void TGIRprocess(byte[] ir)
    {
        Trace.WriteLine("TBOaudio.TGIRprocess - toplevel");
        var key = ir[3];
        if ((ir[0] & 0x7F) >= 2)
            return;
        if (!PowerLinkPower && !HeadphonePlugged)
            return;
        var changed = false;
        if (key is 0x60 or 0x64)
        {
            UnmuteBeforeVolume();
            Trace.WriteLine("TBOaudio.TGIRprocess - perform volup/dw");
            if (key == 0x60)
                VolumeUp();
            else
                VolumeDn();
        }
        if (key is 0x44 or 0x48 or 0x4D or 0x4E or 0x4F)
        {
            UnmuteBeforeVolume();
            AdjustMode = key;
            changed = true;
        }
        if (IsAdjusting())
        {
            switch (key)
            {
                case 0x32 or 0x70:
                    if (Balance < BalanceMax)
                    {
                        BalanceChange((byte)(Balance + 1));
                        changed = true;
                        Trace.WriteLine("BALANCE-VALUE:=         " + Balance);
                    }
                    break;
                case 0x34 or 0x71:
                    if (Balance > BalanceMin)
                    {
                        BalanceChange((byte)(Balance - 1));
                        changed = true;
                        Trace.WriteLine("BALANCE-VALUE:=         " + Balance);
                    }
                    break;
                case 0x1E or 0x72:
                    switch (AdjustMode)
                    {
                        case 0x48:
                            LoudnessChange(true);
                            break;
                        case 0x4D:
                            if (Bass < BassMax)
                                BassChange((byte)(Bass + 1));
                            break;
                        case 0x4E:
                            if (Treble < TrebleMax)
                                TrebleChange((byte)(Treble + 1));
                            break;
                    }
                    changed = true;
                    break;
                case 0x1F or 0x73:
                    switch (AdjustMode)
                    {
                        case 0x48:
                            LoudnessChange(false);
                            break;
                        case 0x4D:
                            if (Bass > BassMin)
                                BassChange((byte)(Bass - 1));
                            break;
                        case 0x4E:
                            if (Treble > TrebleMin)
                                TrebleChange((byte)(Treble - 1));
                            break;
                    }
                    changed = true;
                    break;
                case 0x0B:
                    SaveDefaults();
                    SetDisplayText("Stored");
                    adjustTimer.Enabled = false;
                    AdjustMode = 0;
                    changed = true;
                    break;
                case 0x58 or (byte)Beo4Key.Exit:
                    adjustTimer.Enabled = false;
                    AdjustMode = 0;
                    SetDisplayText("");
                    break;
            }
        }
        else
        {
            if (PowerLinkPower && key == (byte)Beo4Key.Mute)
            {
                SetSpeakerMute(!SpeakerMute);
                if (SpeakerMute)
                {
                    SetDisplayText("Vol --");
                    UserSound = true;
                }
                else
                    SetDisplayText("Vol " + Volume);
                OnSpeakerMute?.Invoke(this, SpeakerMute);
                OnSpeakerVolume?.Invoke(this);
                changed = true;
            }
            if (HeadphonePlugged && key == (byte)Beo4Key.Mute)
            {
                SetHeadphoneMute(!HeadphoneMute);
                SetDisplayText(HeadphoneMute ? "Vol --" : "Vol " + Volume);
                OnHeadphoneMuteChange?.Invoke(this, HeadphoneMute);
                changed = true;
            }
        }
        if (changed)
        {
            adjustTimer.Enabled = false;
            adjustTimer.Enabled = true;
        }
    }

    /// <summary>
    /// VMT +0x3c, 0x41e7404 (name not confirmed in the original; post office event +0x68): sound telegram of the box, service
    /// unchecked (INF and RDS). Take over Sound/UserSound (always +0x38 and +0x58, +0x50 on a new volume),
    /// HeadPhoneSwitch, HeadPhoneMute.
    /// </summary>
    public void SoundTelegram(object sender, UsbObject obj, byte[] d)
    {
        switch (obj)
        {
            case UsbObject.Sound or UsbObject.UserSound:
                if (obj == UsbObject.UserSound)
                {
                    Trace.WriteLine("USER-SOUND DATA RECEIVED..");
                    UserSound = true;
                }
                else
                {
                    Trace.WriteLine("NORMAL SOUND DATA RECEIVED..");
                    UserSound = false;
                }
                if (d.Length < 4)
                {
                    Illegal();
                    return;
                }
                var old = Volume;
                Volume = d[0] & 0x7F;
                Loudness = (d[0] & 0x80) != 0;
                Bass = (sbyte)d[1];
                Treble = (sbyte)d[2];
                Balance = (sbyte)d[3];
                DoChanged();
                if (old != Volume)
                    OnVolume?.Invoke(this);
                OnSpeakerVolume?.Invoke(this);
                break;
            case UsbObject.HeadPhoneSwitch:
                if (d.Length < 1)
                {
                    Illegal();
                    return;
                }
                HeadphonePlugged = d[0] != 0;
                if (SoundActive)
                {
                    // With audio active the box switches itself; the original takes that over into its flags.
                    HeadphoneMute = !HeadphonePlugged;
                    PowerLinkPower = !HeadphonePlugged;
                    SpeakerMute = HeadphonePlugged;
                }
                OnHeadphoneSwitch?.Invoke();
                DoChanged();
                break;
            case UsbObject.HeadPhoneMute:
                // The post office does not pass HeadPhoneMute on to here (0x41cbdec); the branch is dead code in the original.
                if (d.Length < 1)
                {
                    Illegal();
                    return;
                }
                HeadphoneMute = Firmware >= 0x27 ? d[0] != 0 : d[0] == 0;
                DoChanged();
                break;
        }
    }

    private void Illegal() => system.Warning(this, 0x2D, "Illegal Sound Telegram");

    // ---- State ----

    /// <summary>
    /// VMT +0x40, 0x41e760c ("TBOaudio.Initialize"): only with USB. Headphones and speakers muted, power supply off, audio
    /// inactive (WR/Device 01), SoundSw remembered as 0,0,0,1, then query the headphone jack (RD/HeadPhoneSwitch).
    /// The branch for audio active after that is dead code (+0x76 just cleared).
    /// </summary>
    public void Initialize()
    {
        Trace.WriteLine("TBOaudio.Initialize");
        if (!system.PostOffice.UseUSB)
            return;
        Uninitialize();
        system.PostOffice.Transmit(UsbService.Rd, UsbObject.HeadPhoneSwitch);
    }

    /// <summary>VMT +0x44, 0x41e76fc (name not confirmed in the original): like Initialize without RD/HeadPhoneSwitch.</summary>
    public void Uninitialize()
    {
        if (!system.PostOffice.UseUSB)
            return;
        HeadphoneMute = true;
        SpeakerMute = true;
        PowerLinkPower = false;
        SoundActive = false;
        Send(UsbObject.Device, 0x01);
        SoundSwSource = 0;
        SoundSwDistribute = 0;
        SoundSwData = 0;
        SoundSwMute = 1;
    }

    /// <summary>VMT +0x48, 0x41e77b8 (name not confirmed in the original): RD/Sound, only with audio active.</summary>
    public void RequestSound()
    {
        if (SoundActive)
            system.PostOffice.Transmit(UsbService.Rd, UsbObject.Sound);
    }

    /// <summary>VMT +0x4c, 0x41e77d4 (name not confirmed in the original): RD/HeadPhoneSwitch.</summary>
    public void RequestHeadphoneSwitch() => system.PostOffice.Transmit(UsbService.Rd, UsbObject.HeadPhoneSwitch);

    // ---- Setter methods ----

    /// <summary>
    /// VMT +0x50, 0x41e7c64: one step louder; at most every 20 ms (+0x90); within 150 ms (+0x94) with variant
    /// the fast step 82, otherwise 80.
    /// </summary>
    public void VolumeUp()
    {
        if (!SoundActive)
            return;
        var t = (uint)Environment.TickCount;
        if (t - lastVolumeTick < minVolumeInterval)
            return;
        UnmuteBeforeVolume();
        Send(UsbObject.Volume, (byte)(t - lastVolumeTick <= fastVolumeInterval && Version ? 0x82 : 0x80));
        lastVolumeTick = t;
    }

    /// <summary>VMT +0x54, 0x41e7cec: like VolumeUp without the 20 ms lock; fast 83, otherwise 81.</summary>
    public void VolumeDn()
    {
        if (!SoundActive)
            return;
        var t = (uint)Environment.TickCount;
        UnmuteBeforeVolume();
        Send(UsbObject.Volume, (byte)(t - lastVolumeTick <= fastVolumeInterval && Version ? 0x83 : 0x81));
        lastVolumeTick = t;
    }

    /// <summary>VMT +0x58, 0x41e7d64: Bass +.</summary>
    public void BassUp() => SendIfActive(UsbObject.Bass, 0x80);

    /// <summary>VMT +0x5c, 0x41e7d88: Bass −.</summary>
    public void BassDn() => SendIfActive(UsbObject.Bass, 0x81);

    /// <summary>VMT +0x60, 0x41e7dac: Treble +.</summary>
    public void TrebleUp() => SendIfActive(UsbObject.Treble, 0x80);

    /// <summary>VMT +0x64, 0x41e7dd0: Treble −.</summary>
    public void TrebleDn() => SendIfActive(UsbObject.Treble, 0x81);

    /// <summary>VMT +0x68, 0x41e7df4: Balance +.</summary>
    public void BalanceUp() => SendIfActive(UsbObject.Balance, 0x80);

    /// <summary>VMT +0x6c, 0x41e7e18: Balance −.</summary>
    public void BalanceDn() => SendIfActive(UsbObject.Balance, 0x81);

    private void SendIfActive(UsbObject obj, byte value)
    {
        if (SoundActive)
            Send(obj, value);
    }

    /// <summary>0x41e77ec: volume within range (unsigned); without variant even; above 0 unmute first.</summary>
    public void VolumeChange(byte value)
    {
        if (!SoundActive || value < VolumeMin || value > VolumeMax)
            return;
        if (!Version)
            value &= 0xFE;
        if (value > 0)
            UnmuteBeforeVolume();
        Send(UsbObject.Volume, value);
    }

    /// <summary>0x41e7830: balance within range (signed).</summary>
    public void BalanceChange(byte value)
    {
        if (SoundActive && (sbyte)value >= BalanceMin && (sbyte)value <= BalanceMax)
            Send(UsbObject.Balance, value);
    }

    /// <summary>0x41e7860.</summary>
    public void BassChange(byte value)
    {
        if (SoundActive && (sbyte)value >= BassMin && (sbyte)value <= BassMax)
            Send(UsbObject.Bass, value);
    }

    /// <summary>0x41e7890.</summary>
    public void TrebleChange(byte value)
    {
        if (SoundActive && (sbyte)value >= TrebleMin && (sbyte)value <= TrebleMax)
            Send(UsbObject.Treble, value);
    }

    /// <summary>0x41e78c0: on = 0xFF, off = 0x00.</summary>
    public void LoudnessChange(bool on) => SendIfActive(UsbObject.Loudness, (byte)(on ? 0xFF : 0x00));

    /// <summary>
    /// VMT +0x70, 0x41e7904: combined telegram Sound, only with audio active. Volume, treble and bass outside the range
    /// replaced by the remembered ones (balance unchecked); without variant even volume; loudness as bit 7.
    /// </summary>
    public void SetSound(int volume, int balance, int bass, int treble, bool loudness)
    {
        if (!SoundActive)
            return;
        var v = (byte)volume;
        if (v < VolumeMin || v > VolumeMax)
            v = (byte)Volume;
        var t = (sbyte)treble;
        if (t < TrebleMin || t > TrebleMax)
            t = (sbyte)Treble;
        var b = (sbyte)bass;
        if (b < BassMin || b > BassMax)
            b = (sbyte)Bass;
        var first = (byte)((Version ? v : v & 0xFE) | (loudness ? 0x80 : 0));
        Send(UsbObject.Sound, first, (byte)b, (byte)t, (byte)balance);
    }

    /// <summary>
    /// VMT +0x74, 0x41e79b4: store sound as start values (DefaultVolume …), only with audio active and unmuted speakers
    /// or headphones; otherwise warning 0x2E.
    /// </summary>
    public void SaveDefaults()
    {
        if (SoundActive && ((PowerLinkPower && !SpeakerMute) || (HeadphonePlugged && !HeadphoneMute)))
        {
            registry.WriteInteger(Key, "DefaultVolume", (byte)Volume);
            registry.WriteInteger(Key, "DefaultBalance", Balance);
            registry.WriteInteger(Key, "DefaultBass", Bass);
            registry.WriteInteger(Key, "DefaultTreble", Treble);
            registry.WriteInteger(Key, "DefaultLoudness", Loudness ? 1 : 0);
        }
        else
            system.Warning(this, 0x2E, "Sound defaults can only be saved if Sound is ON");
    }

    /// <summary>VMT +0x78, 0x41e7af0: read start values, remember volume, combined telegram.</summary>
    public void LoadDefaults()
    {
        var volume = registry.ReadInteger(Key, "DefaultVolume");
        var balance = registry.ReadInteger(Key, "DefaultBalance");
        var bass = registry.ReadInteger(Key, "DefaultBass");
        var treble = registry.ReadInteger(Key, "DefaultTreble");
        var loudness = registry.ReadInteger(Key, "DefaultLoudness") != 0;
        Volume = (byte)volume;
        SetSound(volume, balance, bass, treble, loudness);
    }

    /// <summary>0x41e7bdc (name not confirmed in the original): set only the source of SoundSw anew (TSystem, PC proxies).</summary>
    public void SetSoundSwSource(byte source) => SetSoundSw(source, SoundSwDistribute, SoundSwData, SoundSwMute);

    /// <summary>
    /// VMT +0x7c, 0x41e7bf8: set SoundSw: byte 0 source (4 Master Link, 1 PC input, 0xFF = do not remember source),
    /// byte 1 distribute, byte 2, byte 3 mute.
    /// </summary>
    public void SetSoundSw(byte source, byte distribute, byte data, byte mute)
    {
        if (SoundActive)
            Send(UsbObject.SoundSw, source, distribute, data, mute);
        if (source != 0xFF)
            SoundSwSource = source;
        SoundSwDistribute = distribute;
        SoundSwData = data;
        SoundSwMute = mute;
        DoChanged();
    }

    /// <summary>0x41e7e3c: headphones mute; from firmware 0x27 HeadPhoneMute m, before that inverted.</summary>
    public void SetHeadphoneMute(bool mute)
    {
        if (SoundActive)
            Send(UsbObject.HeadPhoneMute, (byte)(Firmware >= 0x27 ? (mute ? 1 : 0) : (mute ? 0 : 1)));
        HeadphoneMute = mute;
        DoChanged();
    }

    /// <summary>VMT +0x84, 0x41e7e94: like <see cref="SetHeadphoneMute"/>, then event +0x48.</summary>
    public void SetHeadphoneMuteNotify(bool mute)
    {
        SetHeadphoneMute(mute);
        OnHeadphoneMuteChange?.Invoke(this, mute);
    }

    /// <summary>0x41e7efc: speaker power supply on (PowerLink FF) or off (00).</summary>
    public void SetPowerLinkPower(bool on)
    {
        if (SoundActive)
            Send(UsbObject.PowerLink, (byte)(on ? 0xFF : 0x00));
        PowerLinkPower = on;
        Trace.WriteLine("We now set FfPowerLinkPower : " + (on ? 1 : 0));
        DoChanged();
    }

    /// <summary>0x41e7fe8: speakers muted (PowerLink 80) or unmuted (81).</summary>
    public void SetSpeakerMute(bool mute)
    {
        if (SoundActive)
            Send(UsbObject.PowerLink, (byte)(mute ? 0x80 : 0x81));
        SpeakerMute = mute;
        DoChanged();
    }

    /// <summary>VMT +0x80, 0x41e8038: like <see cref="SetSpeakerMute"/>, then events +0x40 and +0x58.</summary>
    public void SetSpeakerMuteNotify(bool mute)
    {
        SetSpeakerMute(mute);
        OnSpeakerMute?.Invoke(this, mute);
        OnSpeakerVolume?.Invoke(this);
    }

    /// <summary>0x41e80a8: box audio on (WR/Device 00) or off (01), always sent.</summary>
    public void SetSoundActive(bool active)
    {
        Send(UsbObject.Device, (byte)(active ? 0x00 : 0x01));
        SoundActive = active;
        DoChanged();
    }

    /// <summary>0x41e8120: empty (caller in TSystem for video sources). Name not confirmed in the original.</summary>
    public void VideoSourceSelected() { }

    private static byte At(byte[] d, int i) => i < d.Length ? d[i] : (byte)0;
}
