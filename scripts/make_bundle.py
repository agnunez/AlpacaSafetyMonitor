"""Build the release flash bundle (zip) from the current esp32dev build.

Usage (from the repo root):
    ~/.platformio/penv/Scripts/python.exe scripts/make_bundle.py [--guide path/to/guide.pdf]

Creates alpaca_observatory_v<FW_VERSION>.zip in the repo root containing bootloader.bin,
partitions.bin, boot_app0.bin, firmware.bin (web UI embedded), a merged image for a fresh
install at 0x0, the Spanish installation guide (PDF), FLASHING.txt and SHA-256 sums.

Runs `pio run -e esp32dev` first (a no-op when the build is current; PlatformIO decides by
content), so the bundle always contains a build of the current tree. A file-date check was
used before, but a git checkout touches dates without changing content and made it refuse.
"""
import datetime
import hashlib
import os
import re
import shutil
import subprocess
import sys
import zipfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILD = os.path.join(ROOT, ".pio", "build", "esp32dev")
PKG = os.path.join(os.path.expanduser("~"), ".platformio", "packages")
BOOT_APP0 = os.path.join(PKG, "framework-arduinoespressif32", "tools", "partitions", "boot_app0.bin")
ESPTOOL = os.path.join(PKG, "tool-esptoolpy", "esptool.py")
GUIDE = os.path.join(ROOT, "Instalacion_Alpaca32_Observatorio.pdf")
PIO_CANDIDATES = [os.path.join(os.path.dirname(sys.executable), "pio.exe"),
                  os.path.join(os.path.dirname(sys.executable), "pio"), "pio"]

IMAGES = [("bootloader.bin", 0x1000), ("partitions.bin", 0x8000),
          ("boot_app0.bin", 0xE000), ("firmware.bin", 0x10000)]


def fail(msg):
    sys.exit("make_bundle: " + msg)


def main():
    global GUIDE
    if "--guide" in sys.argv:
        GUIDE = os.path.abspath(sys.argv[sys.argv.index("--guide") + 1])
    version = re.search(r'FW_VERSION\s+"([^"]+)"',
                        open(os.path.join(ROOT, "include", "version.h")).read()).group(1)
    pio = next((c for c in PIO_CANDIDATES if os.path.isfile(c) or shutil.which(c)), None)
    if pio is None:
        fail("pio not found (run this script with the PlatformIO python, or put pio on PATH)")
    if subprocess.run([pio, "run", "-e", "esp32dev", "-d", ROOT]).returncode != 0:
        fail("build failed")
    for f in ("bootloader.bin", "partitions.bin", "firmware.bin"):
        if not os.path.isfile(os.path.join(BUILD, f)):
            fail("missing " + f)
    if not os.path.isfile(GUIDE):
        fail("missing " + GUIDE)

    try:
        rev = subprocess.run(["git", "-C", ROOT, "rev-parse", "--short", "HEAD"],
                             capture_output=True, text=True, check=True).stdout.strip()
        dirty = subprocess.run(["git", "-C", ROOT, "status", "--porcelain", "--untracked-files=no"],
                               capture_output=True, text=True, check=True).stdout.strip()
        rev += "-dirty" if dirty else ""
    except Exception:
        rev = "unknown"

    name = "alpaca_observatory_v%s" % version
    out_dir = os.path.join(ROOT, ".pio", "flashbundle", name)
    shutil.rmtree(out_dir, ignore_errors=True)
    os.makedirs(out_dir)
    for f, _off in IMAGES:
        src = BOOT_APP0 if f == "boot_app0.bin" else os.path.join(BUILD, f)
        shutil.copyfile(src, os.path.join(out_dir, f))
    shutil.copyfile(GUIDE, os.path.join(out_dir, "Instalacion_Alpaca32_Observatorio.pdf"))

    merged = "%s_full_0x0.bin" % name
    cmd = [sys.executable, ESPTOOL, "--chip", "esp32", "merge_bin", "-o", os.path.join(out_dir, merged),
           "--flash_mode", "dio", "--flash_freq", "40m", "--flash_size", "4MB"]
    for f, off in IMAGES:
        cmd += ["0x%x" % off, os.path.join(out_dir, f)]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)

    files = [f for f, _ in IMAGES] + [merged]
    sums = ["%s  %s" % (hashlib.sha256(open(os.path.join(out_dir, f), "rb").read()).hexdigest(), f)
            for f in sorted(files)]
    flashing = FLASHING.format(version=version, rev=rev, date=datetime.date.today().isoformat(),
                               merged=merged, sums="\n".join(sums))
    with open(os.path.join(out_dir, "FLASHING.txt"), "w", newline="\r\n") as f:
        f.write(flashing)

    zpath = os.path.join(ROOT, name + ".zip")
    with zipfile.ZipFile(zpath, "w", zipfile.ZIP_DEFLATED) as z:
        for f in sorted(os.listdir(out_dir)):
            z.write(os.path.join(out_dir, f), arcname="%s/%s" % (name, f))
    print("bundle: %s (%d KB, from %s)" % (os.path.relpath(zpath, ROOT), os.path.getsize(zpath) // 1024, rev))


FLASHING = """AlpacaSafetyRoR firmware {version} - flash bundle
Built {date} from {rev} (espressif32@6.4.0, Arduino core 2.0.x)
Board: ESP32 DevKit V1 (esp32doit-devkit-v1), 4 MB flash, DIO, 40 MHz

The web UI (English / Spanish) is embedded in firmware.bin: there is no spiffs.bin
any more. Settings live in SPIFFS (/config.json) and NVS and are created on first boot.

FILES
  bootloader.bin   -> 0x1000
  partitions.bin   -> 0x8000
  boot_app0.bin    -> 0xe000
  firmware.bin     -> 0x10000
  {merged} -> 0x0  (the four above merged)
  Instalacion_Alpaca32_Observatorio.pdf  (installation guide, Spanish)

A) FRESH INSTALL
  esptool.py --chip esp32 erase_flash
  esptool.py --chip esp32 --baud 921600 write_flash 0x0 {merged}
  (or a browser flasher such as https://espressif.github.io/esptool-js/ at offset 0x0)
  !! The merged image also blanks the NVS area (0x9000): stored WiFi networks, API key,
  !! MQTT/AP passwords and the dome UniqueID are erased. erase_flash also clears SPIFFS.

B) UPGRADE OVER USB, KEEPING ALL SETTINGS (NVS and SPIFFS)
  esptool.py --chip esp32 --baud 921600 --before default_reset --after hard_reset \\
    write_flash -z --flash_mode dio --flash_freq 40m --flash_size 4MB \\
    0x1000 bootloader.bin 0x8000 partitions.bin 0xe000 boot_app0.bin 0x10000 firmware.bin

C) UPGRADE OVER THE NETWORK (device already running 2.x)
  Web UI -> OTA tab -> Firmware image: upload firmware.bin. This also updates the web UI.
  Settings are kept. No filesystem image is needed.
  After the update press Ctrl+Shift+R once in the browser (2.1.0 let browsers cache the
  old UI files for up to one hour).

AFTER FLASHING
  - Setup AP SSID = hostname; password "alpaca-setup" on fresh devices.
    Open http://192.168.4.1/setup ; the EN/ES switch is in the page header.
  - Dome tab: choose the driver type (H-bridge or gate kit); the roof stays in
    Error "unconfigured" until you do. For NC endstop switches to GND leave
    "active LOW" unticked.
  - Bench-test with the motor disconnected first (docs/hardware/HARDWARE.md).
  - ConformU 4.0: 0 issues for all three devices, on a bare board only (no sensors, no roof driver).
    Repeat it with your sensors and roof hardware connected.

SHA-256
{sums}
"""

if __name__ == "__main__":
    main()
