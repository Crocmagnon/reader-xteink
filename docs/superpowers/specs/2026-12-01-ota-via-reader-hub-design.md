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
  publishes a GitHub release with the `.bin` and its keyless Sigstore signature.
- **Versions that stay above upstream's** after every upstream merge, so the device's 3-segment
  comparison keeps working.
- **reader-hub verifies the signature** of every release before offering it to a device.
- **reader-hub endpoints**, device-token authenticated: "the latest firmware for my board", and
  "download it", streamed, resumable.
- **On the device**: upstream's "Check for updates" entry and screen, with reader-hub as the source;
  current and new version, size, confirmation, progress; the image's SHA-256 checked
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
  device booting the old firmware. A new firmware that does not paint its first screen must roll back by itself.
- **Booting an image nobody verified**: one that the fork's release workflow did not build and sign,
  one whose bytes differ from what it signed, or one for another board.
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
  GitHub, downloads the asset once, verifies its signature, keeps it by its hash, and serves it with `http.ServeContent` (Range requests, so the device's `fetchResumable`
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

Who is trusted: the device verifies reader-hub's certificate against the ISRG roots and sends its
token; reader-hub verifies GitHub's certificate (Go's system roots); GitHub accepts release assets
from the fork's Actions or from anyone holding a token with write access to the repository. Who could
push a bad image: someone with such a token, someone who gets a malicious commit tagged, someone who
controls srv-1. Accidental damage: a truncated or corrupted file, the wrong board's image.

- **Keyless Sigstore signature, verified by reader-hub (picked, Gabriel's decision).** The release
  workflow signs the `.bin` with `cosign sign-blob`, keyless: GitHub Actions' OIDC token gets a
  short-lived Fulcio certificate naming the workflow, and the signature is recorded in Rekor, the
  public transparency log. The Sigstore bundle (`<bin>.sigstore.json`, the protobuf bundle format
  that sigstore-go reads) is a release asset. Before offering a release, reader-hub verifies the
  bundle against the SHA-256 of the file it stored, with `github.com/sigstore/sigstore-go`:
  - certificate issuer exactly `https://token.actions.githubusercontent.com`;
  - certificate identity (SAN) exactly
    `https://github.com/Crocmagnon/reader-xteink/.github/workflows/reader-xteink-release.yml@refs/tags/xteink-<version>`,
    with the release's own tag *(my call: exact rather than a regexp on the tag, so a bundle cannot
    be carried from one release to another)*;
  - source repository extension `https://github.com/Crocmagnon/reader-xteink`;
  - inclusion in Rekor (one transparency log entry, with its signed timestamp).

  **Covered**: a binary that did not come out of our release workflow at that release's tag, e.g.
  built elsewhere and uploaded by hand with a stolen token, or swapped in a draft before publishing.
  **Not covered**: a malicious commit (or a malicious change to the workflow itself) that gets
  tagged, since the workflow signs whatever it builds; a compromised srv-1, which decides what the
  device gets (the device trusts reader-hub over TLS and checks only the SHA-256 reader-hub gives
  it); a compromise of GitHub's OIDC issuer or of Sigstore.
- **SHA-256 end to end (kept, Gabriel's decision).** reader-hub hashes the file as it stores it
  (`files.Store`); that hash is what the bundle is verified against and what the device is given; the
  device hashes the stream as it writes it and refuses to switch the boot slot on a mismatch.
  Together with what upstream already checks (chip ID, board tag, and `esp_ota_end`'s image checksum
  and appended SHA-256), this covers corruption, truncation and the wrong board.
- **`SHA256SUMS` dropped** *(my call)*: the bundle carries the signed digest, so an unsigned sums file
  adds nothing for reader-hub. A person who downloads a release `.bin` (for the SD update) checks it
  with `cosign verify-blob` and the same identity (the command goes in `docs/reader-xteink/AGENTS.md`).
- **No signature check on the device.** Verifying a Fulcio chain and a Rekor entry on the ESP32 is out
  of proportion; the device's trust stops at reader-hub, as for documents.
- **GitHub artifact attestations** (`actions/attest-build-provenance`) would give the same kind of
  Sigstore bundle, but stored in GitHub's attestation API rather than with the release; reader-hub
  would need a second GitHub API. Not used.
- **A detached Ed25519 signature with an offline key.** Would also cover a tagged malicious commit, but
  only if Gabriel reviews and signs each release by hand, and adds key management. Not used.
- **ESP-IDF secure boot v2 / signed apps.** Burns eFuses (irreversible), needs a bootloader built
  with it, and rules out every other firmware on this device, upstream's web flasher included.
  Rejected (anti-goal, and Gabriel's decision).

### The device code

- **A fork-owned updater with upstream's interface (picked, my call).**
  `src/readerhub/FirmwareUpdater.{h,cpp}` exposes the methods `OtaUpdateActivity` calls on
  `OtaUpdater` (`checkForUpdate`, `isUpdateNewer`, `getLatestVersion`, `installUpdate`,
  `getProcessedSize`, `getTotalSize`) and the same error enum values (`OK`, `NO_UPDATE`,
  `WRONG_DEVICE_ERROR`, …) plus its own. It reuses upstream's free functions (`board_tag::Scanner`,
  `firmware_flash::runningPartitionChipId`) and the reader-hub client's TLS setup and config. The
  activity compares results against `OtaUpdater::…` constants (`OtaUpdateActivity.cpp:32`, `:40`,
  `:191`, `:195`), so `OtaUpdateActivity.h` swaps its include (`:5`) for ours and adds
  `using OtaUpdater = readerhub::FirmwareUpdater;`, and `OtaUpdateActivity.cpp` drops its own include
  of `network/OtaUpdater.h` (`:12`). Hunks in upstream files, in all: those 3 lines, the size line on
  the offer screen, the failure texts for the check (`:40`) and the install (`:195`), about 15 lines
  in `OtaUpdateActivity`; plus the mark-valid hooks (see "Rollback"). `OtaUpdater.cpp` stays
  untouched, so upstream's fixes there merge cleanly (and are ported by hand when relevant: the
  install loop is about 60 duplicated lines).
- **Patching `OtaUpdater.cpp` in place**: no duplication, but hunks in both of its functions (URL,
  JSON parsing replaced, TLS setup, token, hash), in a file upstream changes often.
- **A new activity on the reader-hub screen**: more of our code, a second update screen in the
  firmware, and upstream's screen would still point at upstream's releases.

## Design

### 1. Release pipeline (fork)

- **Versioning: calendar versions, `YYYY.M.N` *(Gabriel's decision)***, e.g. `2026.12.1` for the
  first release of December 2026, `N` counting from 1 within the month. Upstream is at `2.1.0`; a
  year in the major segment stays above it for good, needs no bump at upstream merges, still parses
  as three integers in upstream's `isUpdateNewer`, and tells Gabriel how old the firmware is. The
  upstream base goes in the release notes (`Based on CrossPoint 2.1.0`, the `[crosspoint]` version of
  `platformio.ini`; no upstream commit, which would need the `upstream` remote in CI).
  Rejected: upstream's version plus a large major offset (`102.1.0`), which needs a rule at every
  upstream bump; a fourth segment (`2.1.0.3`), which the 3-segment comparison ignores.
- **Immutable releases** are on for the repository: once published, a release's assets cannot be
  added, replaced or deleted, and its tag cannot move. So the workflow publishes only a complete
  release (below), and **a bad release is never fixed in place: the next version, `N+1`, supersedes
  it**. reader-hub may rely on a published release's assets never changing.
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
  copy to `reader-xteink-<version>-x4pro.bin`; sign it, `cosign sign-blob --yes --bundle
  <bin>.sigstore.json <bin>` (keyless, with `permissions: id-token: write`; cosign installed by
  `sigstore/cosign-installer` pinned to a commit SHA, with an exact `cosign-release`; with cosign 2.x
  add `--new-bundle-format`, cosign 3.x writes it by default); check the bundle with `cosign
  verify-blob` and the expected identity, so a broken signature fails the run rather than reaching
  reader-hub; create a **draft** release with both files (`gh release create <tag> --draft --title
  <version> --notes … <bin> <bin>.sigstore.json`, with `--verify-tag` on a tag push, where the tag exists, and `--target <sha>` on a
  manual dry run, where it does not: a draft creates no tag); then, on a tag push only, publish it
  (`gh release edit <tag> --draft=false`). A failed run
  leaves at most a draft, which is deleted by hand before running again; reader-hub never sees a
  draft (`releases/latest` ignores drafts), so it never sees a release without its assets.
- **Upstream's workflows** *(Gabriel's decision)*: `ci.yml` and `pr-formatting-check.yml` keep running
  on our PRs; `release.yml` and `release_candidate.yml` are disabled with `gh workflow disable` (a
  repository setting, no file change), and so are `release-fonts.yml` (manual, publishes font
  releases) and `pr-firmware-links.yml` (comments firmware links on PRs) *(my call: neither serves
  the fork)*. What the two kept workflows need on the fork, checked on `main` at `68e7e940`:
  - **No workflow has ever run on the fork**, although Actions are allowed (`actions/permissions`:
    enabled) and every workflow is listed active: GitHub holds a fork's workflows until someone
    confirms once in the repository's Actions tab. Gabriel does that once.
  - `ci.yml` (`pull_request` and pushes to `develop`): runs on our PRs as is. Pushes to `main` are not
    built; acceptable, every change comes through a PR. It builds the nine boards' envs, which only
    costs minutes. Its `clang-format` job **fails today**: one of our hunks,
    `src/activities/ActivityManager.h` (the `READER_HUB` enum value, from PR #12), is a line too long
    for `.clang-format`; the fix is to run `bin/clang-format-fix` (clang-format 21 or newer) and
    commit. Its `cppcheck` job (`pio check`, fails on any defect) has never run on our
    `src/readerhub/` and `lib/ReaderHub/` code, and cannot run locally (pioarduino's cppcheck exits
    127 in the dev shell: it links against `libpcre.so.3`, which the CI job installs); its first run is
    on the CI task's PR, and whatever it reports is fixed there. The
    `unit-tests` job builds `test/` with CMake, which includes our `test/reader_hub*` suites.
  - `pr-formatting-check.yml` (`pull_request_target`, `amannn/action-semantic-pull-request`) requires
    Conventional Commit PR titles with the default types (`feat`, `fix`, `docs`, `style`, `refactor`,
    `perf`, `test`, `build`, `ci`, `chore`, `revert`). Our titles so far ("reader-hub client 7: …",
    "dev: …") would fail it. No file change: our PR titles follow it from now on (`feat:`, `docs:`,
    `ci:`, and `chore:` for dev tooling), and `docs/reader-xteink/AGENTS.md` says so.
- **Cutting a release**: `git tag xteink-2026.12.1 origin/main && git push origin xteink-2026.12.1`.
  A `mise run release` task can wrap it (next number, push), builder's call.

### 2. The bridge in reader-hub

**Configuration** (optional block; absent, the endpoints answer 404 and nothing else changes):

```json
"firmware": {
  "repo": "Crocmagnon/reader-xteink",
  "cache_dir": "/var/cache/reader-hub/firmware"
}
```

The asset name (`reader-xteink-{version}-{board}.bin`), its bundle (`<asset>.sigstore.json`), the
tag prefix (`xteink-`) and the expected signing identity (derived from `repo`, the workflow file
`reader-xteink-release.yml` and the tag) are constants in the code, not settings: one repository, one
naming. `api_url`
(default `https://api.github.com`) exists for tests only. No GitHub token: the repository
is public and the call rate is tiny. The cache lives in its own directory, `cache_dir` in the
config, which the nix module points at a systemd `CacheDirectory` (`/var/cache/reader-hub/firmware`),
outside the restic backup since everything in it can be downloaded again *(my call)*. Without
`cache_dir` it defaults to `<state_dir>/firmware/` (local stack, tests). Releases are immutable, so a
cached file, named by its SHA-256, is never revalidated against GitHub; only the question "which
release is the latest" is. Releases are verified once, when first cached; a cached file found after
a restart is verified again (cheap: the bundle and the stored hash, no download). Nothing prunes the cache *(my call)*: a release is about 5.5 MB, a few a
month, and the `CacheDirectory` can be wiped at any time (the next check downloads again).

**Endpoints**, behind the existing `auth` (device token). Any device token may use them *(my call:
gating on the client type would change the `Devices.DeviceUser` port and its callers for no gain; a
Kobo has nothing that asks)*:

- `GET /api/v1/firmware/latest?board=x4pro` → `200` with
  `{"version": "2026.12.1", "board": "x4pro", "size": 5419296, "sha256": "<hex>"}`, the newest
  release that has an asset for that board, already cached and verified. `404` when there is none
  (no release, no asset for the board). `502` when GitHub cannot be reached and nothing is cached,
  when no Sigstore trusted root is available, or when the newest release fails verification or has
  no bundle (logged at error with the tag and the reason): the device then shows a failure, not "up
  to date".
  The server does not compare versions: the device does, as upstream does.
- `GET /api/v1/firmware/{sha256}` → the file, `application/octet-stream`, `ETag` = the hash, served
  with `http.ServeContent` (Range, `Content-Length`). `404` if not cached. Content-addressed, like
  `/api/v1/files/{version}`.

The reader-hub client sends `FreeInk-ESP32` as its `User-Agent` today (`SecureHttpClient`'s
default): the request setup it shares with the updater sets `CrossPoint-ESP32-<version>`, as
`HttpDownloader` does, for the sync too. The server logs it with the device on each check and
download, so Gabriel can see which device runs what.

**Domain and adapters**:

- `internal/domain/firmware`: types `Board` (validated name), `Version` (parsed from the tag:
  `xteink-` then `YYYY.M.N`; a tag that does not parse is no release), `Offer` (version, board,
  size, sha256); the service `Latest(ctx, board) (Offer, error)` and `Open(ctx, sha256)
  (io.ReadSeekCloser, error)`. `Latest` holds the release seen last and when, and re-asks the
  `Releases` port after 10 minutes. For a release it has not offered yet, it downloads the bundle
  (small) and reads the digest it names (`Verifier.Digest`, a hint until verified); if `Blobs`
  already holds that hash (after a restart), it skips the download; otherwise it streams the asset
  into `Blobs`, under `context.WithoutCancel` so a device that gives up does not cut the server's
  download. Then `Verifier.Verify` with the stored file's hash and the tag; only a verified release is
  offered. A failure is logged, the blob removed, and the release not offered. Errors
  `ErrNoFirmware` (404), `ErrUpstream` and `ErrUnverified` (502).
- Ports, declared in the domain: `Releases` (`Latest(ctx) (Release, error)` with tag and assets
  by name; `Download(ctx, asset) (io.ReadCloser, error)`) and `Blobs` (`Put(io.Reader) (sha256,
  size, error)`, `Open(sha256)`, `Remove(sha256)`), and `Verifier` (`Digest(bundle []byte)
  (sha256, error)`; `Verify(ctx, bundle []byte, digest sha256, tag string) error`), all in domain
  types or plain values.
- Adapters: `internal/adapters/github` (new: the releases API and asset download, `Accept:
  application/octet-stream`, redirects followed, bounded size); `Blobs` is the existing
  content-addressed `internal/adapters/files.Store` on another directory, reused as is;
  `internal/adapters/sigstore` (new) implements `Verifier` with sigstore-go; `httpapi`
  gets the two handlers; `config` the optional block. `cmd/reader-hub serve` wires them. `poll` is
  untouched.

**Sigstore trusted root.** sigstore-go's TUF client fetches Sigstore's trusted root (Fulcio CAs,
Rekor keys) from `tuf-repo-cdn.sigstore.dev`, with its cache in `<cache_dir>/tuf`
(`root.NewLiveTrustedRoot`, which refreshes it in the background every 24 hours). It is built at the
first firmware check, not at `serve` start, so a TUF outage never takes the device API down; a failed
build is retried at the next check. **When a refresh fails, the last good root is kept** *(my
call)*: sigstore-go's live root logs the error and keeps the root it has, and a restart reuses the
on-disk cache while its TUF metadata has not expired. With no valid root (first start offline, or
expired metadata and TUF unreachable), nothing can be verified, so nothing is offered (`502`, logged).
Keeping a root a few days old is safe: Sigstore's roots rotate rarely and with overlap.

**Dependency weight.** `github.com/sigstore/sigstore-go` (v1.4.1 at the time of writing, pinned in
`go.mod`) brings about 80 modules into the build graph (go-tuf, Sigstore's protobuf specs,
in-toto, transparency-dev, cryptography helpers) and grows the binary by a few MB; the builder records
the `go.mod` and binary-size delta in the PR. It is the maintained Go library for bundle verification;
the alternative, calling `cosign verify-blob`, would add a second binary to the nix closure and parse
its output. Accepted *(Gabriel's decision to sign; my call on the library)*.

**Turning verification off, local stack only.** The local stack's fake GitHub serves unsigned
releases. `"insecure_skip_signature": true` in the `firmware` block turns verification off; it is
off by default, the config refuses it unless `api_url` is also set (never against GitHub), and
reader-hub logs a warning at start and on every offer while it is on. The nix module never sets it.
*(My call: a test signing identity would need a local Fulcio and Rekor.)*

### 3. The device

**Trigger and screen.** Upstream's Settings entry, "Check for updates", and its
`OtaUpdateActivity`, with `readerhub::FirmwareUpdater` as its updater, and no other entry
*(Gabriel's decision: one update screen, where users of CrossPoint look for it; the reader-hub screen
keeps to documents)*. What the user sees:

1. Upstream's Wi-Fi selection (saved networks join as usual), then "Recherche de mise à jour…".
2. No reader-hub config: upstream's failure screen with the reader-hub screen's hint
   (`STR_RH_NOT_CONFIGURED`). Up to date: upstream's "Pas de mise à jour". Unreachable or token
   refused: the failure screen with the reader-hub screen's texts (`STR_RH_UNREACHABLE`,
   `STR_RH_TOKEN_REFUSED`). Existing strings only, plus one new: "Fichier corrompu" (install).
3. An update: current version, new version and size in MB (`STR_SIZE`), then Cancel / Update. **No battery
   threshold** *(my call)*: an interrupted download is harmless (below), the old firmware stays.
4. Progress: upstream's bar and bytes. Back is ignored during the download (upstream's behaviour);
   upstream's `preventAutoSleep` keeps the device awake.
5. Done: upstream's "Update complete", then restart.

**The check**: `GET /api/v1/firmware/latest?board=<board_tag::boardName()>` with the token, over the
reader-hub client's `SecureHttpClient` setup (`setCACert(ROOT_CERTS)`, the SNTP wait it already does
before TLS, its timeouts), config from `/.reader-hub/config.json`. A small JSON answer, parsed with
the reader-hub client's JSON helpers. Newer means upstream's 3-segment rule; equal or older is "Pas
de mise à jour". Our comparison initialises its numbers (upstream's `sscanf` leaves them undefined on
a string that does not parse): a current version that does not parse (the simulator's) counts as
`0.0.0`, an offered one that does not parse is never newer.

**The install**, as upstream's `installUpdate` with these differences:

- `esp_ota_begin(next, offer.size)`: the size is known, so the slot is erased once, up front;
- source `GET /api/v1/firmware/<sha256>` with the token, verified TLS, through `fetchResumable` so
  a cut connection resumes with a Range request. Its sink's `rewind` returns false: a server that
  ignores Range stops the transfer rather than restarting a half-written slot;
- a streaming SHA-256 (mbedTLS's `mbedtls_sha256_*`, in ESP-IDF; or wolfSSL's) over every byte
  given to `esp_ota_write`;
- after the transfer: stopped, aborted, incomplete or a non-2xx status → `esp_ota_abort`. Then the
  size and the hash against the offer's, **before** `esp_ota_end`: a mismatch → `esp_ota_abort` and
  "Fichier corrompu";
- upstream's checks kept: chip ID from the header, board tag scan, `esp_ota_end`'s own image check.

Only then `esp_ota_set_boot_partition`. Until that call the old slot stays the boot target: a power
cut, a Wi-Fi drop or Back at any earlier point leaves the device on the old firmware, with a
half-written inactive slot that the next attempt erases.

**Memory.** The update runs on its own screen, entered from Settings, never during a sync: the manual
sync runs only on the reader-hub screen and stops when it is left, and the sleep sync runs only while
going to sleep, which the update screen prevents. Nothing of the manifest is in memory. The download
streams in TLS records straight to flash (no SD file, no growing buffer). Before the download, the
updater checks `HttpDownloader::MIN_TLS_FREE_HEAP` and `MIN_TLS_MAX_ALLOC`, and fails cleanly
("Mémoire insuffisante", `STR_DICT_LOW_MEMORY`) below them. Whether a restart frees enough to
retry is measured on the emulator before any such advice goes on screen. It logs the heap before, at its lowest
during, and after, as the sync does (`[RHUB]` style), for the emulator and device measurements.
Upstream's exit path (silent restart when leaving with Wi-Fi on) is kept, so a cancelled check
leaves no fragmentation behind.

**Rollback (mark valid after boot).** A fork file defines `extern "C" bool verifyRollbackLater()`
returning true: the core declares it weak with C linkage (`esp32-hal-misc.c:285`), so a C++
definition without `extern "C"` would be a different, mangled symbol and change nothing; `nm` on the
ELF must show one unmangled `T verifyRollbackLater`, from our object. The core then no longer marks
the app valid at start-up. The firmware calls `esp_ota_mark_app_valid_cancel_rollback()` **on every
boot route, once the first screen has been painted**: setup can route to Home, straight to the
reader (`main.cpp:951-963`, a wake with `openEpubPath` and `lastSleepFromReader`), the crash report,
the SD recovery picker, or a silent-reboot target, so "where Home is entered" would miss most boots.
Every wake from deep sleep is a reset through the bootloader: an image still `PENDING_VERIFY` when
it first sleeps would be rolled back at the next wake although it works. So the call sits in
`loop()`, one-shot, at the first iteration after the render task finished its first frame (a flag
set there; `ActivityManager` has no such signal today), and also on the way into deep sleep if it has
not happened yet. A new image that crashes, watchdogs or resets before its first screen stays
`PENDING_VERIFY`; at the next boot the bootloader marks it invalid and boots the previous slot. On a
boot that is not the first after an OTA the call is a no-op. *(My call: "painted its first screen"
is the validity test. Stricter, e.g. "a reader-hub sync succeeded", would roll back a good firmware
on a day without Wi-Fi.)* This only works if the bootloader on the
device has rollback support: the one PlatformIO flashes (`mise run flash` writes bootloader,
partition table and app) does; the X4 Pro's factory bootloader is unknown. The first USB flash on the
device installs ours; the builder adds a boot log line with the running slot and its OTA state, so the
device shows whether rollback is active.

**Recovery, when OTA itself is broken** (a firmware that boots but whose update path fails):
upstream's SD update (Settings, or holding Down while pressing Power for recovery mode, `main.cpp`)
flashes a `.bin` from the card, and USB flashing with the backup stays available. The release
assets are the files for both. Documented in `docs/reader-xteink/AGENTS.md`.

### 4. Testing without the device

- **reader-hub**: unit tests of the `firmware` service with fake ports, a fake `Verifier` among them
  (new release, cached, verification failure, missing bundle, no asset for the board, GitHub down
  with and without cache, the 10-minute reuse); the `sigstore` adapter against a recorded real bundle
  and a pinned trusted root, offline (`testdata/`: the bundle the release workflow's first manual dry
  run produces, its digest, and the `trusted_root.json` of that day, loaded with
  `root.NewTrustedRootFromPath`): it verifies with that run's identity (`…@refs/heads/main`) and fails
  with another SAN, another repository or another digest. Offline works because the bundle carries
  the Rekor inclusion proof and signed timestamp; the
  `github` adapter against an `httptest` server shaped like the releases API; handler tests (auth,
  not configured, Range); a restart that finds the blob cached and does not download again. An e2e test in `cmd/reader-hub` with a fake GitHub.
- **A fake release for the device**: a fake GitHub in reader-hub's `dev/stack`, as a static tree
  served by `python3 -m http.server` like the stack's articles (`up.sh:54`):
  `repos/<repo>/releases/latest` (a JSON file the stack writes from the caller's release directory,
  with `browser_download_url`s on the same server) and the assets. The stack's reader-hub points at it
  with `firmware.api_url`. In reader-hub because the stack writes reader-hub's config.
- **Emulator images are release builds.** The dev env `x4pro` gets its version from
  `scripts/git_branch.py`, which reads `platformio.ini` itself (`2.1.0-dev-<branch>-<sha>`) and
  ignores `platformio.local.ini`. So both emulator images, the starting one and the offered one (e.g.
  `2099.1.1`), are built from `x4pro-gh_release` with the version in `platformio.local.ini` and the
  test CA through `PLATFORMIO_BUILD_FLAGS` and `PLATFORMIO_BUILD_DIR`, as `mise run build-tls` does.
  That env logs at info level: the lines the steps wait for must be `INF` or above.
- **Emulator, the main check**: a steps file runs Settings, Check for updates, the confirmation, the
  download over HTTPS (the test CA and `dev/tlstest.go proxy` of PR #19, merged, in front of the
  stack), the restart,
  and checks the new version on the boot screen and in the log, with heap readings. Then the failure
  cases: a corrupted asset (the device refuses, still boots the old version); a download cut by the
  slow proxy closing the connection (resume, or failure and old version); a build that aborts before
  its first screen (`-D` flag in our rollback file, test builds only), which must come back on the old version
  after the reset. Whether eink-qemu's flash model keeps `otadata` and the second slot across its
  restart, and runs a rollback-capable bootloader, is the builder's first thing to check; if not,
  rollback is a device-only test.
- **Simulator**: the check screens only (no reader-hub config, up to date, offer, failure texts).
  Its `esp_ota_ops.h` stub has only `esp_ota_get_next_update_partition` and
  `esp_ota_mark_app_valid_cancel_rollback`, and `simulator_x4pro` leaves out
  `network/FirmwareFlasher.cpp`, `OtaBootSwitch.cpp` and `OtaUpdater.cpp` (`platformio.ini:844-850`):
  our install and boot-slot code sits under `#ifndef SIMULATOR` (install returns an error there), and
  every device task keeps `mise run sim-build` green.
- **On the device, once it is here** (with a full flash backup, as for any flash): one OTA to a test
  release and back by SD, the heap during a real TLS download, then the rollback test: a deliberately
  broken build installed over the air must come back on the previous firmware *(my call: a step of
  the device test, not a blocker for shipping)*.

## reader-kobo

reader-kobo has no self-update: its design lists "client self-update" as a non-goal, and Plato forks
update by copying a release zip into `.adds/plato` over USB (thataboy's README); it has no CI either.
Nothing to reuse. The endpoint is keyed by board, so a Kobo bundle could be served the
same way later (board `kobo`, an asset pattern per board), without a protocol change; KoboRoot.tgz
installation on the Kobo side would be its own design.

## Later

- An "update available" line on the reader-hub screen after a sync: the sync reply could carry the
  latest firmware version (an additive manifest field), so no extra request.
- Polling in `poll` and prefetching, if checks become automatic.

## Left to the builder

- Class and file names, the JSON parsing of the offer, the exact hunks in `OtaUpdateActivity`, the
  French and English strings through upstream's i18n.
- Where the render task sets its "first frame done" flag.
- Whether the release workflow builds with upstream's uv steps (default) or with the dev
  environment's Nix shell, and its caching.
- The exact cosign, cosign-installer and sigstore-go versions (current stable at build time,
  pinned).

## Decisions

Gabriel answered the first round of questions; the calls marked *(my call)* above were made for him
by the coordinator or the designer.

1. Calendar versions `YYYY.M.N` *(Gabriel's decision)*.
2. Actions on, with our release workflow on `xteink-*` tags; upstream's `ci.yml` and formatting check
   kept on our PRs; upstream's release and RC workflows disabled *(Gabriel's decision)*.
3. SHA-256 end to end plus verified TLS, and releases signed keyless with cosign, verified by
   reader-hub before it offers them; no secure boot *(Gabriel's decision, replacing the earlier "no
   signature")*. `SHA256SUMS` dropped, the Sigstore trust root kept when a refresh fails, and a
   dev-only switch off *(my calls)*.
4. Trigger from Settings only, through upstream's entry *(Gabriel's decision)*.
5. No battery threshold *(my call)*.
6. The firmware cache in a systemd `CacheDirectory`, outside restic; the nix module gets a
   `firmware` block at deploy time *(my call)*.
7. The rollback test with a broken build is a step of the device test, once the device is here, with
   a USB backup at hand; not a blocker *(my call)*.
8. Any device token may query the firmware endpoints, no gating on the client type *(my call, after
   review)*.
