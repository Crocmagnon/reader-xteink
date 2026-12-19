# Link menu in the reader: implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** tapping a web link in an EPUB opens a menu with the URL, « Afficher le QR code » and « Ajouter à
Readeck »; saved links are queued on the SD card and sent with the next reader-hub sync.

**Architecture:** web links go through the parser's existing link mechanism (link target, underline, `PageLink`)
but never become footnotes; the reader's tap handler sends `http(s)` hrefs to a fork activity
(`src/readerhub/LinkMenuActivity`). The save queue lives in `ReaderHubClient` (persisted state, format 3), is
encoded in the sync request and trimmed by the reply's `saves` results.

**Tech Stack:** C++20 firmware (PlatformIO, ESP32), host gtest (`test/`), the host simulator (`mise run sim-run`),
reader-hub's local stack for the end-to-end check.

**Spec:** `docs/superpowers/specs/2026-12-19-external-link-menu-design.md`

## Global Constraints

- Everything in the fork; keep the diff in upstream files (`lib/Epub`, `src/activities`) small, new code in
  `src/readerhub/` and `lib/ReaderHub/`.
- Web link = href starting with `http://` or `https://`, case-insensitive on the scheme.
- URLs of 256 bytes or more stay plain text (existing `FOOTNOTE_HREF_LEN` limit).
- No sync started from the reader, no Wi-Fi switched on for a link.
- Wire format (reader-hub `internal/adapters/httpapi/wire.go`): request `"saves":[{"id":"…","url":"…"}]`, reply
  `"saves":[{"id":"…","ok":true|false,"error":"…"?}]`; a save missing from the reply is sent again next sync.
- French copy (English in `english.yaml`, French in the French file): « Afficher le QR code » / "Show QR code";
  « Ajouter à Readeck » / "Add to Readeck"; « Lien gardé, envoi à la prochaine synchronisation » / "Link kept, sent
  at next sync"; « Ajout à Readeck refusé : %s » / "Add to Readeck refused: %s"; « erreur inconnue » /
  "unknown error".
- Strings through `tr(STR_*)` and `python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n/`.
- Every new heap allocation justified (`.agents/rules/hardware-resources.md`); no allocation in the page-turn path
  beyond the existing link vector.
- CI (`CI (build)`: clang-format, cppcheck, builds, unit tests) green.

## Review Focus

- An existing state file (format 2) must load with an empty save queue, never be set aside (would lose queued
  positions): Task 2 test `ReadsFormat2WithoutSaves`.
- A sync reply that is not accepted (incomplete, invalid) must leave the queue untouched: Task 2 test
  `RejectedReplyKeepsSaves`.
- An href with an entity (`&amp;`) must reach the menu and the queue decoded (`&`): Task 1 test
  `WebLinkHrefIsDecoded`.
- A web link wrapped over two lines is tappable on both parts and is still not a footnote: Task 1 test
  `WebLinkAcrossBlocksKeepsTarget`.
- The same URL saved twice queues one entry: Task 2 test `SameUrlQueuedOnce`.

---

### Task 1: Web links in the EPUB parser

**Files:**
- Modify: `lib/Epub/Epub/parsers/ChapterHtmlSlimParser.cpp` (`isInternalEpubLink` ~249, `<a>` start ~2228-2262,
  link re-add ~934, link end ~2942-2953)
- Modify: `lib/Epub/Epub/Section.cpp:96` (`SECTION_FILE_VERSION` 81 → 82)
- Test: `test/chapter_html_slim_parser/ChapterHtmlSlimParserTest.cpp`

**Interfaces:**
- Produces: `bool isWebLink(const char* href)` in a new header `lib/Epub/Epub/WebLink.h` (inline; true for
  `http://`/`https://`, scheme case-insensitive). Used by Task 4. Pages carry web links in `Page::links` as
  `PageLink` with the full URL in `href`; `Page::footnotes` never holds a web link.

- [x] **Step 1: Write the failing tests** (in the existing parser test file, using its page-building helpers):
  - `WebLinkBecomesPageLink`: `<p>See <a href="https://example.com/a">this</a>.</p>` → one `PageLink` with href
    `https://example.com/a`, zero footnotes.
  - `WebLinkSchemeCaseInsensitive`: `HTTPS://Example.com` → one `PageLink`.
  - `WebLinkHrefIsDecoded`: `href="https://e.com/?a=1&amp;b=2"` → href `https://e.com/?a=1&b=2`.
  - `WebLinkTooLongStaysText`: an href of 256 bytes → no `PageLink`, no footnote, text present.
  - `WebLinkAcrossBlocksKeepsTarget`: a web link whose text wraps over two lines (narrow viewport) → two `PageLink`
    boxes with the same href, zero footnotes.
  - `InternalLinkStillFootnote`: an existing internal footnote link keeps its footnote entry (guards regression).
  - `MailtoStaysText`: `mailto:` → no `PageLink`.
  - `isWebLink` unit cases: `http://a`, `HTTP://a` true; `ftp://a`, `#x`, `ch2.xhtml`, `""`, `nullptr` false.
- [x] **Step 2: Run** `cmake -S test -B build/test && cmake --build build/test --target ChapterHtmlSlimParserTest && build/test/chapter_html_slim_parser/ChapterHtmlSlimParserTest`: the new tests FAIL (no link for web hrefs).
- [x] **Step 3: Implement.** Add `WebLink.h`. In the `<a>` handler, a web link gets a link target and the underline
  like an internal one, but `currentFootnote.href` stays empty so the link end creates no footnote entry; the
  re-add at ~934 must then take the href from the link target, not from `currentFootnote.href` (keep a parser
  field for the current link's href). `javascript:` stays excluded. Bump `SECTION_FILE_VERSION` to 82.
- [x] **Step 4: Run** the suite: all PASS, including the existing ones. Run `ctest --test-dir build/test -R "page_link|chapter" --output-on-failure`.
- [x] **Step 5: Commit** `feat(reader): web links in EPUBs become tappable links`.

### Task 2: Save queue in the reader-hub client

**Files:**
- Modify: `lib/ReaderHub/ReaderHubClient.h/.cpp`, `lib/ReaderHub/WireJson.h/.cpp`, `lib/ReaderHub/ManifestReader.h/.cpp`,
  `lib/ReaderHub/Persistence.h/.cpp`
- Test: `test/reader_hub/ReaderHubClientTest.cpp`, `test/reader_hub/PersistenceTest.cpp`, `test/reader_hub/ReaderHubTest.cpp`
  (wire), fixtures under `test/reader_hub/fixtures/` as needed

**Interfaces:**
- Produces, in `ReaderHubClient`:
  - `struct SaveRequest { std::string id, url; bool operator==(const SaveRequest&) const = default; };` (in `ClientState.h`)
  - `struct SaveResult { std::string id; bool ok = false; std::string error; };` (in `ClientState.h`)
  - `bool queueSave(const std::string& url);` false when the URL is already queued (nothing added); id from `newId`.
  - `std::vector<SaveRequest> saves;` (persisted, request order)
  - `ApplyResult` gains
    `std::vector<SaveResult> refused;` (results with `ok == false`), and accepted replies drop every save whose id
    the reply answers (ok or not).
- `encodeSyncRequest(updates, held, saves)` gains `const std::vector<SaveRequest>& saves`; `buildRequest` passes
  `saves` (all of them). The `"saves"` key is always present (`[]` when empty), as today.
- `ManifestReader` gains `std::vector<SaveResult> saves;` filled from the reply's top-level `"saves"` array.
- `STATE_FORMAT_VERSION` 2 → 3; format 3 appends the saves after the existing content; `readState` of a format-2
  file returns Ok with `saves` empty.

- [ ] **Step 1: Write the failing tests:**
  - `QueueSaveAddsEntry` / `SameUrlQueuedOnce` (second `queueSave` returns false, `saves.size() == 1`).
  - `RequestCarriesSaves`: `buildRequest` JSON has `"saves":[{"id":"<id>","url":"https://e.com/a"}]`; with no
    saves `"saves":[]`. URL with `"` and `\` is JSON-escaped.
  - `ReplySavesParsed`: reply fixture with `"saves":[{"id":"a","ok":true},{"id":"b","ok":false,"error":"Readeck non configuré"},{"id":"c","ok":false}]` → three `SaveResult`s.
  - `AcceptedReplyDropsAnsweredSaves`: queue a, b, d; reply answers a (ok) and b (refused) → `saves == {d}`,
    `refused` holds b with its error.
  - `RejectedReplyKeepsSaves`: incomplete reply (`complete:false`) → `saves` unchanged, `accepted == false`.
  - `SavesRoundTrip`: `writeState` then `readState` keeps `saves`.
  - `ReadsFormat2WithoutSaves`: a format-2 state blob (existing fixture or one written by the current code before
    the change, kept as a fixture) → `StateLoad::Ok`, `saves` empty, the rest intact.
- [ ] **Step 2: Run** `cmake --build build/test --target ReaderHubTest && ctest --test-dir build/test -R reader_hub --output-on-failure`: new tests FAIL.
- [ ] **Step 3: Implement** as in Interfaces. A save added while a sync request is in flight and not answered by
  its reply stays queued (only answered ids are dropped).
- [ ] **Step 4: Run** the reader_hub tests: all PASS (memory test included).
- [ ] **Step 5: Commit** `feat(reader-hub): queue links to save to Readeck`.

### Task 3: Saving from the device and showing refusals

**Files:**
- Modify: `src/readerhub/ReaderHooks.h/.cpp`, `src/readerhub/SyncRunner.cpp`, `src/readerhub/HubSession.h/.cpp`,
  `src/readerhub/ReaderHubActivity.cpp` (status line ~400-418), `lib/I18n/translations/*.yaml` + generated files

**Interfaces:**
- Consumes: `ReaderHubClient::queueSave`, `ApplyResult::refused` (Task 2).
- Produces: `bool readerhub::hubConfigured();` (config file present and valid) and
  `bool readerhub::saveLink(const std::string& url);` in `ReaderHooks.h`: takes the session lock, `queueSave`,
  saves the state at once; true when the link is queued (also when already queued), false when reader-hub is not
  configured or the state cannot be saved. Never starts a sync. Used by Task 4.

- [ ] **Step 1:** In `SyncRunner.cpp` after `applyReply`: log each refused save to `sync.log`
  (`save refused <id>: <error>`) and keep the first refusal's text in `HubSession` as a one-shot message
  (`std::string takeSaveRefusal()`; not persisted). Log the count of saves sent with the request.
- [ ] **Step 2:** In `ReaderHubActivity`, when `takeSaveRefusal()` is non-empty, the status line shows
  `STR_RH_SAVE_REFUSED` with that text, or `STR_RH_UNKNOWN_ERROR` when the text is empty, in place of the sync time,
  once.
- [ ] **Step 3:** Add the strings of Global Constraints (`STR_LINK_SHOW_QR`, `STR_LINK_ADD_READECK`,
  `STR_LINK_KEPT`, `STR_RH_SAVE_REFUSED`, `STR_RH_UNKNOWN_ERROR`), regenerate i18n.
- [ ] **Step 4:** `mise run build` and `mise run sim-build` succeed; existing reader-hub scenarios
  (`readerhub-sync.txt`) still pass against the local stack.
- [ ] **Step 5: Commit** `feat(reader-hub): send queued links with the sync, show refusals`.

### Task 4: Link menu in the reader

**Files:**
- Create: `src/readerhub/LinkMenuActivity.h/.cpp`
- Modify: `src/activities/reader/EpubReaderActivity.cpp:1041-1049` (tap routing),
  `src/activities/reader/QrDisplayActivity.h/.cpp` (optional caption)
- Create: `dev/sd/links-test.epub` (small EPUB with a web link to the stack's articles, an internal link and a
  footnote) and `dev/scenarios/readerhub-link-save.txt`; document the scenario in `docs/reader-xteink/AGENTS.md`

**Interfaces:**
- Consumes: `isWebLink` (Task 1), `readerhub::hubConfigured`, `readerhub::saveLink` (Task 3).
- Produces: `LinkMenuActivity(GfxRenderer&, MappedInputManager&, std::string url)`; `QrDisplayActivity` gains a
  constructor argument `std::string caption = ""` drawn under the code, truncated to the width.

- [ ] **Step 1:** Tap routing: in the link-tap branch, `isWebLink(link->href)` → start `LinkMenuActivity` for
  result (back to the same page after), else `navigateToHref` as today.
- [ ] **Step 2:** `LinkMenuActivity`: header = the URL truncated with an ellipsis; items « Afficher le QR code »
  (opens `QrDisplayActivity` with the URL as payload and caption; closing it returns to the page) and, only when
  `hubConfigured()`, « Ajouter à Readeck » (`saveLink`, then a short `STR_LINK_KEPT` notice, back to the page).
  Built from the shared list/popup UI the reader already uses (see `EpubReaderFootnoteSelectActivity`), touch and
  buttons; Back closes.
- [ ] **Step 3:** Simulator scenario `readerhub-link-save.txt`: open `links-test.epub`, tap the web link, the menu
  shows (`WAIT:SCREEN: .*Readeck`), open the QR (screenshot), back, tap again, « Ajouter à Readeck », the notice
  shows, back home, the reader-hub screen syncs; then check the bookmark exists in the stack's Readeck
  (`stack.py`), and that tapping the internal link still navigates. Run it against the local stack.
- [ ] **Step 4:** `mise run build`, the scenario passes, `ctest` all green, clang-format clean.
- [ ] **Step 5: Commit** `feat(reader): link menu with QR code and Add to Readeck`.

### Finish

- [ ] Final whole-branch review (relecture skill), fixes as separate commits, CI green.
- [ ] PR marked ready; label `à tester` with the device check of the spec ("Verification on the X4 Pro"); flash
  only with Gabriel's agreement; merge after his test.
