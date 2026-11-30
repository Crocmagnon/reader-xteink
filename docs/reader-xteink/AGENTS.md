# reader-xteink agent guide

reader-xteink is a fork of CrossPoint Reader (ESP32 e-reader firmware) that becomes the Xteink X4 Pro
client of reader-hub. Read this file first; the root `CLAUDE.md` is upstream's.

## Fork rules

- Gabriel's way of working replaces upstream's process rules ("Human ownership", "Mandatory firmware
  handoff", integration on `develop`): subagents, one branch and one draft PR per task against `main`
  of `Crocmagnon/reader-xteink`, review fixes as separate commits, review then merge by the agent,
  hardware testing once the device is there.
- Any contribution to upstream (a PR to `crosspoint-reader/crosspoint-reader`) follows upstream's
  rules in full, process included. Never push to the `upstream` remote.
- Upstream's technical guidance (`.agents/rules/`, memory, HAL, UI) still applies.
- Keep the diff with upstream small. Our files: `dev/`, `mise.toml`, `docs/reader-xteink/`,
  `docs/superpowers/`; in upstream files only the top block of `CLAUDE.md`, one simulator env
  appended to `platformio.ini`, and `.gitignore` lines. Do not touch `src/`, `lib/`, `freeink-sdk/`,
  `nix/`, `.agents/` for tooling.
- Repository prose is English.

## Commands

All via `mise run <task>`. PlatformIO runs inside upstream's Nix shell (`nix develop ./nix`); the first
run creates `.venv` and downloads the ESP32 toolchain into `.cache/platformio` (long, several minutes).

- `mise run build`: build the X4 Pro firmware (`pio run -e x4pro`) to `.pio/build/x4pro/firmware.bin`.
- `mise run pio -- <args>`: any pio command in that shell, e.g. `mise run pio -- --version`.

Any git or pio call that needs the toolchain shell must go through `mise run pio` (or a task built on
it): the FHS env has no host git, and the user's gitconfig rewrites https to ssh, which the env lacks
(`mise run pio` adds nixpkgs git and sets `GIT_CONFIG_GLOBAL=/dev/null`). Keep that prefix in
`mise.toml` only.

`CLAUDE.md` is a symlink to `AGENTS.md`: the fork's top block lives in `AGENTS.md`, and upstream merge
conflicts on it will show there.

Outputs (screenshots, logs) go to the git-ignored `dev/out/`; downloads to `.cache/`.

## Simulator

(To be filled by a later task.)

## Emulator

(To be filled by a later task.)

## Device

(To be filled by a later task.)

## Merging upstream

On a branch from `main`: `git fetch upstream && git merge upstream/develop`, resolve conflicts, run
`mise run build`, open a PR against `main`.
