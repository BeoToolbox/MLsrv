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

## The libraries

There are two libraries, and each comes in two forms.

| | .NET | Native (C interface) |
|---|---|---|
| **Low level** | `MLsrv.dll` | `MLsrv.Native` (`mlsrv.h`) |
| **High level** | `MLsrvControl.dll` | planned |

### Why two libraries: MLsrv and MLsrvControl

**MLsrv** is the 1:1 rebuild of the original's Masterlink units. It has the original's classes and methods and nothing else, so that every method can be compared with the original binary. That makes it exact, but not easy to use: to play radio program 12 you have to know that the original finds the radio device, calls `Activate(3)` on it and later `SendNumber(12)`, and that all of this must run on the box thread.

**MLsrvControl** is a small layer on top of it for people who just want to control the box. One class, `TMLserverControl`, has one method per thing a user does: play a source, send a number, standby, volume up. Each method makes exactly the calls that the original `BeoIpcML.exe` makes when BeoPlayer sends the same command, and it takes care of the box thread. It adds no behaviour of its own, and MLsrv stays untouched.

Use MLsrvControl for an application. Use MLsrv directly when you need something MLsrvControl does not offer, or when you work on the protocol; `TMLserverControl.Admin` gives you the low-level object.

### Why .NET and native

The **.NET** libraries are the source: MLsrv is written in C#, and .NET programs (BeoControl, BeoPort) reference them directly. They need the .NET runtime.

The **native** builds are the same code compiled ahead of time (Native AOT) into an ordinary shared library (`MLsrv.Native.dll`, `libMLsrv.Native.so`, `.dylib`) with a C header. They need no .NET runtime on the target, and every language that can call C can use them: C, C++, Rust, Python, Go and others. A C library has no classes, so the classes appear as opaque handles and each function takes its handle as the first argument.

`BeoPort.Cli` also exists in both forms: run it with .NET from the source, or download the native build and run it without .NET.

### High-level functions (`TMLserverControl`)

| Method | What it does | Calls in MLsrv, as the original |
|---|---|---|
| `Connect(timeout)`, `Disconnect()` | Open and close the box | start and stop of `TMLserverAdmin` |
| `Play(source)` | Play a source (radio `0x6F`, CD `0x8D`, …) | `FindBySource(source).Activate(3)` |
| `Number(n)` | Program or track number | `SendNumber(n)` |
| `Key(key)` | Beo4 key to the running source | `SendKey(key)` |
| `Standby()` | Close the running source | `HardStandby(1, 1, 1)` |
| `AllStandby()` | Switch off every device on the link | `MLsystem.Standby.AllStandby()` |
| `Local(on)` | Local PC input on or off | `ActivateLocallySelected(3)` / `DeactivateLocallySelected(true)` |
| `VolumeUp()`, `VolumeDown()` | One step, unmutes the speakers | `VolumeUp` / `VolumeDn`, `SetSpeakerMute(false)` |
| `BassUp()`, `BassDown()`, `TrebleUp()`, `TrebleDown()`, `BalanceLeft()`, `BalanceRight()` | One step | `BassChange(Bass ± 1)` and so on |
| `SetLoudness(on)`, `Mute()` | Loudness, speaker mute | `LoudnessChange`, `SetSpeakerMuteNotify` |
| `SaveDefaults()` | Store the sound values as start values | `BOaudio.SaveDefaults()` |

Properties: `Connected`, `ActiveSource`, `Position`, `Volume`, `Bass`, `Treble`, `Balance`, `Loudness`, `Muted`, `LocalSelected`, `Admin`. Events: `ConnectedChanged`, `SourceChanged`, `SoundChanged`, `Warning`, `Telegram`.

```csharp
using MLsrv;
using MLsrvControl;

using var box = new TMLserverControl(new TMLserverSettings());
box.SourceChanged += (source, position) => Console.WriteLine($"source 0x{source:X2}, position {position}");
if (await box.Connect(TimeSpan.FromSeconds(5)))
{
    box.Play(0x6F);      // radio
    await Task.Delay(15000);
    box.Number(12);      // program 12
    box.VolumeUp();
}
```

Not covered by MLsrvControl: SystemConfiguration 5 and 7, where the original sends volume and mute as IR commands to the master, and the ListenIn case of the mute command.

### Low-level C interface (`mlsrv.h`)

`MLsrv.Native` exports one function per method that the original `BeoIpcML.exe` calls in the Masterlink units, about 70 in all, named after the original method (`mlsrv_Activate`, `mlsrv_SendNumber`, `mlsrv_HardStandby`, …). The internal methods (telegram processing, state machines) are not exported. Every call is posted to the box thread; callbacks arrive from it.

```c
#include "mlsrv.h"

mlsrv_admin* admin = mlsrv_Create(0, 0, 1, 1, 500, 0x29, 1, 0, 3, 1, 0, 0, 1);
mlsrv_Start(admin);
/* wait for the connected callback, then: */
mlsrv_device* radio = mlsrv_FindBySource(admin, 0x6F);
mlsrv_Activate(radio, 3);
mlsrv_SendNumber(radio, 12);
```

## Repository layout

```
docs/        Protocol notes from the analysis of the original (German)
testdata/    Recorded telegrams
dotnet/
  MLsrv.slnx
  src/MLsrv/            low-level library, the 1:1 rebuild (net11.0)
  src/MLsrvControl/     high-level library on top of MLsrv
  test/MLsrv.Tests/     unit tests
  tools/BeoPort.Cli/    command-line tool
dotnetnative/
  BeoPort.Cli/          Native AOT build of the command-line tool (links the source from dotnet/)
  MLsrv.Native/         Native AOT shared library with the C interface mlsrv.h
  out/<rid>/            build output, not checked in
linux/                  USB setup for Linux: udev rule, install script, readme
```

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
sudo sh install-usb.sh
```

The script and the rule `99-beoport.rules` are in the folder [`linux`](linux) and in every Linux download. It installs libusb with `apt-get` (Debian, Ubuntu, Raspberry Pi OS); on other distributions install libusb 1.0 yourself. [`linux/README.md`](linux/README.md) also shows the steps by hand.

Then unplug the box and plug it in again. Without the rule, only root can open the box.

> MLsrv has so far been tested with the box on Windows on ARM only. Linux and macOS are expected to work through libusb, but they have not been tested.

## BeoPort.Cli

`BeoPort.Cli` controls the box through MLsrvControl; the development commands (`/send`, `/poke`, `/ir`) go directly to MLsrv. It needs no B&O software.

**Download (no .NET needed):** every [release](https://github.com/BeoToolbox/MLsrv/releases) has a native build for each platform: `BeoPort.Cli-win-x64.zip`, `-win-arm64`, `-linux-x64`, `-linux-arm64`, `-osx-arm64`, and next to each the C library as `MLsrv.Native-<platform>.zip`. Unpack it and run `BeoPort.Cli`. On Linux, run the included `install-usb.sh` once (see above).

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
| `/standby`, `/alloff` | Active source to standby; every device on the link off |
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

- **.NET, with source code:** put this repository next to yours and use a `ProjectReference` to `dotnet/src/MLsrvControl/MLsrvControl.csproj` (high level; it brings MLsrv with it) or to `dotnet/src/MLsrv/MLsrv.csproj` (low level only).
- **.NET, without source code:** reference the built `MLsrvControl.dll` and `MLsrv.dll`. Also add `PackageReference LibUsbDotNet` (same version as in `MLsrv.csproj`), because a loose DLL does not bring its dependencies.
- **Any other language:** take `MLsrv.Native-<platform>.zip` from a release. It holds the shared library and `mlsrv.h`.

BeoControl and BeoPort do both .NET ways: they use the source when the sibling folder exists, and otherwise the DLLs they have checked in under `libs/MLsrv`. As an example of a complete integration, see `Adapters/Pc2Adapter/Pc2Device.cs` in BeoControl.

## Disclaimer

This is an independent project. It is not affiliated with or endorsed by Bang & Olufsen. Bang & Olufsen, BeoPort, BeoLink, Masterlink and BeoPlayer are trademarks of Bang & Olufsen A/S. This repository contains no B&O software.
