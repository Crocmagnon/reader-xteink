# reader-xteink: over-the-air updates through reader-hub

## Intent

Gabriel wants to update the X4 Pro's firmware without plugging it in, triggered by hand. Upstream
CrossPoint already has a manual OTA (Settings, "Check for updates"), but it installs upstream's
releases from GitHub, with no certificate check, and would replace the fork with upstream
CrossPoint. This milestone gives the fork its own releases and makes reader-hub the device's only
update source: reader-hub learns of the fork's GitHub releases, keeps a verified copy, and serves it
to the device over the TLS and token the reader-hub client already uses.

Three pieces, in build order: the fork's release pipeline (GitHub Actions), the bridge in reader-hub,
and the device side.

## Goals

- **A release pipeline** on `Crocmagnon/reader-xteink`: a tag builds the `x4pro` firmware and
  publishes a GitHub release with the `.bin` and its SHA-256.
- **Versions that stay above upstream's** after every upstream merge, so the device's 3-segment
  comparison keeps working.
- **reader-hub endpoints**, device-token authenticated: "the latest firmware for my board", and
  "download it", streamed, resumable.
- **On the device**: upstream's "Check for updates" entry and screen, with reader-hub as the source;
  current and new version, size, battery shown, confirmation, progress; the image's SHA-256 checked
  before it can boot; a boot failure of the new image rolls back to the old one.
- **Testable without the device**: the whole path in the emulator against a local reader-hub, on
  HTTPS, with a fake release.

## Non-goals

- Automatic or scheduled update checks, an "update available" badge after a sync, update at sleep.
  Manual only *(Gabriel's requirement)*; a badge is a cheap later addition (see "Later").
- Updating the Kobo (reader-kobo has no self-update; see "reader-kobo").
- Release candidates, channels, staged rollout: one device, one user.
- Downgrades over the air. Going back is the SD card update or USB (see "Recovery").
- Updating the bootloader, partition table or SD content (fonts, plugins) over the air: app slot only,
  as upstream.

## Anti-goals

- **Bricking the device.** A power cut, Wi-Fi drop, truncated download or wrong image must leave the
  device booting the old firmware. A new firmware that does not reach Home must roll back by itself.
- **Booting an image nobody verified**: one whose bytes differ from what the fork's CI built, or one
  for another board.
- **Installing upstream CrossPoint over the fork by accident** (losing the reader-hub client). The
  fork never contacts upstream's releases.
- Anything that burns eFuses (secure boot, flash encryption): irreversible, and it would lock out
  the web flasher, the SD update and upstream's tools.
- An update running while a sync runs, or a sync's heap state carried into the update.

## Constraints

- ESP32-S3, 16 MB flash, two app slots of 6.25 MiB (`partitions.csv`: `app0`/`app1`, `ota_0`/`ota_1`,
  `otadata`). Today's `x4pro` image is about 5.4 MB: about 1.1 MB of headroom, which the release
  pipeline must guard.
- TLS is wolfSSL (`freeink::SecureHttpClient`), verified against the embedded ISRG roots
  (`src/readerhub/certs.h`); production serves an RSA chain for that reason (`reader-hub.nix`,
  wolfSSL without SHA-384). The internal heap is the scarce resource: `HttpDownloader` refuses a TLS
  transfer under 40 KB free / 20 KB largest block; the emulator measured about 72 KB at the low point
  of a sync of 7 documents.
- The arduino-esp32 libraries are built with `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE=y`, and the core
  marks the running app valid at start-up unless the program overrides the weak
  `verifyRollbackLater()` (`esp32-hal-misc.c`). So rollback exists in the build but is switched off
  in practice.
- Keep the diff with upstream small (`docs/reader-xteink/AGENTS.md`): our code in our directories,
  short hunks in upstream files.
- reader-hub's layout: ports in `internal/domain`, adapters in `internal/adapters`, `cmd/` wires
  them. Its public vhost only passes `/api/v1/*` and `/healthz`, so new endpoints under `/api/v1/`
  need no Caddy change. Its `serve` is long-running; `poll` is a oneshot every minute.
- The fork has no CI. GitHub Actions on a fork are off until enabled, and upstream's workflows are in
  the tree (`release.yml` runs on any published release).

## Approaches considered

### Where the device gets the image

- **reader-hub as a bridge with a disk cache (picked).** reader-hub reads the fork's releases from
  GitHub, downloads the asset once, checks it against the release's `SHA256SUMS`, keeps it by its
  hash, and serves it with `http.ServeContent` (Range requests, so the device's `fetchResumable`
  resumes a cut download). The device speaks only to reader-hub, over the TLS and token it already
  trusts; a GitHub outage after the first download does not matter; the server never offers a file it
  has not verified.
- **reader-hub as a streaming proxy to GitHub.** No disk, but no Range unless proxied too, two hops
  per byte, a GitHub hiccup mid-download fails the device, and the server can only verify the hash
  after it has streamed the bytes on.
- **The device straight to GitHub with verified TLS** (upstream's code plus GitHub's roots). No
  server work, but the device needs more roots (DigiCert, Sectigo, and the CDN's), GitHub's
  ECDSA chains may hit wolfSSL's missing SHA-384 as Let's Encrypt's did, the release JSON is about
  32 KB to parse, and it keeps a second, unauthenticated network path on the device. Gabriel already
  suggested the bridge.

### How reader-hub learns of a release

- **On demand, when a device asks (picked, my call).** The check endpoint asks GitHub's
  `releases/latest` at most every 10 minutes (in memory in `serve`), and if the asset for the board is
  not in the cache yet, downloads and verifies it before answering. The device's check waits a few
  seconds the first time after a release; it shows "Recherche…" anyway. No new state, no new timer,
  no coupling with `poll`, and about one GitHub call per manual check, far under the unauthenticated
  limit of 60 per hour.
- **Polling from `poll`** (every minute, throttled to, say, hourly with a timestamp in SQLite). The
  file would be ready before the device asks, but it adds a table or key, a throttle and a GitHub
  call every hour for an event that happens a few times a month. Worth it only if checks become
  automatic.

### Integrity and signing

Threat model: the device verifies reader-hub's certificate against the ISRG roots and sends its
token; reader-hub verifies GitHub's certificate (Go's system roots); GitHub only accepts releases from
the fork's Actions or Gabriel's account. Who could push a bad image: someone with write access to
the GitHub repository, or with control of srv-1. Accidental damage: a truncated or corrupted file,
the wrong board's image.

- **SHA-256 end to end (picked).** CI computes the hash of the file it built and publishes it in
  `SHA256SUMS`; reader-hub checks the downloaded asset against it and hands the hash to the device;
  the device hashes the stream as it writes it and refuses to switch the boot slot on a mismatch.
  Together with what upstream already checks (chip ID, board tag, and `esp_ota_end`'s image checksum
  and appended SHA-256), this covers corruption, truncation, the wrong board and a mix-up between
  releases. It does not cover a compromised GitHub account or srv-1.
- **A detached Ed25519 signature** (public key in the firmware, signature as a release asset,
  checked on the device before switching slots). It adds protection against a compromised srv-1 only
  if the private key stays off srv-1; against a compromised GitHub account only if it also stays out
  of CI, which means Gabriel signs each release by hand. Cost: key management, a signing step, about
  50 lines on the device (wolfSSL's Ed25519, if built in). **Not now (my call)**: srv-1 compromised
  already holds the token and every document, and the GitHub account already holds the source.
  The endpoint and the device check are shaped so that a `signature` field can be added later without
  a protocol change.
- **ESP-IDF secure boot v2 / signed apps.** Burns eFuses (irreversible), needs a bootloader built
  with it, and rules out every other firmware on this device, upstream's web flasher included.
  Rejected (anti-goal).

### The device code

- **A fork-owned updater with upstream's interface (picked, my call).**
  `src/readerhub/FirmwareUpdater.{h,cpp}` exposes the methods `OtaUpdateActivity` calls on
  `OtaUpdater` (`checkForUpdate`, `isUpdateNewer`, `getLatestVersion`, `installUpdate`,
  `getProcessedSize`, `getTotalSize`), plus `getSize`. It reuses upstream's free functions
  (`board_tag::Scanner`, `firmware_flash::runningPartitionChipId`) and the reader-hub client's TLS
  setup and config. Upstream files change by a few lines: the member's type and include in
  `OtaUpdateActivity.h`, and in `OtaUpdateActivity.cpp` the size and battery lines and two error
  texts. `OtaUpdater.cpp` stays untouched, so upstream's fixes there merge cleanly (and are ported
  by hand when relevant: the install loop is about 60 duplicated lines).
- **Patching `OtaUpdater.cpp` in place**: no duplication, but hunks in both of its functions (URL,
  JSON parsing replaced, TLS setup, token, hash), in a file upstream changes often.
- **A new activity on the reader-hub screen**: more of our code, a second update screen in the
  firmware, and upstream's screen would still point at upstream's releases.

## Design

### 1. Release pipeline (fork)

- **Versioning: calendar versions, `YYYY.M.N` (my call)**, e.g. `2026.12.1` for the first release of
  December 2026, `N` counting from 1 within the month. Upstream is at `2.1.0`; a year in the major
  segment stays above it for good, needs no bump at upstream merges, still parses as three integers
  in upstream's `isUpdateNewer`, and tells Gabriel how old the firmware is. The upstream base goes in
  the release notes (`Based on CrossPoint 2.1.0, upstream/develop <sha>`). Alternatives:
  upstream's version plus a large major offset (`102.1.0`), which needs a rule at every upstream
  bump; a fourth segment (`2.1.0.3`), which the 3-segment comparison ignores.
- **Where the version comes from**: the tag. CI writes it into the git-ignored
  `platformio.local.ini` (`[crosspoint]` `version = 2026.12.1`), which `platformio.ini` loads through
  `extra_configs` after its own sections, and builds upstream's `x4pro-gh_release` env (release log
  level, no wait for USB serial). No change to `platformio.ini`. The builder checks that the
  override wins (the version in the built image, `strings`).
- **Workflow**: our own file, `.github/workflows/reader-xteink-release.yml`, on push of a tag
  `xteink-*` (upstream's tags, `2.1.0rc` and `v1.5.0`, are on `origin` too; a prefix keeps ours
  apart), on `ubuntu-latest`, with upstream's `release.yml` steps for the toolchain (setup-python, uv,
  pioarduino core, the pinned Python packages), checkout with submodules. Steps: version from the tag;
  check it matches `^\d{4}\.\d{1,2}\.\d+$` and is greater than the latest release's; build; fail if
  the image exceeds the `app0` size read from `partitions.csv`; check the board tag is in the image;
  copy to `reader-xteink-<version>-x4pro.bin`; write `SHA256SUMS` (`sha256sum` format); then
  `gh release create <tag> --title <version> --notes … <bin> SHA256SUMS`. The release appears only
  with its assets, so reader-hub never sees a release without them.
- **Upstream's workflows**: disabled on the fork with `gh workflow disable` (a repository setting, no
  file change), at least `release.yml`, `release_candidate.yml`, `release-fonts.yml` and
  `pr-firmware-links.yml`; `ci.yml` and `pr-formatting-check.yml` are Gabriel's call.
- **Cutting a release**: `git tag xteink-2026.12.1 origin/main && git push origin xteink-2026.12.1`.
  A `mise run release` task can wrap it (next number, push), builder's call.

### 2. The bridge in reader-hub

**Configuration** (optional block; absent, the endpoints answer 404 and nothing else changes):

```json
"firmware": {
  "repo": "Crocmagnon/reader-xteink",
  "asset": "reader-xteink-{version}-{board}.bin",
  "sums": "SHA256SUMS"
}
```

`api_url` (default `https://api.github.com`) exists for tests only. No GitHub token: the repository
is public and the call rate is tiny. The cache lives in `<state_dir>/firmware/` (a few MB per
release; it falls under restic with the state directory, which is acceptable, or the builder moves it
to a systemd `CacheDirectory`, which needs a nix module change at deploy time).

**Endpoints**, behind the existing `auth` (device token), for devices of client type `crosspoint`
only (a Kobo token gets 404):

- `GET /api/v1/firmware/latest?board=x4pro` → `200` with
  `{"version": "2026.12.1", "board": "x4pro", "size": 5419296, "sha256": "<hex>"}`, the newest
  release that has an asset for that board, already cached and verified. `404` when there is none
  (no release, no asset for the board). `502` when GitHub cannot be reached and nothing is cached.
  The server does not compare versions: the device does, as upstream does.
- `GET /api/v1/firmware/{sha256}` → the file, `application/octet-stream`, `ETag` = the hash, served
  with `http.ServeContent` (Range, `Content-Length`). `404` if not cached. Content-addressed, like
  `/api/v1/files/{version}`.

The device sends its version in its `User-Agent` already (`CrossPoint-ESP32-<version>`); the
server logs it with the device on each check and download, so Gabriel can see which device runs what.

**Domain and adapters**:

- `internal/domain/firmware`: types `Board` (validated name), `Version`, `Offer` (version, board,
  size, sha256); the service `Latest(ctx, board) (Offer, error)` and `Open(ctx, sha256)
  (io.ReadSeekCloser, error)`. `Latest` holds the release seen last and when, re-asks the
  `Releases` port after 10 minutes, and on a new asset streams it into the `Blobs` port and compares
  the hash with the sums before offering it; a mismatch is an error, logged, and the asset is
  dropped. Errors `ErrNoFirmware`, `ErrUpstream`.
- Ports, declared in the domain: `Releases` (`Latest(ctx) (Release, error)` with tag and assets
  by name; `Download(ctx, asset) (io.ReadCloser, error)`) and `Blobs` (`Put(io.Reader) (sha256,
  size, error)`, `Open(sha256)`).
- Adapters: `internal/adapters/github` (new: the releases API and asset download, `Accept:
  application/octet-stream`, redirects followed, bounded size); `Blobs` is the existing
  content-addressed `internal/adapters/files.Store` on another directory, reused as is; `httpapi`
  gets the two handlers; `config` the optional block. `cmd/reader-hub serve` wires them. `poll` is
  untouched.
- The device's client type: `auth` passes user and device; the handler needs the client type. The
  builder extends `Devices.DeviceUser` or adds a lookup, whichever is smaller.

### 3. The device

**Trigger and screen.** Upstream's Settings entry, "Check for updates", and its
`OtaUpdateActivity`, with `readerhub::FirmwareUpdater` as its updater *(my call: one update screen,
where users of CrossPoint look for it; the reader-hub screen keeps to documents)*. What the user sees:

1. Upstream's Wi-Fi selection (saved networks join as usual), then "Recherche de mise à jour…".
2. No reader-hub config: "reader-hub n'est pas configuré" (the same hint as the reader-hub screen).
   Up to date: upstream's "Pas de mise à jour". Unreachable or token refused: upstream's failure
   screen with the reader-hub screen's short texts ("Serveur injoignable", "Jeton refusé").
3. An update: current version, new version, size in MB, and battery percentage, then Cancel /
   Update. **Under 20 % battery the Update choice is replaced by "Batterie trop faible (charger la
   liseuse)" (my call)**: an interrupted download is harmless (below), so this only avoids a
   download that dies halfway; whether the HAL reports charging is the builder's to check, and if it
   does, charging lifts the limit.
4. Progress: upstream's bar and bytes. Back is ignored during the download (upstream's behaviour);
   upstream's `preventAutoSleep` keeps the device awake.
5. Done: upstream's "Update complete", then restart.

**The check**: `GET /api/v1/firmware/latest?board=<board_tag::boardName()>` with the token, over the
reader-hub client's `SecureHttpClient` setup (`setCACert(ROOT_CERTS)`, the SNTP wait it already does
before TLS, its timeouts), config from `/.reader-hub/config.json`. A small JSON answer, parsed with
the reader-hub client's JSON helpers. Newer means upstream's 3-segment rule; equal or older is "Pas
de mise à jour".

**The install**, as upstream's `installUpdate` with three differences:

- source `GET /api/v1/firmware/<sha256>` with the token, verified TLS, through `fetchResumable` so
  a cut connection resumes with a Range request;
- a streaming SHA-256 (mbedTLS's `mbedtls_sha256_*`, in ESP-IDF; or wolfSSL's) over every byte
  given to `esp_ota_write`; after `esp_ota_end`, a mismatch or a size different from the offer's
  means `esp_ota_abort` semantics (the slot is never set to boot) and "Fichier corrompu";
- upstream's checks kept: chip ID from the header, board tag scan, `esp_ota_end`'s own image check.

Only then `esp_ota_set_boot_partition`. Until that call the old slot stays the boot target: a power
cut, a Wi-Fi drop or Back at any earlier point leaves the device on the old firmware, with a
half-written inactive slot that the next attempt erases.

**Memory.** The update runs on its own screen, entered from Settings, never during a sync: the manual
sync runs only on the reader-hub screen and stops when it is left, and the sleep sync runs only while
going to sleep, which the update screen prevents. Nothing of the manifest is in memory. The download
streams in TLS records straight to flash (no SD file, no growing buffer). Before the download, the
updater checks `HttpDownloader::MIN_TLS_FREE_HEAP` and `MIN_TLS_MAX_ALLOC`, and fails cleanly
("Mémoire insuffisante, redémarrer et réessayer") below them. It logs the heap before, at its lowest
during, and after, as the sync does (`[RHUB]` style), for the emulator and device measurements.
Upstream's exit path (silent restart when leaving with Wi-Fi on) is kept, so a cancelled check
leaves no fragmentation behind.

**Rollback (mark valid after boot).** A fork file defines `verifyRollbackLater()` returning true, so
the core no longer marks the app valid at start-up. One hook (one line in an upstream file, where
Home is first displayed) calls `esp_ota_mark_app_valid_cancel_rollback()`. A new image that
crashes, watchdogs or resets before Home stays `PENDING_VERIFY`; at the next boot the bootloader
marks it invalid and boots the previous slot. On a normal boot (not after an OTA) the call is a
no-op. *(My call: "reached Home" is the validity test. Stricter, e.g. "a reader-hub sync succeeded",
would roll back a good firmware on a day without Wi-Fi.)* This only works if the bootloader on the
device has rollback support: the one PlatformIO flashes (`mise run flash` writes bootloader,
partition table and app) does; the X4 Pro's factory bootloader is unknown. The first USB flash on the
device installs ours; the builder adds a boot log line with the running slot and its OTA state, so the
device shows whether rollback is active.

**Recovery, when OTA itself is broken** (a firmware that reaches Home but whose update path fails):
upstream's SD update (Settings, or holding Down while pressing Power for recovery mode, `main.cpp`)
flashes a `.bin` from the card, and USB flashing with the backup stays available. The release
assets are the files for both. Documented in `docs/reader-xteink/AGENTS.md`.

### 4. Testing without the device

- **reader-hub**: unit tests of the `firmware` service with fake ports (new release, cached, hash
  mismatch, no asset for the board, GitHub down with and without cache, the 10-minute reuse); the
  `github` adapter against an `httptest` server shaped like the releases API; handler tests (auth,
  Kobo token 404, Range). An e2e test in `cmd/reader-hub` with a fake GitHub.
- **A fake release for the device**: a small fake GitHub in reader-xteink's `dev/` (Python stdlib,
  like `dev/slow_proxy.py`) serving `releases/latest`, the asset and `SHA256SUMS` from a directory;
  the local stack's reader-hub pointed at it with `firmware.api_url`. The asset is a second `x4pro`
  build with a higher version (`platformio.local.ini` override, e.g. `2099.1.1`), into its own build
  directory.
- **Emulator, the main check**: a steps file runs Settings, Check for updates, the confirmation, the
  download over HTTPS (PR #19's test CA and `dev/tlstest.go proxy` in front of the stack), the restart,
  and checks the new version on the boot screen and in the log, with heap readings. Then the failure
  cases: a corrupted asset (the device refuses, still boots the old version); a download cut by the
  slow proxy closing the connection (resume, or failure and old version); a build that aborts before
  Home (`-D` flag in our rollback file, test builds only), which must come back on the old version
  after the reset. Whether eink-qemu's flash model keeps `otadata` and the second slot across its
  restart, and runs a rollback-capable bootloader, is the builder's first thing to check; if not,
  rollback is a device-only test.
- **Simulator**: the screens only (no reader-hub config, up to date, offer, low battery, failure
  texts), if it stubs `esp_ota_*`; otherwise those screens are checked on the emulator too.
- **On the device, first** (with a full flash backup, as for any flash): one OTA to a test release
  and back by SD, the rollback test build, the heap during a real TLS download.

## reader-kobo

reader-kobo has no self-update: its design lists "client self-update" as a non-goal, and Plato forks
update by copying a release zip into `.adds/plato` over USB (thataboy's README); it has no CI either.
Nothing to reuse. The endpoint is keyed by board and client type, so a Kobo bundle could be served the
same way later (board `kobo`, an asset pattern per board), without a protocol change; KoboRoot.tgz
installation on the Kobo side would be its own design.

## Later

- An "update available" line on the reader-hub screen after a sync: the sync reply could carry the
  latest firmware version (an additive manifest field), so no extra request.
- The Ed25519 signature, if the threat model changes (e.g. a second user's device).
- Polling in `poll` and prefetching, if checks become automatic.

## Left to the builder

- Class and file names, the JSON parsing of the offer, the exact hunks in `OtaUpdateActivity`, the
  French and English strings through upstream's i18n.
- Where exactly "Home first displayed" is hooked for mark-valid.
- Whether the release workflow builds with upstream's uv steps (default) or with the dev
  environment's Nix shell, and its caching.
- The reader-hub cache location (state directory or `CacheDirectory`) and how old cached images are
  pruned (keeping the latest two is enough).
- Whether to read GitHub's asset `digest` field as well as `SHA256SUMS` (redundant; `SHA256SUMS` is
  computed by our build before upload, so it is the one that counts).

## Questions for Gabriel

1. **Version scheme**: calendar versions `2026.12.1` (recommended), or keep upstream's number with an
   offset? The version shows on the boot screen, About and Settings.
2. **Enabling Actions on the fork** and disabling upstream's workflows there (`release.yml` at least):
   which of upstream's checks (`ci.yml`, formatting) do you want to keep running on our PRs?
3. **Signing**: is SHA-256 end to end with verified TLS enough for you, or do you want a detached
   Ed25519 signature with a key you hold offline (you would sign each release by hand)?
4. **Trigger location**: upstream's Settings entry only (recommended), or also an entry on the
   reader-hub screen?
5. **Battery threshold**: refuse under 20 %, or no limit (an interrupted download is harmless)?
6. **reader-hub deployment**: the firmware cache in the state directory (backed up by restic, a few
   MB) or a `CacheDirectory` (a line in `reader-hub.nix`)? And the `firmware` config block in the nix
   module when the feature ships.
7. **Rollback test**: OK to make, on the device, one deliberate bad build that crashes before Home, to
   prove the rollback (with a USB backup at hand)?
