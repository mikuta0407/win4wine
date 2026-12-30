#!/usr/bin/env python3
"""Generate a registry file with Linux hardware entries for Vista Device Manager."""

import argparse
from pathlib import Path
import re
import shlex
import subprocess


# Public Windows device setup classes. The USB class is for host controllers.
# https://learn.microsoft.com/windows-hardware/drivers/install/system-defined-device-setup-classes-available-to-vendors
# https://learn.microsoft.com/windows-hardware/drivers/install/system-defined-device-setup-classes-reserved-for-system-use
CLASS_GUIDS = {
    "Processor": "{50127DC3-0F36-415E-A6CC-4CB3BE910B65}",
    "Display": "{4D36E968-E325-11CE-BFC1-08002BE10318}",
    "Net": "{4D36E972-E325-11CE-BFC1-08002BE10318}",
    "MEDIA": "{4D36E96C-E325-11CE-BFC1-08002BE10318}",
    "DiskDrive": "{4D36E967-E325-11CE-BFC1-08002BE10318}",
    "USB": "{36FC9E60-C465-11CF-8056-444553540000}",
}

PCI_CLASSES = {
    "02": "Net",
    "03": "Display",
    "0401": "MEDIA",
    "0403": "MEDIA",
    "0c03": "USB",
}

ENUM_ROOT = r"HKEY_LOCAL_MACHINE\System\CurrentControlSet\Enum\ROOT"


def read_text(path):
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def cpu_devices(proc):
    for block in read_text(proc / "cpuinfo").strip().split("\n\n"):
        fields = {}
        for line in block.splitlines():
            key, separator, value = line.partition(":")
            if separator:
                fields[key.strip()] = value.strip()
        if fields.get("processor", "").isdigit():
            name = fields.get("model name") or fields.get("Processor") or "Processor"
            yield "Processor", f"CPU_{fields['processor']}", name


def pci_devices():
    try:
        result = subprocess.run(
            ["lspci", "-mm", "-nn", "-D"], capture_output=True, check=True,
            text=True, encoding="utf-8", errors="replace", timeout=10,
        )
    except (OSError, subprocess.SubprocessError):
        return

    for line in result.stdout.splitlines():
        try:
            fields = shlex.split(line)
        except ValueError:
            continue
        if len(fields) < 4:
            continue
        address, category, vendor, model = fields[:4]
        if not re.fullmatch(r"[\da-fA-F]{4,8}:[\da-fA-F]{2}:[\da-fA-F]{2}\.[0-7]", address):
            continue
        match = re.search(r"\[([\da-fA-F]{4})\]$", category)
        if not match:
            continue
        code = match[1].lower()
        device_class = PCI_CLASSES.get(code) or PCI_CLASSES.get(code[:2])
        if device_class:
            instance = "PCI_" + re.sub(r"[:.]", "_", address).upper()
            yield device_class, instance, f"{vendor} {model}"


def disk_devices(sys):
    for entry in sorted((sys / "block").glob("*")):
        if not re.fullmatch(r"[a-zA-Z0-9_-]+", entry.name):
            continue
        model = read_text(entry / "device" / "model").strip()
        if model:
            yield "DiskDrive", f"BLOCK_{entry.name}", model


def audio_devices(proc):
    for line in read_text(proc / "asound" / "cards").splitlines():
        match = re.match(r"\s*(\d+)\s+\[[^\]]+\]:\s*(.+)", line)
        if match:
            yield "MEDIA", f"ALSA_{match[1]}", match[2]


def registry_string(value):
    value = " ".join(value.splitlines()).replace("\0", " ")
    return '"' + value.replace("\\", "\\\\").replace('"', '\\"') + '"'


def inventory_registry(devices):
    lines = ["Windows Registry Editor Version 5.00", ""]
    inventory = {(device_class, instance): label for device_class, instance, label in devices}
    for (device_class, instance), label in sorted(inventory.items()):
        lines.extend((
            f"[{ENUM_ROOT}\\W4W_{device_class.upper()}\\{instance}]",
            f'"Class"="{device_class}"',
            f'"ClassGUID"="{CLASS_GUIDS[device_class]}"',
            f'"DeviceDesc"={registry_string(label)}',
            f'"FriendlyName"={registry_string(label)}',
            '"ConfigFlags"=dword:00000000',
            "",
        ))
    return "\r\n".join(lines)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path, help="destination .reg file")
    args = parser.parse_args()

    proc = Path("/proc")
    sys = Path("/sys")
    devices = [*cpu_devices(proc), *pci_devices(), *disk_devices(sys)]
    if not any(device_class == "MEDIA" for device_class, *_ in devices):
        devices.extend(audio_devices(proc))

    with args.output.open("x", encoding="utf-16", newline="") as output:
        output.write(inventory_registry(devices))


if __name__ == "__main__":
    main()
