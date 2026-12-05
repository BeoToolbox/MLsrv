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
}
