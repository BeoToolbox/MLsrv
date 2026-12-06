// TTimer works with a shared list; tests that let timers elapse must not run in parallel.
[assembly: CollectionBehavior(DisableTestParallelization = true)]

namespace MLsrv.Tests;

// Telegrams and sequences of the units MLsystem and MLsrvSSK per the specification (spec-mlsystem.md).
// The box is simulated with SimulateReceive as the real box answers (capture 2026-12-05); the node address stays 0xFF.
// Without opened device WritePipe writes "TX FAIL(2): … [Raw XX …]"; the tests read the sent frames from there (OnDebug).
// The queue of the state stack is an internal field in the original (+0x2c); the tests read it via reflection.
internal static class StateStackQueue
{
    public static List<TStateRecord> Queue(this TMLserverStateStack stack) =>
        (List<TStateRecord>)typeof(TMLserverStateStack)
            .GetField("queue", System.Reflection.BindingFlags.NonPublic | System.Reflection.BindingFlags.Instance)!
            .GetValue(stack)!;
}

public class MLsystemTests
{
    private static string Hex(byte[] bytes) => Convert.ToHexString(bytes);

    // Simulated box at a post office.
    internal static class Box
    {
        // Rds/MlStatus at the start, Rds/Versions (firmware 0x0130), Inf/HeadPhoneSwitch (not plugged), Inf/MlStatus
        // "TxBufFree" after every WR/ML.
        private static readonly byte[] StartStatus = [0x60, 0x04, 0x41, 0x01, 0x01, 0xFF, 0x61];
        private static readonly byte[] Versions = [0x60, 0x05, 0x49, 0x01, 0x30, 0x01, 0x03, 0x61];
        private static readonly byte[] HeadPhoneSwitch = [0x60, 0x02, 0x06, 0x00, 0x61];
        private static readonly byte[] TxBufFree = [0x60, 0x04, 0x01, 0x01, 0x01, 0xFF, 0x61];

        // Collect the frames that WritePipe reports ("TX FAIL(2): … [Raw XX XX …]").
        public static void Capture(THWpostOffice postOffice, List<string> sent) => postOffice.OnDebug += (_, line) =>
        {
            var i = line.IndexOf("TX FAIL(2): ", StringComparison.Ordinal);
            if (i < 0)
                return;
            var raw = line.IndexOf("[Raw ", i, StringComparison.Ordinal) + 5;
            sent.Add(line[raw..line.IndexOf(']', raw)].Replace(" ", ""));
        };

        // Initialisation as with the box: ML START after the start delay, MlStatus, Versions → READY, then the answer to
        // RD/HeadPhoneSwitch.
        public static void Initialise(THWpostOffice postOffice)
        {
            postOffice.USBproxy.SetInitialised(true);
            TTimer.ProcessTimers(Environment.TickCount64 + 1000);
            postOffice.USBproxy.SimulateReceive(StartStatus);
            postOffice.USBproxy.SimulateReceive(Versions);
            postOffice.USBproxy.SimulateReceive(HeadPhoneSwitch);
        }

        // The box acknowledges every WR/ML with TxBufFree until nothing waits any more.
        public static void Flush(THWpostOffice postOffice, List<string> sent)
        {
            int count;
            do
            {
                count = sent.Count;
                postOffice.USBproxy.SimulateReceive(TxBufFree);
            } while (sent.Count != count);
        }
    }

    internal sealed class Rig
    {
        // The rig created last; Elapse lets its box answer first.
        private static Rig? current;

        public readonly THWpostOffice PostOffice = NewPostOffice();
        public readonly TMLserverStateStack Stack;
        public readonly TMLsystem System;
        private readonly List<string> sent = [];
        public readonly List<string> Warnings = [];

        public Rig(int conf = 3)
        {
            Stack = new TMLserverStateStack(PostOffice);
            System = new TMLsystem(false, PostOffice, Stack, conf, false, true, new TMLserverSettings());
            Box.Capture(PostOffice, sent);
            PostOffice.OnWarning += (_, code, text) => Warnings.Add($"{code}:{text}");
            Box.Initialise(PostOffice);
            sent.Clear();
            Warnings.Clear();
            current = this;
        }

        // Sent USB frames as hex; the box has answered all of them.
        public List<string> Sent
        {
            get
            {
                BoxAnswers();
                return sent;
            }
        }

        // The box acknowledges the sent WR/ML (as before the next telegram from the Master Link arrives).
        public void BoxAnswers() => Box.Flush(PostOffice, sent);

        // Post office with the default values of MLsrvRegistrySettingsRead, debug on.
        public static THWpostOffice NewPostOffice(byte conf = 3) => new(true, false, true, true, 500, 1, 0x29, conf);

        // ML telegram in the USB frame WR/ML (60, length, service|object, data, 61).
        public static string Ml(byte[] tg) => Hex([0x60, (byte)(tg.Length + 1), (byte)UsbService.Wr | (byte)UsbObject.Ml, .. tg, 0x61]);

        // ML telegram of a sent USB frame.
        public static string Unframe(string frame) => frame[6..^2];

        // ML telegram as hex in the USB frame WR/ML.
        public static string Ml(string hex) => Ml(Convert.FromHexString(hex));

        public static void Elapse(int ms = 600000)
        {
            _ = current?.Sent;
            TTimer.ProcessTimers(Environment.TickCount64 + ms);
        }
    }

    // Master's reply to the query: status 0x14, payload 0x04, byte 9 = 4.
    internal static byte[] MasterAnswer(byte to, byte master) => [to, master, 0x01, 0x14, 0x00, 0x00, 0x00, 0x04, 0x03, 0x04, 0x01, 0x01, 0x00];

    [Fact]
    public void MasterQuery_Conf3()
    {
        var rig = new Rig(3);
        rig.System.MasterExist.QueryAM!.Query(new Applicant());
        Assert.Equal("C1FF010B000000040304" + "0A01" + "00" + "E200", Rig.Unframe(rig.Sent[^1]));
    }

    [Fact]
    public void MasterQuery_Conf5_SenderAmAndNn2()
    {
        var rig = new Rig(5);
        rig.System.MasterExist.QueryVM!.Query(new Applicant());
        Assert.StartsWith("C0C1010B0000000403040102", Rig.Unframe(rig.Sent[^1]));
    }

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
    public void MasterExistServe_AnswerAsAm()
    {
        var rig = new Rig(4);
        rig.System.TGprocess([0xC1, 0x2A, 0x01, 0x0B, 0x00, 0x00, 0x00, 0x04, 0x03, 0x04, 0x0A, 0x01, 0x00]);
        Assert.Equal("2AC10114000000040304010101", Rig.Unframe(rig.Sent[^1])[..26]);
    }

    [Fact]
    public void LinkLogQuery_ObservedBytes() =>
        Assert.StartsWith("C0C1010B0000000800 01".Replace(" ", ""), Hex(TAudioLinkLogQuery.QueryTelegram(0xC0, 0x2A, 4)));

    // Clock request from 0x80 to the AM (SystemConfiguration 1): answer with the local time as BCD, year as BCD(year div 10)
    // truncated to one byte (2026 → 0x42), priority 2.
    [Fact]
    public void Clock_BcdAndYearAsInOriginal()
    {
        var rig = new Rig(1);
        var now = DateTime.Now;
        rig.System.TGprocess([0xC1, 0x80, 0x01, 0x0B, 0x00, 0x00, 0x00, 0x40, 0x00, 0x10]);
        var tg = Convert.FromHexString(Rig.Unframe(rig.Sent[^1]));
        static byte Bcd(int value) => (byte)((value / 10 << 4) + value % 10);
        Assert.Equal(23, tg.Length);
        Assert.Equal("80C10114000000400B0B0A0003", Hex(tg[..13]));
        Assert.Equal([0x00, Bcd(now.Day), Bcd(now.Month), Bcd(now.Year / 10), 0x02], tg[16..21]);
        Assert.Equal((byte)tg[..21].Sum(b => b), tg[21]);
    }

    [Fact]
    public void IrSimul()
    {
        var rig = new Rig();
        rig.System.SendIRsimul(0xC1, 0x2A, 0x1E, 0x00, true);
        Assert.Equal("C12A010A00470020050280 1EFFFF00".Replace(" ", ""), Rig.Unframe(rig.Sent[^1])[..30]);
    }

    [Fact]
    public void Constructor_RejectsIllegalConfiguration()
    {
        var postOffice = Rig.NewPostOffice();
        var ex = Assert.Throws<ArgumentException>(() => new TMLsystem(false, postOffice, new TMLserverStateStack(postOffice), 9, false, true, new TMLserverSettings()));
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
        Assert.Equal([Rig.Ml("C1FF010B0000000403040A0100E200")], rig.Sent);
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
        Assert.Equal(Rig.Ml("C0FF010B0000000403040A0100E100"), rig.Sent[^1]);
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
        Assert.Single(rig.Stack.Queue());
        Assert.Single(rig.Sent);

        rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
        rig.System.FunctionKey.KeyResponse(rig.PostOffice, true);
        Assert.Empty(rig.Stack.Queue());
        Assert.Equal(Rig.Ml("C1FF010B0000000403040A0100E200"), rig.Sent[^1]);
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

        Rig.Elapse(6000);
        Assert.Contains("51:States Stack Timeout (Stack Progress is too low)", rig.Warnings);
        Assert.Empty(rig.Stack.Queue());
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
        Assert.Equal(Rig.Ml("C1FF010B0000000403040A0100E200"), rig.Sent[^1]);
        rig.System.TGprocess(MasterAnswer(0xFF, 0xC1));
        Assert.Equal(Rig.Ml("C1FF010B000000450701026F00020100008D00"), rig.Sent[^1]);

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
