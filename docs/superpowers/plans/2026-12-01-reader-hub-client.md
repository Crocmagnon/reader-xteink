# reader-hub client, first slice — Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** The X4 Pro shows reader-hub's collections and documents offline, opens them in
CrossPoint's reader, and syncs reading state with reader-hub, manually and at sleep.

**Architecture:** A protocol core without hardware or UI (`lib/ReaderHub/`: client state, update
queue, manifest adoption, wire JSON, position conversion), unit-tested on the host with upstream's
gtest setup (`test/`); a device layer in `src/readerhub/` (storage on the SD card, HTTPS + Wi-Fi
sync runner, the reader-hub screen, reader and sleep hooks). Upstream files get only small,
commented hooks.

**Tech Stack:** C++ (Arduino on ESP32-S3 via pioarduino), upstream's `lib/JsonParser` streaming
parser, `HTTPClient`/`WiFiClientSecure`, gtest; the dev environment of
`docs/superpowers/plans/2026-11-30-dev-env.md` (`mise run build`, `sim-run`, `smoke-sim`,
`smoke-emu`); reader-hub's local stack (`~/Projects/github.com/Crocmagnon/reader-hub/dev/stack`).

**Spec:** `docs/superpowers/specs/2026-12-01-reader-hub-client-design.md` (behavioural reference:
reader-kobo's design, sections Sync, Reading state, Positions; server: reader-hub's spec and
`internal/adapters/httpapi/wire.go`).

## Global Constraints

- Our code in `lib/ReaderHub/`, `src/readerhub/`, `test/reader_hub*/`, `dev/`; hooks in upstream
  files are small, commented `// reader-hub:` hunks. No change to upstream's KOSync, OPDS or local
  library behaviour.
- Wire format exactly reader-hub's `wire.go`: `POST {url}/api/v1/sync` with
  `Authorization: Bearer {token}`, body `{"updates":[...],"held":{doc:version},"saves":[]}`;
  `GET {url}/api/v1/files/{version}`; reply accepted only if fully parsed, `complete` is true and
  the number of documents equals `count`.
- Positions: format `1`, `approximate: true`, fraction = `visibleTextOffset` / visible code points
  of the spine item.
- Storage: `/.reader-hub/config.json` (`url`, `token`); files `/.reader-hub/<document-id>-<version
  prefix>.epub`; client state written atomically (temp file, then rename).
- Manual sync in the foreground on the reader-hub screen, cancelled cleanly when leaving it. Sleep
  sync only if a saved Wi-Fi network is in range and the last successful sync is older than 1 hour,
  with a 60 s budget. The book being read at sleep counts as open.
- HTTPS verified with embedded ISRG Root X1 and X2; `http://` URLs accepted as written.
- Strings through upstream's i18n (English and French at least). No dialogs for sync failures: a
  status line.
- The manifest is parsed as a stream; never the whole reply in RAM.
- Process: branch per task from `main`, draft PR, review fixes as separate commits; upstream's
  technical guidance (`.agents/rules/`) applies (heap discipline, activity lifecycle, input
  ownership).

## Review Focus

1. A reply cut in the middle (connection lost, server restart): nothing deleted, queue intact, state
   file unchanged or consistent — test in Task 2 (truncated fixtures) and Task 4 (cancel mid-sync).
2. Power cut while writing the state or a file: at boot the previous state or the new one is read,
   never a half-written one; a half-downloaded file is never used — Task 3.
3. A position written on the Kobo while the X4 Pro had queued its own: the server's reconciliation
   decides, the device adopts without losing its queued update — Task 2 fixtures from reader-hub's
   reconciliation cases.
4. Leaving the reader-hub screen during a sync, or sleep arriving during the sleep sync's 60 s: no
   crash, no partial rename, next sync resumes — Task 4 and Task 6.
5. Large manifest (500 documents with descriptions): parsed within the heap budget, heap readings
   before/after in the emulator — Task 2 (fixture) and Task 7 (emulator).

---

### Task 1: Protocol types, wire JSON and position conversion

**Files:** Create `lib/ReaderHub/` (`ClientState.h/.cpp`, `Wire.h/.cpp`, `Position.h/.cpp`),
`test/reader_hub/` (gtest suite registered in `test/CMakeLists.txt`), fixtures
`test/reader_hub/fixtures/*.json`.

**Interfaces — Produces:**
- `struct Position { int format = 1; std::string file; int spine; double fraction; bool approximate = true; }`
- `struct Update { std::string id, documentId; int cycle = 0; std::string cycleToken; enum Kind { SetPosition, MarkRead, MarkUnread } kind; std::optional<Position> position; std::string newCycleToken; int64_t baseRev = 0; std::string prevWriteId; }`
- `struct AdoptedState { int cycle; std::string status; Position position; int64_t positionRev; std::string positionWriteId; std::string lastWriteId; }`
- `std::string encodeSyncRequest(const std::vector<Update>&, const std::map<std::string,std::string>& held)`
- `double fractionFromOffset(uint32_t visibleTextOffset, uint32_t totalVisible)` and
  `uint32_t offsetFromFraction(double fraction, uint32_t totalVisible)`.

- [ ] Tests first: encoding matches reader-hub's JSON field names (`document_id`, `cycle_token`,
  `new_cycle_token`, `base_rev`, `prev_write_id`, `position.format/file/spine/fraction/approximate`);
  exactly one of `cycle`/`cycle_token`; offset↔fraction round trip lands on the same page boundary
  for offsets 0, middle and last; fraction clamped to [0,1].
- [ ] Implement, run the suite (`cmake -S test -B build/test && cmake --build build/test --target
  <suite> && build/test/reader_hub/<suite>`), commit, draft PR.

### Task 2: Client state machine and streaming manifest adoption

**Files:** `lib/ReaderHub/Client.h/.cpp`, `lib/ReaderHub/ManifestReader.h/.cpp`, tests and fixtures.

**Interfaces — Consumes:** Task 1 types. **Produces:**
- `class Client` holding the queue, adopted states, tokens, compact manifest; methods
  `queueSetPosition(doc, Position, cycle)`, `queueMarkRead(doc)`, `queueMarkUnread(doc)` (new cycle
  token from an injected RNG), `std::string buildRequest(std::vector<std::string>& sentIds)`,
  `ApplyResult applyReply(Stream&, const std::vector<std::string>& sentIds, const std::set<std::string>& protectedDocs)`
  returning the downloads to do, the documents to delete, and positions to apply.
- `ManifestReader`: streams the reply with `lib/JsonParser`, fills the compact manifest
  (libraries in order, groups, per document: title, authors, site, file, file size, ranks, state).

- [ ] Tests first, from reader-kobo's rules (its design "Reading state"), each a fixture pair
  (state before + reply → state after): coalescing of an unsent `set_position` (new ID, keeps
  `base_rev`/`prev_write_id`); queue trimmed only of sent IDs; token map rewrites queued updates;
  a field with a queued update is not adopted; a newer cycle resets local position and status;
  `position_rev` advanced only when the position is applied; restored server (lower
  `position_rev`) re-queues the local position; protected documents (open or sleep book) are not
  deleted, re-versioned or repositioned; truncated reply, `complete:false`, count mismatch →
  rejected with no change (Review Focus 1); a 500-document manifest parses with bounded memory
  (Review Focus 5).
- [ ] Implement, run, commit, draft PR.

### Task 3: Storage on the SD card

**Files:** `src/readerhub/Storage.h/.cpp` (+ host test with a temp dir if upstream's `test/`
storage stubs allow; otherwise a simulator check).

**Produces:** `loadConfig() -> optional<Config{url, token}>`, `loadState(Client&)`,
`saveState(const Client&)` (temp + rename), `filePath(doc, version)`, `listHeldFiles()`,
`removeDocumentFiles(doc)`; downloads written to `<name>.part` then renamed.

- [ ] Tests: save then load round trip; a leftover temp state file is ignored and the previous state
  kept; a `.part` file is never listed as held and is deleted at next sync (Review Focus 2).
  `/.reader-hub/` hidden from the Library index and the file browser (check upstream's dot-dir rule;
  add a hook only if needed).
- [ ] Implement, run, commit, draft PR.

### Task 4: Sync runner (Wi-Fi, HTTPS, downloads, cancel)

**Files:** `src/readerhub/SyncRunner.h/.cpp`, `src/readerhub/certs.h` (ISRG Root X1, X2 PEM).

**Consumes:** Tasks 2-3. **Produces:** `SyncRunner::run(Budget, CancelToken&) -> SyncOutcome
{ok, offline, unreachable, tokenRefused, error; message}` doing: Wi-Fi up through upstream's
saved networks (bounded), request, stream reply into `Client::applyReply`, save state, downloads
(skip protected), deletions, Wi-Fi off if it turned it on; status line text from the outcome.

- [ ] Verify on the simulator against reader-hub's local stack: start it
  (`~/Projects/github.com/Crocmagnon/reader-hub/dev/stack/up.sh`, read `dev/stack/run/env`), put a
  `config.json` with `READER_HUB_URL` and `READER_HUB_TOKEN` in the simulator's SD (`dev/sd/`
  overlay generated by the scenario wrapper, never committed with a token), trigger a sync from a
  temporary debug entry or the Task 5 screen if already merged; expected: files of the stack's
  documents on the SD, state saved, server sees the device sync.
- [ ] Cancel test: cancel during download → no `.part` renamed, next sync completes (Review
  Focus 4). Token refused → status "Jeton refusé", nothing changed.
- [ ] Commit, draft PR. Do not stop the stack if it was already running; stop it if you started it.

### Task 5: The reader-hub screen

**Files:** `src/readerhub/ReaderHubActivity.h/.cpp` (+ list sub-activities if needed), hook in the
home screen menu of each theme, i18n strings.

**Produces:** a home entry "reader-hub" opening: top level (groups and ungrouped collections in
manifest order), group → collections, collection → documents by rank (title, authors or site,
state); header with the status line and "Synchroniser" (foreground sync with cancel on exit);
hold Confirm / long-press → "Marquer comme lu" / "Marquer comme non lu"; opening a document opens
CrossPoint's reader on its file.

- [ ] Simulator scenario `dev/scenarios/readerhub-browse.txt`: open the screen, sync against the
  stack, walk group → collection → document, open it, back; screenshots at each level. Expected
  texts from the stack's documents on screen.
- [ ] Commit, draft PR.

### Task 6: Reader and sleep hooks

**Files:** hooks in `src/activities/reader/EpubReaderActivity.cpp` / `ReaderActivity.cpp` and the
sleep path in `src/main.cpp` (as upstream's `syncOnSleep`), `src/readerhub/ReaderHooks.h/.cpp`.

**Produces:** on closing a reader-hub document and before sleep with one open: `queueSetPosition`
from its `CrossPointPosition` (`visibleTextOffset` and the spine item's visible total);
end-of-book → `queueMarkRead`; at open: apply the adopted position if written elsewhere and not
applied yet; the open and sleep book passed as protected; sleep sync when a saved network is in
range and last success > 1 h, 60 s budget.

- [ ] Simulator: read a few pages, back → queue has a `set_position`; sync → server holds it;
  change the position on the server side (reader-hub's sync API as a fake second device, scripted
  with curl) → reopen → lands on the moved page. `SLEEP` step with a stale last sync → sleep sync
  runs; with a fresh one → it does not (log lines).
- [ ] Commit, draft PR.

### Task 7: End to end, emulator, docs

**Files:** `dev/scenarios/readerhub-e2e.txt`, `dev/emu-steps/readerhub.txt`, `mise` task
`e2e-readerhub` (starts the stack if needed, runs the scenario, checks the server's state through
its sync API), `docs/reader-xteink/AGENTS.md` (section "reader-hub client": config, testing).

- [ ] Simulator e2e: sync, read, mark read, sync, server shows read; stop the stack → status
  "Serveur injoignable", reading unaffected.
- [ ] Emulator: the same journey through the emulator's Wi-Fi bridge to the stack, heap readings
  before and after a sync (Review Focus 5), reported.
- [ ] Commit, draft PR.
