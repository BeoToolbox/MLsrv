namespace MLsrv.Tests;

// Telegrams and sequences of the units MLgenDev, MLsysDev and MLctrSrc per the specification (spec-mldevices.md).
// Expected bytes of the fixed cases are the telegrams sent to the system on 2026-11-29 (node 0x2A).
// Without box the own node address is 0xFF; with SystemConfiguration 3, telegrams to 0xFF count as "for me".
public class MLgenDevTests
{
    private static string Hex(byte[] bytes) => Convert.ToHexString(bytes);

    private static string Ml(byte[] tg) => MLsystemTests.Rig.Ml(tg);

    private sealed class Sources
    {
        public readonly MLsystemTests.Rig Rig;
        public readonly TMLcentralSources Central;

        public Sources(int conf = 3)
        {
            Rig = new MLsystemTests.Rig(conf);
            Central = new TMLcentralSources(1, Rig.System);
            Rig.Stack.Register(Central);
        }

        public TMLsystem System => Rig.System;

        public void Receive(string hex)
        {
            var tg = Convert.FromHexString(hex.Replace(" ", ""));
            System.TGprocess(tg);
            Central.TGprocess(tg);
        }

        // Selection up to the wait for LINK_CONNECT_STATUS: key, master query, source selection.
        public void Select(TMLgenericDevice device)
        {
            device.Activate(3);
            System.FunctionKey.KeyResponse(Rig.PostOffice, true);
            System.TGprocess(MLsystemTests.MasterAnswer(0xFF, device.Audio ? (byte)0xC1 : (byte)0xC0));
        }
    }

    [Fact]
    public void MasterQuery() =>
        Assert.Equal(Convert.FromHexString("C12A010B00000004030403010006" + "00"), TMasterExistQuery.Telegram(0xC1, 0x2A, 1));

    [Fact]
    public void SelectSource_Radio() =>
        Assert.Equal("C12A010B000000450701026F0002010000B800", Hex(TMLgenericDevice.SourceSelectTelegram(0xC1, 0x2A, MlSource.ATuner1, 2)));

    [Fact]
    public void SelectSource_Cd() =>
        Assert.Equal("C12A010B000000450701028D0002010000D600", Hex(TMLgenericDevice.SourceSelectTelegram(0xC1, 0x2A, MlSource.ACd1, 2)));

    // Mode 1 (video with LocalTVavailable): byte 10 = 01, bytes 14/15 = 00 01.
    [Fact]
    public void SelectSource_Type1() =>
        Assert.StartsWith("C02A010B000000450701010B00020001", Hex(TMLgenericDevice.SourceSelectTelegram(0xC0, 0x2A, MlSource.VTuner1, 1)));

    [Fact]
    public void Standby() =>
        Assert.Equal("C12A010A0000001003030100010E00", Hex(TMLgenericDevice.SoftStandbyTelegram(0xC1, 0x2A, 1, 0, 1)));

    [Fact]
    public void HardStandby() =>
        Assert.Equal("C12A010A00000011020201000C00", Hex(TMLgenericDevice.HardStandbyTelegram(0xC1, 0x2A, true, false)));

    [Fact]
    public void AllStandby() =>
        Assert.Equal(Convert.FromHexString("802A010A000000110001C700"), TStandby.Telegram(0x2A));

    [Fact]
    public void Key() =>
        Assert.Equal("C12A010A0000000D02016F1E9300", Hex(TMLgenericDevice.SourceControlTelegram(0xC1, 0x2A, MlSource.ATuner1, 0x1E)));

    [Fact]
    public void ActiveSourceQuery_14Bytes() =>
        Assert.Equal("C12A010B00000030000229000000", Hex(TMLlistenInDevice.ActiveSourceTelegram(0xC1, 0x2A)));

    [Fact]
    public void SourceControlKeySet()
    {
        Assert.True(TMLgenericDevice.IsSourceControlKey(0x1E));
        Assert.True(TMLgenericDevice.IsSourceControlKey(0xD9));
        Assert.False(TMLgenericDevice.IsSourceControlKey(0x0C));
        Assert.False(TMLgenericDevice.IsSourceControlKey(0xE0));
    }

    // Devices and order by SystemConfiguration; ListenIn not in the list.
    [Fact]
    public void Devices_ByConfiguration()
    {
        var conf3 = new Sources(3).Central;
        Assert.Equal(["A.TUNER", "A.CD", "A.TAPE", "A.AUX", "N.RADIO", "N.MUSIC", "TV", "V.TAPE", "V.DVD", "V.AUX", "SAT", "DVD", "V.DOORCAM"],
            conf3.Devices.Select(d => d.FriendlyName));
        Assert.Equal("ListenIn", conf3.ListenIn.FriendlyName);
        Assert.Same(conf3.Cd, conf3.FindBySource(0x8D));
        Assert.Same(conf3.Sat, conf3.FindByName("SAT"));

        var conf2 = new Sources(2).Central;
        Assert.Equal(6, conf2.Devices.Count);
        Assert.Null(conf2.Tv);
    }

    // Source selection radio up to confirmation (capture 2026-11-29): device runs via the link, key back with the
    // reply, events via TMLcentralSources; then status from PRI_SYSTEM_STATUS.
    [Fact]
    public void SourceSelect_Connected()
    {
        var s = new Sources();
        var radio = s.Central.Radio;
        var active = new List<string>();
        bool? mute = null;
        s.Central.OnActiveChange += sender => active.Add(((TMLgenericDevice)sender).FriendlyName + "=" + ((TMLgenericDevice)sender).Active);
        s.Central.OnMuteByMaster += (_, m) => mute = m;

        s.Select(radio);
        Assert.Equal(Ml(TMLgenericDevice.SourceSelectTelegram(0xC1, 0xFF, MlSource.ATuner1, 2)), s.Rig.Sent[^1]);
        Assert.Equal((1, 5), (radio.State, radio.SubState));

        s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
        Assert.True(radio.Active);
        Assert.True(radio.ListenLink);
        Assert.False(radio.ListenLocal);
        Assert.Equal(3, radio.Activator);
        Assert.False(mute);
        Assert.Equal(["A.TUNER=True"], active);
        Assert.Equal("6002E40161", s.Rig.Sent[^1]);
        Assert.False(radio.IsBusy());

        s.Receive("FF C1 01 14 00 00 00 82 09 01 04 6F 01 02 00 00 01 FF FF");
        Assert.Equal(1, radio.StatusPosition);
        Assert.Equal(2, radio.StatusActivity);
        Assert.Equal(0xFFFF, radio.StatusMediaPosition);
    }

    // Switch radio → CD (capture 2026-11-29): 0x44 state 7 for radio, then state 5 for CD. Radio replies to the
    // master with SoftStandby from bytes 14/15/16 and is reset.
    [Fact]
    public void Replaced_SoftStandbyAnswer()
    {
        var s = new Sources();
        s.Select(s.Central.Radio);
        s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
        bool? replaced = null;
        s.Central.OnReplaced += (_, r) => replaced = r;

        s.Select(s.Central.Cd);
        s.Receive("FF C1 01 14 00 00 00 44 08 07 02 6F 00 02 01 00 02 00");
        Assert.Equal(Ml(TMLgenericDevice.SoftStandbyTelegram(0xC1, 0xFF, 1, 0, 2)), s.Rig.Sent[^1]);
        Assert.True(replaced);
        Assert.False(s.Central.Radio.Active);

        s.Receive("FF C1 01 14 00 00 00 44 07 05 02 8D 00 02 01 00 00");
        Assert.True(s.Central.Cd.Active);
        Assert.Equal(0x8D, s.Central.GetActiveSource());
    }

    // When a device starts running, TMLcentralSources signs the other running devices off at the master via SoftStandby.
    [Fact]
    public void Central_SoftStandbyOfOthers()
    {
        var s = new Sources();
        s.Select(s.Central.Radio);
        s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
        // State 7 with at least 22 bytes: master has taken over; afterwards state 5 also applies without own selection.
        s.Receive("FF C1 01 14 00 00 00 44 0D 07 02 79 00 02 01 00 02 00 00 00 00 00");
        Assert.True(s.Central.MasterReplaced);
        s.Receive("FF C1 01 14 00 00 00 44 07 05 01 79 00 02 01 00 00");
        Assert.True(s.Central.Atape.Active);
        Assert.False(s.Central.MasterReplaced);
        Assert.Equal(Ml(TMLgenericDevice.SoftStandbyTelegram(0xC1, 0xFF, 1, 0, 1)), s.Rig.Sent[^1]);
        Assert.False(s.Central.Radio.Active);
    }

    // Without LINK_CONNECT_STATUS after 10 s (original value): warning, key back, device not running; a late
    // state 5 is no longer accepted.
    [Fact]
    public void SourceSelect_Timeout10s()
    {
        var s = new Sources();
        var radio = s.Central.Radio;
        Assert.Equal(10000, radio.Timeout);
        s.Select(radio);
        TTimer.ProcessTimers(Environment.TickCount64 + 9000);
        Assert.True(radio.IsBusy());
        TTimer.ProcessTimers(Environment.TickCount64 + 10500);
        Assert.Contains("17:Missing LINK_CONNECT_STATUS response", s.Rig.Warnings);
        Assert.Equal("6002E40161", s.Rig.Sent[^1]);
        s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
        Assert.False(radio.Active);
    }

    // State 9 with code 0x30: selection rejected, device reset, event with byte 16.
    [Fact]
    public void SourceSelect_Rejected()
    {
        var s = new Sources();
        byte? code = null;
        s.Central.OnSelectRejected += (_, c) => code = c;
        s.Select(s.Central.Cd);
        s.Receive("FF C1 01 14 00 00 00 44 08 09 02 8D 00 00 00 30 07 00");
        Assert.Equal((byte)7, code);
        Assert.False(s.Central.Cd.IsBusy());
        Assert.Equal("6002E40161", s.Rig.Sent[^1]);
    }

    // HardStandby of the local connection only, while the link also exists: telegram 00 01, device keeps running.
    [Fact]
    public void HardStandby_Partial()
    {
        var s = new Sources();
        var cd = s.Central.Cd;
        s.Select(cd);
        s.Receive("FF C1 01 14 00 00 00 44 07 05 02 8D 00 02 01 00 00");
        s.Receive("FF C1 01 14 00 00 00 44 0D 07 02 79 00 02 01 00 02 00 00 00 00 00"); // sets MasterReplaced
        s.Receive("FF C1 01 14 00 00 00 44 07 05 01 8D 00 02 01 00 00");
        Assert.True(cd.ListenLink && cd.ListenLocal);
        var connectionChanged = false;
        s.Central.OnConnectionChange += _ => connectionChanged = true;

        cd.HardStandby(0, 0, 1);
        s.System.TGprocess(MLsystemTests.MasterAnswer(0xFF, 0xC1));
        s.System.FunctionKey.KeyResponse(s.Rig.PostOffice, true);
        Assert.Equal(Ml(TMLgenericDevice.HardStandbyTelegram(0xC1, 0xFF, false, true)), s.Rig.Sent[^2]);
        Assert.True(cd.Active);
        Assert.False(cd.ListenLocal);
        Assert.True(connectionChanged);
    }

    // Broadcast "standby to all" resets running devices (event +0x98 via central +0x78).
    [Fact]
    public void StandbyBroadcast_ResetsDevice()
    {
        var s = new Sources();
        s.Select(s.Central.Radio);
        s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
        object? standby = null;
        s.Central.OnStandby += sender => standby = sender;
        s.Receive("80 C1 01 0A 00 00 00 11 00 01");
        Assert.False(s.Central.Radio.Active);
        Assert.Same(s.Central.Radio, standby);
    }

    // IR_SIMUL_LOW with the Beo4 key CD (0x92): selection via the stack with trigger IR.
    [Fact]
    public void IrSimul_SelectsCd()
    {
        var s = new Sources();
        s.Receive("FF C1 01 0A 00 47 00 20 05 02 00 01 FF 00 92");
        Assert.Equal("60012461", s.Rig.Sent[^1]);
        Assert.Equal((1, 1), (s.Central.Cd.State, s.Central.Cd.SubState));
    }

    // Sender by SystemConfiguration: 2 → 0xC0 (PC is video master), reception at 0xC0.
    [Fact]
    public void Sender_Conf2()
    {
        var s = new Sources(2);
        s.Central.Radio.Activate(3);
        s.System.FunctionKey.KeyResponse(s.Rig.PostOffice, true);
        Assert.Equal(Ml(TMasterExistQuery.Telegram(0xC1, 0xFF, 2)), s.Rig.Sent[^1]);
        s.System.TGprocess(MLsystemTests.MasterAnswer(0xC0, 0xC1));
        Assert.Equal(Ml(TMLgenericDevice.SourceSelectTelegram(0xC1, 0xC0, MlSource.ATuner1, 2)), s.Rig.Sent[^1]);
    }

    // SendNumber 105: keys 1, 0, 5 (the tens digit checks the initial number).
    [Fact]
    public void SendNumber_Digits()
    {
        var s = new Sources();
        var radio = s.Central.Radio;
        s.Select(radio);
        s.Receive("FF C1 01 14 00 00 00 44 07 05 02 6F 00 02 01 00 00");
        radio.SendNumber(105);
        // The first key press (1) is already running and waiting for the key, 0 and 5 wait at the stack.
        Assert.Equal((4, 1), (radio.State, radio.SubState));
        Assert.Equal([0, 5], s.Rig.Stack.Queue.Select(r => (int)r.P2));
        Assert.Equal(5, radio.LastDigit);
    }

    // ListenIn: LinkLog at the audio master reports CD; the device becomes the CD and selects it.
    [Fact]
    public void ListenIn_LinkLog()
    {
        var s = new Sources();
        var listenIn = s.Central.ListenIn;
        listenIn.ListenIn(1);
        Assert.Equal(Ml(TMasterExistQuery.Telegram(0xC1, 0xFF, 3)), s.Rig.Sent[^1]);
        s.System.TGprocess(MLsystemTests.MasterAnswer(0xFF, 0xC1));
        Assert.Equal(Ml(TAudioLinkLogQuery.QueryTelegram(0xC1, 0xFF, 3)), s.Rig.Sent[^1]);
        s.System.TGprocess(Convert.FromHexString("FFC10114000000080406020100" + "8D"));
        Assert.Equal(MlSource.ACd1, listenIn.Source);
        Assert.True(listenIn.Audio);
        Assert.Equal((1, 1), (listenIn.State, listenIn.SubState));
        Assert.Equal("60012461", s.Rig.Sent[^1]);
    }
}
