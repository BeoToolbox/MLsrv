# MLsrv for .NET

.NET 11 libraries for the B&O BeoPort, the same for every platform:

| File | What it is |
|---|---|
| `MLsrvControl.Net.dll` | High level: one class, `TMLserverControl` (play, number, standby, volume, …), owns the box thread |
| `MLsrv.Net.dll` | Low level: the 1:1 rebuild of the Masterlink units of the original `BeoIpcML.exe` |
| `LibUsbDotNet*.dll` | USB access (WinUSB on Windows, libusb elsewhere) |

## Use

Reference `MLsrvControl.Net.dll` and `MLsrv.Net.dll` in your project, and add `PackageReference LibUsbDotNet` with the version that is in this zip, because a loose DLL does not bring its dependencies.

```csharp
using MLsrv;
using MLsrvControl;

using var box = new TMLserverControl(new TMLserverSettings());
if (await box.Connect(TimeSpan.FromSeconds(5)))
    box.Play(0x6F);   // radio
```

## USB setup (once)

- **Windows:** in the folder `windows`, double-click `install-usb.cmd` and answer the prompt with Yes. See `windows/README.md`.
- **Linux:** in the folder `linux`, run `sudo sh install-usb.sh`. See `linux/README.md`.
- **macOS:** `brew install libusb`.

More: https://github.com/BeoToolbox/MLsrv
