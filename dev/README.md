# dev/

Our development tooling for reader-xteink. Index of tasks, filled as they land.

- `shell.nix`: native toolchain for the simulator. `sim.py`: simulator runner. `scenarios/`: simulator scripts. `sd/`: SD card content copied fresh for each run.
- `emu.py`: eink-qemu runner (install, window, smoke, compare). `emu-steps/`: emulator step files. `opds/`: static OPDS catalogue served to the simulator.
- `device.py`: flash, monitor and backup-flash for the X4 Pro (detects the USB port first).
