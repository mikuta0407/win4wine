#!/usr/bin/env python3
"""Exercise the Vista inventory generator with synthetic Linux hardware."""

from pathlib import Path
import runpy
import subprocess
import tempfile
import unittest
from unittest.mock import patch

SCRIPT = Path(__file__).resolve().parents[1] / "scripts" / "vista-device-inventory.py"
INVENTORY = runpy.run_path(str(SCRIPT))


class VistaDeviceInventoryTest(unittest.TestCase):
    def test_cpu_disk_and_audio(self):
        with tempfile.TemporaryDirectory() as directory:
            root = Path(directory)
            (root / "cpuinfo").write_text("processor : 7\nmodel name : Test CPU\n")
            (root / "asound").mkdir()
            (root / "asound" / "cards").write_text(" 2 [Test]: Test audio\n")
            disk = root / "block" / "nvme0n1" / "device"
            disk.mkdir(parents=True)
            (disk / "model").write_text("Test SSD\n")

            self.assertEqual(list(INVENTORY["cpu_devices"](root)),
                             [("Processor", "CPU_7", "Test CPU")])
            self.assertEqual(list(INVENTORY["disk_devices"](root)),
                             [("DiskDrive", "BLOCK_nvme0n1", "Test SSD")])
            self.assertEqual(list(INVENTORY["audio_devices"](root)),
                             [("MEDIA", "ALSA_2", "Test audio")])

    def test_pci_uses_numeric_classes(self):
        output = (
            '0000:01:00.0 "Display [0300]" "Vendor [0001]" "GPU [0002]"\n'
            '0000:02:00.0 "Ethernet [0200]" "Vendor" "Network"\n'
            '0000:02:00.1 "Audio [0403]" "Vendor" "Audio"\n'
            '0000:02:00.2 "USB [0c03]" "Vendor" "USB"\n'
            '0000:02:00.3 "Bridge [0604]" "Vendor" "Bridge"\n'
            'invalid "Other [0200]" "Vendor" "Unusable ID"\n'
        )
        with patch("subprocess.run", return_value=subprocess.CompletedProcess([], 0, output)):
            devices = list(INVENTORY["pci_devices"]())
        self.assertEqual([device[0] for device in devices], ["Display", "Net", "MEDIA", "USB"])
        self.assertEqual(devices[0][1], "PCI_0000_01_00_0")

    def test_registry_escapes_labels_and_limits_writes(self):
        output = INVENTORY["inventory_registry"]([
            ("Net", "PCI_0000_01_00_0", "Old label"),
            ("Net", "PCI_0000_01_00_0", 'Name "quoted" \\ path\nline'),
        ])
        self.assertEqual(output.count("[HKEY_LOCAL_MACHINE"), 1)
        self.assertIn(r"Enum\ROOT\W4W_NET\PCI_0000_01_00_0", output)
        self.assertIn(r'"FriendlyName"="Name \"quoted\" \\ path line"', output)
        self.assertNotIn("Old label", output)
        self.assertNotIn(r"Control\Class", output)
        self.assertNotIn("IconPath", output)


if __name__ == "__main__":
    unittest.main()
