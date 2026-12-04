namespace MLsrv.Tests;

public class MLsrvTypTests
{
    [Fact]
    public void Parse_ReadsHeaderAndPayload()
    {
        // Constructed example following the reconstructed layout, not from real hardware.
        byte[] data = [0x80, 0xC1, 0x01, 0x14, 0x00, 0x8C, 0x00, 0x87, 0x02, 0x02, 0xAA, 0xBB];

        var telegram = MasterLinkTelegram.Parse(data);

        Assert.Equal(MlNode.All, telegram.Destination);
        Assert.Equal(MlNode.Am, telegram.Source);
        Assert.Equal(MlTelegramType.Status, telegram.Type);
        Assert.Equal(MlSource.Ma, telegram.Source0);
        Assert.Equal(MlSource.ACd, telegram.Source1);
        Assert.Equal(0x0087, telegram.PayloadType);
        Assert.Equal(2, telegram.PayloadCount);
        Assert.Equal(new byte[] { 0x02, 0xAA, 0xBB }, telegram.Payload);
    }

    [Fact]
    public void Parse_RejectsShortTelegram()
    {
        Assert.Throws<FormatException>(() => MasterLinkTelegram.Parse(new byte[8]));
    }

    [Fact]
    public void Parse_RejectsUnknownFormatByte()
    {
        byte[] data = [0x80, 0xC1, 0x02, 0x14, 0x00, 0x8C, 0x00, 0x87, 0x00];

        Assert.Throws<FormatException>(() => MasterLinkTelegram.Parse(data));
    }
}
