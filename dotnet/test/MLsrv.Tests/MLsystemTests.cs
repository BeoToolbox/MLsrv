// TTimer works with a shared list; tests that let timers elapse must not run in parallel.
[assembly: CollectionBehavior(DisableTestParallelization = true)]

namespace MLsrv.Tests;

// Telegrams and sequences of the units MLsystem and MLsrvSSK per the specification (spec-mlsystem.md).
// Without box the own node address is 0xFF; sent telegrams arrive via THWpostOffice.OnTransmit.
public class MLsystemTests
{
    private static string Hex(byte[] bytes) => Convert.ToHexString(bytes);

    internal sealed class Rig
    {
        public readonly THWpostOffice PostOffice = NewPostOffice();
        public readonly TMLserverStateStack Stack;
        public readonly TMLsystem System;
        public readonly List<string> Sent = [];
        public readonly List<string> Warnings = [];

        public Rig(int conf = 3)
        {
            Stack = new TMLserverStateStack(PostOffice);
            System = new TMLsystem(false, PostOffice, Stack, conf, false, true, 1);
            PostOffice.OnTransmit += bytes => Sent.Add(Hex(bytes));
            PostOffice.OnWarning += (_, code, text) => Warnings.Add($"{code}:{text}");
        }

        // Post office with the default values of MLsrvRegistrySettingsRead, without box.
        public static THWpostOffice NewPostOffice(byte conf = 3) => new(false, false, true, true, 500, 1, 0x29, conf);

        // ML telegram in the USB frame WR/ML.
        public static string Ml(byte[] tg) => Hex(new TBLActiveTG(UsbService.Wr, UsbObject.Ml, tg).ToBytes());

        public static void Elapse() => TTimer.ProcessTimers(Environment.TickCount64 + 600000);
    }

    // Master's reply to the query: status 0x14, payload 0x04, byte 9 = 4.
    internal static byte[] MasterAnswer(byte to, byte master) => [to, master, 0x01, 0x14, 0x00, 0x00, 0x00, 0x04, 0x03, 0x04, 0x01, 0x01, 0x00];

    [Fact]
    public void MasterQuery_Conf3() =>
        Assert.Equal("C12A010B000000040304" + "0A01" + "00" + "0D00", Hex(TMasterExistQuery.Telegram(0xC1, 0x2A, 3)));

    [Fact]
    public void MasterQuery_Conf5_SenderAmAndNn2() =>
        Assert.StartsWith("C0C1010B0000000403040102", Hex(TMasterExistQuery.Telegram(0xC0, 0x2A, 5)));

    [Theory]
    [InlineData(1, "02C0C180")]
    [InlineData(2, "01C08083")]
    [InlineData(3, "00828083")]
    [InlineData(7, "1080808307")]
    public void OptionData(int conf, string expected) => Assert.Equal(expected, Hex(TUSBMLproxy.OptionData(conf)!));

    [Fact]
    public void AllStandby_SenderByConfiguration()
    {
        Assert.Equal("802A010A000000110001C700", Hex(TStandby.Telegram(0x2A)));
        Assert.StartsWith("80C0", Hex(TStandby.Telegram(0xC0)));
    }

    [Fact]
    public void MasterExistServe_AnswerAsAm() =>
        Assert.Equal("2AC10114000000040304010101", Hex(TMasterExistServe.AnswerTelegram(0x2A, 0xC1, 4))[..26]);

    [Fact]
    public void LinkLogQuery_ObservedBytes() =>
        Assert.StartsWith("C0C1010B0000000800 01".Replace(" ", ""), Hex(TAudioLinkLogQuery.QueryTelegram(0xC0, 0x2A, 4)));

    [Fact]
    public void Clock_BcdAndYearAsInOriginal()
    {
        var tg = TAutoClock.ClockTelegram(0x80, 0xC1, new DateTime(2026, 12, 2, 15, 4, 59), 2);
        Assert.Equal(23, tg.Length);
        Assert.Equal("80C101140000004 00B0B0A0003150459000212 4202".Replace(" ", ""), Hex(tg[..21]));
    }

    [Fact]
    public void IrSimul() =>
        Assert.Equal("C12A010A00470020050280 1EFFFF00".Replace(" ", ""), Hex(TMLsystem.IRsimulTelegram(0xC1, 0x2A, 0x1E, 0x00, true))[..30]);

    [Fact]
    public void Constructor_RejectsIllegalConfiguration()
    {
        var postOffice = Rig.NewPostOffice();
        var ex = Assert.Throws<ArgumentException>(() => new TMLsystem(false, postOffice, new TMLserverStateStack(postOffice), 9, false, true, 1));
        Assert.Equal("TMLsystem.SystemConfiguration is illegal", ex.Message);
    }

    [Fact]
    public void SubObjectsByConfiguration()
    {
        var conf1 = new Rig(1).System;
        Assert.NotNull(conf1.MasterExist.Serve);
        Assert.Null(conf1.MasterExist.QueryAM);
        Assert.Null(conf1.AudioLinkLog.Query);
        Assert.NotNull(conf1.AutoClock);
        Assert.True(conf1.AcceptAddr(0xC0, false, false));

        var conf3 = new Rig(3).System;
        Assert.NotNull(conf3.MasterExist.QueryAM);
        Assert.NotNull(conf3.MasterExist.QueryVM);
        Assert.Null(conf3.MasterExist.Serve);
        Assert.Null(conf3.AutoClock);
        Assert.True(conf3.AcceptAddr(0xFF, false, false));
        Assert.False(conf3.AcceptAddr(0xC1, false, false));
        Assert.True(conf3.AcceptAddr(0x80, true, false));
    }

    // AllStandby with SystemConfiguration 3: master query to 0xC1, key, broadcast, key back, result.
    [Fact]
    public void Standby_Flow()
    {
        var rig = new Rig();
        bool? result = null;
        rig.System.Standby.OnResult += (_, ok) => result = ok;

        rig.System.Standby.AllStandby();
        Assert.Equal([Rig.Ml(TMasterExistQuery.Telegram(0xC1, 0xFF, 3))], rig.Sent);
        Assert.Equal((8, 2), (rig.System.Standby.State, rig.System.Standby.SubState));

        rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
        Assert.Equal("60012461", rig.Sent[^1]);
        Assert.Equal((8, 1), (rig.System.Standby.State, rig.System.Standby.SubState));

        rig.System.FunctionKey.KeyResponse(rig.PostOffice, true);
        Assert.Equal(Rig.Ml(TStandby.Telegram(0xFF)), rig.Sent[^2]);
        Assert.Equal("6002E40161", rig.Sent[^1]);
        Assert.True(result);
        Assert.False(rig.System.Standby.IsBusy());
        Assert.Null(rig.System.FunctionKey.LocalKeyOwner);
    }

    // No audio master: with Conf 3 the video master is asked; if it is missing too, warning 0x0E without result.
    [Fact]
    public void Standby_NoMaster()
    {
        var rig = new Rig();
        bool? result = null;
        rig.System.Standby.OnResult += (_, ok) => result = ok;

        rig.System.Standby.AllStandby();
        Rig.Elapse();
        Assert.Equal(Rig.Ml(TMasterExistQuery.Telegram(0xC0, 0xFF, 3)), rig.Sent[^1]);
        Rig.Elapse();
        Assert.Contains("14:Standby failed (Master doesn't exist)", rig.Warnings);
        Assert.Null(result);
        Assert.False(rig.System.Standby.IsBusy());
    }

    [Fact]
    public void Standby_KeyDenied()
    {
        var rig = new Rig();
        bool? result = null;
        rig.System.Standby.OnResult += (_, ok) => result = ok;
        rig.System.Standby.AllStandby();
        rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));

        Rig.Elapse(); // 7 s without reply from the box
        Assert.Contains("3:Timeout on Function Key Request", rig.Warnings);
        Assert.False(result);
        Assert.DoesNotContain("6002E40161", rig.Sent);
    }

    // The second job waits until the first ends with Next.
    [Fact]
    public void Stack_SecondOrderWaits()
    {
        var rig = new Rig();
        rig.System.Standby.AllStandby();
        rig.System.Standby.AllStandby();
        Assert.Single(rig.Stack.Queue);
        Assert.Single(rig.Sent);

        rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
        rig.System.FunctionKey.KeyResponse(rig.PostOffice, true);
        Assert.Empty(rig.Stack.Queue);
        Assert.Equal(Rig.Ml(TMasterExistQuery.Telegram(0xC1, 0xFF, 3)), rig.Sent[^1]);
    }

    // The watchdog measures how long a job waits: it expires while the first sequence waits for the key.
    [Fact]
    public void Stack_WatchdogClearsQueue()
    {
        var rig = new Rig();
        object? timeout = null;
        rig.Stack.OnTimeout += sender => timeout = sender;
        rig.Stack.Timeout = 5000;
        rig.System.Standby.AllStandby();
        rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
        rig.System.Standby.AllStandby();

        TTimer.ProcessTimers(Environment.TickCount64 + 6000);
        Assert.Contains("51:States Stack Timeout (Stack Progress is too low)", rig.Warnings);
        Assert.Empty(rig.Stack.Queue);
        Assert.Same(rig.Stack, timeout);
    }

    // Two local candidates: the second gets the key directly from the first, only then does it go back to the box.
    [Fact]
    public void FunctionKey_PassesToNextApplicant()
    {
        var rig = new Rig();
        var a = new Applicant();
        var b = new Applicant();
        var key = rig.System.FunctionKey;

        key.RequestKey(a);
        key.RequestKey(b);
        Assert.Single(rig.Sent, "60012461");
        key.KeyResponse(rig.PostOffice, true);
        Assert.Equal(1, a.Granted);
        key.ReleaseKey(a);
        Assert.Equal(1, b.Granted);
        Assert.DoesNotContain("6002E40161", rig.Sent);
        key.ReleaseKey(b);
        Assert.Equal("6002E40161", rig.Sent[^1]);
        Assert.False(key.KeyAtPC);
    }

    // Source selection via the stack: key, master query, selection, wait for LINK_CONNECT_STATUS.
    [Fact]
    public void Device_SourceSelect()
    {
        var rig = new Rig();
        var sources = new TMLcentralSources(1, rig.System);
        rig.Stack.Register(sources);
        var radio = sources.Radio;

        radio.Activate(3);
        Assert.Equal("60012461", rig.Sent[^1]);
        rig.System.FunctionKey.KeyResponse(rig.PostOffice, true);
        Assert.Equal(Rig.Ml(TMasterExistQuery.Telegram(0xC1, 0xFF, 3)), rig.Sent[^1]);
        rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
        Assert.Equal(Rig.Ml(TMLgenericDevice.SourceSelectTelegram(0xC1, 0xFF, MlSource.ATuner1, 2)), rig.Sent[^1]);

        // Without LINK_CONNECT_STATUS: warning, key back, device not running.
        Rig.Elapse();
        Assert.Contains("17:Missing LINK_CONNECT_STATUS response", rig.Warnings);
        Assert.Equal("6002E40161", rig.Sent[^1]);
        Assert.False(radio.Active);
        Assert.False(radio.IsBusy());
    }

    private sealed class Applicant : TMLServerBaseComponent
    {
        public int Granted;

        public override void KeyGranted() => Granted++;
    }
}
