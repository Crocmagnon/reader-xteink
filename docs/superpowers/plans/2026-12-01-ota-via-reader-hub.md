# OTA via reader-hub Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Update the X4 Pro's firmware over the air, by hand from Settings, from the fork's own
GitHub releases, served by reader-hub.

**Architecture:** A tag on `Crocmagnon/reader-xteink` builds `x4pro` and publishes an immutable
release with the `.bin` and `SHA256SUMS`. reader-hub's new `firmware` domain asks GitHub for the
latest release on demand, caches the verified asset by SHA-256 and serves it to CrossPoint devices.
On the device, a fork-owned updater behind upstream's `OtaUpdateActivity` checks reader-hub, streams
the image to the inactive slot over verified TLS, checks the SHA-256 and switches slots; the new image
is marked valid only once Home is shown.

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
  behind the device token, CrossPoint client type only (Kobo token → `404`).
- reader-hub config block: `"firmware": {"repo", "asset", "sums", "cache_dir", "api_url"}`;
  `asset` default `reader-xteink-{version}-{board}.bin`, `sums` default `SHA256SUMS`, `cache_dir`
  default `<state_dir>/firmware`, `api_url` default `https://api.github.com`. Absent block: endpoints
  404. Latest release re-asked after 10 minutes; cached files never revalidated.
- reader-hub layout: domain declares ports, adapters never import each other, ports take and return
  domain types or plain values; `mise run lint` and `mise run test` green.
- reader-xteink: our code in `src/readerhub/`, `lib/ReaderHub/`, `dev/`, `docs/`; upstream files only
  in short commented hunks (`// reader-hub:`); `OtaUpdater.cpp` untouched; `bin/clang-format-fix`
  (clang-format ≥ 21) before each commit touching C++.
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
  create xteink-<version> --draft --title <version> --notes "Based on CrossPoint <upstream version
  from platformio.ini>, upstream/develop <merge-base sha>" --target <sha> <bin> SHA256SUMS`; on tag
  push only, `gh release edit xteink-<version> --draft=false`. `permissions: contents: write`.
- [ ] **Step 6:** Locally: write `platformio.local.ini` with `version = 2026.12.0`, `mise run pio --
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
  type Offer struct { Version string; Board Board; Size int64; SHA256 reading.FileVersion }
  type Asset struct { Name string; Size int64; URL string }
  type Release struct { Tag string; Assets []Asset }
  type Releases interface {               // the newest published release
      Latest(ctx context.Context) (Release, error)
      Download(ctx context.Context, a Asset) (io.ReadCloser, error)
  }
  type Blobs interface {                  // files.Store satisfies it
      Put(r io.Reader) (reading.FileVersion, int64, error)
      Open(v reading.FileVersion) (io.ReadSeekCloser, error)
      Remove(v reading.FileVersion) error
  }
  type Config struct { AssetPattern, SumsName, TagPrefix string } // TagPrefix "xteink-"
  func NewService(r Releases, b Blobs, c Config, now func() time.Time) *Service
  func (s *Service) Latest(ctx context.Context, b Board) (Offer, error)
  func (s *Service) Open(ctx context.Context, v reading.FileVersion) (io.ReadSeekCloser, error)
  var ErrNoFirmware, ErrUpstream error
  ```
- `Latest`: release cached in memory for 10 minutes (`now`); version = tag without `TagPrefix`;
  asset name = pattern with `{version}`, `{board}`; sums parsed from the `SumsName` asset
  (`<hex>  <name>` lines); asset downloaded once into `Blobs`, its hash compared with the sums
  (mismatch: `Remove`, log, `ErrNoFirmware`); offers are remembered by (tag, board) and never
  re-verified. Concurrent calls download once (a mutex is enough). `Open` serves only a hash it has
  offered.

- [ ] **Step 1: Write the failing tests:** `TestLatestDownloadsVerifiesAndOffers` (offer equals
  `{2026.12.1, x4pro, len, sha}`; one download), `TestLatestReusesWithinTenMinutes` (second call: no
  `Releases.Latest`), `TestLatestReasksAfterTenMinutes`, `TestLatestNoAssetForBoard` (`ErrNoFirmware`),
  `TestLatestMissingSums`, `TestLatestAssetNotInSums`, `TestLatestHashMismatch` (`ErrNoFirmware`,
  blob removed), `TestLatestGitHubDownUsesCache` (earlier offer returned), `TestLatestGitHubDownNothingCached`
  (`ErrUpstream`), `TestOpenUnknownHash` (`ErrNoFirmware`), `TestParseBoard`.
- [ ] **Step 2:** `go test ./internal/domain/firmware/` → FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** `mise run test && mise run lint` → PASS. Commit; draft PR `feat: firmware domain`.

### Task 4: GitHub adapter, config, endpoints, local stack (reader-hub)

**Files:**
- Create: `internal/adapters/github/releases.go`, `releases_test.go` (`httptest` server)
- Modify: `internal/adapters/config/config.go` (+test): `Firmware *Firmware` with `Repo, Asset, Sums,
  CacheDir, APIURL string`
- Modify: `internal/domain/hub/ports.go`: `DeviceUser` also returns `ClientType` (sqlite adapter and
  callers follow)
- Modify: `internal/adapters/httpapi/server.go` (+test): the two handlers; `New` takes a
  `*firmware.Service` (nil: 404)
- Modify: `cmd/reader-hub/main.go` (wire in `serve`), `cmd/reader-hub/e2e_test.go` (one OTA case)
- Modify: `dev/stack/up.sh`, `dev/stack/stack.py`, `dev/stack/README.md`: with
  `FIRMWARE_RELEASE_DIR=<dir>` set, serve a fake GitHub (stdlib `http.server`: `GET
  /repos/<repo>/releases/latest` built from the files in the dir, assets under `/assets/<name>`)
  and add the `firmware` block with its `api_url`

**Interfaces:**
- Consumes: Task 3's `Releases`, `Blobs`, `Service`, `ErrNoFirmware`, `ErrUpstream`.
- Produces: `github.New(apiURL, repo string, hc *http.Client) *Releases`; the endpoints of Global
  Constraints, with `Cache-Control: no-store` on `latest`, `ETag` and `http.ServeContent` on the
  file. Logs device and `User-Agent` on each call.
- GitHub calls: `GET {api}/repos/{repo}/releases/latest`, `Accept: application/vnd.github+json`;
  assets via their `browser_download_url`, redirects followed; responses bounded (release JSON 1 MiB,
  asset 8 MiB).

- [ ] **Step 1: Write the failing tests:** adapter `TestLatestParsesAssets`, `TestLatestNotFound`
  (no release → `firmware.ErrNoFirmware`), `TestDownloadFollowsRedirect`, `TestDownloadTooLarge`;
  config `TestFirmwareDefaults` (asset, sums, cache_dir, api_url defaults), `TestFirmwareRepoRequired`;
  httpapi `TestFirmwareLatest` (200 body), `TestFirmwareLatestKoboToken` (404),
  `TestFirmwareLatestNotConfigured` (404), `TestFirmwareLatestUpstreamDown` (502),
  `TestFirmwareFileRange` (`Range: bytes=10-` → 206, rest of the file), `TestFirmwareFileNoToken`
  (401); e2e `TestE2EFirmware` (fake GitHub, device token, check then download, bytes hash to the
  offer).
- [ ] **Step 2:** Run → FAIL.
- [ ] **Step 3:** Implement.
- [ ] **Step 4:** `mise run test && mise run lint` → PASS.
- [ ] **Step 5:** Stack check: put a dummy `reader-xteink-2099.1.1-x4pro.bin` and its `SHA256SUMS` in a
  dir, `FIRMWARE_RELEASE_DIR=<dir> dev/stack/up.sh`, then `curl -H "Authorization: Bearer
  $READER_HUB_TOKEN" "$READER_HUB_URL/api/v1/firmware/latest?board=x4pro"` → the offer;
  `curl … /api/v1/firmware/<sha>` | `sha256sum` → same hash. `down.sh`. Commit; draft PR
  `feat: serve firmware updates to CrossPoint devices`.

### Task 5: Rollback (reader-xteink)

Independent of reader-hub; can run in parallel with Tasks 2–4.

**Files:**
- Create: `src/readerhub/OtaValidity.{h,cpp}`: `bool verifyRollbackLater()` returning true (overrides
  the core's weak symbol); `void readerhub::logBootSlot()` (running partition label and its
  `esp_ota_get_state_partition` state, `[OTA]` tag); `void readerhub::markFirmwareValid()` (calls
  `esp_ota_mark_app_valid_cancel_rollback()` once, logs `firmware marked valid` only when the state
  was `ESP_OTA_IMG_PENDING_VERIFY`). Under `#ifdef READER_XTEINK_OTA_CRASH_TEST`, `logBootSlot`
  calls `abort()` (test builds only).
- Modify: `src/main.cpp` (`logBootSlot()` in setup; `markFirmwareValid()` where Home is first
  entered), one line each, `// reader-hub:`
- Modify: `mise.toml` (task `build-crash-test`: `-DREADER_XTEINK_OTA_CRASH_TEST` into
  `.pio/build-crash/`), `docs/reader-xteink/AGENTS.md` ("Rollback")

- [ ] **Step 1:** `mise run build && mise run smoke-emu`; the log shows the slot line and no
  `firmware marked valid` (a USB-flashed image is not pending). Check `strings` that the symbol
  `verifyRollbackLater` is ours (`nm` on the ELF: one definition, in `OtaValidity`).
- [ ] **Step 2:** Check whether eink-qemu runs a rollback-capable bootloader and keeps `otadata`
  across restarts (its flash image builder in `dev/emu.py`, eink-qemu's docs). Record the answer in
  `AGENTS.md`; Task 7's rollback steps depend on it.
- [ ] **Step 3:** Commit; draft PR `feat: roll back a firmware that does not reach Home`, with the
  boot log lines and the eink-qemu finding.

### Task 6: Update check through reader-hub (reader-xteink)

**Files:**
- Create: `lib/ReaderHub/FirmwareOffer.{h,cpp}` (host-tested): parse the offer JSON, version
  comparison, hex digest compare
- Create: `test/reader_hub/FirmwareOfferTest.cpp` (+ `test/reader_hub/CMakeLists.txt`)
- Create: `src/readerhub/FirmwareUpdater.{h,cpp}`: the methods `OtaUpdateActivity` calls
  (`checkForUpdate`, `isUpdateNewer`, `getLatestVersion`, `installUpdate`, `getProcessedSize`,
  `getTotalSize`) plus `size_t getSize() const`; `installUpdate` returns `INTERNAL_UPDATE_ERROR` in
  this task
- Modify: `src/activities/settings/OtaUpdateActivity.h` (include and member type:
  `readerhub::FirmwareUpdater updater;`), `OtaUpdateActivity.cpp` (size line on the offer screen;
  texts for not configured, unreachable, token refused)
- Modify: upstream i18n sources for the new strings (FR and EN), per `.agents/rules` translation
  workflow
- Create: `dev/scenarios/ota-check.txt`, `ota-uptodate.txt`, `ota-unconfigured.txt` (simulator)

**Interfaces:**
- Produces (`lib/ReaderHub/FirmwareOffer.h`):
  ```cpp
  struct FirmwareOffer { std::string version, board, sha256; size_t size = 0; };
  bool parseFirmwareOffer(const char* json, size_t len, FirmwareOffer& out);  // false: malformed
  bool isNewerVersion(const char* latest, const char* current);  // upstream's 3-segment rule, -rc kept
  bool digestMatches(const uint8_t (&sha)[32], const std::string& hex);
  ```
- `FirmwareUpdater::OtaUpdaterError` = upstream's `OtaUpdater::OtaUpdaterError` values plus
  `NOT_CONFIGURED`, `UNAUTHORIZED`, `DIGEST_MISMATCH`, `LOW_MEMORY`.
- Check request: `GET <url>/api/v1/firmware/latest?board=<board_tag::boardName()>`, config via the
  reader-hub client's loader, TLS setup and SNTP wait as `SyncRunner`'s (share them, not copy:
  move the request setup into a function both call). `404` → `NO_UPDATE`.

- [ ] **Step 1: Write the failing tests:** `FirmwareOfferTest.Parses` (fixture
  `{"version":"2026.12.2","board":"x4pro","size":5419296,"sha256":"<64 hex>"}`),
  `RejectsBadDigestLength`, `RejectsMissingField`, `Newer` (`2026.12.2` > `2026.12.1`,
  `2026.12.1` > `2.1.0`), `NotNewer` (`2026.12.1` vs `2026.12.1`, `2026.12.1` vs `2099.1.1`),
  `DigestMatches`, `DigestMismatch`.
- [ ] **Step 2:** `cmake -S test -B build/test -G Ninja && cmake --build build/test && ctest
  --test-dir build/test -R FirmwareOffer` → FAIL.
- [ ] **Step 3:** Implement `FirmwareOffer`, then `FirmwareUpdater::checkForUpdate` and the activity
  hunks.
- [ ] **Step 4:** Host tests pass; `mise run build` passes.
- [ ] **Step 5:** Simulator against the stack of Task 4 with `FIRMWARE_RELEASE_DIR` holding a dummy
  `2099.1.1` release: `ota-check` reaches the offer screen (`WAIT:SCREEN: .*2099\.1\.1`), shows
  the size; `ota-uptodate` (empty release dir: the server answers 404) shows "Pas de mise à jour";
  `ota-unconfigured` (no config) shows the not-configured text. Commit; draft PR
  `feat: check for firmware updates through reader-hub`.

### Task 7: Install over the air (reader-xteink)

Prerequisite: PR #19 (emulator HTTPS with a test CA) merged.

**Files:**
- Modify: `src/readerhub/FirmwareUpdater.cpp`: `installUpdate`
- Create: `dev/emu-steps/ota.txt`, `ota-corrupt.txt`, `ota-cut.txt`, `ota-rollback.txt`
- Create: `dev/e2e_ota.py` and `mise.toml` task `emu-ota`: builds the current firmware and a second
  one with `platformio.local.ini` version `2099.1.1` into its own build dir, puts the latter as a
  release in a temp dir, starts the stack with `FIRMWARE_RELEASE_DIR`, the TLS proxy of PR #19, runs
  the steps files, puts everything back. With `OTA_RELEASE_DIR=<dir>` it serves that directory's
  release instead of building `2099.1.1`, and `OTA_BASE_VERSION=<v>` builds the starting firmware
  with that version (Task 8)
- Modify: `docs/reader-xteink/AGENTS.md` ("OTA" section: how to test, how to recover by SD or USB)

**Interfaces:**
- Consumes: Task 6's `FirmwareOffer`, `digestMatches`, error codes; Task 5's boot log lines.
- `installUpdate`: heap pre-check (`HttpDownloader::MIN_TLS_FREE_HEAP`, `MIN_TLS_MAX_ALLOC`, else
  `LOW_MEMORY`); `esp_ota_begin(next, OTA_SIZE_UNKNOWN)`; `fetchResumable` on
  `/api/v1/firmware/<sha256>` with token and `ROOT_CERTS`; per chunk: upstream's chip-ID and board-tag
  checks, `mbedtls_sha256_update`, `esp_ota_write`, progress on whole-percent change; then
  `esp_ota_end`; size ≠ offer or `!digestMatches` → `DIGEST_MISMATCH` and no slot switch; else
  `esp_ota_set_boot_partition`. Heap logged before, lowest during, after (`[RHUB]` style).

- [ ] **Step 1:** Write `ota.txt`: Settings, Check for updates, Wi-Fi, Update, wait for the restart,
  `expect-log:` the `firmware marked valid` line; `dev/e2e_ota.py` then checks the log's boot
  version equals the release's (`2099.1.1` by default). Run `mise run emu-ota`
  → FAIL (install not implemented).
- [ ] **Step 2:** Implement `installUpdate`.
- [ ] **Step 3:** `mise run emu-ota` → `ota.txt` passes; heap lines recorded.
- [ ] **Step 4:** `ota-corrupt.txt` (the fake release serves a file whose bytes differ from its
  `SHA256SUMS` after reader-hub cached it: replace the cached blob file): "Fichier corrompu", reboot
  shows the old version. `ota-cut.txt` (`dev/slow_proxy.py` variant closing the connection at 50 %):
  resume completes, or failure with the old version booting. Both pass.
- [ ] **Step 5:** If Task 5 found eink-qemu rollback-capable: `ota-rollback.txt` installs a
  `build-crash-test` image as `2099.1.2` and expects the old version after the reset. Otherwise
  record it as a device-only test in `AGENTS.md`.
- [ ] **Step 6:** `mise run e2e-readerhub` and `mise run smoke-emu` still pass. Commit; draft PR
  `feat: install firmware updates over the air`, with the heap readings.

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
  release's two files: a `2026.12.0` local build updates to `2026.12.1` (`OTA_BASE_VERSION=2026.12.0
  OTA_RELEASE_DIR=<downloaded release> mise run emu-ota`, `ota.txt` only).
- [ ] **Step 4:** `curl` production's `latest` with the X4 Pro's device token from a workstation:
  `200` with `2026.12.1` and the release's hash. The device test (OTA, SD recovery, rollback with a
  crash-test build) waits for the device.
