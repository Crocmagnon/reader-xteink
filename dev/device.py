#!/usr/bin/env python3
"""X4 Pro device commands: flash, monitor, backup-flash. Stdlib only on the host.

Detects the board before touching pio/esptool: Espressif USB Serial/JTAG is VID 303a (/dev/ttyACM*).
PORT=/dev/ttyACM1 overrides the detection. Nothing here writes to the device except `flash`.
"""
import datetime
import glob
import json
import os
import struct
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "dev" / "out" / "device"
ESPTOOL = ".cache/platformio/packages/tool-esptoolpy/esptool.py"  # installed by the first pio build
# On the X4 Pro esptool's flasher stub stalls after 8 KB, so every command talks to the ROM loader (--no-stub),
# and the firmware is not written through `pio run -t upload`, which always loads the stub.
ESPTOOL_CMD = [".venv/bin/python", ESPTOOL, "--chip", "esp32s3", "--no-stub"]
SHELL = ["mise", "run", "shell", "--"]
FLASH_SIZE = 0x1000000  # 16 MB


def die(msg: str) -> None:
    print(f"device: {msg}", file=sys.stderr)
    sys.exit(1)


def find_port() -> str:
    port = os.environ.get("PORT")
    if port:
        if not os.path.exists(port):
            die(f"PORT={port} does not exist")
        return port
    for dev in sorted(glob.glob("/dev/ttyACM*")):
        try:
            vid = (Path("/sys/class/tty") / Path(dev).name / "device" / ".." / "idVendor").read_text().strip()
        except OSError:
            continue
        if vid == "303a":
            return dev
    die(
        "no X4 Pro found on USB (no Espressif 303a serial port in /dev/ttyACM*). Check:\n"
        "  - the USB-C cable carries data (not charge-only), plugged straight in\n"
        "  - the device is awake (press Power) and in normal mode, not in USB Drive mode\n"
        "    (File Transfer > USB Drive); USB Serial/JTAG is the default, leaving USB Drive reboots into it\n"
        "  - 'ls /dev/ttyACM*' and 'dmesg | tail' show a port; you may need the dialout/uucp group\n"
        "  - a USB-locked unit needs the Xteink Unlocker first (see docs/reader-xteink/AGENTS.md)\n"
        "  - another port? PORT=/dev/ttyACM1 mise run <task>"
    )


def check_access(port: str) -> None:
    if not os.access(port, os.R_OK | os.W_OK):
        die(f"cannot open {port}: permission denied; on Arch add yourself to the uucp group "
            "(sudo usermod -aG uucp $USER), then log out and in")


def check_backup() -> None:
    if os.environ.get("SKIP_BACKUP") == "1":
        return
    if not any(f.stat().st_size == FLASH_SIZE for f in OUT.glob("flash-*.bin")):
        die("no full flash backup (dev/out/device/flash-*.bin of 16777216 bytes): run "
            "'mise run backup-flash' first, or SKIP_BACKUP=1 to flash without one")


def partitions(table: bytes) -> list[tuple[int, int, int, int]]:
    """(type, subtype, offset, size) of each entry of a built partition table (partitions.bin)."""
    entries = []
    for i in range(0, len(table) - 31, 32):
        magic, ptype, subtype, offset, size = struct.unpack_from("<HBBII", table, i)
        if magic != 0x50AA:  # 0xEBEB (MD5 entry) or 0xFFFF end the table
            break
        entries.append((ptype, subtype, offset, size))
    return entries


def flash_images() -> list[tuple[int, str]]:
    """What `pio run -t upload` writes, from pio's own metadata (build dir, framework, partition table), as
    (offset, path). Refuses an image over the NVS: it holds the device secret (lib/DeviceSecret)."""
    out = subprocess.run(SHELL + ["pio", "project", "metadata", "-e", "x4pro", "--json-output"], cwd=ROOT,
                         capture_output=True, text=True)
    lines = [l for l in out.stdout.splitlines() if l.startswith("{")]
    if out.returncode or not lines:
        die(f"pio project metadata failed:\n{out.stderr}")
    env = json.loads(lines[-1])["x4pro"]
    images = [(int(i["offset"], 16), i["path"]) for i in env["extra"]["flash_images"]]
    table = next((p for _, p in images if Path(p).name == "partitions.bin"), None)
    if not table:
        die(f"no partitions.bin among pio's flash images: {images}")
    entries = partitions(Path(table).read_bytes())
    app = next((offset for ptype, _, offset, _ in entries if ptype == 0), None)
    nvs = [(offset, offset + size) for ptype, subtype, offset, size in entries if (ptype, subtype) == (1, 2)]
    if app is None or not nvs:
        die(f"{table}: no app or no NVS partition")
    images.append((app, str(Path(env["prog_path"]).with_suffix(".bin"))))
    for offset, path in images:
        end = offset + Path(path).stat().st_size
        for start, stop in nvs:
            if offset < stop and start < end:
                die(f"{path} at {offset:#x}-{end:#x} would overwrite the NVS ({start:#x}-{stop:#x})")
    return images


def run(cmd: list[str]) -> None:
    sys.exit(subprocess.call(cmd, cwd=ROOT))


def monitor(port: str) -> None:
    """Serial log to stdout and dev/out/device/monitor.log, until Ctrl-C or MONITOR_SECONDS.
    Reopens the port when the board resets (USB re-enumerates)."""
    import serial  # pyserial, from the toolchain shell

    OUT.mkdir(parents=True, exist_ok=True)
    limit = float(os.environ.get("MONITOR_SECONDS", "0"))
    end = time.time() + limit if limit else None
    with open(OUT / "monitor.log", "ab") as log:
        while end is None or time.time() < end:
            try:
                s = serial.Serial(None, 115200, timeout=0.5)
                s.port = port
                # Linux opens the port with DTR and RTS raised, and RTS alone resets the board: drop RTS first.
                s.dtr, s.rts = True, False
                with s:
                    s.dtr = False
                    while end is None or time.time() < end:
                        data = s.read(4096)
                        if data:
                            sys.stdout.buffer.write(data)
                            sys.stdout.buffer.flush()
                            log.write(data)
                            log.flush()
            except (serial.SerialException, OSError):
                time.sleep(0.5)  # ponytail: retries until MONITOR_SECONDS or Ctrl-C if the board is unplugged


def main() -> None:
    cmd = sys.argv[1] if len(sys.argv) > 1 else ""
    if cmd == "_monitor":  # runs inside the toolchain shell, where pyserial exists
        try:
            monitor(sys.argv[2])
        except KeyboardInterrupt:
            pass
        return
    if cmd not in ("flash", "monitor", "backup"):
        die("usage: device.py flash|monitor|backup")
    if cmd == "flash":
        check_backup()  # before detection: the refusal does not depend on the device
    port = find_port()
    check_access(port)
    print(f"device: X4 Pro on {port}")
    if cmd == "flash":
        if subprocess.call(SHELL + ["pio", "run", "-e", "x4pro"], cwd=ROOT):
            die("build failed")
        args = [a for offset, path in flash_images() for a in (hex(offset), path)]
        run(SHELL + ESPTOOL_CMD + ["--port", port, "write-flash", "--flash-mode", "dio", "--flash-size", "16MB", *args])
    elif cmd == "monitor":
        run(SHELL + ["python3", "dev/device.py", "_monitor", port])
    else:
        OUT.mkdir(parents=True, exist_ok=True)
        dest = OUT / f"flash-{datetime.datetime.now():%Y%m%d-%H%M%S}.bin"
        if dest.exists():
            die(f"{dest} exists; move it first (never overwrite a backup)")
        print(f"device: reading 16 MB flash to {dest} (about 2.5 min)")
        rc = subprocess.call(
            SHELL + ESPTOOL_CMD + ["--port", port, "read-flash", "0", hex(FLASH_SIZE), str(dest)], cwd=ROOT)
        size = dest.stat().st_size if dest.exists() else 0
        if not rc and size != FLASH_SIZE:
            print(f"device: backup is {size} bytes, expected {FLASH_SIZE}", file=sys.stderr)
            rc = 1
        if rc:
            dest.unlink(missing_ok=True)
        sys.exit(rc)


if __name__ == "__main__":
    main()
