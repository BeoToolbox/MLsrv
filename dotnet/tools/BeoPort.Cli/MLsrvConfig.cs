using System.Text.Json;
using System.Text.Json.Serialization;
using MLsrv;

/// <summary>
/// Rebuild-specific: configuration file of BeoPort.Cli (BeoIpcML reads CompatibilityMode from the same file).
/// <see cref="Attach"/> fills <see cref="TMLserverSettings"/> at startup from this file and stores whatever MLsrv writes there.
/// </summary>
public sealed class TMLserverConfig
{
    private const string Root = @"Software\Bang & Olufsen\";

    /// <summary>File in ApplicationData (Windows %APPDATA%, Linux ~/.config).</summary>
    public static string FilePath { get; } = Path.Combine(
        Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData), "Bang & Olufsen", "BeoPort", "beoport.config.json");

    /// <summary>true = behave as the original (TMLcentralSources.OriginalCompatibility).</summary>
    public bool CompatibilityMode { get; set; }

    /// <summary>Integer values, "BeoLink PC\UseUSB" (key relative to Software\Bang &amp; Olufsen).</summary>
    public Dictionary<string, int> Values { get; set; } = new(StringComparer.OrdinalIgnoreCase);

    /// <summary>Binary values, as <see cref="Values"/>.</summary>
    public Dictionary<string, byte[]> Binaries { get; set; } = new(StringComparer.OrdinalIgnoreCase);

    public static TMLserverConfig Load()
    {
        if (!File.Exists(FilePath))
            return new TMLserverConfig();
        var config = JsonSerializer.Deserialize(File.ReadAllText(FilePath), TMLserverConfigJson.Default.TMLserverConfig) ?? new TMLserverConfig();
        config.Values = new(config.Values ?? [], StringComparer.OrdinalIgnoreCase);
        config.Binaries = new(config.Binaries ?? [], StringComparer.OrdinalIgnoreCase);
        return config;
    }

    public void Save()
    {
        Directory.CreateDirectory(Path.GetDirectoryName(FilePath)!);
        lock (this)
            File.WriteAllText(FilePath, JsonSerializer.Serialize(this, TMLserverConfigJson.Default.TMLserverConfig));
    }

    /// <summary>Load all values of the keys BeoLink PC and BeoLinkMedia into <paramref name="settings"/> and store its writes.</summary>
    public void Attach(TMLserverSettings settings)
    {
        foreach (var key in new[] { TMLserverSettings.BeoLinkPC, TMLserverSettings.BeoLinkMedia })
        {
            var prefix = Relative(key) + "\\";
            foreach (var (id, value) in Values.Where(v => v.Key.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)))
                settings.Load(key, id[prefix.Length..], value);
            foreach (var (id, value) in Binaries.Where(v => v.Key.StartsWith(prefix, StringComparison.OrdinalIgnoreCase)))
                settings.Load(key, id[prefix.Length..], value);
        }
        settings.OnWriteInteger += (key, name, value) =>
        {
            lock (this)
                Values[Relative(key) + "\\" + name] = value;
            Save();
        };
        settings.OnWriteBinary += (key, name, value) =>
        {
            lock (this)
                Binaries[Relative(key) + "\\" + name] = value;
            Save();
        };
    }

    // "SOFTWARE\Bang & Olufsen\BeoLink PC" → "BeoLink PC".
    private static string Relative(string key)
    {
        key = key.TrimStart('\\');
        return key.StartsWith(Root, StringComparison.OrdinalIgnoreCase) ? key[Root.Length..] : key;
    }
}

// JSON source generation instead of reflection, so that the CLI also works trimmed and with Native AOT.
[JsonSerializable(typeof(TMLserverConfig))]
[JsonSourceGenerationOptions(WriteIndented = true)]
internal partial class TMLserverConfigJson : JsonSerializerContext;
