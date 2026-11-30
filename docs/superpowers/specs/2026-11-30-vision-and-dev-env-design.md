# reader-xteink: vision and development environment

## Intent

reader-xteink is the X4 Pro client of reader-hub (`Crocmagnon/reader-hub`), the third project of
its spec (`docs/superpowers/specs/2026-11-28-reader-hub-design.md` there): a maintained fork of
CrossPoint Reader, as `Crocmagnon/reader-kobo` is the Kobo client forked from Plato. Upstream
CrossPoint closed new network connectors (`SCOPE.md`, "Temporarily Closed Areas"), so the reader-hub
connector lives in this fork for good.

Gabriel has not received the Xteink X4 Pro yet and does not know CrossPoint. This first design does
two things: it writes the vision down, and it sets up a development environment in which an agent
can build the firmware, see the screen and act on it without the device, so that work can start
before the device arrives and continue on it afterwards.

## Vision (the product, built in later milestones)

How Gabriel will use it: reading in short bursts, a few pages at a time while waiting in a queue,
instead of taking the phone out. It complements the Kobo Libra H2O, which stays the main reader.

- **His reader-hub documents on the device**, as reader-hub defines them: collections, groups,
  display order, the same manifest as the Kobo client. No other source of documents is needed.
- **Positions synced with reader-hub**, in its position format (spine index, fraction of the spine
  document's text), so that the Kobo and the X4 Pro resume each other's reading. The normative text
  count, deferred until now, is validated on CrossPoint's engine (reader-hub spec, "Positions").
- **Resuming is what matters most**: taking the device out of the pocket goes straight back to the
  page being read, with no menu and no network wait. Browsing collections is secondary.
- **Everything reads offline.** In a queue there is usually no known Wi-Fi: documents are already on
  the SD card, and a sync never blocks reading.
- **Sync happens at home on Wi-Fi, or through the phone's hotspot**, which is not always available.
  A likely routine: sync in the morning before leaving. Frequent sync is more comfortable but costs
  battery; Gabriel wants a few days of battery life. Scheduled syncs, or "sync every N minutes while
  charging", are ideas to keep in mind and decide with real battery figures, later.
- **Battery life is a fork concern.** No published figure exists for CrossPoint on the X4 Pro.
  Stock firmware with the light off lasts about a week at two hours of reading a day. CrossPoint has
  a known sleep drain on the X4 Pro, about 1.5 to 2 % per hour (upstream issue #2857, open; the
  probable fix, PR #3340, which shuts the SD card down before deep sleep, was closed unmerged; the
  "None" or "Dark" sleep screen avoids it), and no light sleep between page turns (only a CPU
  downclock after 3 s idle). Measuring on the device, then fixing the sleep drain, is likely the
  first work once the device arrives. Upstream's sync on sleep (#4531, for KOSync) is the natural
  moment for the reader-hub sync and a model for it.
- **Anti-goals**: having to wait for a sync before reading; finding on the Kobo a position older
  than the one read on the X4 Pro; a battery that does not last a few days.
- The X4 Pro differs from the Kobo: a 4.3" 480×800 touch screen, two side page-turn buttons, a
  capacitive Home key, an ESP32-S3 with 8 MB PSRAM, Wi-Fi only. The library logic is the Kobo
  client's; its presentation is redesigned for this screen in the milestone that builds it.

## This milestone: a working development environment

### Goals

1. **The fork.** `Crocmagnon/reader-xteink`, a GitHub fork of `crosspoint-reader/crosspoint-reader`
   (MIT), default branch `main` created from upstream `develop` at `6b868235`, remote `upstream` for
   later merges. *(Done while writing this document, with Gabriel's approval.)*
2. **Build the firmware** for the X4 Pro (`pio run -e x4pro`) from a reproducible toolchain.
3. **Eyes and hands, three levels**, each scriptable by an agent (send keys and touches, wait for a
   log line, take a screenshot), each with one command and a short how-to:
   - **Simulator, the everyday loop**: `crosspoint-simulator` (MIT,
     `github.com/crosspoint-reader/crosspoint-simulator`) builds the firmware natively with an X4 Pro
     profile (`-DSIMULATOR_DEVICE_X4_PRO`: touch, swipe, Home key, frontlight). Driven by
     `CROSSPOINT_SIM_INPUT_SCRIPT` (keys, `TAP`, `SWIPE`, `WAIT:<regex>`, `SHOT:<path>`), headless
     where possible. Its HTTP goes through the host, so it can reach a local reader-hub.
   - **Emulator, the check of the real binary**: `eink-qemu` (`github.com/serialx/eink-qemu`,
     QEMU with an X4 Pro machine calibrated on the hardware: dual core, PSRAM, GT911 touch, RTC,
     fuel gauge, sleep; a simulated access point bridged to the host). It runs the unmodified
     `x4pro` `.bin`, headless, with step scripts (`press:`, `wait-log:`, `shot:`, `heap:`) and a
     `compare` of two builds (boot time, heap, screen diffs). Used before a release, for memory and
     sleep, which matter for battery life.
   - **The device, prepared, tested when it arrives**: flash and monitor over USB (`pio run -e
     x4pro -t upload`, `esptool --chip esp32s3`, the serial log). Screenshots and input injection on
     the device need a small debug command in the firmware (over serial), designed in a later
     milestone once the device is in hand.
4. **A smoke scenario run at all levels it can**: boot to the home screen, open a test EPUB, turn a
   page, take screenshots. It passes or fails on log lines and on-screen text
   (`WAIT:<regex>`, `CROSSPOINT_SIM_SCREEN_TEXT=1`, `wait-log:`), not on pixel comparison: screenshots
   are what the agent and Gabriel look at, not references. *(My call: pixel references break between
   levels, machines and the two possible panel controllers.)* On the simulator, the network path is
   proven with upstream code only: the OPDS browser fetches a small static OPDS feed served locally
   (`python3 -m http.server`), through the host's network. *(My call: reader-hub serves no OPDS, and
   a debug call in `src/` would grow the diff for a check the reader-hub milestone makes anyway.)*
5. **Agent instructions in the fork**: where our work lives, how to build, run, screenshot and drive
   each level, how to merge upstream. **Gabriel's decision**: in this fork his way of working replaces
   upstream's process rules ("Human ownership", "Mandatory firmware handoff", integration on
   `develop`): subagents, one draft PR per task on `main`, review then merge by the agent, hardware
   testing once the device is there. Any contribution to upstream (a PR to
   `crosspoint-reader/crosspoint-reader`) follows upstream's rules in full, process included.
   Upstream's technical guidance (`.agents/rules`, memory, HAL,
   UI) still applies. A short block at the top of `CLAUDE.md` says so and points to our guide, kept
   in its own file; the rest of `CLAUDE.md` and `.agents/` stay untouched, so upstream merges stay
   easy.

### Non-goals

- Any reader-hub feature (manifest, files, positions, library screens, sync triggers): next
  milestones, each with its own design.
- Contributing to upstream; an upstream CI or release pipeline for the fork.
- CI of our own: the smoke scenario runs locally, by hand or by an agent. *(My call: a CI needs
  cached toolchains and strict headless runs; worth it once there is reader-hub code to protect.)*
- Building eink-qemu from source when a release fits.

### Constraints

- Keep the diff with upstream small and in few files, so that merging `upstream/develop` stays easy:
  our tooling in its own directory and files where possible.
- Pin every tool we add (simulator revision, eink-qemu release with its checksum), as
  `reader-hub`'s `dev/stack` pins Readeck and Miniflux. The toolchain comes from upstream's Nix shell
  as it is (nixpkgs-unstable through its `flake.lock`, pioarduino installed by `uv` on first run):
  no flake of our own unless that shell cannot build. *(My call: our own flake would conflict at
  every upstream merge; upstream's pinning is enough for a dev environment.)*
- Linux amd64 host (Gabriel's machine); Nix is available, PlatformIO is not installed.
- Gabriel's repositories use `main` as default branch.

## Approaches considered

- **Simulator for everyday work, emulator before release, device scripts ready (picked).** The
  simulator rebuilds in seconds and talks to a local reader-hub; the emulator catches what the
  simulator fakes (memory, Wi-Fi stack, sleep); the device comes last.
- **Emulator only.** Most faithful, one tool, but every iteration builds and boots a full flash
  image: much slower for UI work.
- **Simulator only.** Fastest, but misses exactly the memory and sleep problems that decide battery
  life and stability on the device.
- For the repository: a GitHub fork renamed `reader-xteink` (picked, as for reader-kobo) rather than a
  standalone repository, to keep upstream merges simple.

## Left to the builder

- How the simulator is wired in: a committed PlatformIO env (e.g. `simulator_x4pro`) with the
  simulator as `lib_deps` pinned to a revision, following its sample `platformio.ini`; whatever
  needs patching in the simulator stays out of the firmware tree.
- How the toolchain is provided: upstream's Nix shell (`nix/`) if it gives pioarduino, SDL2 and the
  OpenSSL headers the simulator needs, extended in our files otherwise.
- Where screenshots go (git-ignored) and in which format the references are kept; BMP from the
  simulator may be converted to PNG for viewing.
- Task runner: one entry point per action (build, simulate, emulate, flash, monitor); `mise` tasks
  as in Gabriel's other repositories are the default.
- The test EPUB of the smoke scenario: one of upstream's `test/epubs` or a generated one.
