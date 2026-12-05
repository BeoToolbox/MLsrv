#!/bin/sh
# One-time USB setup for the B&O BeoPort on Linux: installs libusb and the udev rule that lets a normal user open
# the box. Run it with sudo from the folder it is in:  sudo sh install-usb.sh
set -e

if [ "$(id -u)" -ne 0 ]; then
    echo "Run this with sudo: sudo sh install-usb.sh" >&2
    exit 1
fi

if command -v apt-get >/dev/null 2>&1; then
    apt-get install -y libusb-1.0-0
else
    echo "No apt-get here: install libusb 1.0 with your package manager (often called libusb1)."
fi

cp "$(dirname "$0")/99-beoport.rules" /etc/udev/rules.d/99-beoport.rules
udevadm control --reload-rules
udevadm trigger

echo "Done. Unplug the BeoPort and plug it in again."
