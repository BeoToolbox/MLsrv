using System.Text.Json;
using Microsoft.Win32;

namespace MLsrv;

/// <summary>
/// Rebuild-specific: configuration file of the hosts (BeoIpcML, BeoPort.Cli, BeoControl); MLsrv itself never uses it.
/// <see cref="Attach"/> fills <see cref="TMLserverSettings"/> at startup from this file and stores whatever MLsrv writes
/// there (BeoPort.Cli, BeoControl, all systems). <see cref="AttachRegistry"/> does the same with the Registry as the
/// original (BeoIpcML together with the original B&amp;O software on Windows).
/// </summary>
public sealed class TMLserverConfig
{
    private const string Root = @"Software\Bang & Olufsen\";

    private static readonly JsonSerializerOptions JsonOpts = new() { WriteIndented = true };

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
        var config = JsonSerializer.Deserialize<TMLserverConfig>(File.ReadAllText(FilePath), JsonOpts) ?? new TMLserverConfig();
        config.Values = new(config.Values ?? [], StringComparer.OrdinalIgnoreCase);
        config.Binaries = new(config.Binaries ?? [], StringComparer.OrdinalIgnoreCase);
        return config;
    }

    public void Save()
    {
        Directory.CreateDirectory(Path.GetDirectoryName(FilePath)!);
        lock (this)
            File.WriteAllText(FilePath, JsonSerializer.Serialize(this, JsonOpts));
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

    /// <summary>As <see cref="Attach"/>, but with the keys in HKCU as the original.</summary>
    [System.Runtime.Versioning.SupportedOSPlatform("windows")]
    public static void AttachRegistry(TMLserverSettings settings)
    {
        foreach (var keyName in new[] { TMLserverSettings.BeoLinkPC, TMLserverSettings.BeoLinkMedia })
        {
            using var key = Registry.CurrentUser.OpenSubKey(keyName);
            if (key is null)
                continue;
            foreach (var name in key.GetValueNames())
            {
                switch (key.GetValue(name))
                {
                    case int value:
                        settings.Load(keyName, name, value);
                        break;
                    case byte[] data:
                        settings.Load(keyName, name, data);
                        break;
                }
            }
        }
        settings.OnWriteInteger += (key, name, value) =>
        {
            using var regKey = Registry.CurrentUser.CreateSubKey(key);
            regKey.SetValue(name, value, RegistryValueKind.DWord);
        };
        settings.OnWriteBinary += (key, name, value) =>
        {
            using var regKey = Registry.CurrentUser.CreateSubKey(key);
            regKey.SetValue(name, value, RegistryValueKind.Binary);
        };
    }

    // "SOFTWARE\Bang & Olufsen\BeoLink PC" → "BeoLink PC".
    private static string Relative(string key)
    {
        key = key.TrimStart('\\');
        return key.StartsWith(Root, StringComparison.OrdinalIgnoreCase) ? key[Root.Length..] : key;
    }
}
