namespace MLsrv.Tests;

// Units BOaudio, MLsrvAdm, PLmsgCtr and HWpstOfc per spec-audioadmin.md and spec-hwpstofc.md. Without box: sent
// the box is simulated and sent telegrams are read from the debug output (see MLsystemTests.Box); the admin is never
// started (Start opens the box).
public class AudioAdminTests
{
    private static string Hex(byte[] bytes) => Convert.ToHexString(bytes);

    private sealed class AdminRig
    {
        public readonly TMLserverSettings Registry = new();
        public readonly List<string> Writes = [];
        private readonly List<string> sent = [];
        public readonly TMLserverAdmin Admin;

        // initialise: the simulated box reports READY (see MLsystemTests.Box).
        public AdminRig(byte conf = 3, bool initialise = true)
        {
            Registry.OnWriteInteger += (_, name, value) => Writes.Add($"{name}={value}");
            Admin = new TMLserverAdmin(true, false, true, true, 500, 1, 0x29, true, false, conf, 1, 0, false, true, Registry);
            MLsystemTests.Box.Capture(Admin.PostOffice, sent);
            if (initialise)
                MLsystemTests.Box.Initialise(Admin.PostOffice);
            sent.Clear();
        }

        // Sent USB frames as hex; the box has answered all of them.
        public List<string> Sent
        {
            get
            {
                MLsystemTests.Box.Flush(Admin.PostOffice, sent);
                return sent;
            }
        }

        public TBOaudio Audio => Admin.BOaudio;

        // Switch sound active and clear the list.
        public void SoundOn()
        {
            Audio.SetSoundActive(true);
            Sent.Clear();
        }
    }

    [Fact]
    public void Constructor_WritesMissingRegistryDefaults()
    {
        var rig = new AdminRig();
        Assert.Contains("DefaultVolume=20", rig.Writes);
        Assert.Contains("MixerMuteTime=2000", rig.Writes);
        Assert.Contains("NMusicDefaultAddress=122", rig.Writes);
        Assert.Contains("NRadioDefaultLSAddress=147", rig.Writes);
        Assert.Contains("TimeoutState=14000", rig.Writes);
        Assert.Contains("TimeoutInitialiseUSB=12000", rig.Writes);
        Assert.Contains("CompatabilityAssociation=22", rig.Writes);
        Assert.Equal(TMLserverAdmin.cAdminStopped, rig.Admin.RunState);
        Assert.Null(rig.Admin.PLmsgCtr);
    }

    [Fact]
    public void Constructor_TakesNetSourceAddressesFromRegistry()
    {
        var registry = new TMLserverSettings();
        registry.Load(TMLserverSettings.BeoLinkPC, "NMusicDefaultAddress", 0x7B);
        var admin = new TMLserverAdmin(false, false, true, true, 500, 1, 0x29, true, false, 3, 1, 0, false, true, registry);
        Assert.Equal((MlSource)0x7B, admin.CentralSources!.Nmusic.Source);
        Assert.Equal(0x7B, admin.PCsources.Music.Source);
    }

    [Fact]
    public void Audio_SendsNothingWhileSoundInactive()
    {
        var rig = new AdminRig();
        rig.Audio.VolumeUp();
        rig.Audio.BassChange(1);
        rig.Audio.SetSpeakerMute(false);
        Assert.Empty(rig.Sent);
        Assert.False(rig.Audio.SpeakerMute);
    }

    [Fact]
    public void Audio_VolumeChange_RangeAndEven()
    {
        var rig = new AdminRig();
        rig.SoundOn();
        rig.Audio.VolumeChange(0x49); // above 72
        Assert.Empty(rig.Sent);
        rig.Audio.VolumeChange(0x15);
        Assert.Equal("6002EB1461", rig.Sent[^1]);
    }

    [Fact]
    public void Audio_BalanceChange_SignedRange()
    {
        var rig = new AdminRig();
        rig.SoundOn();
        rig.Audio.BalanceChange(0xF8); // −8
        Assert.Empty(rig.Sent);
        rig.Audio.BalanceChange(0xF9); // −7
        Assert.Equal("6002EEF961", rig.Sent[^1]);
    }

    [Fact]
    public void Audio_VolumeUp_UnmutesAndIsThrottled()
    {
        var rig = new AdminRig();
        rig.Audio.SetSoundActive(true);
        rig.Audio.SetPowerLinkPower(true);
        rig.Audio.SetSpeakerMute(true);
        rig.Sent.Clear();
        rig.Audio.VolumeUp();
        Assert.Equal(["6002EA8161", "6002EB8061"], rig.Sent);
        rig.Audio.VolumeUp(); // within 20 ms
        Assert.Equal(2, rig.Sent.Count);
    }

    [Fact]
    public void Audio_VolumeDn_FastStepWithVersion()
    {
        var rig = new AdminRig(4);
        Assert.True(rig.Audio.Version);
        rig.SoundOn();
        rig.Audio.VolumeDn();
        rig.Audio.VolumeDn();
        Assert.Equal("6002EB8361", rig.Sent[^1]);
    }

    [Fact]
    public void Audio_SoundTelegram_TakesValuesAndUserSound()
    {
        var rig = new AdminRig();
        var volumeEvents = 0;
        rig.Audio.OnVolume += _ => volumeEvents++;
        rig.Audio.SoundTelegram(rig.Admin.PostOffice, UsbObject.UserSound, [0x94, 0x02, 0xFE, 0x01]);
        Assert.Equal(0x14, rig.Audio.Volume);
        Assert.True(rig.Audio.Loudness);
        Assert.Equal(2, rig.Audio.Bass);
        Assert.Equal(-2, rig.Audio.Treble);
        Assert.Equal(1, rig.Audio.Balance);
        Assert.True(rig.Audio.UserSound);
        Assert.Equal(1, volumeEvents);
        rig.Audio.SoundTelegram(rig.Admin.PostOffice, UsbObject.Sound, [0x14, 0x00, 0x00, 0x00]);
        Assert.False(rig.Audio.UserSound);
        Assert.Equal(1, volumeEvents);
    }

    [Fact]
    public void Audio_IllegalSoundTelegram_Warns()
    {
        var rig = new AdminRig();
        var warnings = new List<string>();
        rig.Admin.PostOffice.OnWarning += (_, code, text) => warnings.Add($"{code}:{text}");
        rig.Audio.SoundTelegram(rig.Admin.PostOffice, UsbObject.Sound, [0x14]);
        Assert.Contains("45:Illegal Sound Telegram", warnings);
    }

    [Fact]
    public void Audio_IrMuteKey_TogglesSpeakerAndDisplay()
    {
        var rig = new AdminRig();
        rig.Audio.SetSoundActive(true);
        rig.Audio.SetPowerLinkPower(true);
        rig.Audio.SetSpeakerMute(false);
        rig.Sent.Clear();
        rig.Audio.TGIRprocess([0x00, 0x01, 0x00, 0x0D]);
        Assert.True(rig.Audio.SpeakerMute);
        Assert.Equal("Vol --", rig.Audio.DisplayText);
        Assert.Equal("6002EA8061", rig.Sent[^1]);
    }

    [Fact]
    public void Audio_IrSoundMenu_BassUp()
    {
        var rig = new AdminRig();
        rig.Audio.SetSoundActive(true);
        rig.Audio.SetPowerLinkPower(true);
        rig.Sent.Clear();
        rig.Audio.TGIRprocess([0x00, 0x01, 0x00, 0x4D]);
        Assert.True(rig.Audio.IsAdjusting());
        rig.Audio.TGIRprocess([0x00, 0x01, 0x00, 0x1E]);
        Assert.Equal("6002EC0161", rig.Sent[^1]);
        rig.Audio.TGIRprocess([0x00, 0x01, 0x00, 0x7F]);
        Assert.False(rig.Audio.IsAdjusting());
    }

    [Fact]
    public void Audio_Initialize_Telegrams()
    {
        var rig = new AdminRig();
        rig.Audio.Initialize();
        Assert.Equal(["6002E70161", "60012661"], rig.Sent);
        Assert.True(rig.Audio.SpeakerMute);
        Assert.Equal(1, rig.Audio.SoundSwMute);
    }

    [Fact]
    public void Admin_PcSourceSwitchesBoxSoundOn()
    {
        var rig = new AdminRig();
        rig.Admin.PCsources.Music.ActivateLocallySelected(3);
        Assert.Equal(["6002E70061", "6005E314000000" + "61", "6005E50100000061", "6002EAFF61", "6002EA8161"], rig.Sent);
        rig.Sent.Clear();
        rig.Admin.PCsources.Music.DeactivateLocallySelected(false);
        // Headphones are already muted since READY (TBOaudio.Initialize), so no WR/HeadPhoneMute.
        Assert.Equal(["6002EA8061", "6002EA0061", "6005E50000000161", "6002E70161"], rig.Sent);
    }

    [Fact]
    public void Admin_MuteByMasterBlocksSwitch()
    {
        var rig = new AdminRig();
        rig.Admin.MuteByMaster(true);
        // CD only reports "mute" when selected (device field +0x3b = 0); N.MUSIC would release again by itself afterwards.
        rig.Admin.PCsources.Cd.ActivateLocallySelected(3);
        Assert.Empty(rig.Sent);
    }

    // SystemConfiguration 1: sender 0xC1.
    [Fact]
    public void Admin_AnswerProgramStatus()
    {
        var rig = new AdminRig(1);
        rig.Sent.Clear();
        rig.Admin.AnswerProgramStatus(0x2A);
        Assert.Equal("2AC1011400" + "00003C010FC1" + "0D00", MLsystemTests.Rig.Unframe(rig.Sent[^1]));
    }

    [Theory]
    [InlineData("01 02 0A 0D", "01020A0D")]
    [InlineData("c2 c0 01 ;Kommentar", "C2C001")]
    [InlineData("01 0G", null)]
    public void HexTextToBytes(string text, string? expected) =>
        Assert.Equal(expected, TMLserverAdmin.HexTextToBytes(text, 0x12C) is { } bytes ? Hex(bytes) : null);

    [Fact]
    public void PokeReceiveTGIR_RejectsWrongLength() =>
        Assert.Throws<FormatException>(() => new AdminRig().Admin.PokeReceiveTGIR("01 02 03"));

    [Fact]
    public void PLmsgCtr_OnlyWithConfiguration4678()
    {
        Assert.Null(new AdminRig(5).Admin.PLmsgCtr);
        Assert.NotNull(new AdminRig(4).Admin.PLmsgCtr);
    }

    [Fact]
    public void PLmsgCtr_VolumeMessage()
    {
        var rig = new AdminRig(4);
        var pl = rig.Admin.PLmsgCtr!;
        // After READY TBOaudio.Initialize has muted the speakers (then the message carries mute, 0xFF).
        rig.Audio.SetSpeakerMute(false);
        rig.Audio.SoundTelegram(rig.Admin.PostOffice, UsbObject.Sound, [0x14, 0x00, 0x00, 0x00]);
        // Event +0x58 → TriggerVolume → send immediately; volume 0x14 → PL 0x50.
        Assert.Equal("6007FA30D06580501461", rig.Sent[^1]);
        Assert.Equal("30D065805014", Hex([.. pl.Message]));
    }

    [Fact]
    public void PLmsgCtr_AddBitsMsbFirst()
    {
        var pl = new AdminRig(4).Admin.PLmsgCtr!;
        pl.Clear();
        pl.AddBits(4, 3);
        pl.AddBits(1, 1);
        pl.AddBits(0, 4);
        Assert.Equal("90", Hex([.. pl.Message]));
        Assert.Equal(0x00, pl.LsToPLAdr(0x80));
        Assert.Equal(0x07, pl.LsToPLAdr(0x8D));
        Assert.Equal(0x01, pl.LsToPLAdr(0x99));
    }

    [Fact]
    public void PostOffice_InitialisationFlow()
    {
        var rig = new AdminRig(initialise: false);
        var proxy = rig.Admin.PostOffice.USBproxy;
        var initChanges = 0;
        rig.Admin.PostOffice.OnInitChanged += _ => initChanges++;
        proxy.SetInitialised(true);
        Assert.True(proxy.Initialising);
        // Start delay elapsed → STR/ML (without box: only warning "Not connected").
        MLsystemTests.Rig.Elapse();
        proxy.SimulateReceive([0x60, 0x04, 0x01, 0x01, 0x00, 0x2A, 0x61]);
        Assert.Equal(0x2A, proxy.NodeAddress);
        Assert.Equal(0x2A, rig.Admin.MLsystem.Node);
        Assert.False(proxy.Initialised);
        proxy.SimulateReceive([0x60, 0x05, 0x49, 0x01, 0x30, 0x01, 0x03, 0x61]);
        Assert.True(proxy.Initialised);
        Assert.True(rig.Admin.PostOffice.Initialised);
        Assert.Equal(0x0130, proxy.FirmSWver);
        Assert.Equal(3, proxy.BLHWVersion);
        Assert.Equal(2, initChanges);
        // prPstOffInitChanged writes hardware and firmware.
        Assert.Contains("BLHWVersion=3", rig.Writes);
        Assert.Contains("FirmSWver=304", rig.Writes);
    }

    [Fact]
    public void PostOffice_IgnoresTelegramsBeforeReady()
    {
        var rig = new AdminRig(initialise: false);
        var keys = new List<bool>();
        rig.Admin.PostOffice.OnKey += (_, granted) => keys.Add(granted);
        rig.Admin.PostOffice.USBproxy.SimulateReceive([0x60, 0x02, 0x44, 0x02, 0x61]);
        Assert.Empty(keys);
    }

    [Fact]
    public void PostOffice_IrPackingAndKeyDeny()
    {
        var rig = new AdminRig();
        var proxy = rig.Admin.PostOffice.USBproxy;
        proxy.SetInitialised(true);
        MLsystemTests.Rig.Elapse();
        proxy.SimulateReceive([0x60, 0x04, 0x01, 0x01, 0x00, 0x2A, 0x61]);
        proxy.SimulateReceive([0x60, 0x05, 0x49, 0x01, 0x30, 0x01, 0x03, 0x61]);
        var irs = new List<string>();
        var keys = new List<bool>();
        rig.Admin.PostOffice.OnReceiveTGIR += (_, ir) => irs.Add(Hex(ir));
        rig.Admin.PostOffice.OnKey += (_, granted) => keys.Add(granted);
        proxy.SimulateReceive([0x60, 0x05, 0x02, 0x00, 0x01, 0x07, 0x60, 0x61]);
        Assert.Equal(["00010060"], irs);
        proxy.SimulateReceive([0x60, 0x02, 0x44, 0x02, 0x61]);
        Assert.Equal([false], keys);
    }

    [Fact]
    public void ProxyOptionData_NoneOutsideRange() => Assert.Null(TUSBMLproxy.OptionData(0));

    private static TTimer TimerOf(object owner, string field) =>
        (TTimer)owner.GetType().GetField(field, System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance)!
            .GetValue(owner)!;

    // Destructor 0x421029c and the destructors of the sub-objects: the timers are freed (switched off), the lists emptied.
    [Fact]
    public void Dispose_FreesTheSubObjects()
    {
        var admin = new TMLserverAdmin(false, false, true, true, 500, 1, 0x29, true, false, 4, 1, 0, false, true, new TMLserverSettings());
        var clock = TimerOf(admin.MLsystem.AutoClock!, "timer");
        var activeSource = TimerOf(admin.CentralSources.ListenIn, "activeSourceTimer");
        activeSource.Enabled = true;
        Assert.True(clock.Enabled);

        admin.Dispose();

        Assert.False(clock.Enabled);
        Assert.False(activeSource.Enabled);
        Assert.Empty(admin.StateStack.Queue());
    }
}
