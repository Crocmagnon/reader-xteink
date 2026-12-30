# reader-xteink

reader-xteink is a fork of [CrossPoint Reader](https://github.com/crosspoint-reader/crosspoint-reader), the
open-source e-reader firmware, for the Xteink X4 Pro. It makes the device a client of
[reader-hub](https://github.com/Crocmagnon/reader-hub).

## What it adds to CrossPoint

- A reader-hub library screen, with reading-progress sync and background sync over Wi-Fi.
- Firmware updates over the air through reader-hub, with automatic rollback of a firmware that never paints its
  first screen.
- A link menu in the reader: a tap on a web link shows its QR code and an "Add to Readeck" button.
- A host simulator and an emulator ([eink-qemu](https://github.com/serialx/eink-qemu)) to test without a device.

Everything else is CrossPoint's firmware: EPUB reader, file formats, themes, fonts, USB Drive. The menus hide
KOReader Sync, OPDS, plugins, the library and every File Transfer mode but USB Drive, so there is no web server. The
X4 Pro build leaves out CrossPoint's Bluetooth page turner and Dessen apps, and offers the interface in French and
English only.

## Target device

The Xteink X4 Pro (`env:x4pro`, touch screen). Other boards are neither built in CI nor tested here; they may still build locally with `pio`.

## Quick start

Tasks run with [mise](https://mise.jdx.dev); PlatformIO runs in a Nix shell. The first build downloads the
toolchain and takes several minutes.

```sh
mise run build          # X4 Pro firmware, .pio/build/x4pro/firmware.bin
mise run backup-flash   # full flash backup: do this before the first flash
mise run flash          # build and flash over USB
mise run sim            # host simulator window
```

All tasks, the simulator, the emulator, flashing and the rules for contributing are in
[`docs/reader-xteink/AGENTS.md`](docs/reader-xteink/AGENTS.md).

## Reader features and user guide

The reading features come from CrossPoint. Its [repository](https://github.com/crosspoint-reader/crosspoint-reader)
has the full feature list and device support. The [user guide](USER_GUIDE.md) and the other files in
[`docs/`](docs/) describe that firmware and apply here.

## License

MIT, inherited from CrossPoint Reader. See [`LICENSE`](LICENSE).
