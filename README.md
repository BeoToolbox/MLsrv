# MLsrv

MLsrv is the device layer for the Bang & Olufsen **BeoPort** box ("BeoLink PC 2", USB `0CD4:0101`). The box connects a PC to a Bang & Olufsen Masterlink (ML) system. MLsrv talks to it over USB: it selects sources, sets volume and sound, switches speakers and routing, and reports what happens on the link.

It is a rebuild of the Masterlink part of the original B&O program `BeoIpcML.exe`, reverse engineered from the original binary and kept as close to it as possible: the same module and class names (`TMLserverAdmin`, `TMLcentralSources`, `BOaudio`, …), the same methods, the same order of steps and the same telegrams. So every part of its behaviour can be checked against the original. Where it deviates on purpose, a comment in the code says so.

## Why this exists

The original BeoPort software runs on Windows only, and only with its own kernel driver, `beopcusb.sys` (version 3.0.0.1, from 2002). On Windows 11 on Intel/AMD PCs (x64) the original still works with the box; if all you want is BeoPlayer on such a PC, use the original. On Windows on ARM it does not: there is no ARM64 build of the driver, and Windows cannot emulate kernel drivers.

MLsrv frees the Masterlink logic from that driver and from Windows. The driver adds no protocol of its own; it only passes the USB transfers through. MLsrv therefore uses a generic USB stack instead of a B&O driver: WinUSB on Windows, libusb on Linux and macOS. It runs on Windows (x64 and ARM64), Linux (x64 and ARM64, for example a Raspberry Pi) and macOS.

In the original, the Masterlink logic is compiled into `BeoIpcML.exe`. Here it is a separate library, so that your own projects can use it, too: a home automation bridge, a web or app remote, a script on a small Linux board. Nothing of the B&O software is needed. Current uses:

| Consumer | Uses MLsrv for |
|---|---|
| [BeoControl](https://github.com/BeoToolbox/BeoControl) (`Pc2Adapter`) | PC2 device in BeoControl (TUI, Blazor, MAUI) |
| BeoPort (`BeoIpcML.exe` rebuild) | Runs the original B&O BeoPlayer software with the box on Windows on ARM |
| `BeoPort.Cli` / `beoport-cli` (this repository) | Controls the box from a terminal on any platform |

## The libraries

There are two libraries, and each comes in two forms. Both forms have the same classes and methods.

| | .NET (C#) | Native (C++) |
|---|---|---|
| **Low level** | `MLsrv.Net.dll` | `mlsrv` (`mlsrv.h`) |
| **High level** | `MLsrvControl.Net.dll` | `mlsrvcontrol` (`mlsrvcontrol.h`) |

The .NET assemblies end in `.Net` so that they cannot be mistaken for the native `mlsrv.dll`; Windows and macOS do not tell `MLsrv.dll` and `mlsrv.dll` apart. The namespaces stay `MLsrv` and `MLsrvControl`.

### Why two libraries: MLsrv and MLsrvControl

**MLsrv** is the 1:1 rebuild of the original's Masterlink units. It has the original's classes and methods and nothing else, so that every method can be compared with the original binary. That makes it exact, but not easy to use: to play radio program 12 you have to know that the original finds the radio device, calls `Activate(3)` on it and later `SendNumber(12)`, and that something must drive the timers and read the box, as the message loop of the original does.

**MLsrvControl** is a small layer on top of it for people who just want to control the box. One class, `TMLserverControl`, has one method per thing a user does: play a source, send a number, standby, volume up. Each method makes exactly the calls that the original `BeoIpcML.exe` makes when BeoPlayer sends the same command, and it owns the box thread, which drives MLsrv. It adds no behaviour of its own, and MLsrv stays untouched.

Use MLsrvControl for an application. Use MLsrv directly when you need something MLsrvControl does not offer, or when you work on the protocol; `TMLserverControl.Admin` gives you the low-level object; call it in the box thread with `TMLserverControl.Post`.

### Why .NET and native

The **.NET** libraries are for .NET programs such as BeoControl, which reference them directly. They need the .NET runtime.

The **native** libraries are the C++20 port in `cpp` (`mlsrv` and `mlsrvcontrol`): ordinary shared libraries with a C header. They need no .NET runtime on the target, and every language that can call C can use them: C, C++, Rust, Python, Go and others. A C library has no classes, so the classes appear as opaque handles and each function takes its handle as the first argument.

The command-line tool also exists in both forms: `BeoPort.Cli` (C#) runs with .NET from the source; `beoport-cli` (C++) is downloaded and runs without .NET.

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

Properties: `Connected`, `ActiveSource`, `Position`, `Volume`, `Bass`, `Treble`, `Balance`, `Loudness`, `Muted`, `LocalSelected`, `Admin`, `InvokeRequired`. Events: `ConnectedChanged`, `SourceChanged`, `SoundChanged`, `Warning`, `ThreadException`. `Post(action)` runs an action in the box thread.

There is no telegram event, as in the original: with `Debug` on, `TUSBMLproxy` writes every telegram as an `OnDebug` line `TX: … [Raw …]` or `RX: … [Raw …]` (BeoPort.Cli parses these lines).

Flashing the box (`TUSBMLproxy.Flash`, class `TBLactiveFlash`: `FlashHex`, `FlashCancel`, `OnFlashEnd`, `OnMessage`, `OnError`) is rebuilt from the original; it is reached through `Admin`.

The C interface `mlsrvcontrol.h` (C++ build) has the same functions as `mlsrvcontrol_<Method>`.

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

`mlsrv.h` has one function per public member of the public MLsrv classes, about 710, named `mlsrv_<Class>_<Member>` (`mlsrv_TMLgenericDevice_Activate`, `mlsrv_TMLgenericDevice_SendNumber`, …); properties as `_get_`/`_set_`, events as callback setters, `_Create`/`_Destroy` for every public constructor that exists in the original (plus `TMLserverSettings` and `TTimer`). The public enums and constants are there as `mlsrv_<Enum>_<Member>` and `mlsrv_<Class>_<Name>`. No exception leaves a function: a call that fails returns 0, NULL or -1 and `mlsrv_LastError` (`mlsrvcontrol_LastError`) gives the message. MLsrv has no thread of its own: every call runs in the caller's thread, and the host drives MLsrv with `mlsrv_TTimer_ProcessTimers`, `mlsrv_TTimer_get_NextDue` and `mlsrv_TUSBMLproxy_Poll`. `mlsrvcontrol` does that for you; the header comment of `mlsrv.h` has the details.

```c
#include "mlsrvcontrol.h"

mlsrv_TMLserverSettings* settings = mlsrv_TMLserverSettings_Create();
mlsrvcontrol* box = mlsrvcontrol_Create(settings, 3);
if (mlsrvcontrol_Connect(box, 5000))
{
    mlsrvcontrol_Play(box, 0x6F);   /* radio */
    mlsrvcontrol_Number(box, 12);   /* program 12 */
    mlsrvcontrol_VolumeUp(box);
}
mlsrvcontrol_Destroy(box);
mlsrv_TMLserverSettings_Destroy(settings);
```

## Repository layout

```
docs/        Protocol notes from the analysis of the original (German)
testdata/    Recorded telegrams
dotnet/
  MLsrv.Net.slnx
  src/MLsrv/            low-level library, the 1:1 rebuild (net11.0)
  src/MLsrvControl/     high-level library on top of MLsrv
  test/MLsrv.Tests/     unit tests
  tools/BeoPort.Cli/    command-line tool
cpp/                    C++20 port: mlsrv and mlsrvcontrol with C interfaces, beoport-cli, tests (CMake)
linux/                  USB setup for Linux: udev rule, install script, readme
```

## Build

You need the .NET 11 SDK.

```bash
dotnet build dotnet/MLsrv.Net.slnx
dotnet test  dotnet/MLsrv.Net.slnx
```

C++ port (CMake 3.20, a C++20 compiler; libusb-1.0 with pkg-config outside Windows):

```bash
cmake -S cpp -B cpp/build -DCMAKE_BUILD_TYPE=Release
cmake --build cpp/build
cpp/build/mlsrv_tests
```

## USB driver setup

Only one program can have the box open at a time. Quit BeoPlayer, BeoControl, or any other program that is using it first, or you will get `USB Device not found`.

### Windows (x64 and ARM64)

The box has to use the WinUSB driver that ships with Windows; it must not use the old B&O driver. Plug in the box and double-click `install-usb.cmd`; it starts `install-usb.ps1` with administrator rights and binds the box to WinUSB:

```powershell
.\install-usb.cmd
```

Both files are in the folder [`windows`](windows) and in every Windows download. [`windows/README.md`](windows/README.md) has the details.

Alternatively, by hand:

1. Plug in the box and open **Device Manager**.
2. Right-click the box and choose **Update driver** → **Browse my computer** → **Let me pick from a list**.
3. Choose **Universal Serial Bus devices** → **WinUsb Device** and confirm.

The setting belongs to that USB port. If you plug the box into another port, run the script or the steps again. Zadig did not work on Windows on ARM; this manual way did. The BeoPort setup can also do this step for you.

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

**Download (no .NET needed):** every [release](https://github.com/BeoToolbox/MLsrv/releases) has the C++ build for each platform: `MLsrv.Cpp-win-x64.zip`, `-win-arm64`, `-linux-x64`, `-linux-arm64`, `-osx-arm64`, with `beoport-cli` and the C libraries. Unpack it and run `beoport-cli`. Run the included USB setup once (see above): `install-usb.cmd` on Windows, `install-usb.sh` on Linux.

**From source (.NET 11 SDK):**

```bash
dotnet run --project dotnet/tools/BeoPort.Cli
```

**C++ build yourself** (CMake and Ninja; Visual Studio "Desktop development with C++" on Windows, `libusb-1.0-0-dev` on Linux, `brew install libusb` on macOS):

```bash
cmake -S cpp -B cpp/build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build cpp/build
```

The release builds come from the GitHub Action `.github/workflows/native-release.yml`. It runs when a tag `v*` is pushed, and it attaches the zips to the release.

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

- **.NET, with source code:** put this repository next to yours and use a `ProjectReference` to `dotnet/src/MLsrvControl/MLsrvControl.Net.csproj` (high level; it brings MLsrv with it) or to `dotnet/src/MLsrv/MLsrv.Net.csproj` (low level only).
- **.NET, without source code:** reference the built `MLsrvControl.Net.dll` and `MLsrv.Net.dll`. Also add `PackageReference LibUsbDotNet` (same version as in `MLsrv.Net.csproj`), because a loose DLL does not bring its dependencies.
- **Any other language:** take `MLsrv.Cpp-<platform>.zip` (`mlsrv` and `mlsrvcontrol` with `mlsrv.h` and `mlsrvcontrol.h`) from a release.

BeoControl does both .NET ways: they use the source when the sibling folder exists, and otherwise the DLLs they have checked in under `libs/MLsrv`. As an example of a complete integration, see `Adapters/Pc2Adapter/Pc2Device.cs` in BeoControl.

## Disclaimer

This is an independent project. It is not affiliated with or endorsed by Bang & Olufsen. Bang & Olufsen, BeoPort, BeoLink, Masterlink and BeoPlayer are trademarks of Bang & Olufsen A/S. This repository contains no B&O software.
