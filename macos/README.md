# BeoPort on macOS

USB access to the B&O BeoPort (USB ID `0cd4:0101`) on macOS (Apple silicon) goes through libusb. macOS needs no driver setup.

## Setup (once)

Install libusb with [Homebrew](https://brew.sh):

```bash
brew install libusb
```

## Run

`BeoPort.Cli` downloads, in the folder you unpacked:

```bash
xattr -dr com.apple.quarantine .
chmod +x BeoPort.Cli
./BeoPort.Cli
```

The first line removes the download mark; the program is not signed, so macOS would block it otherwise. `/help` lists the commands. No .NET runtime is needed.

Only one program can have the box open at a time; otherwise you get `USB Device not found`.

> Not yet tested with the box on macOS.

More: https://github.com/BeoToolbox/MLsrv
