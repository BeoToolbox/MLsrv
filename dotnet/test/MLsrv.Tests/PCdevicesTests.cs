namespace MLsrv.Tests;

// Telegrams and sequences of the units PCgenDev, PCsysDev and PCsrc per the specification (spec-pcdevices.md). Without box
// the own node address is 0xFF; sent telegrams are in the USB frame WR/ML in Rig.Sent.
public class PCdevicesTests
{
    private static string Hex(byte[] bytes) => Convert.ToHexString(bytes);

    private static string Ml(byte[] tg) => MLsystemTests.Rig.Ml(tg);

    private static string Unframe(string frame) => MLsystemTests.Rig.Unframe(frame);

    private static byte[] Tg(string hex) => Convert.FromHexString(hex.Replace(" ", ""));

    private sealed class PcRig
    {
        public readonly MLsystemTests.Rig Rig;
        public readonly TPCsources Sources;

        public PcRig(int conf = 3, bool withSl = true)
        {
            Rig = new MLsystemTests.Rig(conf);
            Sources = new TPCsources(false, Rig.System, true, withSl, new TMLserverSettings());
            Rig.Stack.Register(Sources);
        }

        public TMLsystem System => Rig.System;

        public void Receive(byte[] tg)
        {
            Rig.BoxAnswers();
            System.TGprocess(tg);
            Sources.TGprocess(tg);
        }
    }

    [Fact]
    public void PriSystemStatus()
    {
        var rig = new PcRig(3);
        var music = rig.Sources.Music;
        music.ActivateLocallySelected(3);
        music.SetPosition(3);
        rig.Rig.Sent.Clear();
        music.SendPriSystemStatus(0x2A);
        Assert.Equal("2AC20114000000820A01067A0302000000000001" + "14" + "00", Unframe(rig.Rig.Sent[^1]));
    }

    // Sent telegram of TPCMLmaster.SendLinkConnectStatus (mode 4, PC is AM 0xC1).
    private static byte[] LinkConnectStatus(byte source, byte type, byte p5, ushort p6)
    {
        var rig = new PcRig(4);
        rig.Sources.AudioMaster!.SendLinkConnectStatus(0x2A, source, type, p5, p6);
        return Convert.FromHexString(Unframe(rig.Rig.Sent[^1]));
    }

    [Fact]
    public void LinkConnectStatus_Connected_Audio() =>
        Assert.Equal("2AC10114000000440805027A0002010000" + "00" + "D000", Hex(LinkConnectStatus(0x7A, 5, 0, 0)));

    [Fact]
    public void LinkConnectStatus_Lengths()
    {
        Assert.Equal(20, LinkConnectStatus(0x7A, 5, 0, 0).Length);
        Assert.Equal(26, LinkConnectStatus(0x29, 5, 0, 0).Length);
        Assert.Equal(20, LinkConnectStatus(0x7A, 7, 3, 0).Length);
        var rejected = LinkConnectStatus(0x8D, 9, 0, 0x0020);
        Assert.Equal("2AC10114000000440609028D0002" + "0020", Hex(rejected)[..32]);
        Assert.Equal(18, rejected.Length);
        Assert.Equal((byte)rejected.Take(16).Sum(b => b), rejected[16]);
    }

    // Invalid type: crash dump and fatal error, then the 20-byte telegram without the type-specific part.
    [Fact]
    public void LinkConnectStatus_InvalidType_SendsBase() =>
        Assert.Equal("2AC10114000000440806027A000201000000D100", Hex(LinkConnectStatus(0x7A, 6, 0, 0)));

    // Master (mode 4): foreign source 0x8D in the link log of the VM → LINK_CONNECT_COMMAND / DISCONNECT_SIGNAL to 0xC0,
    // NextEvent 2 (N.MUSIC is audio), 20 bytes.
    [Fact]
    public void DisconnectSource()
    {
        var rig = new PcRig(4);
        rig.Receive(Tg("C1 2A 01 0B 00 00 00 45 08 01 01 7A 00 02 01 00 00 00 00"));
        rig.System.TGprocess(MLsystemTests.MasterAnswer(0xC1, 0xC0));
        rig.Rig.Sent.Clear();
        rig.System.TGprocess(Tg("C1 C0 01 14 00 00 00 08 04 06 02 01 00 8D"));
        Assert.Equal(TMLServerBaseComponentWithState.cSubStateWaitUpdSrcUsers, rig.Sources.AudioMaster!.SubState);
        Assert.Equal("C0C1010B000000440803028D0002010002007000", Unframe(rig.Rig.Sent[^1]));
    }

    [Fact]
    public void LinkLogAnswer()
    {
        // Mode 4 (PC is AM 0xC1): link log query (0x30) from 0x2A; nothing selected → 12 bytes without source.
        var rig = new PcRig(4);
        rig.Receive(Tg("C1 2A 01 0B 00 00 00 30 00 02"));
        Assert.Equal("2AC10114000000300004" + "34" + "00", Unframe(rig.Rig.Sent[^1]));
        rig.Sources.Music.ActivateLocallySelected(3);
        rig.Receive(Tg("C1 2A 01 0B 00 00 00 30 00 02"));
        Assert.Equal("2AC101140000003002060" + "87A", Unframe(rig.Rig.Sent[^1])[..24]);
        Assert.Equal(14 * 2, Unframe(rig.Rig.Sent[^1]).Length);
    }

    [Fact]
    public void StandbyTerminated()
    {
        var rig = new PcRig(3);
        rig.Sources.SendStandbyTerminated(0x2A, 0xC1, 0x7A);
        Assert.Equal("2AC1010A000000100104" + "7A", Unframe(rig.Rig.Sent[^1])[..22]);
    }

    [Fact]
    public void SourceStatus_Kinds()
    {
        var rig = new PcRig(3);
        var music = rig.Sources.Music;
        byte[] Sent(byte kind)
        {
            music.SendSourceStatus(kind, 0, 1, 1, 0);
            return Convert.FromHexString(Unframe(rig.Rig.Sent[^1]));
        }
        var full = Sent(0);
        Assert.Equal(43, full.Length);
        Assert.StartsWith("83C20114007A0087" + "1F047A01" + "00001FBE01", Hex(full));
        Assert.Equal((byte)full.Take(0x29).Sum(b => b), full[0x29]);
        var free = Sent(1);
        Assert.Equal(38, free.Length);
        Assert.Equal(0x1A, free[8]);
        Assert.Equal(6, free[0x15]);
        Assert.Equal((byte)free.Take(0x24).Sum(b => b), free[0x24]);
        var position = Sent(2);
        Assert.Equal(0x28, position[0x0F]);
    }

    [Fact]
    public void AsciiStatus_FixedLengthTwice()
    {
        var rig = new PcRig(3);
        var music = rig.Sources.Music;
        music.SetDisplayText("ABC");
        music.SendAsciiStatus();
        var first = Convert.FromHexString(Unframe(rig.Rig.Sent[^2]));
        var second = Convert.FromHexString(Unframe(rig.Rig.Sent[^1]));
        Assert.Equal(12 + 0x11, first.Length);
        Assert.Equal("ABC         ", System.Text.Encoding.ASCII.GetString(first, 0x0F, 12));
        Assert.Equal(2, second[0x0B]);
        Assert.Equal((byte)(first[^2] + 1), second[^2]);
    }

    // Characteristic values from PCsysDev and distributor per SystemConfiguration (jump table 0x41dd857).
    [Fact]
    public void Construct_Conf3_SlWithNetSources()
    {
        var rig = new PcRig(3);
        var s = rig.Sources;
        Assert.Null(s.AudioMaster);
        Assert.Null(s.VideoMaster);
        Assert.NotNull(s.SLhandler);
        Assert.Equal([s.Music, s.Radio], s.SLhandler!.Devices);
        Assert.Equal(0xC2, s.Music.MasterNode);
        Assert.True(s.Music.StatusToRequesterOnly);
        Assert.Equal(0x8D, s.Cd.Source);
        Assert.Null(s.Dvd);
        Assert.Equal(["PC", "CD", "TV", "N.MUSIC", "N.RADIO", "NAVIGATOR", "PHOTO", "PHOTO", "PHOTO"], s.Devices.Select(d => d.Name));
    }

    [Fact]
    public void Construct_Conf3_WithoutInternetSwitch() =>
        Assert.Empty(new PcRig(3, withSl: false).Sources.SLhandler!.Devices);

    [Fact]
    public void Construct_Conf4_AudioMasterAndCdChanged()
    {
        var s = new PcRig(4).Sources;
        Assert.Equal([s.Music, s.Radio], s.AudioMaster!.Devices);
        Assert.Equal([s.Navigator!], s.SLhandler!.Devices);
        Assert.Equal(0xC1, s.Music.MasterNode);
        Assert.Equal(0x8E, s.Cd.Source);
        Assert.Equal(0x7A, s.Cd.LinkKey);
        Assert.NotNull(s.Dvd);
    }

    [Fact]
    public void Construct_Conf1_BothMasters()
    {
        var s = new PcRig(1).Sources;
        Assert.Equal([s.Cd, s.Music, s.Radio], s.AudioMaster!.Devices);
        Assert.Equal([s.Sound, s.Tv!], s.VideoMaster!.Devices);
        Assert.Null(s.SLhandler);
    }

    // ActivateLocallySelected (0x41da7a8): N.MUSIC reports mute and immediately releases again (+0x3b), CD only mute.
    [Fact]
    public void Activate_SelectEvents()
    {
        var s = new PcRig(3).Sources;
        List<string> events = [];
        s.OnSelect += (d, value) => events.Add($"{d.Name}:{value}");
        s.Music.ActivateLocallySelected(3);
        Assert.Equal(["N.MUSIC:True", "N.MUSIC:False"], events);
        Assert.Equal(2, s.Music.State);
        Assert.Equal("N.MUSIC", s.Music.DisplayText);
        events.Clear();
        s.Cd.ActivateLocallySelected(3);
        Assert.Equal(["CD:True"], events);
        Assert.False(s.Music.LocallySelected);
        events.Clear();
        s.Cd.DeactivateLocallySelected(true);
        Assert.Equal(["CD:False"], events);
        Assert.Equal(6, s.Cd.State);
    }

    // Mode 5 and 7: instead of selecting, IR_SIMUL_LOW to the video master.
    [Fact]
    public void Activate_Conf7_SendsSimulLow()
    {
        var rig = new PcRig(7);
        rig.Sources.Music.ActivateLocallySelected(3);
        Assert.False(rig.Sources.Music.LocallySelected);
        Assert.Equal([Ml(Tg("C0C1010A0047002005020001FFFF948D00"))], rig.Rig.Sent);
    }

    // SL (mode 3): SOURCE_CONNECT_COMMAND for N.MUSIC → distribute, status to the requester.
    [Fact]
    public void Sl_SourceConnectCommand_StartsDistributing()
    {
        var rig = new PcRig(3);
        var s = rig.Sources;
        s.Cd.ActivateLocallySelected(3);
        rig.Rig.Sent.Clear();
        rig.Receive(Tg("C2 2A 01 0B 7A 00 00 6C 03 01 00 00 00"));
        Assert.True(s.Music.Distributing);
        Assert.Equal(0x2A, s.Music.Requester);
        Assert.True(s.Music.LocallySelected);
        Assert.False(s.Cd.LocallySelected);
        Assert.Contains(Ml(TPCSLhandler.SourceConnectStatusTelegram(0x2A, 0x7A, 1)), rig.Rig.Sent);
        Assert.Contains(Ml(Tg("2AC20114000000820A01067A00020000000000011100")), rig.Rig.Sent);
        var sent = rig.Rig.Sent.ToList();
        s.Music.SendSourceStatus(0, 0, 1, 1, 0);
        Assert.Contains(rig.Rig.Sent[^1], sent);

        // STANDBY to 0xC2 ends the distributing.
        rig.Receive(Tg("C2 2A 01 0A 7A 00 00 10 00 03"));
        Assert.False(s.Music.Distributing);
    }

    // Master (mode 4, PC is AM): LINK_CONNECT_COMMAND → ask VM, Link Log at the VM empty → own Link Log, distribute.
    [Fact]
    public void Master_LinkConnectCommand_OwnLinkLog()
    {
        var rig = new PcRig(4);
        var s = rig.Sources;
        rig.Receive(Tg("C1 2A 01 0B 00 00 00 45 08 01 01 7A 00 02 01 00 00 00 00"));
        Assert.Equal(TMLServerBaseComponentWithState.cStateSourceSelect, s.AudioMaster!.State);
        Assert.Equal(TMLServerBaseComponentWithState.cSubStateMasterExist, s.AudioMaster.SubState);
        rig.System.TGprocess(MLsystemTests.MasterAnswer(0xC1, 0xC0));
        Assert.Equal(TMLServerBaseComponentWithState.cSubStateLinkLogQuery, s.AudioMaster.SubState);
        rig.Rig.Sent.Clear();
        rig.System.TGprocess(Tg("C1 C0 01 14 00 00 00 08 00 04"));
        Assert.False(s.AudioMaster.IsBusy());
        Assert.True(s.Music.Distributing);
        var serve = rig.System.AudioLinkLog.Serve!;
        Assert.True(serve.Active);
        Assert.Equal(0x7A, serve.Source);
        Assert.Equal([0x2A], serve.Listeners);
        Assert.Contains(Ml(Tg("2AC10114000000440805027A000201000000D000")), rig.Rig.Sent);
    }

    // Master: foreign source → LINK_CONNECT_STATUS(REJECTED, 0x0020).
    [Fact]
    public void Master_LinkConnectCommand_NotOurDevice()
    {
        var rig = new PcRig(4);
        rig.Receive(Tg("C1 2A 01 0B 00 00 00 45 08 01 01 6F 00"));
        Assert.Equal([Ml(Tg("2AC10114000000440609026F00020020E600"))], rig.Rig.Sent);
    }

    // CanActivate (0x420eeb4): SourceUnselect to TPCMLmaster may start while an ML device is selecting a source.
    [Fact]
    public void Stack_CanActivate_MasterUnselectDuringMlSelect()
    {
        var admin = new TMLserverAdmin(false, false, true, true, 500, 1, 0x29, true, false, 4, 1, 0, false, true, new TMLserverSettings());
        admin.CentralSources.Cd.Activate(3);
        Assert.Equal(TMLServerBaseComponentWithState.cStateSourceSelect, admin.CentralSources.Cd.State);
        var master = admin.PCsources.AudioMaster!;
        Assert.True(admin.StateStack.CanActivate(new TStateRecord(master, TMLServerBaseComponentWithState.cStateSourceUnselect)));
        Assert.False(admin.StateStack.CanActivate(new TStateRecord(master, TMLServerBaseComponentWithState.cStateShutDown)));
    }
    [Theory]
    [InlineData(0x8D, "A_CD1 ")]
    [InlineData(0x7A, "N_MUSIC ")]
    [InlineData(0x47, "V_PC1 ")]
    [InlineData(0x50, " ")]
    public void SourceName(byte source, string name) => Assert.Equal(name, TPCsources.SourceName(source));
}
