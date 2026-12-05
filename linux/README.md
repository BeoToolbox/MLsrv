# BeoPort on Linux

The files in this folder set up USB access to the B&O BeoPort (USB ID `0cd4:0101`). They come with every Linux download of `BeoPort.Cli` and `MLsrv.Native`.

| File | Purpose |
|---|---|
| `install-usb.sh` | One-time setup: installs libusb and the udev rule |
| `99-beoport.rules` | udev rule that lets a normal user open the box, not only root |

## Setup

Run this once, in the folder you unpacked:

```bash
sudo sh install-usb.sh
```

Then unplug the BeoPort and plug it in again.

The script uses `apt-get`, so it fits Debian, Ubuntu and Raspberry Pi OS. On other distributions install libusb 1.0 yourself (the package is often called `libusb1`); the script still installs the rule.

## Run

```bash
chmod +x BeoPort.Cli
./BeoPort.Cli
```

`/help` lists the commands. No .NET runtime is needed.

## By hand, without the script

```bash
sudo apt install libusb-1.0-0
sudo cp 99-beoport.rules /etc/udev/rules.d/
sudo udevadm control --reload-rules
sudo udevadm trigger
```

## Notes

- Only one program can open the box at a time.
- MLsrv has so far been tested with the box on Windows on ARM only. Linux is expected to work through libusb, but it has not been tested.
- Full documentation: <https://github.com/BeoToolbox/MLsrv>
