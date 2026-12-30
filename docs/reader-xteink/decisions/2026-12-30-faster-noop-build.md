# Cache what PlatformIO and SCons compute again at every build

Date: 2026-12-30 · Status: accepted

## Context

`mise run build` took 39.5 s with nothing to compile (issue #106). No step of it rebuilds anything: the firmware is
not linked again. The time goes to Python code that repeats the same work (profile of SCons, pioarduino
platformio-core 6.1.19, SCons 4.8.1):

- `LibBuilderBase.build()` (PlatformIO) walks the whole dependency tree of a library each time another library
  depends on it: 9,513 calls for about 60 libraries, 11 s.
- The library dependency finder (mode `chain`) resolves the same symbolic links and lists the same include directories
  thousands of times: 10 s.
- `FileFinder.filedir_lookup()` (SCons) looks for the directory of each `#include <dir/file.h>` in every include
  directory, again for each library: 11 million calls, 5.5 s.

## Decision

`dev/faster_scons.py`, a PlatformIO `pre:` script, puts a cache in front of these four functions, in memory and for
one build. `[reader_xteink_slim]` in `platformio.ini` loads it, so upstream's lines do not change. SCons still scans
every source and header at every build, and decides alone what to rebuild.

With nothing to compile: 39.5 s before, 13.4 s after. After a change to one `.cpp` file: 60 s before, 34 s after, of
which the link takes 18 s.

Checked with and without the script: a change to a `.cpp`, a `.h`, a translation, a library source, a library header
and a build flag recompiles the same files and gives the same `firmware.bin`, byte for byte.

The script replaces functions of PlatformIO, whose version is pinned (`nix/flake.nix`, `ci.yml`). When that version
changes, check the script again: if a function is gone, the build stops with an error. To rule the script out, remove
its line from `platformio.ini`.

## Rejected options

- **SCons's `--implicit-cache`.** 39.5 s to 30.2 s, or 9.3 s together with the script, but it can leave an old
  firmware: a header added to the SDK in front of another one of the same name recompiled nothing.
- **`lib_ldf_mode = off`** (not tried). Every library would have to be listed by hand, and upstream adds some.
- **`PLATFORMIO_OFFLINE=1`.** No gain.
- **Turn off Python's garbage collector.** Less than 1 s.
- **A faster link.** No debug information saves 2 s and breaks crash decoding; no map file saves nothing.
