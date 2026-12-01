# OTA via reader-hub Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Update the X4 Pro's firmware over the air, by hand from Settings, from the fork's own
GitHub releases, served by reader-hub.

**Architecture:** A tag on `Crocmagnon/reader-xteink` builds `x4pro` and publishes an immutable
release with the `.bin` and `SHA256SUMS`. reader-hub's new `firmware` domain asks GitHub for the
latest release on demand, caches the verified asset by SHA-256 and serves it to the devices.
On the device, a fork-owned updater behind upstream's `OtaUpdateActivity` checks reader-hub, streams
the image to the inactive slot over verified TLS, checks the SHA-256 and switches slots; the new image
is marked valid only once it has painted its first screen, on whatever route the boot takes.

**Tech Stack:** GitHub Actions, PlatformIO/pioarduino (ESP-IDF OTA API, wolfSSL), googletest on the
host, eink-qemu; Go (stdlib `net/http`), NixOS.

**Spec:** `docs/superpowers/specs/2026-12-01-ota-via-reader-hub-design.md` (reader-xteink). Executors
read both.

**Execution:** subagent-driven, one branch and one **draft PR** per task in the named repository;
review fixes as separate commits; the PR is marked ready once review fixes are in. PR titles follow
Conventional Commits (`feat:`, `fix:`, `docs:`, `ci:`, `chore:`), which reader-xteink's
`pr-formatting-check.yml` enforces.

## Global Constraints

- Versions: `YYYY.M.N`, regex `^[0-9]{4}\.[0-9]{1,2}\.[0-9]+$`; tags `xteink-<version>`.
- Asset names: `reader-xteink-<version>-<board>.bin` and `SHA256SUMS` (`sha256sum` format); board
  `x4pro`.
- Releases are immutable once published: never edit or re-upload a published release; a bad release
  is superseded by `N+1`. Tests never publish a release (drafts only, deleted afterwards).
- reader-hub endpoints: `GET /api/v1/firmware/latest?board=<board>` → `200 {"version","board","size","sha256"}`
  / `404` / `502`; `GET /api/v1/firmware/{sha256}` → the file (Range, `ETag` = hash) / `404`. Both
  behind the device token; any device token (no client-type gating).
- reader-hub config block: `"firmware": {"repo", "cache_dir", "api_url"}`; `cache_dir` default
  `<state_dir>/firmware`, `api_url` default `https://api.github.com`. Constants in code, not config:
  asset `reader-xteink-{version}-{board}.bin`, sums `SHA256SUMS`, tag prefix `xteink-`. Absent block:
  endpoints 404. Latest release re-asked after 10 minutes; cached files never revalidated, never
  pruned.
- reader-hub layout: domain declares ports, adapters never import each other, ports take and return
  domain types or plain values; `mise run lint` and `mise run test` green.
- reader-xteink: our code in `src/readerhub/`, `lib/ReaderHub/`, `dev/`, `docs/`; upstream files only
  in short commented hunks (`// reader-hub:`); `OtaUpdater.cpp` untouched; `bin/clang-format-fix`
  (clang-format ≥ 21) before each commit touching C++; `mise run build` and `mise run sim-build` green
  after each device task (code the simulator cannot build sits under `#ifndef SIMULATOR`).
- `platformio.local.ini` is the user's personal overrides file: a script that writes it refuses to
  run when one exists that it did not write (marker comment `; written by <script>`), and removes it
  afterwards.
- Device TLS: `SecureHttpClient` with `setCACert(ROOT_CERTS)`, never `setInsecure()`, token as
  `Authorization: Bearer`.
- No battery threshold. Trigger: Settings → "Check for updates" only.
- Never write to production (srv-1, the public reader-hub) before Task 8.

## Review Focus

1. **Power cut or Back during the download** (before `esp_ota_set_boot_partition`): the old firmware
   still boots. Test: Task 7, `ota-cut` emulator steps (slow proxy closes mid-file).
2. **A served file whose bytes differ from the offer** (wrong hash, short file): no slot switch,
   "Fichier corrompu". Test: Task 6 `FirmwareOfferTest.DigestMismatch` and Task 7 `ota-corrupt` steps.
3. **GitHub down or rate-limited** when a device checks: cached offer still answered; nothing cached
   → `502`, device shows "Serveur injoignable". Test: Task 3 `TestLatestGitHubDownUsesCache`,
   `TestLatestGitHubDownNothingCached`.
4. **A release without an asset for the board, or without `SHA256SUMS`, or whose sums lack the
   asset**: `404`, never an unverified offer. Test: Task 3 `TestLatestMissingSums`,
   `TestLatestAssetNotInSums`.
5. **The device on a version newer than or equal to the server's** (a local dev build, `2099.1.1`):
   "Pas de mise à jour", never a downgrade. Test: Task 6 `FirmwareOfferTest.NotNewer`.

---

### Task 1: CI green on the fork (reader-xteink)

Prerequisite, by Gabriel: open the Actions tab of `Crocmagnon/reader-xteink` once and confirm
workflows (no workflow has ever run on the fork).

**Files:**
- Modify: `src/activities/ActivityManager.h:21` (clang-format reflow of the `HomeMenuItem` enum, keep
  the `// reader-hub:` marker)
- Modify: whatever `cppcheck` reports in `src/readerhub/`, `lib/ReaderHub/`
- Modify: `docs/reader-xteink/AGENTS.md` (CI and PR-title rule: Conventional Commits; release and RC
  workflows disabled on the fork)

- [ ] **Step 1:** Disable upstream's release workflows:
  `gh workflow disable -R Crocmagnon/reader-xteink "Compile Release"`, then the same for
  `"Compile Release Candidate"`, `"Build & Publish SD Card Fonts"`, `"PR firmware links"`.
  Check: `gh workflow list -R Crocmagnon/reader-xteink --all` shows those four `disabled_manually`,
  `CI (build)` and `PR Formatting` active.
- [ ] **Step 2:** Run `./bin/clang-format-fix`; expected diff: `ActivityManager.h` only. Commit.
- [ ] **Step 3:** Open the draft PR titled `ci: get upstream's CI green on the fork`. Expected: `PR
  Formatting` passes; `CI (build)` runs `clang-format`, `cppcheck`, `build` (9 envs), `unit-tests`.
- [ ] **Step 4:** Fix each `cppcheck` defect it reports in our files (inline suppression only for a
  false positive, with the reason). `pio check` cannot run locally (exit 127, `libpcre.so.3`); the PR
  run is the check. Commit, push, repeat until `Test Status` is green.
- [ ] **Step 5:** Update `AGENTS.md` (PR titles, which workflows run). Commit.

### Task 2: Release workflow (reader-xteink)

**Files:**
- Create: `.github/workflows/reader-xteink-release.yml`
- Create: `dev/release_check.py` (version and image checks, Python stdlib, run by the workflow and
  testable locally)
- Create: `dev/test_release_check.py`
- Modify: `mise.toml` (task `release-check`), `docs/reader-xteink/AGENTS.md` ("Releases" section:
  cutting one, immutability, superseding)

**Interfaces:**
- Produces: release assets `reader-xteink-<version>-x4pro.bin`, `SHA256SUMS`; tag `xteink-<version>`.
- `dev/release_check.py version <version> <latest-or-empty>`: exit 0 iff the version matches the
  regex and is greater than latest (3 integer segments). `dev/release_check.py image <bin>
  <partitions.csv>`: exit 0 iff size ≤ `app0` size and the image contains the `x4pro` board tag
  (`FirmwareBoardTag.h` format).

- [ ] **Step 1: Write the failing tests** in `dev/test_release_check.py` (`unittest`):
  `test_version_format` (`2026.12.1` ok; `2.1.0`, `2026.12`, `v2026.12.1` rejected),
  `test_version_must_increase` (`2026.12.2` over `2026.12.1` ok; `2026.12.1` over `2026.12.1` and
  `2026.11.9` over `2026.12.1` rejected; `2026.12.1` over empty ok), `test_image_too_large` (a file
  of `0x640001` bytes rejected), `test_image_board_tag` (a file without the tag rejected).
- [ ] **Step 2:** `python3 -m unittest dev/test_release_check.py` → FAIL (module missing).
- [ ] **Step 3:** Implement `dev/release_check.py`.
- [ ] **Step 4:** Tests pass. Commit.
- [ ] **Step 5:** Write the workflow. Triggers: `push: tags: ['xteink-*']` (publish) and
  `workflow_dispatch` with input `version` (draft only, never published). Steps: checkout with
  submodules at the tag (or `main` for dispatch); version from the tag; `release_check.py version`
  against `gh release view --json tagName` of the latest release (empty if none); toolchain steps
  copied from upstream's `release.yml` (setup-python 3.13, uv, pioarduino core 6.1.19 and the pinned
  packages, penv pin); write `platformio.local.ini` with `[crosspoint]` / `version = <version>`;
  `pio run -e x4pro-gh_release -j1`; `strings firmware.bin | grep -x <version>` (the override won);
  `release_check.py image`; copy to the asset name; `sha256sum <bin> > SHA256SUMS`; `gh release
  create xteink-<version> --draft --title <version> --notes "Based on CrossPoint <[crosspoint]
  version of platformio.ini>" <bin> SHA256SUMS`, plus `--verify-tag` on a tag push and `--target
  <sha>` on a dispatch (a draft creates no tag); on tag push only, `gh release edit xteink-<version>
  --draft=false`. `permissions: contents: write`.
- [ ] **Step 6:** Locally (no `platformio.local.ini` present; otherwise stop and ask): write
  `platformio.local.ini` with `version = 2026.12.0`, `mise run pio --
  run -e x4pro-gh_release`, `strings .pio/build/x4pro-gh_release/firmware.bin | grep -x 2026.12.0`
  → one line. Delete `platformio.local.ini`.
- [ ] **Step 7:** Open the draft PR `ci: release workflow for x4pro`; after merge the coordinator runs
  `gh workflow run reader-xteink-release.yml -R Crocmagnon/reader-xteink -f version=2026.12.0`.
  Expected: a **draft** release `xteink-2026.12.0` with the two assets; `sha256sum -c` on the
  downloaded pair passes. Delete the draft (`gh release delete xteink-2026.12.0 --yes`); no tag
  remains (`git ls-remote --tags origin 'xteink-*'` empty). (Workflows run from the default branch,
  so this check happens right after merge; the PR description says so.)

### Task 3: `firmware` domain (reader-hub)

**Files:**
- Create: `internal/domain/firmware/firmware.go` (types, ports, service)
- Create: `internal/domain/firmware/firmware_test.go` (fake ports)

**Interfaces:**
- Produces:
  ```go
  type Board string                       // ParseBoard: ^[a-z0-9_]{1,32}$
  func ParseBoard(s string) (Board, error)
  type Version string                     // ParseVersion: "xteink-" + ^[0-9]{4}\.[0-9]{1,2}\.[0-9]+$
  func ParseVersion(tag string) (Version, error)
  type Offer struct { Version Version; Board Board; Size int64; SHA256 reading.FileVersion }
  type Asset struct { Name string; Size int64; URL string }
  type Release struct { Tag string; Assets []Asset }
  type Releases interface {               // the newest published release
      Latest(ctx context.Context) (Release, error)
      Download(ctx context.Context, a Asset) (io.ReadCloser, error)
  }
  type Blobs interface {                  // files.Store satisfies it as is
      Put(r io.Reader) (reading.FileVersion, int64, error)
      Open(v reading.FileVersion) (io.ReadSeekCloser, error)
      Remove(v reading.FileVersion) error
  }
  func NewService(r Releases, b Blobs, now func() time.Time, log *slog.Logger) *Service
  func (s *Service) Latest(ctx context.Context, b Board) (Offer, error)
  func (s *Service) Open(ctx context.Context, v reading.FileVersion) (io.ReadSeekCloser, error)
  var ErrNoFirmware, ErrUpstream error
  ```
- Constants in this package: asset name `reader-xteink-{version}-{board}.bin`, sums `SHA256SUMS`,
  tag prefix `xteink-`, release reuse 10 minutes.
- `Latest`: release cached in memory for 10 minutes (`now`); a tag that does not parse →
  `ErrNoFirmware`. For an offer not made yet: download `SHA256SUMS` (lines `<hex>  <name>` or
  `<hex> *<name>`), take the asset's hash; `Blobs.Open(hash)` succeeds (restart) → offer, no
  download; else download the asset under `context.WithoutCancel(ctx)` into `Blobs`, compare (mismatch:
  `Remove`, log, `ErrNoFirmware`). Offers remembered by (tag, board), never re-verified. Concurrent
  calls download once (a mutex). `Open` serves only a hash it has offered.

- [ ] **Step 1: Write the failing tests:** `TestLatestDownloadsVerifiesAndOffers` (offer equals
  `{2026.12.1, x4pro, len, sha}`; one download), `TestLatestReusesWithinTenMinutes` (second call: no
  `Releases.Latest`), `TestLatestReasksAfterTenMinutes`, `TestLatestReusesCachedBlobAfterRestart`
  (a new `Service` on a `Blobs` that holds the hash: no asset download), `TestLatestDownloadSurvivesCancel`
  (caller ctx cancelled during the download: blob still stored), `TestLatestNoAssetForBoard`
  (`ErrNoFirmware`), `TestLatestMissingSums`, `TestLatestAssetNotInSums`, `TestLatestHashMismatch`
  (`ErrNoFirmware`, blob removed), `TestLatestBadTag` (`v2.1.0` → `ErrNoFirmware`),
  `TestLatestGitHubDownUsesCache` (earlier offer returned), `TestLatestGitHubDownNothingCached`
  (`ErrUpstream`), `TestOpenUnknownHash` (`ErrNoFirmware`), `TestParseSums` (both line forms, blank
  lines skipped, a malformed line rejected), `TestParseBoard`, `TestParseVersion`.
- [ ] **Step 2:** `go test ./internal/domain/firmware/` → FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** `mise run test && mise run lint` → PASS. Commit; draft PR `feat: firmware domain`.

### Task 4: GitHub adapter, config, endpoints, local stack (reader-hub)

**Files:**
- Create: `internal/adapters/github/releases.go`, `releases_test.go` (`httptest` server)
- Modify: `internal/adapters/config/config.go` (+test): `Firmware *Firmware` with `Repo, CacheDir,
  APIURL string`
- Modify: `internal/adapters/httpapi/server.go` (+test): the two handlers; `New` takes a
  `*firmware.Service` (nil: 404). `auth` unchanged.
- Modify: `cmd/reader-hub/main.go` (wire in `serve`: `files.New(cfg.Firmware.CacheDir)` as `Blobs`),
  `cmd/reader-hub/e2e_test.go` (one OTA case)
- Modify: `dev/stack/up.sh`, `dev/stack/README.md`: with `FIRMWARE_RELEASE_DIR=<dir>` set (the
  `.bin` and `SHA256SUMS`), write a static fake GitHub tree under `$run/github/`
  (`repos/Crocmagnon/reader-xteink/releases/latest`, a JSON file with `tag_name` from the `.bin`'s
  name and `assets[].{name,size,browser_download_url}` pointing at `$run/github/assets/`), serve it
  with `python3 -m http.server` as the articles are (`up.sh:54`), and add the `firmware` block with
  that `api_url`

**Interfaces:**
- Consumes: Task 3's `Releases`, `Blobs`, `Service`, `ErrNoFirmware`, `ErrUpstream`.
- Produces: `github.New(apiURL, repo string, hc *http.Client) *Releases`; the endpoints of Global
  Constraints, `Cache-Control: no-store` on `latest`, `ETag` and `http.ServeContent` on the file.
  Logs device and `User-Agent` on each call.
- GitHub calls: `GET {api}/repos/{repo}/releases/latest`, `Accept: application/vnd.github+json`
  (`404` → `firmware.ErrNoFirmware`, others → `ErrUpstream`); assets via `browser_download_url`,
  redirects followed; responses bounded (release JSON 1 MiB, asset 8 MiB).

- [ ] **Step 1: Write the failing tests:** adapter `TestLatestParsesAssets`, `TestLatestNotFound`,
  `TestDownloadFollowsRedirect`, `TestDownloadTooLarge`; config `TestFirmwareDefaults` (cache_dir,
  api_url), `TestFirmwareRepoRequired`; httpapi `TestFirmwareLatest` (200 body),
  `TestFirmwareLatestNotConfigured` (404), `TestFirmwareLatestUpstreamDown` (502),
  `TestFirmwareFileRange` (`Range: bytes=10-` → 206, rest of the file), `TestFirmwareFileNoToken`
  (401); e2e `TestE2EFirmware` (fake GitHub, device token, check then download, bytes hash to the
  offer).
- [ ] **Step 2:** Run → FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** `mise run test && mise run lint` → PASS.
- [ ] **Step 5:** Stack check: a dummy `reader-xteink-2099.1.1-x4pro.bin` and its `SHA256SUMS`
  (`sha256sum` output) in a dir, `FIRMWARE_RELEASE_DIR=<dir> dev/stack/up.sh`, then `curl -H
  "Authorization: Bearer $READER_HUB_TOKEN" "$READER_HUB_URL/api/v1/firmware/latest?board=x4pro"` →
  the offer; `curl … /api/v1/firmware/<sha>` | `sha256sum` → same hash. `down.sh`. Commit; draft PR
  `feat: serve firmware updates to the devices`.

### Task 5: Rollback (reader-xteink)

Independent of reader-hub; can run in parallel with Tasks 2–4.

**Files:**
- Create: `src/readerhub/OtaValidity.{h,cpp}`:
  - `extern "C" bool verifyRollbackLater()` returning true (the core's weak symbol has C linkage,
    `esp32-hal-misc.c:285`; a C++ definition would be a different, mangled symbol);
  - `void readerhub::logBootSlot()`: running partition label and its `esp_ota_get_state_partition`
    state, `[OTA]` tag, `LOG_INF`;
  - `void readerhub::markFirmwareValid()`: one-shot (static flag); calls
    `esp_ota_mark_app_valid_cancel_rollback()`, logs `firmware marked valid` (INF) only when the
    state was `ESP_OTA_IMG_PENDING_VERIFY`;
  - all of it under `#ifndef SIMULATOR` (the simulator's `esp_ota_ops.h` stub lacks
    `esp_ota_get_running_partition` and `esp_ota_get_state_partition`), no-ops there;
  - under `#ifdef READER_XTEINK_OTA_CRASH_TEST`, `logBootSlot` calls `abort()` (test builds only).
- Modify: `src/activities/ActivityManager.{h,cpp}`: `bool firstFrameDone() const`, an atomic flag
  the render task sets after its first completed render (`// reader-hub:`, two short hunks)
- Modify: `src/main.cpp`: `logBootSlot()` early in `setup()`; at the top of `loop()`, `if
  (activityManager.firstFrameDone()) readerhub::markFirmwareValid();`; in `enterDeepSleep()`
  (`main.cpp:577`), `readerhub::markFirmwareValid();` before sleeping. One line each, `// reader-hub:`.
  The call in `enterDeepSleep()` is unconditional, even if no frame was painted yet: accepted (an image that
  reaches deep sleep has booted).
  Every boot route (Home, the reader on wake `main.cpp:951-963`, crash report, SD recovery, silent
  reboot targets) reaches `loop()` and paints; a deep-sleep wake resets through the bootloader, so an
  image must be valid before its first sleep.
- Modify: `mise.toml` (task `build-crash-test`: `-DREADER_XTEINK_OTA_CRASH_TEST` into
  `.pio/build-crash/`), `docs/reader-xteink/AGENTS.md` ("Rollback")

- [ ] **Step 1:** `mise run build`; `nm .pio/build/x4pro/firmware.elf | grep -w verifyRollbackLater`
  → exactly one line, `T verifyRollbackLater` (unmangled); `nm -C` on our object
  (`.pio/build/x4pro/src/readerhub/OtaValidity.cpp.o`) shows it defined there.
- [ ] **Step 2:** `mise run smoke-emu`: the log shows the slot line, and the smoke steps still pass
  (no `firmware marked valid`: a USB-flashed image is not pending). `mise run sim-build` passes.
- [ ] **Step 3:** Check whether eink-qemu runs a rollback-capable bootloader and keeps `otadata`
  across restarts (its flash image builder in `dev/emu.py`, eink-qemu's docs). Record the answer in
  `AGENTS.md`; Task 7's rollback steps depend on it.
- [ ] **Step 4:** Commit; draft PR `feat: roll back a firmware that never paints its first screen`,
  with the `nm` line, the boot log lines and the eink-qemu finding.

### Task 6: Update check through reader-hub (reader-xteink)

Consumes Task 4 merged in reader-hub (the stack's fake GitHub and endpoints).

**Files:**
- Create: `lib/ReaderHub/FirmwareOffer.{h,cpp}` (host-tested): parse the offer JSON, version
  comparison, hex digest compare
- Create: `test/reader_hub/FirmwareOfferTest.cpp` (+ `test/reader_hub/CMakeLists.txt`)
- Create: `src/readerhub/FirmwareUpdater.{h,cpp}`: the methods `OtaUpdateActivity` calls
  (`checkForUpdate`, `isUpdateNewer`, `getLatestVersion`, `installUpdate`, `getProcessedSize`,
  `getTotalSize`, which returns the offer's size after a successful check, for the offer screen); `installUpdate`
  returns `INTERNAL_UPDATE_ERROR` in this task
- Modify: `src/readerhub/SyncRunner.cpp`: move its request setup (`setCACert(ROOT_CERTS)`, timeout,
  `Authorization`) into a function both callers use, which also sets `setUserAgent("CrossPoint-ESP32-"
  CROSSPOINT_VERSION)` (today the client sends `SecureHttpClient`'s default, `FreeInk-ESP32`,
  `SecureHttpClient.h:781`)
- Modify: `src/activities/settings/OtaUpdateActivity.h:5`: include `readerhub/FirmwareUpdater.h`
  instead of `network/OtaUpdater.h`, and `using OtaUpdater = readerhub::FirmwareUpdater;`, so the
  member and every `OtaUpdater::…` comparison (`OtaUpdateActivity.cpp:32`, `:40`, `:191`, `:195`) stay
  as written
- Modify: `src/activities/settings/OtaUpdateActivity.cpp`: drop the include at `:12`; on the offer
  screen a size line (`STR_SIZE`, MB); in the check-failure branch (`:40`) set `failedDetail` from the
  error: `NOT_CONFIGURED` → `STR_RH_NOT_CONFIGURED`, `UNAUTHORIZED` → `STR_RH_TOKEN_REFUSED`,
  `HTTP_ERROR` → `STR_RH_UNREACHABLE`. No new strings in this task.
- Create: `dev/scenarios/ota-check.txt`, `ota-uptodate.txt`, `ota-unconfigured.txt` (simulator)

**Interfaces:**
- Produces (`lib/ReaderHub/FirmwareOffer.h`):
  ```cpp
  struct FirmwareOffer { std::string version, board, sha256; size_t size = 0; };
  bool parseFirmwareOffer(const char* json, size_t len, FirmwareOffer& out);  // false: malformed
  // Upstream's 3-segment rule and its -rc case, with initialised numbers: a current version that
  // does not parse counts as 0.0.0; a latest that does not parse is never newer.
  bool isNewerVersion(const char* latest, const char* current);
  bool digestMatches(const uint8_t (&sha)[32], const std::string& hex);
  ```
- `readerhub::FirmwareUpdater::OtaUpdaterError`: upstream's `OtaUpdater::OtaUpdaterError` values
  (same names) plus `NOT_CONFIGURED`, `UNAUTHORIZED`, `DIGEST_MISMATCH`, `LOW_MEMORY`.
- Check request: `GET <url>/api/v1/firmware/latest?board=<board_tag::boardName()>` through the shared
  request setup and the SNTP wait `SyncRunner` does; config via the reader-hub client's loader
  (missing → `NOT_CONFIGURED`). `404` → `NO_UPDATE`, `401/403` → `UNAUTHORIZED`, no answer or 5xx →
  `HTTP_ERROR`.

- [ ] **Step 1: Write the failing tests:** `FirmwareOfferTest.Parses` (fixture
  `{"version":"2026.12.2","board":"x4pro","size":5419296,"sha256":"<64 hex>"}`),
  `RejectsBadDigestLength`, `RejectsMissingField`, `Newer` (`2026.12.2` > `2026.12.1`,
  `2026.12.1` > `2.1.0`), `NotNewer` (`2026.12.1` vs `2026.12.1`, `2026.12.1` vs `2099.1.1`),
  `UnparsableCurrent` (`2026.12.1` vs `dev-simulator` → newer), `UnparsableLatest` (`garbage` vs
  `2026.12.1` → not newer), `DigestMatches`, `DigestMismatch`.
- [ ] **Step 2:** `cmake -S test -B build/test -G Ninja && cmake --build build/test && ctest
  --test-dir build/test -R FirmwareOffer` → FAIL.
- [ ] **Step 3:** Implement `FirmwareOffer`, then `FirmwareUpdater::checkForUpdate`, the shared request
  setup and the activity hunks.
- [ ] **Step 4:** Host tests pass (all of `ReaderHubTest` too); `mise run build` and `mise run
  sim-build` pass; `mise run e2e-readerhub` passes (the sync still works with the new User-Agent).
- [ ] **Step 5:** Simulator against the stack of Task 4 with `FIRMWARE_RELEASE_DIR` holding a dummy
  `2099.1.1` release: `ota-check` reaches the offer screen (`WAIT:SCREEN: .*2099\.1\.1`) and shows
  the size; `ota-uptodate` (empty release dir: the server answers 404) shows "Pas de mise à jour";
  `ota-unconfigured` (no config) shows `STR_RH_NOT_CONFIGURED`'s text. Commit; draft PR
  `feat: check for firmware updates through reader-hub`.

### Task 7: Install over the air (reader-xteink)

**Files:**
- Modify: `src/readerhub/FirmwareUpdater.cpp`: `installUpdate` (under `#ifndef SIMULATOR`; in the
  simulator it returns `INTERNAL_UPDATE_ERROR`: its `esp_ota_ops.h` stub has no
  `esp_ota_begin/write/end/abort/set_boot_partition`)
- Modify: `src/activities/settings/OtaUpdateActivity.cpp:195`: `failedDetail` also for
  `DIGEST_MISMATCH` → `STR_RH_FIRMWARE_CORRUPT` and `LOW_MEMORY` → `STR_DICT_LOW_MEMORY`
- Modify: `lib/I18n/translations/english.yaml`, `french.yaml`: `STR_RH_FIRMWARE_CORRUPT` ("Corrupt
  file" / "Fichier corrompu"), per `.agents/rules` translation workflow
- Create: `dev/emu-steps/ota.txt`, `ota-corrupt.txt`, `ota-cut.txt`, `ota-rollback.txt`
- Create: `dev/e2e_ota.py` and `mise.toml` task `emu-ota`
- Modify: `docs/reader-xteink/AGENTS.md` ("OTA" section: how to test, how to recover by SD or USB)

**Interfaces:**
- Consumes: Task 6's `FirmwareOffer`, `digestMatches`, error codes; Task 5's log lines.
- `installUpdate`: heap pre-check (`HttpDownloader::MIN_TLS_FREE_HEAP`, `MIN_TLS_MAX_ALLOC`, else
  `LOW_MEMORY`); `esp_ota_begin(next, offer.size)`; `fetchResumable` on
  `/api/v1/firmware/<sha256>` through the shared request setup, sink `write` = upstream's chip-ID and
  board-tag checks, `mbedtls_sha256_update`, `esp_ota_write`, progress on whole-percent change; sink
  `rewind` = `[] { return false; }` (a server ignoring Range stops the transfer). After it: `stopped`,
  `aborted`, `!complete` or a non-2xx status → `esp_ota_abort`, `HTTP_ERROR` (or `WRONG_DEVICE_ERROR`
  from the checks); bytes ≠ `offer.size` or `!digestMatches` → `esp_ota_abort`, `DIGEST_MISMATCH`;
  only then `esp_ota_end`, then `esp_ota_set_boot_partition`. Heap logged before, lowest during,
  after (`[RHUB]` style).
- `dev/e2e_ota.py`: both emulator images are release builds, because the dev env `x4pro` takes its
  version from `scripts/git_branch.py` (`platformio.ini` only, `2.1.0-dev-…`): `x4pro-gh_release`
  with `platformio.local.ini` `version = <v>` (per Global Constraints), `PLATFORMIO_BUILD_FLAGS=
  -DREADER_HUB_TEST_CA -I<root>/dev/out/tls` and its own `PLATFORMIO_BUILD_DIR`, as `mise run
  build-tls` does. Base version `OTA_BASE_VERSION` (default `2026.1.1`), offered version `2099.1.1`;
  `OTA_RELEASE_DIR=<dir>` serves that directory's release instead of building one. It starts the stack
  with `FIRMWARE_RELEASE_DIR`, `dev/tlstest.go proxy` in front, runs the steps files with
  `EMU_BUILD`/`EMU_READER_HUB_URL`, checks the boot version line against the expected one, and puts
  everything back. The steps wait only for `INF` lines or above (release builds log at info).

- [ ] **Step 1:** Write `ota.txt`: Settings, Check for updates, Wi-Fi, Update, wait for the restart,
  `expect-log:` the `firmware marked valid` line; `e2e_ota.py` checks the boot version is the
  release's. Run `mise run emu-ota` → FAIL (install not implemented).
- [ ] **Step 2:** Implement `installUpdate` and the failure texts.
- [ ] **Step 3:** `mise run emu-ota` → `ota.txt` passes; heap lines recorded. If the heap pre-check
  can fail in practice, measure whether a restart (`silentRestart`) frees enough before adding any
  "restart and retry" text; otherwise `STR_DICT_LOW_MEMORY` alone.
- [ ] **Step 4:** `ota-corrupt.txt` (after reader-hub cached the blob, `e2e_ota.py` overwrites the
  cached file's bytes, same name): "Fichier corrompu", reboot shows the old version. `ota-cut.txt`
  (`dev/slow_proxy.py` variant closing the connection at 50 %): the Range resume completes, or the
  install fails and the old version boots. Both pass.
- [ ] **Step 5:** If Task 5 found eink-qemu rollback-capable: `ota-rollback.txt` installs a
  `build-crash-test` image offered as `2099.1.2` and expects the old version after the reset.
  Otherwise record it as a device-only test in `AGENTS.md`.
- [ ] **Step 6:** `mise run sim-build`, `mise run e2e-readerhub` and `mise run smoke-emu` still pass.
  Commit; draft PR `feat: install firmware updates over the air`, with the heap readings.

### Task 8: Deploy and first release (coordinator, not a subagent)

- [ ] **Step 1 (nixos-config):** PR adding to `hosts/srv-1/services/reader-hub.nix` the `firmware`
  block (`repo = "Crocmagnon/reader-xteink"`, `cache_dir = "/var/cache/reader-hub/firmware"`) and
  `CacheDirectory = "reader-hub"` on `reader-hub.service`, plus a header comment line (cache outside
  restic, safe to delete). Dry build, merge, deploy; `reader-hub.service` active; the reader-hub flake
  input points at a reader-hub with Task 4 merged.
- [ ] **Step 2 (reader-xteink):** `git tag xteink-2026.12.1 origin/main && git push origin
  xteink-2026.12.1`. The workflow publishes `xteink-2026.12.1` with both assets; `gh release view`
  shows it immutable and latest; `sha256sum -c SHA256SUMS` on the downloaded pair passes.
- [ ] **Step 3:** Emulator against a local stack (not production) whose fake GitHub serves the real
  release's two files: `OTA_BASE_VERSION=2026.12.0 OTA_RELEASE_DIR=<downloaded release> mise run
  emu-ota` (`ota.txt` only). The base image is built with the test CA, so the download runs over
  the test HTTPS proxy; the real release is only installed and booted, its own TLS (ISRG roots) is not
  exercised here.
- [ ] **Step 4:** `curl` production's `latest` with the X4 Pro's device token from a workstation:
  `200` with `2026.12.1` and the release's hash. The device test (OTA, SD recovery, rollback with a
  crash-test build) waits for the device.
