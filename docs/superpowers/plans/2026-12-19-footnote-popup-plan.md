# Footnotes in a popup — implementation plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or
> superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** tapping a reference to an EPUB note opens a popup at the bottom of the page with the note (text and
images) instead of jumping; footnotes are hidden from the text flow.

**Architecture:** a shared markup helper says what is a note, a hidden footnote, a reference or a backlink. The
chapter parser uses it to hide footnotes and raise references. A streaming extractor copies one note out of a
spine file's XHTML; a layout helper turns it into `Page`s the way the dictionary does, with images; a child
activity draws the current page with the popup over it. One helper in `EpubReaderActivity` routes the three ways
of following a footnote link through the popup first.

**Tech Stack:** C++ (ESP32-C3, PlatformIO), expat, gtest host tests (`test/`), crosspoint-simulator scenarios.

**Spec:** `docs/superpowers/specs/2026-12-19-footnote-popup-design.md` (read it first; this plan does not repeat
its reasons).

## Global Constraints

- Branch `feat/62-footnote-popup`, one draft PR against `main` of `Crocmagnon/reader-xteink`
  (`gh repo set-default Crocmagnon/reader-xteink` first). Review fixes are separate commits.
- Keep the upstream diff small: new code in new files; in upstream files (`ChapterHtmlSlimParser.cpp`, `Section.cpp`,
  `EpubReaderActivity.{h,cpp}`, `ActivityResult.h` if needed, `english.yaml`, `french.yaml`, `test/CMakeLists.txt`)
  only the hooks this plan names.
- `src/util/DictHtmlPages.cpp` is not modified.
- `epub:type` is a space-separated token list: match tokens. The attribute name is literally `epub:type`.
- Note markers: `epub:type` tokens `footnote`, `endnote`, `rearnote`, `note`; `role` `doc-footnote`, `doc-endnote`,
  `doc-note`. Hidden in the flow: `epub:type` tokens `footnote`, `footnotes`; `role` `doc-footnote`. Reference:
  `epub:type` token `noteref` or `role="doc-noteref"`. Backlink: `epub:type` token `referrer` or
  `role="doc-backlink"`.
- Extracted note capped at 16 KB (`MAX_NOTE_BYTES = 16 * 1024`).
- Layout heap gate as the dictionary: 64 KB free and 40 KB largest block before, 40 KB / 32 KB per retained page.
- Popup: at most 40% of the screen height (`320` px in 480×800 portrait, computed from the screen height), full
  width minus the reader's side margins (`getOrientedViewableTRBL` + `SETTINGS.screenMargin`).
- `SECTION_FILE_VERSION` 82 → 83 with a changelog comment line.
- Every user-facing string uses `tr(STR_*)`; new keys go to `lib/I18n/translations/english.yaml` and
  `french.yaml`, then `python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n/`.
- Heavy jobs one at a time; PlatformIO `-j 4` at most.
- Host tests: `cmake -S test -B build/test && cmake --build build/test -j 4 && ctest --test-dir build/test
  --output-on-failure -R <suite>` (prefix with `mise run shell --` if the host lacks a compiler or expat).
- Firmware build: `mise run build`. Simulator: `mise run sim-build`, `mise run sim-run dev/scenarios/<name>.txt`.
- clang-format the touched C++ files (CI checks it).

## Review Focus

1. A reference whose target is in the **same file** (`href="#fn1"`): resolves to the current spine item, not a
   failed lookup. Test in Task 2 (extractor works on any path) and in the Task 4 scenario (same-file note).
2. An **ordinary internal link** (table of contents, cross-reference to a chapter): still jumps, never shows the
   "Note unavailable" message. Test in Task 2 (`NotANote`) and the Task 4 scenario.
3. A **hidden footnote container's heading** (`<section epub:type="footnotes"><h2>Notes</h2>…`) disappears with it,
   while an endnotes chapter stays. Test in Task 1.
4. A note whose **text contains markup** (`<i>`, `<b>`, `&amp;`, non-ASCII): copied well-formed and escaped, laid out
   with its styles. Test in Task 2 (escaping) and Task 3 (italic word laid out).
5. **Two different notes with images** opened one after the other: each shows its own image, not the first one's
   cached file. Test in Task 3 (distinct image base paths per note).

---

### Task 1: Note markup helper, hidden footnotes and raised references in the chapter parser

**Files:**
- Create: `lib/Epub/Epub/NoteMarkup.h` (header-only, inline functions)
- Modify: `lib/Epub/Epub/parsers/ChapterHtmlSlimParser.cpp` (next to the pagebreak check at `:2215-2222`; the `<a>`
  branch at `:2230-2283`; the `<sup>` branch at `:2447-2462`)
- Modify: `lib/Epub/Epub/Section.cpp:97` (version 83, comment "v83: footnotes hidden, note references raised")
- Test: `test/chapter_html_slim_parser/ChapterHtmlSlimParserTest.cpp` (new `TEST_F`s on the `ChapterWebLinkTest`
  fixture, which has `parseHtml`, `hasText`, `allLinks`), and `test/note_markup/NoteMarkupTest.cpp` (new suite,
  registered in `test/CMakeLists.txt` like `page_link`)

**Interfaces:**
- Produces (`NoteMarkup.h`, namespace `NoteMarkup`; `atts` is expat's null-terminated name/value array):
  - `bool hasToken(const char* list, const char* token)` — whitespace-separated token match, null-safe.
  - `bool isNote(const XML_Char** atts)` — note markers (Global Constraints).
  - `bool isHiddenFootnote(const XML_Char** atts)`
  - `bool isNoteRef(const XML_Char** atts)`
  - `bool isBacklink(const XML_Char** atts)`

- [x] **Step 1: Write the failing tests**

`NoteMarkupTest`: `hasToken("footnote foo", "footnote")` true; `hasToken("footnotes", "footnote")` false;
`hasToken(nullptr, "x")` false; `isNote` true for `epub:type="endnote"`, `epub:type="rearnote x"`,
`role="doc-note"`, false for `epub:type="noteref"`; `isHiddenFootnote` true for `epub:type="footnotes"` and
`role="doc-footnote"`, false for `epub:type="endnote"` and `epub:type="note"`; `isBacklink` true for
`role="doc-backlink"` and `epub:type="referrer"`.

Parser tests:
- `FootnoteAsideIsHidden`: `parseHtml("<p>Body</p><aside epub:type=\"footnote\" id=\"n1\"><p>Hidden</p></aside>")`
  → `hasText("Body")`, `!hasText("Hidden")`.
- `FootnotesContainerAndHeadingHidden`: `<section epub:type="footnotes"><h2>Notes</h2><aside …>Gone</aside></section>`
  → neither `Notes` nor `Gone` present.
- `RoleDocFootnoteHidden`: `<div role="doc-footnote"><p>Gone</p></div>` hidden.
- `EndnotesAndNoteBoxStayShown`: `<section epub:type="endnotes"><p>Kept1</p></section><aside epub:type="note"><p>Kept2</p></aside>`
  → both present.
- `NoteRefIsSuperscript`: `<p>Word<a epub:type="noteref" href="#n1">1</a></p>` → the word `1` has the same
  superscript style as `<sup>1</sup>` laid out alone (compare the word style bits the existing sup tests use).
- `NoteRefInsideSupNotRaisedTwice`: `<sup><a role="doc-noteref" href="#n1">1</a></sup>` → same style as plain
  `<sup>1</sup>`.
- `SupInsideNoteRefNotRaisedTwice`: `<a epub:type="noteref" href="#n1"><sup>1</sup></a>` → same style as plain
  `<sup>1</sup>`.

- [x] **Step 2: Run them to verify they fail**

Run: host tests with `-R 'NoteMarkup|ChapterWebLinkTest'`. Expected: NoteMarkup does not build (missing header);
the hiding and superscript tests FAIL on `hasText` / style.

- [x] **Step 3: Implement `NoteMarkup.h`, then the parser hooks**

- Hiding: in `startElement`, where the pagebreak check sets `skipUntilDepth`, also skip when
  `NoteMarkup::isHiddenFootnote(atts)`. Ids inside the skipped subtree are not recorded (spec, "Hiding notes").
- Raising: in the `<a>` branch, when `NoteMarkup::isNoteRef(atts)` and no `<sup>` is open, apply the `<sup>` style
  entry (reuse what the `<sup>` branch pushes); in the `<sup>` branch, do not apply the style again when it opens
  inside a raised reference. Track this with one depth field on the parser, like `footnoteLinkDepth`.
- Bump `SECTION_FILE_VERSION` to 83.

- [x] **Step 4: Run the tests to verify they pass**

Run: the full host suite (`ctest --test-dir build/test --output-on-failure`). Expected: all PASS, including the
existing footnote assertions (`ChapterHtmlSlimParserTest.cpp:438-451`, `:2301-2322`).

- [x] **Step 5: Commit** — `feat(epub): hide footnotes and raise note references (#62)`

### Task 2: Streaming note extractor

**Files:**
- Create: `lib/Epub/Epub/NoteExtractor.h`, `lib/Epub/Epub/NoteExtractor.cpp`
- Test: `test/note_extractor/NoteExtractorTest.cpp` + `CMakeLists.txt` (HalFile stubs as in
  `test/chapter_html_slim_parser/stubs`), registered in `test/CMakeLists.txt`

**Interfaces:**
- Consumes: `NoteMarkup::isNote`, `NoteMarkup::isBacklink` (Task 1).
- Produces:
  ```cpp
  enum class NoteExtractStatus { Ok, NotANote, IdNotFound, TooLarge, Unreadable };
  const char* noteExtractStatusName(NoteExtractStatus);  // for logs
  // Reads the XHTML file at `path` (SD), finds the element with id `id`, and when it is or is inside a note,
  // writes the outermost note element as "<html><body>…</body></html>" into xhtmlOut.
  NoteExtractStatus extractNote(const std::string& path, const char* id, size_t maxBytes, std::string& xhtmlOut);
  constexpr size_t MAX_NOTE_BYTES = 16 * 1024;
  ```

- [x] **Step 1: Write the failing tests** (each writes a small XHTML file to a temp dir, as `parseHtml` does)

- `ExtractsAsideById`: the spec's typical markup (`section epub:type="footnotes"` > `aside id="ntb-001"`), id
  `ntb-001` → `Ok`, output contains `Lire`, `<i>Chaos sous la montagne</i>`, and `1`; no `href="chap2.xhtml`.
- `BacklinkDroppedTextKept`: output has the backlink's text `1` but no `<a` for it.
- `TargetInsideNoteYieldsWholeNote`: `<aside epub:type="footnote"><p id="inner">A</p><p>B</p></aside>`, id `inner`
  → `Ok`, contains `A` and `B`.
- `RoleDocEndnoteRecognised`, `TokenListRecognised` (`epub:type="footnote foo"`).
- `OrdinaryTargetIsNotANote`: `<h2 id="ch3">Chapter</h2>` → `NotANote`, `xhtmlOut` empty.
- `MissingIdNotFound` → `IdNotFound`. `MissingFileUnreadable` → `Unreadable`.
- `OverCapTooLarge`: note of 20 KB text, `maxBytes = MAX_NOTE_BYTES` → `TooLarge`.
- `EscapesTextAndAttributes`: note text `a &amp; b <` (as `&lt;`), `é`; output re-escapes `&amp;`, `&lt;`, keeps
  UTF-8 `é`, and parses back with expat without error.
- `KeepsImageSource`: `<aside epub:type="footnote" id="n"><img src="../img/a.jpg" alt="x"/></aside>` → output keeps
  `src="../img/a.jpg"`.

- [x] **Step 2: Run them to verify they fail** — `-R NoteExtractor`, expected: build fails (no `NoteExtractor.h`).

- [x] **Step 3: Implement `extractNote`**

Streaming expat pass over the file (1 KB reads, like the chapter parser; no namespace processing). The target may
be inside a note that opened before the id is seen, so capture every outermost note while streaming:

```
on start(el):
  if capturing: append start tag (skip backlink tags, keep their children) ; depth++
  elif isNote(el): start capturing at this element (buffer = its start tag)
  if el.id == id: found = true; if not capturing: stop → NotANote
on end(el):
  if capturing and this closes the captured note:
    if found: stop → Ok (wrap buffer in <html><body>…</body></html>)
    else: clear buffer, stop capturing
on any append while capturing: past maxBytes, stop appending and mark the capture overflowed;
  at the end of an overflowed capture: found → TooLarge, else reset
end of file without found → IdNotFound; file cannot be opened → Unreadable
```

Output is re-serialised (escape `& < > "` in text and attribute values), not copied as raw bytes.

- [x] **Step 4: Run the tests to verify they pass** — `-R NoteExtractor`, all PASS.

- [x] **Step 5: Commit** — `feat(epub): extract one note from a spine file (#62)`

### Task 3: Note layout into pages, with images

**Files:**
- Create: `src/util/NotePages.h`, `src/util/NotePages.cpp`
- Test: `test/chapter_html_slim_parser/NotePagesTest.cpp`, added to that suite's `CMakeLists.txt` with
  `${REPO_ROOT}/src/util/NotePages.cpp` (as `DictionaryHtmlPagesTest.cpp` is)

**Interfaces:**
- Produces:
  ```cpp
  enum class NotePagesStatus { Ok, LowMemory, LayoutFailed, Empty };
  const char* notePagesStatusName(NotePagesStatus);
  // Lays out `xhtml` (from extractNote) with the reader's text settings into pages of viewportWidth×viewportHeight.
  // `epub` may be null (no images); `noteFileHref` is the note file's path inside the EPUB (images resolve against
  // its directory); `imageKey` makes the cached image paths unique to this note.
  NotePagesStatus buildNotePages(GfxRenderer& renderer, const std::shared_ptr<Epub>& epub,
                                 const std::string& xhtml, const std::string& noteFileHref,
                                 const std::string& imageKey, uint16_t viewportWidth, uint16_t viewportHeight,
                                 std::vector<std::unique_ptr<Page>>& pagesOut);
  ```

- [x] **Step 1: Write the failing tests** (null `epub`, as the dictionary tests do)

- `LaysOutShortNoteOnOnePage`: `<html><body><aside><p>1. Lire <i>Chaos</i>, roman.</p></aside></body></html>`,
  viewport 440×300 → `Ok`, one page, the word `Chaos` italic.
- `LongNotePaginates`: 3000 characters of text, viewport 440×120 → `Ok`, more than one page.
- `EmptyNoteIsEmpty`: `<html><body><aside></aside></body></html>` → `Empty`.
- `ImageBasePathIsPerNote`: with a stub `Epub` or by reading the parser's `imageBasePath` through the test's
  `#define private public` trick: two calls with image keys `"3_n1"` and `"3_n2"` give different base paths
  ending in `img_note_3_n1_` and `img_note_3_n2_`.

- [x] **Step 2: Run them to verify they fail** — `-R NotePages`, expected: build fails (no `NotePages.h`).

- [x] **Step 3: Implement `buildNotePages`**

Same flow and limits as `buildDictionaryHtmlPages` (`src/util/DictHtmlPages.cpp:194-275`: heap gate, temporary
file, `ChapterHtmlSlimParser`, page and element caps, cleanup), with these differences: temporary file
`/.crosspoint/notehtml.tmp`; the XHTML is written as is (no `writeNormalizedXhtml`: it is already well-formed);
parser arguments `epub`, `contentBase` = directory of `noteFileHref` with its trailing `/`, `imageBasePath` =
`epub->getCachePath() + "/img_note_" + imageKey + "_"` (empty when `epub` is null), `imageRendering` =
`epub ? SETTINGS.imageRendering : 2`. `Empty` when the layout yields no page or no element.

- [x] **Step 4: Run the tests to verify they pass** — `-R 'NotePages|DictionaryHtmlPages'`, all PASS.

- [x] **Step 5: Commit** — `feat(reader): lay out a note into pages with images (#62)`

### Task 4: The popup and the reader hook

**Files:**
- Create: `src/activities/reader/FootnotePopupActivity.h`, `.cpp`
- Modify: `src/activities/reader/EpubReaderActivity.h`, `.cpp` (the tap at `:1060-1069`; `openFootnoteSelect`
  at `:739-770`, both its single-entry shortcut and its result handler; the Home "Footnotes" action and the
  reader menu reach the popup through `openFootnoteSelect`)
- Modify: `lib/I18n/translations/english.yaml` (`STR_NOTE_UNAVAILABLE: "Note unavailable"`), `french.yaml`
  (`STR_NOTE_UNAVAILABLE: "Note indisponible"`), regenerate `lib/I18n/`
- Create: `dev/make_footnotes_epub.py` (writes `dev/sd/footnotes.epub`, committed), `dev/scenarios/footnotes.txt`
- Modify: `dev/scenarios/smoke.txt` only if a second EPUB at the SD root breaks its "only entry" assumption
- Modify: `docs/reader-xteink/AGENTS.md` (Scenarios list: one line for `footnotes.txt`)

**Interfaces:**
- Consumes: `extractNote` (Task 2), `buildNotePages` (Task 3).
- Produces:
  - `bool EpubReaderActivity::openNotePopup(const std::string& href)` — true when the href's target is a note
    (popup or "Note unavailable" message shown), false when the caller must jump (`NotANote`, `IdNotFound`, href
    not resolved, web link).
  - `void EpubReaderActivity::followLink(const std::string& href)` — `if (!openNotePopup(href))
    navigateToHref(href, true);`. The tap and both `navigateToHref` calls of `openFootnoteSelect` call it.
  - `FootnotePopupActivity(GfxRenderer&, MappedInputManager&, std::unique_ptr<Page> readerPage, int readerMarginLeft,
    int readerMarginTop, std::vector<std::unique_ptr<Page>> notePages)` and a message-only constructor taking
    `StrId` instead of `notePages`; it finishes with a cancelled result, nothing to return.

- [x] **Step 1: Write the test EPUB and the failing scenario**

`dev/make_footnotes_epub.py` (stdlib `zipfile`) builds an EPUB 3 with: `chap1.xhtml` holding a reference to a note
in `notes.xhtml` (`<a epub:type="noteref" href="notes.xhtml#n1">1</a>`), a same-file reference (`href="#n2"`, aside
at the end of `chap1.xhtml`), a reference to a long note (`#n3`, about 2500 characters), a reference to a note with a
small JPEG image (`#n4`), a reference to an endnote in `endnotes.xhtml`, and an ordinary link to `chap2.xhtml`;
note texts carry unique words (`Alphanote`, `Betanote`, `Gammanote`, `Endnotetext`). `dev/scenarios/footnotes.txt`
opens the book, taps each reference (coordinates from the first screenshot; the screen text gives the page), and
checks with `WAIT:SCREEN:` that the popup shows the note's word and the reader page is still `1/`, that a tap at the
top of the screen closes it, that the long note shows `1/2` then `2/2` after `SWIPE` up and after `RIGHT`, that
`RIGHT` on its last page closes it, that the ordinary link enters chapter 2, and that `Alphanote` never appears as
page text after turning to the end of chapter 1.

- [x] **Step 2: Run it to verify it fails** — `mise run sim-build && mise run sim-run dev/scenarios/footnotes.txt`.
Expected: FAIL at the first popup `WAIT` (today the tap jumps to `notes.xhtml`).

- [x] **Step 3: Implement `openNotePopup`, `followLink` and `FootnotePopupActivity`**

- `openNotePopup`: resolve the spine index as `navigateToHref` does; the note file is `<cache>/html/<N>.html` when it
  exists, else inflate the spine item to it the way `Section.cpp:346-421` does (reuse that code path if it is
  callable; otherwise a temporary file under the book cache); `extractNote(path, id, MAX_NOTE_BYTES, xhtml)`;
  `NotANote` / `IdNotFound` → return false; `TooLarge` / `Unreadable` → message; `Ok` → `buildNotePages` with the
  popup's inner size and `imageKey = std::to_string(spine) + "_" + id` (sanitised to `[A-Za-z0-9_-]`); not `Ok` →
  message; else open the popup with the current page loaded as `openFootnoteSelect` does.
- Logs (tag `NOTE`): `LOG_INF` on opening (href, xhtml bytes, page count); `LOG_INF` on every false or message
  outcome (href, `noteExtractStatusName` / `notePagesStatusName`).
- Popup: renders the reader page, then a white box with a 1 px border at the bottom, the note page at the reader's
  side margins, `n/m` bottom right when there are several pages; one-page note → box fitted to the page's content
  height. First line without an extra top gap; last line's descenders inside the box. Input: `wasSwipe` Up / Down
  and Right / Left buttons page; Right on the last page and a tap outside the box finish; a tap inside does
  nothing; on finish the reader redraws its page (`requestUpdate`). Message mode: the same box with the
  `tr(STR_NOTE_UNAVAILABLE)` line; any tap or button finishes it.
- Strings and AGENTS.md line as listed in Files.

- [x] **Step 4: Run the scenario and the existing ones to verify they pass**

Run: `mise run sim-run dev/scenarios/footnotes.txt`, `mise run sim-run dev/scenarios/smoke.txt`,
`mise run sim-run dev/scenarios/boot.txt`; look at the popup screenshots (`dev/out/sim/footnotes/shot-*.png`): box at
the bottom, page visible above, image shown in the `n4` popup. Then `mise run build` (X4 Pro firmware) and the full
host suite. Expected: all pass, firmware builds.

- [x] **Step 5: Commit** — `feat(reader): show footnotes in a popup (#62)`; push; open the draft PR
  `feat: footnotes in a popup` (closes #62), short factual description, attribution line.

## After the tasks

- Independent review of the whole branch (Opus, `relecture` skill, verdict with the SHA), fixes as separate commits.
- CI green; PR marked ready; label `à tester` on the PR with what to try on the X4 Pro (spec, "Verification"); flash
  only with Gabriel's agreement; merge after his test.
