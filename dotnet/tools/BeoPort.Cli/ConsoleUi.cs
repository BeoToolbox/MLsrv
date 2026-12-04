using System.Runtime.InteropServices;
using System.Text;

/// <summary>
/// Console layout with ANSI sequences: log in a scroll region at the top, status line and input line fixed at the
/// bottom. Without a terminal (output redirected, commands as arguments) plain line output.
/// </summary>
sealed class ConsoleUi
{
    private const string Prompt = "> ";
    private readonly object sync = new();
    private readonly List<string> history = [];
    private readonly StringBuilder input = new();
    private int cursor;
    private int height, width;
    private string status = "";

    public ConsoleUi(bool interactive)
    {
        Interactive = interactive && !Console.IsInputRedirected && !Console.IsOutputRedirected && EnableAnsi();
        if (Interactive)
            Layout();
    }

    /// <summary>Split screen with input line; false = plain line output.</summary>
    public bool Interactive { get; }

    /// <summary>All further output is also written here (/log save).</summary>
    public TextWriter? File { get; set; }

    /// <summary>Line into the log region; color as ANSI code (e.g. "32" green), null = default.</summary>
    public void WriteLine(string text, string? color = null)
    {
        lock (sync)
        {
            File?.WriteLine(text);
            if (!Interactive)
            {
                Console.WriteLine(text);
                return;
            }
            CheckSize();
            var line = color is null ? text : $"\e[{color}m{text}\e[0m";
            Console.Write($"\e[{height - 2};1H\n{line}\e[K");
            DrawInput();
        }
    }

    /// <summary>Text of the status line above the input.</summary>
    public void SetStatus(string text)
    {
        lock (sync)
        {
            status = text;
            if (Interactive)
                DrawInput();
        }
    }

    public void Clear()
    {
        lock (sync)
        {
            if (Interactive)
                Layout();
        }
    }

    /// <summary>Read one input line with editing, history (↑/↓) and completion (Tab); null at Ctrl+C or end of input.</summary>
    public string? ReadLine(Func<string, IEnumerable<string>> complete)
    {
        if (!Interactive)
            return Console.ReadLine();
        Console.TreatControlCAsInput = true;
        var index = history.Count;
        while (true)
        {
            var key = Console.ReadKey(true);
            lock (sync)
            {
                switch (key.Key)
                {
                    case ConsoleKey.Enter:
                        var line = input.ToString();
                        input.Clear();
                        cursor = 0;
                        if (line.Trim().Length > 0 && (history.Count == 0 || history[^1] != line))
                            history.Add(line);
                        DrawInput();
                        return line;
                    case ConsoleKey.C when key.Modifiers.HasFlag(ConsoleModifiers.Control):
                        return null;
                    case ConsoleKey.Backspace when cursor > 0:
                        input.Remove(--cursor, 1);
                        break;
                    case ConsoleKey.Delete when cursor < input.Length:
                        input.Remove(cursor, 1);
                        break;
                    case ConsoleKey.LeftArrow when cursor > 0:
                        cursor--;
                        break;
                    case ConsoleKey.RightArrow when cursor < input.Length:
                        cursor++;
                        break;
                    case ConsoleKey.Home:
                        cursor = 0;
                        break;
                    case ConsoleKey.End:
                        cursor = input.Length;
                        break;
                    case ConsoleKey.Escape:
                        input.Clear();
                        cursor = 0;
                        break;
                    case ConsoleKey.UpArrow when index > 0:
                        SetInput(history[--index]);
                        break;
                    case ConsoleKey.DownArrow when index < history.Count:
                        SetInput(++index < history.Count ? history[index] : "");
                        break;
                    case ConsoleKey.Tab:
                        Complete(complete);
                        break;
                    default:
                        if (!char.IsControl(key.KeyChar))
                            input.Insert(cursor++, key.KeyChar);
                        break;
                }
                DrawInput();
            }
        }
    }

    /// <summary>Reset the scroll region and leave the cursor below the log.</summary>
    public void Close()
    {
        lock (sync)
        {
            if (Interactive)
                Console.Write($"\e[r\e[{height};1H\e[2K");
            File?.Dispose();
            File = null;
        }
    }

    private void SetInput(string text)
    {
        input.Clear().Append(text);
        cursor = input.Length;
    }

    // Complete the word in front of the cursor; with several candidates show them and fill the common prefix.
    private void Complete(Func<string, IEnumerable<string>> complete)
    {
        var text = input.ToString(0, cursor);
        var start = text.LastIndexOf(' ') + 1;
        var word = text[start..];
        var candidates = complete(text).Where(c => c.StartsWith(word, StringComparison.OrdinalIgnoreCase)).Distinct().ToList();
        if (candidates.Count == 0)
            return;
        var prefix = candidates.Aggregate((a, b) => new string(a.TakeWhile((c, i) => i < b.Length && char.ToLowerInvariant(b[i]) == char.ToLowerInvariant(c)).ToArray()));
        if (candidates.Count == 1)
            prefix += " ";
        else if (prefix.Length == word.Length)
        {
            File?.WriteLine(string.Join("  ", candidates));
            Console.Write($"\e[{height - 2};1H\n\e[90m{string.Join("  ", candidates)}\e[0m\e[K");
        }
        input.Remove(start, word.Length).Insert(start, prefix);
        cursor = start + prefix.Length;
    }

    private void Layout()
    {
        height = Console.WindowHeight;
        width = Console.WindowWidth;
        Console.Write($"\e[2J\e[1;{height - 2}r");
        DrawInput();
    }

    private void CheckSize()
    {
        if (Console.WindowHeight != height || Console.WindowWidth != width)
            Layout();
    }

    // Status line (inverse) and input line; with a long input only its end is visible.
    private void DrawInput()
    {
        var bar = (" " + status).PadRight(width);
        if (bar.Length > width)
            bar = bar[..width];
        var room = Math.Max(1, width - Prompt.Length - 1);
        var offset = Math.Max(0, cursor - room);
        var shown = input.ToString(offset, Math.Min(input.Length - offset, room));
        Console.Write($"\e[{height - 1};1H\e[7m{bar}\e[0m\e[{height};1H\e[2K\e[1m{Prompt}\e[0m{shown}\e[{height};{Prompt.Length + cursor - offset + 1}H");
    }

    // Windows: switch on ANSI processing of the console (Windows Terminal does it itself, conhost not always).
    private static bool EnableAnsi()
    {
        if (!OperatingSystem.IsWindows())
            return true;
        var handle = GetStdHandle(-11);
        return GetConsoleMode(handle, out var mode) && SetConsoleMode(handle, mode | 0x0004);
    }

    [DllImport("kernel32.dll")]
    private static extern nint GetStdHandle(int handle);

    [DllImport("kernel32.dll")]
    private static extern bool GetConsoleMode(nint handle, out uint mode);

    [DllImport("kernel32.dll")]
    private static extern bool SetConsoleMode(nint handle, uint mode);
}
