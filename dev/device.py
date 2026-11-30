#!/usr/bin/env python3
"""X4 Pro device commands: flash, monitor, backup-flash. Stdlib only on the host.

Detects the board before touching pio/esptool: Espressif USB Serial/JTAG is VID 303a (/dev/ttyACM*).
PORT=/dev/ttyACM1 overrides the detection. Nothing here writes to the device except `flash`.
"""
import datetime
import glob
import os
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "dev" / "out" / "device"
ESPTOOL = ".cache/platformio/packages/tool-esptoolpy/esptool.py"  # installed by the first pio build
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
                with serial.Serial(port, 115200, timeout=0.5) as s:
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
    port = find_port()
    print(f"device: X4 Pro on {port}")
    if cmd == "flash":
        run(SHELL + ["pio", "run", "-e", "x4pro", "-t", "upload", "--upload-port", port])
    elif cmd == "monitor":
        run(SHELL + ["python3", "dev/device.py", "_monitor", port])
    else:
        OUT.mkdir(parents=True, exist_ok=True)
        dest = OUT / f"flash-{datetime.date.today().isoformat()}.bin"
        if dest.exists():
            die(f"{dest} exists; move it first (never overwrite a backup)")
        if not (ROOT / ESPTOOL).exists():
            die(f"{ESPTOOL} missing: run 'mise run build' once, pio downloads it")
        print(f"device: reading 16 MB flash to {dest} (about 3 min at 921600 baud)")
        rc = subprocess.call(
            SHELL + [".venv/bin/python", ESPTOOL, "--chip", "esp32s3", "--port", port, "--baud", "921600",
                     "read_flash", "0", hex(FLASH_SIZE), str(dest)], cwd=ROOT)
        if rc:
            dest.unlink(missing_ok=True)
        sys.exit(rc)


if __name__ == "__main__":
    main()
