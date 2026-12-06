namespace MLsrv.Tests;

// USB frames as the post office sends them (without opened device: "TX FAIL(2): … [Raw …]" in the debug output).
public class HWpstOfcTests
{
    private static string Transmitted(UsbService service, UsbObject obj, params byte[] data)
    {
        var postOffice = MLsystemTests.Rig.NewPostOffice();
        List<string> sent = [];
        MLsystemTests.Box.Capture(postOffice, sent);
        postOffice.Transmit(service, obj, data);
        return Assert.Single(sent);
    }

    [Fact]
    public void Transmit_GetVersion() =>
        Assert.Equal("60012961", Transmitted(UsbService.Rd, UsbObject.Versions));

    [Fact]
    public void Transmit_MlStart() =>
        Assert.Equal("60038012FF61", Transmitted(UsbService.Str, UsbObject.Ml, 0x12, 0xFF));

    [Fact]
    public void Transmit_Option1() =>
        Assert.Equal("6005F602C0C18061", Transmitted(UsbService.Wr, UsbObject.Option, 0x02, 0xC0, 0xC1, 0x80));

    // Flashing (TBLactiveFlash, TUSBMLproxy 0x41ce2bc): the box answers every STR/WR Flash with INF/Flash, byte 0 = 0 OK.
    private static readonly byte[] FlashOk = [0x60, 0x02, 0x10, 0x00, 0x61];

    private sealed class FlashRig : IDisposable
    {
        public readonly THWpostOffice PostOffice = MLsystemTests.Rig.NewPostOffice();
        public readonly List<string> Sent = [];
        public readonly List<string> Warnings = [];
        public readonly List<string> Messages = [];
        public readonly List<byte> Errors = [];
        public readonly string File = Path.GetTempFileName();

        public FlashRig(params string[] lines)
        {
            System.IO.File.WriteAllLines(File, lines);
            MLsystemTests.Box.Capture(PostOffice, Sent);
            MLsystemTests.Box.Initialise(PostOffice);
            PostOffice.OnWarning += (_, code, text) => Warnings.Add($"{code:X2}:{text}");
            Flash.OnMessage += (_, text) => Messages.Add(text);
            Flash.OnError += (_, code) => Errors.Add(code);
            Sent.Clear();
        }

        public TBLactiveFlash Flash => PostOffice.USBproxy.Flash;

        public void Dispose()
        {
            PostOffice.Destroy();
            try
            {
                System.IO.File.Delete(File);
            }
            catch (IOException)
            {
                // FlashCancel leaves the file open, as in the original.
            }
        }
    }

    [Fact]
    public void Flash_SingleBytes_Activate()
    {
        using var rig = new FlashRig("V0102 test", ":02010000ABCD85", ":00000001FF");
        var count = -1;
        rig.Flash.OnFlashEnd = (_, n) =>
        {
            count = n;
            return false; // activate
        };
        var stopAck = 0;
        rig.PostOffice.USBproxy.OnFlashStopAck += _ => stopAck++;

        rig.Flash.FlashHex(rig.File, 0, false);
        Assert.Equal(["60019061"], rig.Sent); // STR/Flash
        rig.PostOffice.USBproxy.SimulateReceive(FlashOk);
        rig.PostOffice.USBproxy.SimulateReceive(FlashOk);
        Assert.Equal(["60019061", "6004F00100AB61", "6004F00101CD61"], rig.Sent);
        rig.PostOffice.USBproxy.SimulateReceive(FlashOk);
        Assert.Equal(2, count);
        Assert.Equal("6001B061", rig.Sent[^1]); // STP/Flash activates the new program
        Assert.Contains("Activating new program in USB device", rig.Messages);
        rig.PostOffice.USBproxy.SimulateReceive(FlashOk);
        Assert.Equal(1, stopAck);
        Assert.Empty(rig.Errors);
    }

    [Fact]
    public void Flash_Extended_BlocksAndBaseAddress_CancelWithoutHandler()
    {
        using var rig = new FlashRig(":0302000011223395", ":0103000044B8", ":00000001FF");

        rig.Flash.FlashHex(rig.File, 0x1000, true);
        rig.PostOffice.USBproxy.SimulateReceive(FlashOk);
        rig.PostOffice.USBproxy.SimulateReceive(FlashOk);
        rig.PostOffice.USBproxy.SimulateReceive(FlashOk);
        // Contiguous bytes in one FlashExtended block; the byte at the gap starts the next block.
        Assert.Equal(["60019061", "6006F4120011223361", "6004F413004461"], rig.Sent);
        Assert.Equal("Flash has been cancelled", rig.Messages[^1]);
        Assert.Empty(rig.Errors);
    }

    [Fact]
    public void Flash_ChecksumError()
    {
        using var rig = new FlashRig(":02010000ABCD86");

        rig.Flash.FlashHex(rig.File, 0, false);
        rig.PostOffice.USBproxy.SimulateReceive(FlashOk);
        Assert.Equal(["60019061"], rig.Sent);
        Assert.Equal([(byte)7], rig.Errors);
        Assert.Contains("25:Checksum Error in HEX file: \":02010000ABCD86\"", rig.Warnings);
    }

    [Fact]
    public void Flash_SyntaxError()
    {
        using var rig = new FlashRig(":0201000XABCD85");

        rig.Flash.FlashHex(rig.File, 0, false);
        rig.PostOffice.USBproxy.SimulateReceive(FlashOk);
        Assert.Equal([(byte)6], rig.Errors);
    }

    [Fact]
    public void Flash_ByteError_FromBox()
    {
        using var rig = new FlashRig(":02010000ABCD85");

        rig.Flash.FlashHex(rig.File, 0, false);
        rig.PostOffice.USBproxy.SimulateReceive([0x60, 0x02, 0x10, 0x01, 0x61]);
        Assert.Equal([(byte)1], rig.Errors);
    }

    [Fact]
    public void Flash_Timeout()
    {
        using var rig = new FlashRig(":02010000ABCD85");

        rig.Flash.FlashHex(rig.File, 0, false);
        TTimer.ProcessTimers(Environment.TickCount64 + 11001);
        Assert.Contains("25:Flash byte Write response TIMEOUT", rig.Warnings);
        Assert.Equal([(byte)3], rig.Errors);
    }

    [Fact]
    public void Flash_Cancel()
    {
        using var rig = new FlashRig(":02010000ABCD85");

        rig.Flash.FlashHex(rig.File, 0, false);
        rig.Flash.FlashCancel();
        Assert.Equal("Flash has been cancelled", rig.Messages[^1]);
        rig.Flash.FlashHex(rig.File, 0, false); // not active any more: starts again
        Assert.Equal(["60019061", "60019061"], rig.Sent);
    }

    [Fact]
    public void Flash_MissingFile()
    {
        using var rig = new FlashRig();

        rig.Flash.FlashHex(rig.File + ".none", 0, false);
        Assert.Empty(rig.Sent);
        Assert.Contains("25:FlashHex: Hex file does not exist", rig.Warnings);
    }
}
