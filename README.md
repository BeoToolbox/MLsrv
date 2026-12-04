# MLsrv

MLsrv is the device layer for the Bang & Olufsen **BeoPort** box ("BeoLink PC 2", USB `0CD4:0101`). The box connects a PC to a Bang & Olufsen Masterlink (ML) system. MLsrv talks to it over USB: it selects sources, sets volume and sound, switches speakers and routing, and reports what happens on the link.

It is a rebuild of the Masterlink part of the original B&O program `BeoIpcML.exe`. It uses the original's module and class names (`TMLserverAdmin`, `TMLcentralSources`, `BOaudio`, …), so its behaviour can be checked against the original binary.

## Why this exists

The original BeoPort software reaches the box through its own kernel driver, `beopcusb.sys`. It is version 3.0.0.1, from 2002. There is no ARM64 build of it, and Windows cannot emulate kernel drivers. So on Windows on ARM the original software starts but never connects to the box. It has not been checked whether the old driver still loads on current x64 Windows 11.

The driver adds no protocol of its own; it only passes the USB transfers through. MLsrv therefore uses a generic USB stack instead of a B&O driver: WinUSB on Windows, libusb on Linux. It uses both through [LibUsbDotNet](https://www.nuget.org/packages/LibUsbDotNet).

In the original, the Masterlink logic is compiled into `BeoIpcML.exe`. Here it is a separate library, so that any program can use it:

| Consumer | Uses MLsrv for |
|---|---|
| [BeoControl](https://github.com/BeoToolbox/BeoControl) (`Pc2Adapter`) | PC2 device in BeoControl (TUI, Blazor, MAUI) |
| BeoPort (`BeoIpcML.exe` rebuild) | Runs the original B&O BeoPlayer software with the box |
| `BeoPort.Cli` (this repository) | Controls the box from a terminal on any platform |

## Repository layout

```
docs/        Protocol notes from the analysis of the original (German)
testdata/    Recorded telegrams
dotnet/
  MLsrv.slnx
  src/MLsrv/            the library (net11.0)
  test/MLsrv.Tests/     unit tests
  tools/BeoPort.Cli/    command-line tool
dotnetnative/
  BeoPort.Cli/          Native AOT build of the command-line tool (links the source from dotnet/)
  out/<rid>/            build output, not checked in
```

Later language versions (for example `c`, `rust`) will go next to `dotnet`.

## Build

You need the .NET 11 SDK.

```bash
dotnet build dotnet/MLsrv.slnx
dotnet test  dotnet/MLsrv.slnx
```

## USB driver setup

Only one program can have the box open at a time. Quit BeoPlayer, BeoControl, or any other program that is using it first, or you will get `USB Device not found`.

### Windows (x64 and ARM64)

The box has to use the WinUSB driver that ships with Windows; it must not use the old B&O driver.

1. Plug in the box and open **Device Manager**.
2. Right-click the box and choose **Update driver** → **Browse my computer** → **Let me pick from a list**.
3. Choose **Universal Serial Bus devices** → **WinUsb Device** and confirm.

The setting belongs to that USB port. If you plug the box into another port, repeat the steps. Zadig did not work on Windows on ARM; this manual way did. The BeoPort setup can also do this step for you.

### Linux

libusb is needed, and a udev rule so that a normal user may open the box:

```bash
sudo apt install libusb-1.0-0            # Debian/Ubuntu; other distributions: libusb1
sudo sh -c 'echo "SUBSYSTEM==\"usb\", ATTR{idVendor}==\"0cd4\", ATTR{idProduct}==\"0101\", MODE=\"0666\"" > /etc/udev/rules.d/99-beoport.rules'
sudo udevadm control --reload-rules
sudo udevadm trigger
```

Then unplug the box and plug it in again. Without the rule, only root can open the box.

> MLsrv has so far been tested with the box on Windows on ARM only. Linux and macOS are expected to work through libusb, but they have not been tested.

## BeoPort.Cli

`BeoPort.Cli` controls the box directly through MLsrv. It needs no B&O software.

**Download (no .NET needed):** every [release](https://github.com/BeoToolbox/MLsrv/releases) has a native build for each platform: `BeoPort.Cli-win-x64.zip`, `-win-arm64`, `-linux-x64`, `-linux-arm64`, `-osx-arm64`. Unpack it and run `BeoPort.Cli`. On Linux, libusb and the udev rule from above are still needed.

**From source (.NET 11 SDK):**

```bash
dotnet run --project dotnet/tools/BeoPort.Cli
```

**Native build yourself** (also needs the platform's C++ tools: Visual Studio "Desktop development with C++" on Windows, `clang` and `zlib1g-dev` on Linux):

```bash
dotnet publish dotnetnative/BeoPort.Cli -c Release -r win-arm64 -o dotnetnative/out/win-arm64
```

The native builds come from the GitHub Action `.github/workflows/native-release.yml`. It runs when a tag `v*` is pushed, and it attaches the zips to the release.

Started without arguments, it is interactive: the log is at the top and the input line at the bottom. `/help` lists the commands. With arguments, it runs each argument as a command in order and then exits:

```bash
dotnet run --project dotnet/tools/BeoPort.Cli -- "/radio" "/wait 3000" "/vol +" "/status" "/standby"
```

| Command | Purpose |
|---|---|
| `/radio`, `/cd`, `/nmusic`, `/nradio`, `/aaux`, `/source <name>` | Activate a source |
| `/standby`, `/alloff` | Active source to standby, all sources off |
| `/vol`, `/bass`, `/treble`, `/balance` `+`\|`-`\|`<n>` | Sound |
| `/loudness on\|off`, `/mute speaker\|hp on\|off` | Loudness, mute |
| `/key <code>`, `/num <n>` | Beo4 key or digits to the active source |
| `/status` | Active source, link state, node address |
| `/config` | Show or change settings, see `/help config` |
| `/log raw\|parsed\|off\|filter <text>\|save [file]` | Log output |
| `/send <hex>`, `/ir <hex>`, `/poke <hex>` | Raw telegrams (development) |

Settings are stored in `beoport.config.json` under `Bang & Olufsen/BeoPort` in the user's application data folder (`%APPDATA%` on Windows, `~/.config` on Linux).

## Compatibility mode

`TMLcentralSources.OriginalCompatibility` is **off by default**. In that case the PC follows a source change made at the master. For example, if someone switches the master from radio to CD, the PC follows to CD. Set it to `true` (`/config beoport compat on` in the CLI) to behave exactly like the original, which does not follow.

## Using MLsrv in your project

- **With source code:** put this repository next to yours and use a `ProjectReference` to `dotnet/src/MLsrv/MLsrv.csproj`.
- **Without source code:** reference the built `MLsrv.dll`. Also add `PackageReference LibUsbDotNet` (same version as in `MLsrv.csproj`), because a loose DLL does not bring its dependencies.

BeoControl and BeoPort do both: they use the source when the sibling folder exists, and otherwise the DLL they have checked in under `libs/MLsrv`. As an example of a complete integration, see `Adapters/Pc2Adapter/Pc2Device.cs` in BeoControl.

## Disclaimer

This is an independent project. It is not affiliated with or endorsed by Bang & Olufsen. Bang & Olufsen, BeoPort, BeoLink, Masterlink and BeoPlayer are trademarks of Bang & Olufsen A/S. This repository contains no B&O software.
