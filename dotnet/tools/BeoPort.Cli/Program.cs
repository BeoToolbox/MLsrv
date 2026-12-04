// Development tool: operates the box directly via the device layer (MLsrv), without BeoIpc.
// Without arguments interactive (log at the top, input at the bottom); otherwise every argument is a command, run in
// order, then the program ends. Example: BeoPort.Cli "/radio" "/wait 3000" "/status"
var ui = new ConsoleUi(args.Length == 0);
var commands = new Commands(ui);

if (args.Length > 0)
{
    foreach (var arg in args)
    {
        commands.Execute(arg);
        if (commands.Exit)
            break;
    }
}
else
{
    commands.EnsureStarted();
    ui.WriteLine("BeoPort.Cli – /help lists the commands", "1");
    while (!commands.Exit && ui.ReadLine(commands.Complete) is { } line)
        commands.Execute(line);
}

commands.Stop();
ui.Close();
