namespace MLsrv.Tests;

public class HWpstOfcTests
{
    [Fact]
    public void ToBytes_GetVersion()
    {
        var telegram = new TBLActiveTG(UsbService.Rd, UsbObject.Versions, []);

        Assert.Equal(new byte[] { 0x60, 0x01, 0x29, 0x61 }, telegram.ToBytes());
    }

    [Fact]
    public void ToBytes_MlStart()
    {
        var telegram = new TBLActiveTG(UsbService.Str, UsbObject.Ml, [0x12, 0xFF]);

        Assert.Equal(new byte[] { 0x60, 0x03, 0x80, 0x12, 0xFF, 0x61 }, telegram.ToBytes());
    }

    [Fact]
    public void ToBytes_Option1()
    {
        var telegram = new TBLActiveTG(UsbService.Wr, UsbObject.Option, [0x02, 0xC0, 0xC1, 0x80]);

        Assert.Equal(new byte[] { 0x60, 0x05, 0xF6, 0x02, 0xC0, 0xC1, 0x80, 0x61 }, telegram.ToBytes());
    }

    [Fact]
    public void Parse_RoundTrip()
    {
        var bytes = new byte[] { 0x60, 0x05, 0xF6, 0x10, 0xC1, 0x80, 0x83, 0x61 };

        var telegram = TBLActiveTG.Parse(bytes);

        Assert.Equal(UsbService.Wr, telegram.Service);
        Assert.Equal(UsbObject.Option, telegram.Object);
        Assert.Equal(new byte[] { 0x10, 0xC1, 0x80, 0x83 }, telegram.Data);
        Assert.Equal(bytes, telegram.ToBytes());
    }

    [Theory]
    [InlineData(new byte[] { 0x60, 0x01, 0x61 }, "Bad USB Telegram Size")]
    [InlineData(new byte[] { 0x61, 0x01, 0x29, 0x61 }, "Bad USB Telegram Header")]
    [InlineData(new byte[] { 0x60, 0x01, 0x29, 0x60 }, "Bad USB Telegram Header")]
    [InlineData(new byte[] { 0x60, 0x02, 0x29, 0x61 }, "Bad USB Telegram Data Size")]
    [InlineData(new byte[] { 0x60, 0x01, 0x69, 0x61 }, "Bad Telegram Service")]
    [InlineData(new byte[] { 0x60, 0x01, 0x37, 0x61 }, "Bad Telegram Object")]
    public void Parse_Rejects(byte[] bytes, string message)
    {
        var ex = Assert.Throws<FormatException>(() => TBLActiveTG.Parse(bytes));

        Assert.StartsWith(message, ex.Message);
    }
}
