# BeoPort on Windows

The files in this folder set up USB access to the B&O BeoPort (USB ID `0CD4:0101`) on Windows x64 and ARM64. They come with every Windows download.

## Setup (once)

1. Quit BeoPlayer and any other program that uses the box.
2. Plug in the BeoPort.
3. Double-click **`install-usb.cmd`** and answer the Windows prompt with **Yes**.

It switches the box to the WinUSB driver that ships with Windows. Nothing is downloaded and no other driver is installed.

The setting belongs to the USB port. If you later plug the box into another port, run `install-usb.cmd` again.

| File | Purpose |
|---|---|
| `install-usb.cmd` | Double-click this. Asks for administrator rights and starts `install-usb.ps1`. |
| `install-usb.ps1` | Does the work: binds every plugged-in BeoPort to WinUSB. |

## Driver by hand

If the script fails, the Device Manager does the same:

1. Right-click the box in **Device Manager** and choose **Update driver** → **Browse my computer** → **Let me pick from a list**.
2. Choose **Universal Serial Bus devices** → **WinUsb Device** and confirm.

## Run

`BeoPort.Cli` downloads: double-click `BeoPort.Cli.exe`, or start it in a terminal. `/help` lists the commands. No .NET runtime is needed.

Only one program can have the box open at a time; otherwise you get `USB Device not found`.

More: https://github.com/BeoToolbox/MLsrv
