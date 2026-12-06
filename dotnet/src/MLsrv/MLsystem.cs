using System.Diagnostics;

namespace MLsrv;

// Original: unit MLsystem. All methods run in the box thread of the host (TMLserverControl in MLsrvControl); none of them waits. Sequences
// run via the state stack (TMLserverStateStack), responses arrive via TGprocess, wait times via TTimer.
// As in the original, telegrams are handed to the box with checksum and trailing 00 (each sender computes them).
// Received telegrams (tg) count from the destination byte, without checksum. Length checks when reading are
// rebuild-specific: the original reads without checking (even beyond the end); the result there is then random.

/// <summary>
/// Original: unit MLsystem, class TMLsystem (method table 0x41d1194, parent class TComponent) – the PC as a node
/// on the Master Link: services master query, LinkLog, bus key, Standby, clock and the dependencies on
/// SystemConfiguration (sender, receive addresses, sub-objects, option of the box).
/// </summary>
public sealed class TMLsystem
{
    /// <summary>+0x30, 0x41d1c9c (Owner dropped; the Admin owns the object).</summary>
    /// <param name="standbyDebug">Debug output of <see cref="TStandby"/>.</param>
    /// <param name="systemConfiguration">Registry "SystemConfiguration", 1–8.</param>
    /// <param name="disablePCNavigator">Registry "DisablePCNavigator" (field +0x27).</param>
    /// <param name="fKeyBox">Bus key via the USB object Key of the box (otherwise ML lock manager); without USB always off.</param>
    /// <param name="registry">Rebuild-specific: the Registry values; TMasterExist (0x41d20dc) and TMLgenericDevice
    /// (0x41d6e28) read "InternetSwitch" from it (0x41c7db4) as the original reads the Registry.</param>
    public TMLsystem(bool standbyDebug, THWpostOffice postOffice, TMLserverStateStack stateStack, int systemConfiguration,
        bool disablePCNavigator, bool fKeyBox, TMLserverSettings registry)
    {
        this.registry = registry;
        PostOffice = postOffice ?? throw new ArgumentException("TMLsystem.PostOffice has not been assigned");
        StateStack = stateStack ?? throw new ArgumentException("TMLsystem.StateStack has not been assigned");
        if (systemConfiguration is < 1 or > 8)
            throw new ArgumentException("TMLsystem.SystemConfiguration is illegal");
        SystemConfiguration = (byte)systemConfiguration;
        DisablePCNavigator = disablePCNavigator;
        if (!postOffice.UseUSB)
            fKeyBox = false;
        MasterExist = new TMasterExist(this);
        AudioLinkLog = new TAudioLinkLog(this);
        FunctionKey = new TFunctionKey(this, fKeyBox);
        Standby = new TStandby(standbyDebug, this);
        if (SystemConfiguration is 1 or 4 or 5 or 6 or 8)
            AutoClock = new TAutoClock(this);
    }

    /// <summary>
    /// Destructor 0x41d1e74: free FunctionKey (+0x40), AudioLinkLog (+0x3c), MasterExist (+0x38) and AutoClock (+0x48); the
    /// inherited TComponent.Destroy then frees the owned Standby (+0x44, created with Owner = self at 0x41d1d7f).
    /// </summary>
    public void Destroy()
    {
        FunctionKey.Destroy();
        AudioLinkLog.Destroy();
        MasterExist.Destroy();
        AutoClock?.Destroy();
        Standby.Destroy();
    }

    /// <summary>Field +0x24: Registry "SystemConfiguration" (1 PC is AM and VM, 2 PC is VM, 3/7 ordinary node, 4/5/6/8 PC is AM).</summary>
    public byte SystemConfiguration { get; }

    /// <summary>Field +0x25, set by the Admin (Registry "LocalTVavailable").</summary>
    public bool LocalTVavailable { get; set; }

    /// <summary>Field +0x26, set by the Admin (Registry "ForceType2connections").</summary>
    public bool ForceType2connections { get; set; }

    /// <summary>Field +0x27.</summary>
    public bool DisablePCNavigator { get; }

    // Rebuild-specific: Registry values for TMasterExist and TMLgenericDevice.
    internal readonly TMLserverSettings registry;

    /// <summary>Event +0x28 (sender), fired by <see cref="CrashDump"/>; Admin: 0x4211e48.</summary>
    public event Action<object>? OnCrashDump;

    /// <summary>Field +0x30 (name confirmed in the original: "TMLsystem.PostOffice").</summary>
    public THWpostOffice PostOffice { get; }

    /// <summary>Field +0x34.</summary>
    public TMLserverStateStack StateStack { get; }

    /// <summary>Field +0x38.</summary>
    public TMasterExist MasterExist { get; }

    /// <summary>Field +0x3c.</summary>
    public TAudioLinkLog AudioLinkLog { get; }

    /// <summary>Field +0x40.</summary>
    public TFunctionKey FunctionKey { get; }

    /// <summary>Field +0x44.</summary>
    public TStandby Standby { get; }

    /// <summary>Field +0x48, only for SystemConfiguration 1, 4, 5, 6, 8.</summary>
    public TAutoClock? AutoClock { get; }

    /// <summary>
    /// Own node address (0x41d1eec, name not confirmed in the original): PostOffice.GetNodeAddress (0x41cce04), with USB
    /// the one last reported by the box (USB proxy +0x50, 0xFF unknown), otherwise LastLegalAdr (PostOffice +0x22).
    /// </summary>
    public byte Node => PostOffice.GetNodeAddress();

    /// <summary>+0x34, 0x41d1ef8: telegram in fixed order to key, LinkLog, master query, clock.</summary>
    public void TGprocess(byte[] tg)
    {
        FunctionKey.TGprocess(tg);
        AudioLinkLog.TGprocess(tg);
        MasterExist.TGprocess(tg);
        AutoClock?.TGprocess(tg);
    }

    /// <summary>+0x38, 0x41d1f6c (name not confirmed in the original): IR code (4 bytes) to Standby.</summary>
    public void IRprocess(byte[] ir) => Standby.IRprocess(ir);

    /// <summary>
    /// +0x3c, 0x41d1f84 (name not confirmed in the original): is a telegram to <paramref name="adr"/> meant for this PC?
    /// ALL (0x80) and ALL_SOURCE_USERS (0x83) only if allowed; otherwise according to SystemConfiguration.
    /// </summary>
    public bool AcceptAddr(byte adr, bool allowAll, bool allowAllSourceUsers)
    {
        if (allowAll && adr == (byte)MlNode.All)
            return true;
        if (allowAllSourceUsers && adr == (byte)MlNode.AllSourceUsers)
            return true;
        return SystemConfiguration switch
        {
            1 => adr is (byte)MlNode.Vm or (byte)MlNode.Am,
            2 => adr == (byte)MlNode.Vm,
            3 or 7 => adr == Node,
            4 or 5 or 6 or 8 => adr == (byte)MlNode.Am,
            _ => false,
        };
    }

    /// <summary>
    /// +0x40, 0x41d2040 (name not confirmed in the original): IR_SIMUL_LOW (payload 0x20) from V_PC1 (0x47) to
    /// <paramref name="destination"/>; bit 7 in byte 11 with <paramref name="flag"/>.
    /// </summary>
    public void SendIRsimul(byte destination, byte source, byte code, byte x, bool flag)
    {
        byte[] t = [destination, source, 0x01, (byte)MlTelegramType.CommandA, 0x00, (byte)MlSource.VPc1, 0x00, (byte)MlPayload.IrSimulLow, 0x05, 0x02, (byte)(flag ? 0x80 : 0x00), code, 0xFF, 0xFF, x];
        SendMl([.. t, (byte)t.Sum(b => b), 0x00]);
    }

    /// <summary>+0x44, 0x41d2020 (name from "WARNING: "): to PostOffice.Warning.</summary>
    public void Warning(object sender, int code, string text) => PostOffice.Warning(sender, code, text);

    /// <summary>+0x48, 0x41d20c8 (name from "Calling CrashDump").</summary>
    public void CrashDump() => OnCrashDump?.Invoke(this);

    /// <summary>
    /// 0x41d1ed0 (name not confirmed in the original): SystemConfiguration 1 or 6 and no OptionsProgramming. Callers
    /// in the IPC units, e.g. whether "ShutDown" goes to "Video".
    /// </summary>
    public bool IsConf1or6WithoutOptionsProgramming() =>
        SystemConfiguration is 1 or 6 && PostOffice.OptionsProgramming == 0;

    /// <summary>
    /// 0x41c95cc (unit not determined, name not confirmed in the original): the original shows "A FATAL ERROR OCCURED …" with
    /// class name and text and on "Yes" terminates the program. Not possible without a UI: the text goes to the
    /// debug output and execution continues as with "No".
    /// </summary>
    internal static void FatalError(object obj, string text) =>
        Trace.WriteLine($"A FATAL ERROR OCCURED in {obj.GetType().Name}: {text}");

    // ---- Sending via the post office (THWpostOffice +0x18 Transmit) ----

    internal void Box(UsbObject obj, params byte[] data) => Send(new TBLActiveTG(UsbService.Wr, obj, data));

    /// <summary>Send ML telegram: PostOffice.Transmit(WR, ML) (THWpostOffice +0x18). Name not confirmed in the original.</summary>
    internal void SendMl(byte[] telegram) => Send(new TBLActiveTG(UsbService.Wr, UsbObject.Ml, telegram));

    internal void Send(TBLActiveTG telegram) => PostOffice.Transmit(telegram.Service, telegram.Object, telegram.Data);
}

/// <summary>
/// Original: unit MLsystem, class TMasterExist (method table 0x41d125c) – holds the master queries and the
/// answering parts; which exist depends on SystemConfiguration. Plus PRODUCT_INFO (screen on the PC).
/// </summary>
public sealed class TMasterExist
{
    private readonly TMLsystem system;      // +0x24
    private readonly TTimer timer;          // +0x28

    /// <summary>+0x30, 0x41d20dc.</summary>
    internal TMasterExist(TMLsystem system)
    {
        this.system = system;
        UserMasterExistQuery = new TUserMasterExistQuery(system);
        switch (system.SystemConfiguration)
        {
            case 1:
                Serve = new TMasterExistServe(system);
                break;
            case 2:
                QueryAM = new TMasterExistQuery(system, (byte)MlNode.Am);
                Serve = new TMasterExistServe(system);
                if (system.registry.RegReadInt(TMLserverSettings.BeoLinkPC, "InternetSwitch", 1) == 1)
                    SL = new TMasterExistSL(system);
                break;
            case 3:
            case 7:
                QueryAM = new TMasterExistQuery(system, (byte)MlNode.Am);
                QueryVM = new TMasterExistQuery(system, (byte)MlNode.Vm);
                if (system.registry.RegReadInt(TMLserverSettings.BeoLinkPC, "InternetSwitch", 1) == 1)
                    SL = new TMasterExistSL(system);
                break;
            case 4:
            case 5:
            case 6:
            case 8:
                QueryVM = new TMasterExistQuery(system, (byte)MlNode.Vm);
                Serve = new TMasterExistServe(system);
                if (system.registry.RegReadInt(TMLserverSettings.BeoLinkPC, "InternetSwitch", 1) == 1 && !system.DisablePCNavigator)
                    SL = new TMasterExistSL(system);
                break;
        }
        timer = new TTimer { Interval = 2000, Enabled = false, OnTimer = OnTimer };
    }

    /// <summary>
    /// Destructor 0x41d2364: free UserMasterExistQuery (+0x40), QueryAM (+0x38), QueryVM (+0x3c), Serve (+0x44) and the
    /// timer (+0x28); the inherited TComponent.Destroy then frees the owned SL (+0x48, Owner = self at 0x41d21bd).
    /// </summary>
    public void Destroy()
    {
        UserMasterExistQuery.Destroy();
        QueryAM?.Destroy();
        QueryVM?.Destroy();
        Serve?.Destroy();
        timer.Enabled = false;
        SL?.Destroy();
    }

    /// <summary>Query to the audio master 0xC1 (field +0x38).</summary>
    public TMasterExistQuery? QueryAM { get; }

    /// <summary>Query to the video master 0xC0 (field +0x3c).</summary>
    public TMasterExistQuery? QueryVM { get; }

    /// <summary>Field +0x40, always.</summary>
    public TUserMasterExistQuery UserMasterExistQuery { get; }

    /// <summary>Field +0x44.</summary>
    public TMasterExistServe? Serve { get; }

    /// <summary>Field +0x48.</summary>
    public TMasterExistSL? SL { get; }

    /// <summary>Screen on the PC: 1 = present, 0xFF = no response (event +0x30, sender, value; TSystem: 0x420afd0).</summary>
    public event Action<object, byte>? OnPCscreenExist;

    /// <summary>Wait time of the PRODUCT_INFO query (field +0x28).</summary>
    internal TTimer ProductInfoTimer => timer;

    internal void DoPCscreenExist(object sender, byte value) => OnPCscreenExist?.Invoke(sender, value);

    /// <summary>+0x34, 0x41d23cc.</summary>
    public void TGprocess(byte[] tg)
    {
        Trace.WriteLine("TMasterExist.TGprocess");
        QueryAM?.TGprocess(tg);
        QueryVM?.TGprocess(tg);
        UserMasterExistQuery.TGprocess(tg);
        Serve?.TGprocess(tg);
        SL?.TGprocess(tg);
    }

    /// <summary>0x41d247c (name from the debug text "PRODUCT_INFO_COMMAND"): request to the video master, timer on.</summary>
    public void SendProductInfo()
    {
        Trace.WriteLine("Her sendes PRODUCT_INFO_COMMAND-telegram");
        byte[] t = [(byte)MlNode.Vm, system.Node, 0x01, (byte)MlTelegramType.CommandB, 0x00, 0x00, 0x00, (byte)MlPayload.MasterPresent, 0x01, 0x17, 0x01];
        system.SendMl([.. t, (byte)t.Sum(b => b), 0x00]);
        timer.Enabled = true;
    }

    // 0x41d2528.
    private void OnTimer()
    {
        timer.Enabled = false;
        OnPCscreenExist?.Invoke(this, 0xFF);
        Trace.WriteLine("OnPcScreenExist - TIMEOUT");
    }
}

/// <summary>
/// Original: unit MLsystem, class TUserMasterExistQuery (method table 0x41d1360, parent TMLServerBaseComponent) –
/// master query for IPC requesters (TSystem) with their own query objects (always 1000 ms).
/// </summary>
public sealed class TUserMasterExistQuery : TMLServerBaseComponent
{
    private readonly TMasterExistQuery queryAM;   // +0x34
    private readonly TMasterExistQuery queryVM;   // +0x38
    private readonly List<(object? Requester, byte Address)> records = []; // +0x3c

    /// <summary>+0x58, 0x41d517c.</summary>
    internal TUserMasterExistQuery(TMLsystem system)
    {
        queryAM = new TMasterExistQuery(system, (byte)MlNode.Am);
        queryVM = new TMasterExistQuery(system, (byte)MlNode.Vm);
    }

    /// <summary>
    /// Destructor 0x41d5204: free queryAM (+0x34) and queryVM (+0x38), dispose the records of list +0x3c and free it.
    /// </summary>
    public void Destroy()
    {
        queryAM.Destroy();
        queryVM.Destroy();
        records.Clear();
    }

    /// <summary>Result (event +0x40: sender, address, exists, requester); TSystem: 0x4208e94.</summary>
    public event Action<object, byte, bool, object?>? OnResult;

    /// <summary>+0x3c, 0x41d5348.</summary>
    public override void AMexist(bool exists) => Result((byte)MlNode.Am, exists);

    /// <summary>+0x40, 0x41d5354.</summary>
    public override void VMexist(bool exists) => Result((byte)MlNode.Vm, exists);

    /// <summary>+0x54, 0x41d52d0: report the result to every requester of this address and remove it.</summary>
    public void Result(byte address, bool exists)
    {
        for (var i = 0; i < records.Count;)
        {
            var record = records[i];
            if (record.Address != address)
            {
                i++;
                continue;
            }
            OnResult?.Invoke(this, address, exists, record.Requester);
            records.RemoveAt(i);
        }
    }

    /// <summary>+0x5c, 0x41d5280.</summary>
    public void TGprocess(byte[] tg)
    {
        queryAM.TGprocess(tg);
        queryVM.TGprocess(tg);
    }

    /// <summary>+0x60, 0x41d5360: register requester and ask 0xC1 or otherwise 0xC0.</summary>
    public void Query(byte address, object? requester)
    {
        records.Add((requester, address));
        if (address == (byte)MlNode.Am)
            queryAM.Query(this);
        else
            queryVM.Query(this);
    }
}

/// <summary>
/// Original: unit MLsystem, class TMasterExistQuery (method table 0x41d1458) – asks whether the audio master
/// (0xC1) or video master (0xC0) exists. Response or timeout goes to all waiting requesters
/// (AMexist/VMexist).
/// </summary>
public sealed class TMasterExistQuery
{
    private readonly TMLsystem system;                              // +0x24
    private readonly TTimer timer;                                  // +0x28
    private readonly List<TMLServerBaseComponent> requesters = [];  // +0x2c

    /// <summary>+0x30, 0x41d2574.</summary>
    internal TMasterExistQuery(TMLsystem system, byte destination)
    {
        this.system = system;
        Destination = destination;
        timer = new TTimer { Interval = 1000, Enabled = false, OnTimer = OnTimer };
    }

    /// <summary>
    /// Destructor 0x41d2608: free the timer (+0x28) and the requester list (+0x2c).
    /// </summary>
    public void Destroy()
    {
        timer.Enabled = false;
        requesters.Clear();
    }

    /// <summary>Queried master (field +0x30).</summary>
    public byte Destination { get; }

    /// <summary>Wait time in ms (0x41d28d0 / 0x41d28d8; Registry "TimeoutResponseMEQ").</summary>
    public int Timeout
    {
        get => timer.Interval;
        set => timer.Interval = value;
    }

    /// <summary>+0x34, 0x41d27cc: response (status 0x14, payload 0x04, byte 9 = 4) of the queried master.</summary>
    public void TGprocess(byte[] tg)
    {
        if (tg.Length < 10)
            return;
        if (!(system.AcceptAddr(tg[0], false, false) || tg[0] == system.Node))
            return;
        if (tg[1] != Destination || tg[3] != (byte)MlTelegramType.Status || tg[6] != 0 || tg[7] != (byte)MlPayload.MasterPresent || tg[9] != 0x04)
            return;
        timer.Enabled = false;
        AnswerAll(true);
    }

    /// <summary>+0x38, 0x41d279c: register requester (even twice) and send the query again.</summary>
    public void Query(TMLServerBaseComponent requester)
    {
        timer.Enabled = false;
        requesters.Add(requester);
        SendQuery();
        timer.Enabled = true;
    }

    // 0x41d2648 (name not confirmed in the original): query; sender for SystemConfiguration 1, 3, 7 the own node, for 2
    // 0xC0, otherwise 0xC1; bytes 10 and 11 according to SystemConfiguration.
    private void SendQuery()
    {
        var systemConfiguration = system.SystemConfiguration;
        var sender = systemConfiguration switch
        {
            2 => (byte)MlNode.Vm,
            4 or 5 or 6 or 8 => (byte)MlNode.Am,
            _ => system.Node,
        };
        byte tt = systemConfiguration switch
        {
            1 => 0x03,
            2 => 0x02,
            4 or 5 or 6 => 0x01,
            _ => 0x0A,
        };
        byte nn = (byte)(systemConfiguration == 5 ? 0x02 : 0x01);
        byte[] t = [Destination, sender, 0x01, (byte)MlTelegramType.CommandB, 0x00, 0x00, 0x00, (byte)MlPayload.MasterPresent, 0x03, 0x04, tt, nn, 0x00];
        system.SendMl([.. t, (byte)t.Sum(b => b), 0x00]);
    }

    // 0x41d2880.
    private void OnTimer()
    {
        timer.Enabled = false;
        AnswerAll(false);
    }

    // As in the original: report to the front one, then remove it, until the list is empty.
    private void AnswerAll(bool exists)
    {
        while (requesters.Count > 0)
        {
            if (Destination == (byte)MlNode.Vm)
                requesters[0].VMexist(exists);
            else
                requesters[0].AMexist(exists);
            requesters.RemoveAt(0);
        }
    }
}

/// <summary>
/// Original: unit MLsystem, class TMasterExistServe (method table 0x41d1520) – answers master queries
/// when the PC itself is master (SystemConfiguration 1, 2, 4, 5, 6, 8).
/// </summary>
public sealed class TMasterExistServe
{
    private readonly TMLsystem system; // +0x24

    /// <summary>0x41d28e4.</summary>
    internal TMasterExistServe(TMLsystem system) => this.system = system;

    /// <summary>Destructor 0x41d296c: only the inherited TComponent.Destroy.</summary>
    public void Destroy()
    {
    }

    /// <summary>+0x34, 0x41d2b34.</summary>
    public void TGprocess(byte[] tg)
    {
        if (tg.Length < 10)
            return;
        if (tg[0] is not ((byte)MlNode.Vm or (byte)MlNode.Am) || tg[3] != (byte)MlTelegramType.CommandB || tg[6] != 0 || tg[7] != (byte)MlPayload.MasterPresent || tg[8] < 3 || tg[9] != 0x04)
            return;
        switch (system.SystemConfiguration)
        {
            case 1:
                SendAnswer(tg[1], tg[0]);
                break;
            case 2 when tg[0] == (byte)MlNode.Vm:
                SendAnswer(tg[1], (byte)MlNode.Vm);
                break;
            case 4 or 5 or 6 or 8 when tg[0] == (byte)MlNode.Am:
                SendAnswer(tg[1], (byte)MlNode.Am);
                break;
        }
    }

    // 0x41d29bc (name not confirmed in the original): response as AM <c>01 01 (01 for Conf 4/5/6/8)</c>, otherwise <c>02 01 01</c>.
    private void SendAnswer(byte destination, byte sender)
    {
        byte x = 0x02, y = 0x01, z = 0x01;
        if (sender == (byte)MlNode.Am)
        {
            x = 0x01;
            z = (byte)(system.SystemConfiguration is 4 or 5 or 6 or 8 ? 0x01 : 0x00);
        }
        byte[] t = [destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, (byte)MlPayload.MasterPresent, 0x03, 0x04, x, y, z, 0x00];
        system.SendMl([.. t, (byte)t.Sum(b => b), 0x00]);
    }
}

/// <summary>
/// Original: unit MLsystem, class TMasterExistSL (method table 0x41d15e4) – answers node 0xC2 on payload
/// 0x96 and evaluates the PRODUCT_INFO response of the video master. Meaning of 0xC2 and 0x96 not confirmed.
/// </summary>
public sealed class TMasterExistSL
{
    private const byte C2 = 0xC2;

    private readonly TMLsystem system; // +0x24

    /// <summary>0x41d2928.</summary>
    internal TMasterExistSL(TMLsystem system) => this.system = system;

    /// <summary>Destructor 0x41d2994: only the inherited TComponent.Destroy.</summary>
    public void Destroy()
    {
    }

    /// <summary>+0x34, 0x41d2bd4.</summary>
    public void TGprocess(byte[] tg)
    {
        if (tg.Length >= 11 && tg[0] == C2 && tg[1] is (byte)MlNode.Vm or (byte)MlNode.Am && tg[2] == 0x01
            && (MlTelegramType)tg[3] is MlTelegramType.CommandB or MlTelegramType.CommandA && tg[4] == 0 && tg[5] == 0 && tg[6] == 0 && tg[7] == 0x96)
        {
            if (tg[9] == 0x01 && tg[10] == 0x01)
                system.SendMl(Answer96aTelegram(tg[1], C2));
            if (tg[9] == 0x04 && tg[10] == 0x10)
                system.SendMl(Answer96bTelegram(tg[1], C2));
        }

        if (tg.Length >= 13 && tg[1] == (byte)MlNode.Vm && tg[2] == 0x01 && tg[3] == (byte)MlTelegramType.Status && tg[4] == 0 && tg[5] == 0
            && tg[6] == 0 && tg[7] == (byte)MlPayload.MasterPresent && tg[9] == 0x17 && tg[10] == 0x01 && tg[11] == 0x01 && tg[12] == 0x80)
        {
            system.MasterExist.ProductInfoTimer.Enabled = false;
            system.MasterExist.DoPCscreenExist(this, 1);
            Trace.WriteLine("FMLsystem.MasterExist.OnPcScreenExist - TRUE");
        }
    }

    /// <summary>0x41d2a50. Name not confirmed in the original.</summary>
    public static byte[] Answer96aTelegram(byte destination, byte sender)
    {
        byte[] t = [destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, 0x96, 0x03, 0x02, 0x01, 0x07, 0xFE];
        return [.. t, (byte)t.Sum(b => b), 0x00];
    }

    /// <summary>0x41d2abc. Name not confirmed in the original.</summary>
    public static byte[] Answer96bTelegram(byte destination, byte sender)
    {
        byte[] t = [destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, 0x96, 0x06, 0x04, 0x11, 0x35, 0x00, 0x00, 0x00, 0x10];
        return [.. t, (byte)t.Sum(b => b), 0x00];
    }
}

/// <summary>
/// Original: unit MLsystem, class TFunctionKey (method table 0x41d16a4; debug texts "TFunctionKey.ReleaseKey",
/// "TFunctionKey.KeyResponse") – the bus key. With the box via the USB object Key (request RD/Key, return WR/Key 01),
/// without the box via the ML lock manager (payload 0x5C). Local applicants wait in a list; they
/// get the result via KeyGranted/KeyDenied.
/// </summary>
public sealed class TFunctionKey
{
    private readonly TMLsystem system;                              // +0x24
    private readonly List<TMLServerBaseComponent> applicants = [];  // +0x38
    private readonly TTimer responseTimer;                          // +0x3c
    private readonly TTimer? retryTimer;                            // +0x40
    private int noSendCount;                                        // +0x44, never found set in the original

    /// <summary>+0x30, 0x41d2d18.</summary>
    internal TFunctionKey(TMLsystem system, bool box)
    {
        this.system = system;
        Box = box;
        if (box)
            responseTimer = new TTimer { Interval = 7000, Enabled = false, OnTimer = OnResponseTimer };
        else
        {
            responseTimer = new TTimer { Interval = 500, Enabled = false, OnTimer = OnResponseTimer };
            retryTimer = new TTimer { Interval = 300, Enabled = false, OnTimer = OnRetryTimer };
        }
    }

    /// <summary>
    /// Destructor 0x41d2e04: free the retry timer (+0x40), the response timer (+0x3c) and the applicant list (+0x38).
    /// </summary>
    public void Destroy()
    {
        if (retryTimer != null)
            retryTimer.Enabled = false;
        responseTimer.Enabled = false;
        applicants.Clear();
    }

    /// <summary>Key via the USB object Key of the box (field +0x30).</summary>
    public bool Box { get; }

    /// <summary>The key is held by the PC (field +0x31).</summary>
    public bool KeyAtPC { get; private set; }

    /// <summary>Current local owner (field +0x34).</summary>
    public TMLServerBaseComponent? LocalKeyOwner { get; private set; }


    /// <summary>Event +0x28 (sender).</summary>
    public event Action<object>? OnChange;

    /// <summary>
    /// Wait time in ms (0x41d3a58 / 0x41d3a74; Registry "TimeoutResponseKey"): only effective with USB, otherwise always 5000.
    /// </summary>
    public int Timeout
    {
        get => system.PostOffice.UseUSB ? responseTimer.Interval : 5000;
        set
        {
            if (system.PostOffice.UseUSB)
                responseTimer.Interval = value;
        }
    }

    /// <summary>+0x34, 0x41d2e50: only without box: KEY_TRANSFER to us and foreign requests while the key is here.</summary>
    public void TGprocess(byte[] tg)
    {
        if (Box || tg.Length < 10)
            return;
        if (tg[0] == system.Node && tg[3] == (byte)MlTelegramType.Status && tg[6] == 0 && tg[7] == 0x5C && tg[9] == 0x02)
        {
            KeyAtPC = true;
            responseTimer.Enabled = false;
            SendLockCmd(tg[1], (byte)MlTelegramType.CommandA, 0x04);
            if (LocalKeyOwner is null)
            {
                if (applicants.Count > 0)
                {
                    LocalKeyOwner = applicants[0];
                    applicants.RemoveAt(0);
                    LocalKeyOwner.KeyGranted();
                }
            }
            else
                system.Warning(this, 5, "Unexpected LOCK_MANAGER_STATUS(KEY_TRANSFER)");
            DoOnChange();
        }
        if (KeyAtPC && (tg[0] == (byte)MlNode.All || tg[0] == system.Node) && tg[3] == (byte)MlTelegramType.CommandB && tg[6] == 0 && tg[7] == 0x5C && tg[9] == 0x01)
        {
            if (LocalKeyOwner is null)
            {
                KeyAtPC = false;
                SendLockStatus(tg[1], true);
                DoOnChange();
            }
            else
                SendLockStatus(tg[1], false);
        }
    }

    /// <summary>+0x38, 0x41d2fec: request the key for <paramref name="applicant"/>; response via KeyGranted/KeyDenied.</summary>
    public void RequestKey(TMLServerBaseComponent? applicant)
    {
        if (applicant is null)
        {
            system.CrashDump();
            TMLsystem.FatalError(this, "RequestKey: Illegal Applicant");
            return;
        }
        if (applicant == LocalKeyOwner)
        {
            system.Warning(this, 4, "Unexpected local Key Request");
            return;
        }
        if (KeyAtPC)
        {
            if (LocalKeyOwner is null)
            {
                LocalKeyOwner = applicant;
                applicant.KeyGranted();
            }
            else if (!applicants.Contains(applicant))
                applicants.Add(applicant);
            return;
        }
        if (!applicants.Contains(applicant))
            applicants.Add(applicant);
        if (responseTimer.Enabled || retryTimer is { Enabled: true })
            return;
        if (Box)
        {
            if (noSendCount == 0)
                system.Send(new TBLActiveTG(UsbService.Rd, UsbObject.Key, []));
            else
            {
                noSendCount--;
                DoOnChange();
            }
            responseTimer.Enabled = true;
        }
        else
        {
            SendLockCmd((byte)MlNode.All, (byte)MlTelegramType.CommandB, 0x01);
            responseTimer.Enabled = true;
            responseTimer.Tag = 1;
        }
    }

    /// <summary>
    /// +0x3c, 0x41d313c: return the key. If another local applicant is waiting, it gets it directly (without
    /// telegram); otherwise it goes back to the box (WR/Key 01). Without box it stays here until a foreign request.
    /// </summary>
    public void ReleaseKey(TMLServerBaseComponent? applicant)
    {
        Trace.WriteLine("TFunctionKey.ReleaseKey(" + (applicant is null ? "nil" : applicant.Name) + ")");
        if (applicant is null || applicant != LocalKeyOwner)
        {
            Trace.WriteLine("Calling CrashDump");
            system.CrashDump();
            TMLsystem.FatalError(this, "ReleaseKey: Illegal Applicant (ClassName = " + (applicant?.GetType().Name ?? "nil") + ")");
        }
        if (applicants.Count > 0)
        {
            Trace.WriteLine("Applicants > 0");
            LocalKeyOwner = applicants[0];
            Trace.WriteLine("Popped off \"" + LocalKeyOwner.Name + "\"");
            applicants.RemoveAt(0);
            Trace.WriteLine("Calling KeyGranted on " + LocalKeyOwner.Name);
            LocalKeyOwner.KeyGranted();
        }
        else
        {
            Trace.WriteLine("Applicants = 0");
            LocalKeyOwner = null;
            if (Box)
            {
                Trace.WriteLine("Release Key back to USB device");
                system.Box(UsbObject.Key, 0x01);
                KeyAtPC = false;
                DoOnChange();
            }
        }
    }

    /// <summary>
    /// 0x41d3660 (name from "TFunctionKey.KeyResponse"): response of the box to RD/Key (PostOffice event +0x70) or
    /// timeout. Granted: the first applicant becomes owner (KeyGranted). Refused: only the first applicant
    /// gets KeyDenied.
    /// </summary>
    public void KeyResponse(object sender, bool granted)
    {
        Trace.WriteLine("TFunctionKey.KeyResponse(KeyGranted=" + (granted ? 1 : 0) + ")");
        responseTimer.Enabled = false;
        var changed = granted != KeyAtPC;
        KeyAtPC = granted;
        if (granted)
        {
            if (LocalKeyOwner is null)
            {
                Trace.WriteLine("TFunctionKey.KeyResponse: No local keyowner (as expected)");
                if (applicants.Count > 0)
                {
                    Trace.WriteLine("TFunctionKey.KeyResponse: " + applicants.Count + " applicants waiting for key");
                    LocalKeyOwner = applicants[0];
                    applicants.RemoveAt(0);
                    Trace.WriteLine("TFunctionKey.KeyResponse: LocalKeyOwner.Name=" + LocalKeyOwner.Name);
                    Trace.WriteLine("TFunctionKey.KeyResponse: Calling KeyGranted");
                    LocalKeyOwner.KeyGranted();
                    changed = true;
                }
            }
            else
            {
                Trace.WriteLine("TFunctionKey.KeyResponse: Local keyowner already existed!");
                system.Warning(this, 0, "Unexpected Key granted.");
            }
        }
        else
        {
            system.Warning(sender, 2, "Key denied");
            if (LocalKeyOwner is null)
            {
                if (applicants.Count > 0)
                {
                    applicants[0].KeyDenied();
                    applicants.RemoveAt(0);
                    changed = true;
                }
            }
            else
                system.Warning(this, 1, "Unexpected Key denied.");
        }
        Trace.WriteLine("TFunctionKey.KeyResponse: Calling DoOnStatusChange");
        if (changed)
            DoOnChange();
    }

    // 0x41d3428.
    private void OnResponseTimer()
    {
        responseTimer.Enabled = false;
        if (Box)
        {
            system.Warning(this, 3, "Timeout on Function Key Request");
            KeyResponse(this, false);
            return;
        }
        if (responseTimer.Tag <= 5)
        {
            SendLockCmd((byte)MlNode.All, (byte)MlTelegramType.CommandA, 0x05);
            retryTimer!.Enabled = true;
            return;
        }
        system.Warning(this, 3, "We will steal Function Key after having retried for > 5 times");
        KeyAtPC = true;
        DoOnChange();
        if (LocalKeyOwner is null && applicants.Count > 0)
        {
            LocalKeyOwner = applicants[0];
            applicants.RemoveAt(0);
            LocalKeyOwner.KeyGranted();
        }
    }

    // 0x41d3534.
    private void OnRetryTimer()
    {
        retryTimer!.Enabled = false;
        SendLockCmd((byte)MlNode.All, (byte)MlTelegramType.CommandB, 0x01);
        responseTimer.Tag++;
        responseTimer.Enabled = true;
    }

    // 0x41d3560.
    private void SendLockCmd(byte destination, byte type, byte sub)
    {
        byte[] t = [destination, system.Node, 0x01, type, 0x00, 0x00, 0x00, 0x5C, 0x01, sub, 0x01];
        system.SendMl([.. t, (byte)t.Sum(b => b), 0x00]);
    }

    // 0x41d35d4.
    private void SendLockStatus(byte destination, bool granted)
    {
        byte[] t = [destination, system.Node, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, 0x5C, 0x01, (byte)(granted ? 0x02 : 0x03), 0x01];
        system.SendMl([.. t, (byte)t.Sum(b => b), 0x00]);
    }

    // 0x41d364c.
    private void DoOnChange() => OnChange?.Invoke(this);
}

/// <summary>
/// Original: unit MLsystem, class TAudioLinkLog (method table 0x41d1768) – holds query and response of the
/// audio LinkLog (which source the audio master distributes); which exist depends on SystemConfiguration.
/// </summary>
public sealed class TAudioLinkLog
{
    /// <summary>+0x30, 0x41d3a8c.</summary>
    internal TAudioLinkLog(TMLsystem system)
    {
        if (system.SystemConfiguration is not 1)
            Query = new TAudioLinkLogQuery(system);
        if (system.SystemConfiguration is 1 or 2 or 4 or 5 or 6 or 8)
            Serve = new TAudioLinkLogServe(system);
    }

    /// <summary>
    /// Destructor 0x41d3b84: free Query (+0x28) and Serve (+0x2c).
    /// </summary>
    public void Destroy()
    {
        Query?.Destroy();
        Serve?.Destroy();
    }

    /// <summary>Field +0x28.</summary>
    public TAudioLinkLogQuery? Query { get; }

    /// <summary>Field +0x2c.</summary>
    public TAudioLinkLogServe? Serve { get; }

    /// <summary>+0x34, 0x41d3bc4.</summary>
    public void TGprocess(byte[] tg)
    {
        Query?.TGprocess(tg);
        Serve?.TGprocess(tg);
    }
}

/// <summary>
/// Original: unit MLsystem, class TAudioLinkLogQuery (method table 0x41d1824) – asks a master for its
/// LinkLog (payload 0x08); response LinkLogReady(sender, source, RecordLock) or LinkLogFail.
/// </summary>
public sealed class TAudioLinkLogQuery
{
    private readonly TMLsystem system;                              // +0x24
    private readonly TTimer timer;                                  // +0x28
    private readonly List<TMLServerBaseComponent> requesters = [];  // +0x30

    /// <summary>+0x30, 0x41d3c14.</summary>
    internal TAudioLinkLogQuery(TMLsystem system)
    {
        this.system = system;
        timer = new TTimer { Interval = 2000, Enabled = false, OnTimer = OnTimer };
    }

    /// <summary>
    /// Destructor 0x41d3cac: free the timer (+0x28) and the requester list (+0x30).
    /// </summary>
    public void Destroy()
    {
        timer.Enabled = false;
        requesters.Clear();
    }

    /// <summary>Destination of the running request (field +0x2c).</summary>
    public byte Destination { get; private set; }

    /// <summary>Reported source (field +0x2d).</summary>
    public byte Source { get; private set; }

    /// <summary>Reported RecordLock (field +0x2e).</summary>
    public bool RecordLock { get; private set; }

    /// <summary>Wait time in ms (0x41d3fa8 / 0x41d3fb0; Registry "TimeoutResponseLogQuery").</summary>
    public int Timeout
    {
        get => timer.Interval;
        set => timer.Interval = value;
    }

    /// <summary>+0x34, 0x41d3d7c: response (status 0x14, payload 0x08) from 0xC0/0xC1; byte 9: 4 empty, 5 part, 6 last part.</summary>
    public void TGprocess(byte[] tg)
    {
        if (tg.Length < 10 || !system.AcceptAddr(tg[0], false, false) || tg[1] is not ((byte)MlNode.Vm or (byte)MlNode.Am)
            || tg[3] != (byte)MlTelegramType.Status || tg[6] != 0 || tg[7] != (byte)MlPayload.AudioLinkLog)
            return;
        if (tg[9] == 0x04)
        {
            Source = 0;
            RecordLock = false;
            timer.Enabled = false;
            AnswerAll(tg[1]);
            return;
        }
        if (tg[9] is not (0x05 or 0x06))
            return;
        timer.Enabled = false;
        if (tg[8] >= 2 && tg.Length >= 12 && tg[10] == 0x02 && tg[11] == 0x01)
        {
            if (tg[8] >= 3 && tg.Length >= 13)
                RecordLock = tg[12] == 0x01;
            if (tg[8] >= 4 && tg.Length >= 14)
                Source = tg[13];
        }
        if (tg[9] == 0x06)
            AnswerAll(tg[1]);
        else
            timer.Enabled = true;
    }

    /// <summary>+0x38, 0x41d3cec: register requester; if no request is running, ask <paramref name="destination"/>.</summary>
    public void RequestLinkLog(TMLServerBaseComponent? requester, byte destination)
    {
        if (requester is null)
        {
            system.CrashDump();
            TMLsystem.FatalError(this, "RequestLinkLog: Illegal Requester");
            return;
        }
        if (!requesters.Contains(requester))
            requesters.Add(requester);
        if (timer.Enabled)
            return;
        Destination = destination;
        Source = 0;
        RecordLock = false;
        system.SendMl(QueryTelegram(destination, system.Node, system.SystemConfiguration));
        timer.Enabled = true;
    }

    /// <summary>
    /// Request (0x41d3ee8, name not confirmed in the original): sender 2 → 0xC0, 3/7 → own node, 4/5/6/8 → 0xC1.
    /// For Conf 1 the sender is not set in the original (there is no request there); here own node.
    /// </summary>
    public static byte[] QueryTelegram(byte destination, byte node, int systemConfiguration)
    {
        var sender = systemConfiguration switch
        {
            2 => (byte)MlNode.Vm,
            4 or 5 or 6 or 8 => (byte)MlNode.Am,
            _ => node,
        };
        byte[] t = [destination, sender, 0x01, (byte)MlTelegramType.CommandB, 0x00, 0x00, 0x00, (byte)MlPayload.AudioLinkLog, 0x00, 0x01];
        return [.. t, (byte)t.Sum(b => b), 0x00];
    }

    // 0x41d3eb4.
    private void OnTimer()
    {
        timer.Enabled = false;
        while (requesters.Count > 0)
        {
            requesters[0].LinkLogFail();
            requesters.RemoveAt(0);
        }
    }

    private void AnswerAll(byte sender)
    {
        while (requesters.Count > 0)
        {
            requesters[0].LinkLogReady(sender, Source, (byte)(RecordLock ? 1 : 0));
            requesters.RemoveAt(0);
        }
    }
}

/// <summary>
/// Original: unit MLsystem, class TAudioLinkLogServe (method table 0x41d18f0) – answers LinkLog requests
/// when the PC is master: active source, RecordLock and listeners.
/// </summary>
public sealed class TAudioLinkLogServe
{
    private readonly TMLsystem system;          // +0x24
    private readonly List<int> listeners = [];  // +0x2c

    /// <summary>+0x30, 0x41d3fbc.</summary>
    internal TAudioLinkLogServe(TMLsystem system) => this.system = system;

    /// <summary>
    /// Destructor 0x41d400c: free the listener list (+0x2c).
    /// </summary>
    public void Destroy()
    {
        listeners.Clear();
    }

    /// <summary>Field +0x28.</summary>
    public bool Active { get; private set; }

    /// <summary>Field +0x29.</summary>
    public byte Source { get; private set; }

    /// <summary>Field +0x2a.</summary>
    public bool RecordLock { get; private set; }

    /// <summary>Listeners as node addresses (field +0x2c).</summary>
    public IReadOnlyList<int> Listeners => listeners;

    /// <summary>Field +0x30.</summary>
    public bool Suspended { get; private set; }

    /// <summary>Event +0x38 (sender).</summary>
    public event Action<object>? OnChange;

    /// <summary>+0x34, 0x41d4758: answer a request (type 0x0B, payload 0x08, byte 9 = 1) to us.</summary>
    public void TGprocess(byte[] tg)
    {
        if (tg.Length < 10 || !system.AcceptAddr(tg[0], false, false) || tg[3] != (byte)MlTelegramType.CommandB || tg[6] != 0 || tg[7] != (byte)MlPayload.AudioLinkLog || tg[9] != 0x01)
            return;
        switch (system.SystemConfiguration)
        {
            case 1:
                SendStatus(tg[1], tg[0]);
                break;
            case 2 when tg[0] == (byte)MlNode.Vm:
                SendStatus(tg[1], (byte)MlNode.Vm);
                break;
            case 4 or 5 or 6 or 8 when tg[0] == (byte)MlNode.Am:
                SendStatus(tg[1], (byte)MlNode.Am);
                break;
        }
    }

    /// <summary>+0x38, 0x41d4118.</summary>
    public void Activate(byte source, bool recordLock, IEnumerable<int>? newListeners)
    {
        if (newListeners is null)
        {
            system.CrashDump();
            TMLsystem.FatalError(this, "Activate: Listeners is nil");
            return;
        }
        Source = source;
        RecordLock = recordLock;
        listeners.Clear();
        listeners.AddRange(newListeners);
        Active = true;
        Suspended = false;
        DoOnChange();
    }

    /// <summary>+0x3c, 0x41d41b8: with <paramref name="destination"/> ≠ 0 sign off the listeners first.</summary>
    public void Deactivate(byte destination, byte sender)
    {
        if (destination != 0)
            SendDisconnect(destination, sender);
        Active = false;
        listeners.Clear();
        Source = 0;
        RecordLock = false;
        Suspended = false;
        DoOnChange();
    }

    /// <summary>+0x40, 0x41d4268.</summary>
    public void Unsuspend(byte source)
    {
        if (!Active)
            TMLsystem.FatalError(this, "Unsuspend: LinkLog is not Active");
        if (!Suspended)
            TMLsystem.FatalError(this, "Unsuspend: LinkLog is not suspended");
        Suspended = false;
        Source = source;
        DoOnChange();
    }

    /// <summary>+0x44, 0x41d41e8.</summary>
    public void AddListener(int address)
    {
        if (!Active)
            TMLsystem.FatalError(this, "AddListener: LinkLog is not Active");
        if (listeners.Contains(address))
            return;
        listeners.Add(address);
        DoOnChange();
    }

    /// <summary>+0x48, 0x41d430c: remove; without listeners the LinkLog is no longer active.</summary>
    public void RemoveListener(int address)
    {
        if (!Active)
            TMLsystem.FatalError(this, "RemoveListener: LinkLog is not Active");
        if (!listeners.Contains(address))
            TMLsystem.FatalError(this, "RemoveListener: Listener #" + address + " is not a member");
        listeners.Remove(address);
        if (listeners.Count == 0)
        {
            Source = 0;
            RecordLock = false;
            Active = false;
            Suspended = false;
        }
        DoOnChange();
    }

    /// <summary>0x41d4054.</summary>
    public void SetSource(byte value)
    {
        if (!Active)
            TMLsystem.FatalError(this, "SetSource: LinkLog is not Active");
        if (value == Source)
            return;
        Source = value;
        DoOnChange();
    }

    /// <summary>0x41d40b4.</summary>
    public void SetRecordLock(bool value)
    {
        if (!Active)
            TMLsystem.FatalError(this, "SetRecordLock: LinkLog is not Active");
        if (value == RecordLock)
            return;
        RecordLock = value;
        DoOnChange();
    }

    /// <summary>0x41d4260.</summary>
    public void Suspend() => Suspended = true;

    // 0x41d4468 (name not confirmed in the original): LinkLog status, without source empty, otherwise with RecordLock and source.
    private void SendStatus(byte destination, byte sender)
    {
        byte[] t = Source == 0
            ? [destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, (byte)MlPayload.AudioLinkLog, 0x00, 0x04]
            : [destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, (byte)MlPayload.AudioLinkLog, 0x04, 0x06, 0x02, 0x01, (byte)(RecordLock ? 1 : 0), Source];
        system.SendMl([.. t, (byte)t.Sum(b => b), 0x00]);
    }

    // 0x41d45fc: sign off listeners (payload 0x1C).
    private void SendDisconnect(byte destination, byte sender)
    {
        List<byte> tg = [destination, sender, 0x01, (byte)MlTelegramType.CommandA, 0x00, 0x00, 0x00, 0x1C, (byte)(listeners.Count + 1), 0x01, 0x01];
        tg.AddRange(listeners.Select(l => (byte)l));
        system.SendMl([.. tg, (byte)tg.Sum(b => b), 0x00]);
    }

    // 0x41d4040.
    private void DoOnChange() => OnChange?.Invoke(this);
}

/// <summary>
/// Original: unit MLsystem, class TStandby (method table 0x41d1aa4, parent TMLServerBaseComponentWithState) –
/// switches off all devices on the Master Link (state 8 "AllStandby") via the state stack: master query,
/// key, broadcast, key back.
/// </summary>
public sealed class TStandby : TMLServerBaseComponentWithState
{
    private readonly TMLsystem system; // +0x40

    /// <summary>+0x68, 0x41d47fc.</summary>
    internal TStandby(bool debug, TMLsystem system)
    {
        SetDebug(debug);
        this.system = system;
        system.StateStack.Register(this);
    }

    /// <summary>Destructor 0x41d4854: only the inherited TComponent.Destroy.</summary>
    public void Destroy()
    {
    }

    /// <summary>Result of the sequence (event +0x48: sender, success); Admin: 0x421242c.</summary>
    public event Action<object, bool>? OnResult;

    /// <summary>+0x70, 0x41d4c68 (name from the state "AllStandby"): request to the state stack.</summary>
    public void AllStandby() => system.StateStack.Push(new TStateRecord(this, cStateAllStandby));

    /// <summary>
    /// +0x6c, 0x41d4c44: Standby key (0x0C) from the box's IR receiver triggers AllStandby. Assumption regarding the meaning of
    /// byte 0 (lower 3 bits &lt; 2) and byte 1 (0x0F).
    /// </summary>
    public void IRprocess(byte[] ir)
    {
        if (ir.Length >= 4 && (ir[0] & 7) < 2 && ir[1] == 0x0F && ir[3] == (byte)Beo4Key.Standby)
            AllStandby();
    }

    /// <summary>+0x64, 0x41d487c.</summary>
    public override void ActivateParentState(TStateRecord record)
    {
        if (record.Component != this)
            return;
        if (IsBusy())
        {
            system.CrashDump();
            TMLsystem.FatalError(this, "ActivateParentState: Not in idle state");
        }
        SetState(record.State, cSubStateIdle);
        Trigger(cActionBegin, 0, 0, 0);
    }

    /// <summary>+0x58, 0x41d48f4 ("TStandby.prStateMachineTrigger").</summary>
    public override void Trigger(byte action, byte a, byte b, byte c)
    {
        base.Trigger(action, a, b, c);
        if (State == cStateIdle)
            return;
        if (State != cStateAllStandby)
        {
            system.Warning(this, 0x31, "TStandby.prStateMachineTrigger: Illegal State \"" + State);
            return;
        }
        var conf = system.SystemConfiguration;
        switch (SubState)
        {
            case cSubStateIdle when action == cActionBegin:
                SetState(cStateAllStandby, cSubStateMasterExist);
                if (conf == 1)
                    AMexist(true);
                else if (conf is 4 or 5 or 6 or 8)
                    system.MasterExist.QueryVM!.Query(this);
                else
                    system.MasterExist.QueryAM!.Query(this);
                break;
            case cSubStateMasterExist when action == cActionMasterExist:
                SetState(cStateAllStandby, cSubStateKeyTransfer);
                system.FunctionKey.RequestKey(this);
                break;
            case cSubStateMasterExist when action == cActionMasterNoExist:
                if (conf is 4 or 5 or 6 or 8 && a == (byte)MlNode.Vm)
                    AMexist(true); // PC itself is audio master: continue without video master
                else if (conf is 3 or 7 && a == (byte)MlNode.Am)
                {
                    SetState(cStateAllStandby, cSubStateMasterExist);
                    system.MasterExist.QueryVM!.Query(this);
                }
                else
                {
                    system.Warning(this, 0x0E, "Standby failed (Master doesn't exist)");
                    ResetState();
                    system.StateStack.Next();
                }
                break;
            case cSubStateKeyTransfer:
                if (action == cActionKeyGranted)
                {
                    system.SendMl(Telegram(Sender(conf, system.Node)));
                    system.FunctionKey.ReleaseKey(this);
                }
                ResetState();
                system.StateStack.Next();
                OnResult?.Invoke(this, action == cActionKeyGranted);
                break;
        }
    }

    // Sender of the broadcast (0x41d4b80): Conf 1, 2 → 0xC0; 3, 7 → own node; 4, 5, 6, 8 → 0xC1.
    private static byte Sender(int conf, byte node) => conf switch
    {
        1 or 2 => (byte)MlNode.Vm,
        4 or 5 or 6 or 8 => (byte)MlNode.Am,
        _ => node,
    };

    /// <summary>Telegram "Standby to all" (0x41d4b80): broadcast to 0x80, payload 0x11. Name not confirmed in the original.</summary>
    public static byte[] Telegram(byte sender)
    {
        byte[] t = [(byte)MlNode.All, sender, 0x01, (byte)MlTelegramType.CommandA, 0x00, 0x00, 0x00, (byte)MlPayload.StandbyHard, 0x00, 0x01];
        return [.. t, (byte)t.Sum(b => b), 0x00];
    }
}

/// <summary>
/// Original: unit MLsystem, class TAutoClock (method table 0x41d1b94, parent TMLServerBaseComponent) – distributes
/// the PC's time of day (payload 0x40) when the PC is master (SystemConfiguration 1, 4, 5, 6, 8), as long as no
/// clock with higher priority is sending.
/// </summary>
public sealed class TAutoClock : TMLServerBaseComponent
{
    private static readonly long FileTimeEpochTicks = new DateTime(1601, 1, 1).Ticks;

    private readonly TMLsystem system;  // +0x30
    private readonly TTimer timer;      // +0x34
    private uint fileTimeLow, fileTimeHigh; // +0x38/+0x3c
    private uint tickCount;             // +0x40
    private readonly byte priority = 2; // +0x44
    private byte highestForeignPriority; // +0x45

    /// <summary>+0x54, 0x41d4c8c.</summary>
    internal TAutoClock(TMLsystem system)
    {
        this.system = system;
        timer = new TTimer { Interval = 10000, Enabled = true, OnTimer = OnTimer };
    }

    /// <summary>
    /// Destructor 0x41d4d14: free the timer (+0x34).
    /// </summary>
    public void Destroy()
    {
        timer.Enabled = false;
    }

    /// <summary>0x41d4d48 / 0x41d4d50: timer; when switched on, immediately send the time to all.</summary>
    public bool Enabled => timer.Enabled;

    /// <summary>0x41d4d50.</summary>
    public void SetEnabled(bool value)
    {
        if (value == timer.Enabled)
            return;
        timer.Enabled = value;
        if (value)
            SendClock((byte)MlNode.All, (byte)MlNode.Am);
    }

    /// <summary>+0x58, 0x41d50cc: a foreign clock with higher priority switches off; answer a clock request to us.</summary>
    public void TGprocess(byte[] tg)
    {
        if (tg.Length > 0x14 && tg[3] == (byte)MlTelegramType.Status && tg[6] == 0 && tg[7] == 0x40 && tg[9] == 0x0B)
        {
            var value = tg[0x14];
            if (value > highestForeignPriority)
                highestForeignPriority = value;
            if (value > priority)
                SetEnabled(false);
        }
        if (tg.Length >= 10 && system.AcceptAddr(tg[0], true, false) && tg[3] == (byte)MlTelegramType.CommandB && tg[6] == 0 && tg[7] == 0x40 && tg[9] == 0x10)
            SendClock(tg[1], tg[0]);
    }

    /// <summary>+0x5c, 0x41d5174 (name not confirmed in the original; caller not found): request the time from the video master.</summary>
    public void RequestClock() => SendClockRequest((byte)MlNode.Vm);

    // 0x41d4d78: send and remember the time (local time). Values as BCD; year as in the code as BCD(year div 10)
    // truncated to one byte (2026 → 0x42).
    private void SendClock(byte destination, byte sender)
    {
        var now = DateTime.Now;
        RememberTime(now);
        Trace.WriteLine("Dato:::::" + now);
        byte[] t = [destination, sender, 0x01, (byte)MlTelegramType.Status, 0x00, 0x00, 0x00, 0x40, 0x0B, 0x0B, 0x0A, 0x00, 0x03,
            Bcd(now.Hour), Bcd(now.Minute), Bcd(now.Second), 0x00, Bcd(now.Day), Bcd(now.Month), Bcd(now.Year / 10), priority];
        system.SendMl([.. t, (byte)t.Sum(b => b), 0x00]);
    }

    // 0x41d4f54.
    private static byte Bcd(int value) => (byte)((value / 10 << 4) + value % 10);

    // 0x41d4f84.
    private void SendClockRequest(byte sender)
    {
        RememberTime(DateTime.Now);
        byte[] t = [(byte)MlNode.All, sender, 0x01, (byte)MlTelegramType.CommandB, 0x00, 0x00, 0x00, 0x40, 0x00, 0x10];
        system.SendMl([.. t, (byte)t.Sum(b => b), 0x00]);
    }

    // Remember local time as FILETIME (SystemTimeToFileTime on GetLocalTime, milliseconds) and GetTickCount.
    private void RememberTime(DateTime now)
    {
        var fileTime = (ulong)((now.Ticks - FileTimeEpochTicks) / 10000 * 10000);
        fileTimeLow = (uint)fileTime;
        fileTimeHigh = (uint)(fileTime >> 32);
        tickCount = (uint)Environment.TickCount;
    }

    /// <summary>
    /// 0x41d5008: if the clock deviates from GetTickCount by more than 10 s, send the time to all. As in the original: the code forms the 64-bit
    /// times with <c>shl eax, 0x20</c> (on x86 a shift by 0) as <c>high OR low</c> in 32 bits.
    /// </summary>
    private void OnTimer()
    {
        var now = DateTime.Now;
        var fileTime = (ulong)((now.Ticks - FileTimeEpochTicks) / 10000 * 10000);
        uint low = (uint)fileTime, high = (uint)(fileTime >> 32);
        var ticksElapsed = (uint)Environment.TickCount - tickCount;
        var fileTimeDiff = ((long)(high | low) - (long)(fileTimeHigh | fileTimeLow)) / 10000;
        if (Math.Abs(fileTimeDiff - ticksElapsed) > 10000)
            SendClock((byte)MlNode.All, (byte)MlNode.Am);
        fileTimeLow = low;
        fileTimeHigh = high;
        tickCount = (uint)Environment.TickCount;
    }
}
