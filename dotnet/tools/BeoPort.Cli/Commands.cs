using System.Diagnostics;
using MLsrv;
using MLsrvControl;

/// <summary>
/// Command table of the CLI and the box: creates the admin (on the first box command), runs commands typed in or
/// given as arguments and writes the telegram log. User commands go through MLsrvControl, developer commands
/// (/send, /poke, /ir …) directly to MLsrv.
/// </summary>
sealed partial class Commands
{
    private sealed record Command(string Name, string[] Aliases, string Args, string Help, bool Box, Action<string[]> Run);

    // Constructor values of TMLserverAdmin (defaults of MLsrvRegistrySettingsRead); changed by /config beoport, effective after /restart.
    private readonly Dictionary<string, int> config = new(StringComparer.OrdinalIgnoreCase)
    {
        ["Debug"] = 0, ["DebugAll"] = 0, ["UseUSB"] = 1, ["UseGrayBox"] = 1, ["DelayInitialise"] = 500,
        ["LastLegalAdr"] = 0x29, ["LocalTVavailable"] = 1, ["ForceType2connections"] = 0, ["SystemConfiguration"] = 3,
        ["InternetSwitch"] = 1, ["OptionsProgramming"] = 0, ["DisablePCNavigator"] = 0, ["FKeyBox"] = 1,
    };

    private static readonly string[] SourceNames = ["radio", "cd", "atape", "aaux", "nradio", "nmusic", "tv", "vtape", "vtape2", "vaux", "sat", "dvd", "doorcam"];

    // Master Link source numbers of SourceNames, in the same order.
    private static readonly MlSource[] SourceIds =
    [
        MlSource.ATuner1, MlSource.ACd1, MlSource.ATape1, MlSource.AAux1, MlSource.NRadio, MlSource.NMusic, MlSource.VTuner1,
        MlSource.VTape1, MlSource.VTape2, MlSource.VAux1, MlSource.VSat1, MlSource.VCd1, MlSource.VDoorCamera,
    ];

    private readonly ConsoleUi ui;
    private readonly List<Command> commands = [];
    private readonly Stopwatch clock = Stopwatch.StartNew();
    private TMLserverAdmin? admin;
    private TMLserverControl? control;
    private string logMode = "parsed";
    private string logFilter = "";

    public Commands(ConsoleUi ui)
    {
        this.ui = ui;
        Add("help", ["?"], "[command]", "Overview, or help on one command", false, Help);
        Add("exit", ["quit"], "", "Quit", false, _ => Exit = true);
        Add("clear", [], "", "Clear the log area", false, _ => ui.Clear());
        Add("wait", [], "<ms>", "Wait (for commands given as arguments)", false, a => Thread.Sleep(Number(a, 0)));

        Add("source", [], "<name>", "Activate a source: " + string.Join(", ", SourceNames), true, a => Activate(Arg(a, 0)));
        foreach (var name in new[] { "radio", "cd", "aaux", "nmusic", "nradio" })
            Add(name, [], "", $"Activate source {name}", true, _ => Activate(name));
        Add("standby", [], "", "Active source to standby", true, _ => control!.Standby());
        Add("alloff", [], "", "All devices on the Master Link to standby", true, _ => control!.AllStandby());
        Add("status", [], "", "Active source, activator, busy state, link bits, node address", true, _ => Box(Status));
        Add("key", [], "<code>", "Key to the active source (hex or decimal)", true, a => control!.Key((byte)Number(a, 0)));
        Add("num", [], "<n>", "Number as digit keys to the active source", true, a => control!.Number((byte)Number(a, 0)));

        Add("vol", [], "+|-|<n>", "Volume", true, a => Sound(a, c => c.VolumeUp(), c => c.VolumeDown(), (x, v) => x.VolumeChange(v)));
        Add("bass", [], "+|-|<n>", "Bass", true, a => Sound(a, c => c.BassUp(), c => c.BassDown(), (x, v) => x.BassChange(v)));
        Add("treble", [], "+|-|<n>", "Treble", true, a => Sound(a, c => c.TrebleUp(), c => c.TrebleDown(), (x, v) => x.TrebleChange(v)));
        Add("balance", [], "+|-|<n>", "Balance", true, a => Sound(a, c => c.BalanceRight(), c => c.BalanceLeft(), (x, v) => x.BalanceChange(v)));
        Add("loudness", [], "on|off", "Loudness", true, a => { var on = OnOff(a, 0); if (SoundOn()) control!.SetLoudness(on); });
        Add("mute", [], "speaker|hp on|off", "Mute speakers or headphones", true, Mute);
        Add("sound", [], "", "Request sound values from the device", true, _ => { if (SoundOn()) Box(x => x.BOaudio.RequestSound()); });
        Add("powerlink", [], "on|off", "PowerLink power", true, a => { var on = OnOff(a, 0); Box(x => x.BOaudio.SetPowerLinkPower(on)); });

        Add("ir", [], "<hex>", "Inject an IR telegram (4 bytes)", true, a => { var t = Hex(a); Box(x => x.PokeReceiveTGIR(t)); });
        Add("send", [], "<hex>", "Send an ML telegram", true, a => { var t = Hex(a); Box(x => x.PostOffice.TransmitMLasText(t)); });
        Add("poke", [], "<hex>", "Simulate ML reception", true, a => { var t = Hex(a); Box(x => x.PokeReceiveTGML(t)); });
        Add("deviceid", [], "", "Query the box device ID", true, _ => Box(x => x.PostOffice.USBproxy.RequestDeviceID()));
        Add("clock", [], "", "Request the clock", true, _ => Box(x =>
        {
            if (x.MLsystem.AutoClock is { } clock)
                clock.RequestClock();
            else
                ui.WriteLine($"No clock with SystemConfiguration {x.MLsystem.SystemConfiguration} (only 1, 4, 5, 6, 8).", "31");
        }));

        Add("config", [], "[beoport|bo <name> <value>]", "Show or change settings: BeoPort and B&O system (see /help config)", false, Config);
        Add("restart", [], "", "Rebuild the admin with the start values", false, _ => Restart());
        Add("log", [], "raw|parsed|off|filter <text>|save [file]", "Control the log output", false, LogCommand);
    }

    /// <summary>/exit was given.</summary>
    public bool Exit { get; private set; }

    /// <summary>Run one command line ("/" optional); errors go to the log.</summary>
    public void Execute(string line)
    {
        var parts = line.Trim().TrimStart('/').Split(' ', StringSplitOptions.RemoveEmptyEntries);
        if (parts.Length == 0)
            return;
        var command = Find(parts[0]);
        if (command is null)
        {
            ui.WriteLine($"Unknown command: {parts[0]} (/help)", "31");
            return;
        }
        try
        {
            if (command.Box)
                EnsureStarted();
            command.Run(parts[1..]);
        }
        catch (Exception ex) when (ex is FormatException or ArgumentException or IndexOutOfRangeException or InvalidOperationException or UnauthorizedAccessException)
        {
            ui.WriteLine($"Error: {ex.Message}  ({command.Name} {command.Args})", "31");
        }
    }

    /// <summary>Candidates for Tab completion of the word in front of the cursor.</summary>
    public IEnumerable<string> Complete(string text)
    {
        var parts = text.TrimStart().Split(' ');
        if (parts.Length <= 1)
            return commands.SelectMany(c => c.Aliases.Prepend(c.Name)).Select(n => "/" + n).Where(n => n.StartsWith("/" + parts[0].TrimStart('/'), StringComparison.OrdinalIgnoreCase));
        return Find(parts[0])?.Name switch
        {
            "source" => SourceNames,
            "help" => commands.Select(c => c.Name),
            "config" when parts.Length == 2 => ["beoport", "bo"],
            "config" when parts.Length == 3 && parts[1].Equals("bo", StringComparison.OrdinalIgnoreCase) => BoValues.Keys,
            "config" when parts.Length == 3 => ["compat", .. config.Keys],
            "config" when parts[2].Equals("compat", StringComparison.OrdinalIgnoreCase) => ["on", "off"],
            "config" when parts[2].Equals("loudness", StringComparison.OrdinalIgnoreCase) => ["on", "off"],
            "config" => [],
            "log" => ["raw", "parsed", "off", "filter", "save"],
            "mute" when parts.Length == 2 => ["speaker", "hp"],
            "loudness" or "powerlink" or "mute" => ["on", "off"],
            _ => [],
        };
    }

    /// <summary>Start the admin when it is not running yet.</summary>
    public void EnsureStarted()
    {
        if (admin is not null)
            return;
        bool B(string name) => config[name] != 0;
        byte Y(string name) => (byte)config[name];
        var serverConfig = TMLserverConfig.Load();
        var settings = new TMLserverSettings();
        serverConfig.Attach(settings);
        admin = new TMLserverAdmin(B("Debug"), B("DebugAll"), B("UseUSB"), B("UseGrayBox"), (ushort)config["DelayInitialise"], 1,
            Y("LastLegalAdr"), B("LocalTVavailable"), B("ForceType2connections"), Y("SystemConfiguration"), Y("InternetSwitch"),
            Y("OptionsProgramming"), B("DisablePCNavigator"), B("FKeyBox"), settings);
        control = new TMLserverControl(admin);
        admin.CentralSources.OriginalCompatibility = serverConfig.CompatibilityMode;
        // The telegrams come as debug lines "TX: … [Raw …]" / "RX: … [Raw …]" of the USB proxy (only with Debug on).
        admin.PostOffice.USBproxy.SetDebug(true);
        admin.PostOffice.USBproxy.OnDebug += (_, line) =>
        {
            if (TelegramLine().Match(line) is { Success: true } m)
                Log(m.Groups[1].Value, Convert.FromHexString(m.Groups[2].Value.Replace(" ", "")));
        };
        admin.PostOffice.OnWarning += (_, code, text) => ui.WriteLine($"WARNING {code}: {text}", "33");
        admin.PostOffice.OnConnectedChanged += _ => UpdateStatus();
        admin.PostOffice.OnInitChanged += _ => UpdateStatus();
        control.ThreadException += ex => ui.WriteLine($"Error: {ex.Message}", "31");
        var c = control;
        control.SoundChanged += () => ui.WriteLine(
            $"Sound: volume {c.Volume}, bass {c.Bass}, treble {c.Treble}, balance {c.Balance}, loudness {(c.Loudness ? "on" : "off")}", "1");
        admin.CentralSources.OnActiveSourceChange += (_, source) =>
        {
            ui.WriteLine($"== Source: {(MlSource)source}", "1;35");
            UpdateStatus();
        };
        control.Post(admin.Start);
        UpdateStatus();
    }

    /// <summary>Wait until the box thread has processed all commands so far, then stop the admin (at most 400 ms like BeoIpcML).</summary>
    public void Stop()
    {
        if (admin is not { } a || control is not { } c)
            return;
        using var done = new ManualResetEventSlim();
        c.Post(done.Set);
        done.Wait(2000);
        using var stopped = new ManualResetEventSlim();
        a.OnStopped += _ => stopped.Set();
        c.Post(a.Stop);
        stopped.Wait(400);
        c.Dispose();
        a.Dispose();
        admin = null;
        control = null;
    }

    private void Add(string name, string[] aliases, string args, string help, bool box, Action<string[]> run) =>
        commands.Add(new Command(name, aliases, args, help, box, run));

    private Command? Find(string name) =>
        commands.FirstOrDefault(c => c.Name.Equals(name, StringComparison.OrdinalIgnoreCase) || c.Aliases.Contains(name, StringComparer.OrdinalIgnoreCase));

    private void Box(Action<TMLserverAdmin> action)
    {
        var a = admin!;
        control!.Post(() => action(a));
    }

    private void Help(string[] args)
    {
        if (args.Length > 0)
        {
            var c = Find(args[0].TrimStart('/')) ?? throw new ArgumentException($"Unknown command: {args[0]}");
            var aliases = c.Aliases.Length > 0 ? "  (also /" + string.Join(", /", c.Aliases) + ")" : "";
            ui.WriteLine($"/{c.Name} {c.Args}{aliases}", "1");
            ui.WriteLine("  " + c.Help);
            if (c.Name == "config")
                foreach (var line in ConfigHelp)
                    ui.WriteLine(line);
            return;
        }
        foreach (var c in commands)
            ui.WriteLine($"  {("/" + c.Name + " " + c.Args).PadRight(50)} {c.Help}");
        ui.WriteLine("  Tab completes, ↑/↓ history, Esc clears the line, Ctrl+C quits.", "90");
    }

    private void Activate(string name)
    {
        var index = Array.IndexOf(SourceNames, name.ToLowerInvariant());
        if (index < 0)
            throw new ArgumentException($"Unknown source: {name}");
        if (!control!.Play((byte)SourceIds[index]))
            ui.WriteLine($"Source {name} does not exist with SystemConfiguration {admin!.MLsystem.SystemConfiguration}.", "31");
    }

    private void Status(TMLserverAdmin a)
    {
        var s = a.CentralSources;
        ui.WriteLine($"Box: {(a.PostOffice.Connected ? "connected" : "not connected")}, initialised: {a.PostOffice.Initialised}, Node 0x{a.PostOffice.GetNodeAddress():X2}, Admin-State {a.RunState}");
        ui.WriteLine($"Source: {(MlSource)s.GetActiveSource()}, Activator 0x{s.GetActivator():X2}, Busy {s.GetBusyState()}, Link-Bits {s.GetLinkBits()}");
    }

    // "+" and "-" one step through MLsrvControl; a number sets the value directly in TBOaudio.
    private void Sound(string[] args, Action<TMLserverControl> up, Action<TMLserverControl> down, Action<TBOaudio, byte> set)
    {
        var value = Arg(args, 0);
        if (!SoundOn())
            return;
        switch (value)
        {
            case "+": up(control!); break;
            case "-": down(control!); break;
            default: var v = (byte)Number(args, 0); Box(a => set(a.BOaudio, v)); break;
        }
    }

    // TBOaudio sends sound telegrams only while audio is active (0x41e77b8 and the setters); otherwise say why nothing happens.
    private bool SoundOn()
    {
        if (admin!.BOaudio.SoundActive)
            return true;
        ui.WriteLine("No source active – sound commands need a running source.", "31");
        return false;
    }

    private void Mute(string[] args)
    {
        var on = OnOff(args, 1);
        switch (Arg(args, 0).ToLowerInvariant())
        {
            case "speaker": Box(a => a.BOaudio.SetSpeakerMute(on)); break;
            case "hp": Box(a => a.BOaudio.SetHeadphoneMute(on)); break;
            default: throw new ArgumentException("speaker or hp expected");
        }
    }

    // /config bo: B&O system values (key BeoLink PC): name → value name and default (TBOaudio).
    private static readonly Dictionary<string, (string Value, int Default)> BoValues = new(StringComparer.OrdinalIgnoreCase)
    {
        ["volume"] = ("DefaultVolume", 20), ["bass"] = ("DefaultBass", 0), ["treble"] = ("DefaultTreble", 0),
        ["balance"] = ("DefaultBalance", 0), ["loudness"] = ("DefaultLoudness", 0),
    };

    private static readonly string[] ConfigHelp =
    [
        "  /config                           Show all settings",
        "  /config beoport <name> <value>    BeoPort settings",
        "      compat on|off                 behave exactly like the original B&O software",
        "      UseUSB, SystemConfiguration … start values of BeoPort.Cli",
        "  /config bo <name> <value>         B&O system settings",
        "      volume, bass, treble, balance, loudness",
        "  Changes take effect after /restart.",
    ];

    private void Config(string[] args)
    {
        var serverConfig = TMLserverConfig.Load();
        var settings = new TMLserverSettings();
        serverConfig.Attach(settings);
        if (args.Length == 0)
        {
            ui.WriteLine("BeoPort", "1");
            ui.WriteLine($"  {"compat",-22} {(serverConfig.CompatibilityMode ? "on" : "off")}");
            foreach (var (key, value) in config)
                ui.WriteLine($"  {key,-22} {value} (0x{value:X})");
            ui.WriteLine("B&O system", "1");
            foreach (var (name, (value, def)) in BoValues)
            {
                var current = settings.ValueExists(TMLserverSettings.BeoLinkPC, value) ? settings.ReadInteger(TMLserverSettings.BeoLinkPC, value) : def;
                ui.WriteLine($"  {name,-22} {(name == "loudness" ? (current != 0 ? "on" : "off") : current)}");
            }
            ui.WriteLine("Changes take effect after /restart.", "90");
            return;
        }
        var section = Arg(args, 0).ToLowerInvariant();
        var setting = Arg(args, 1);
        if (section == "beoport" && setting.Equals("compat", StringComparison.OrdinalIgnoreCase))
        {
            serverConfig.CompatibilityMode = OnOff(args, 2);
            serverConfig.Save();
        }
        else if (section == "beoport" && config.ContainsKey(setting))
        {
            var name = config.Keys.First(k => k.Equals(setting, StringComparison.OrdinalIgnoreCase));
            config[name] = Number(args, 2);
        }
        else if (section == "bo" && BoValues.TryGetValue(setting, out var bo))
            settings.WriteInteger(TMLserverSettings.BeoLinkPC, bo.Value,
                setting.Equals("loudness", StringComparison.OrdinalIgnoreCase) ? (OnOff(args, 2) ? 1 : 0) : Number(args, 2));
        else
            throw new ArgumentException("/config beoport|bo <name> <value>, see /help config");
        ui.WriteLine($"{section} {setting} = {string.Join(' ', args[2..])}, effective after /restart");
    }

    private void Restart()
    {
        Stop();
        EnsureStarted();
        ui.WriteLine("Admin restarted.");
    }

    private void LogCommand(string[] args)
    {
        switch (Arg(args, 0).ToLowerInvariant())
        {
            case "raw" or "parsed" or "off":
                logMode = args[0].ToLowerInvariant();
                break;
            case "filter":
                logFilter = string.Join(' ', args[1..]);
                ui.WriteLine(logFilter.Length > 0 ? $"Filter: {logFilter}" : "Filter off");
                break;
            case "save" when args.Length > 1:
                ui.File?.Dispose();
                ui.File = new StreamWriter(args[1], true) { AutoFlush = true };
                ui.WriteLine($"Logging to {Path.GetFullPath(args[1])}.");
                break;
            case "save":
                ui.File?.Dispose();
                ui.File = null;
                ui.WriteLine("Log file closed.");
                break;
            default:
                throw new ArgumentException("raw, parsed, off, filter or save expected");
        }
    }

    private void UpdateStatus()
    {
        if (admin is not { } a)
            return;
        var box = a.PostOffice.Connected ? a.PostOffice.Initialised ? "box ready" : "box connected" : "no box";
        var compat = a.CentralSources.OriginalCompatibility ? "on" : "off";
        ui.SetStatus($"BeoPort  │  {box}  │  Source: {(MlSource)a.CentralSources.GetActiveSource()}  │  Log: {logMode}  │  Compat: {compat}  │  /help");
    }

    [System.Text.RegularExpressions.GeneratedRegex(@": (TX|RX): (?!IGNORING).*\[Raw ([0-9A-F ]*)\]$")]
    private static partial System.Text.RegularExpressions.Regex TelegramLine();

    private void Log(string direction, byte[] bytes)
    {
        if (logMode == "off")
            return;
        var text = Convert.ToHexString(bytes);
        if (logMode == "parsed")
        {
            try
            {
                text += Parsed(bytes);
            }
            catch (FormatException ex)
            {
                text += $"  ?? {ex.Message}";
            }
        }
        var line = $"{direction} {clock.ElapsedMilliseconds,7} ms  {text}";
        if (logFilter.Length == 0 || line.Contains(logFilter, StringComparison.OrdinalIgnoreCase))
            ui.WriteLine(line, direction == "TX" ? "36" : "32");
    }

    // USB frame (60, length, service|object, data, 61) and, for ML, the Master Link header as text.
    private static string Parsed(byte[] bytes)
    {
        if (bytes.Length < 4)
            throw new FormatException($"Bad USB Telegram Size: {bytes.Length}");
        if (bytes[0] != 0x60 || bytes[^1] != 0x61)
            throw new FormatException($"Bad USB Telegram Header: 0x{bytes[0]:X2}/0x{bytes[^1]:X2}");
        if (bytes[1] != bytes.Length - 3)
            throw new FormatException($"Bad USB Telegram Data Size: {bytes[1]}");
        var service = (UsbService)(bytes[2] & 0xE0);
        if (!Enum.IsDefined(service))
            throw new FormatException($"Bad Telegram Service: 0x{(byte)service:X2}");
        var obj = (UsbObject)(bytes[2] & 0x1F);
        if (!Enum.IsDefined(obj))
            throw new FormatException($"Bad Telegram Object: 0x{(byte)obj:X2}");
        var text = $"  {service}/{obj}";
        if (obj == UsbObject.Ml && service != UsbService.Str)
        {
            var data = bytes[3..^1];
            if (data.Length < 9)
                throw new FormatException($"Illegal ML Telegram length: {data.Length}");
            if (data[2] != 0x01)
                throw new FormatException($"Unbekanntes ML-Telegrammformat: 0x{data[2]:X2}");
            text += $"  {(MlNode)data[1]}>{(MlNode)data[0]} {(MlTelegramType)data[3]} {(MlSource)data[4]}/{(MlSource)data[5]} Typ 0x{data[6] << 8 | data[7]:X4} [{Convert.ToHexString(data[9..])}]";
        }
        return text;
    }

    private static string Arg(string[] args, int i) => i < args.Length ? args[i] : throw new ArgumentException("Argument missing");

    // Decimal or hex with 0x prefix.
    private static int Number(string[] args, int i)
    {
        var s = Arg(args, i);
        return s.StartsWith("0x", StringComparison.OrdinalIgnoreCase) ? Convert.ToInt32(s[2..], 16) : int.Parse(s);
    }

    private static bool OnOff(string[] args, int i) => Arg(args, i).ToLowerInvariant() switch
    {
        "on" or "1" => true,
        "off" or "0" => false,
        _ => throw new ArgumentException("on or off expected"),
    };

    // Hex bytes with or without spaces into the form "XX XX …" that HexTextToBytes expects.
    private static string Hex(string[] args)
    {
        var digits = string.Concat(args).Replace("-", "");
        if (digits.Length == 0 || digits.Length % 2 != 0)
            throw new FormatException("Hex bytes expected, e.g. 0102A0");
        return string.Join(" ", Enumerable.Range(0, digits.Length / 2).Select(i => digits.Substring(i * 2, 2)));
    }
}
