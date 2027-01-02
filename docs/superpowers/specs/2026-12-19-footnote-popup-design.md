# Footnotes in a popup — design

Date: 2026-12-19 · Status: draft, awaiting Gabriel's approval · Issue: https://github.com/Crocmagnon/reader-xteink/issues/62

Prior art: reader-kobo did the same feature ([issue #84](https://github.com/Crocmagnon/reader-kobo/issues/84),
[PR #85](https://github.com/Crocmagnon/reader-kobo/pull/85), design
`docs/plans/2026-12-19-footnote-popup-design.md` in reader-kobo). Gabriel approved its decisions there; this design
keeps them unless the hardware or CrossPoint's code says otherwise, and reuses the traps it met on the device.

## Intent

In an EPUB, tapping a footnote reference ("¹") must show the note without leaving the page being read. Today the
reader follows the reference like any internal link (`src/activities/reader/EpubReaderActivity.cpp:1060-1069`,
`navigateToHref`): it jumps to the note, shown as ordinary text at the end of the chapter, pushes the position on
the link stack, and Back returns. The notes also clutter the end of the chapter.

Typical book markup (EPUB 3), reference and note often in two different spine files:

```html
<!-- chap2.xhtml -->
<a epub:type="noteref" role="doc-noteref" href="chap2-2.xhtml#ntb-001">1</a>
<!-- chap2-2.xhtml -->
<section epub:type="footnotes">
  <aside epub:type="footnote" role="doc-footnote" id="ntb-001">
    <p><a href="chap2.xhtml#ap_ntb-001-1" epub:type="referrer" role="doc-backlink">1</a>. Lire <i>Chaos sous la montagne</i>, roman.</p>
  </aside>
</section>
```

## Goals

- Tapping a link whose target is a note opens a popup at the bottom of the screen, over the page, with the note's
  text. The page does not move.
- A note taller than the popup reads page by page.
- Tapping outside the popup closes it.
- Footnotes are no longer shown in the text flow.

## Non-goals

- Note placed at the bottom of the page itself (touches all the pagination; abandoned in reader-kobo).
- Smooth pixel scrolling in the popup (renders badly on e-ink).
- Formats other than EPUB (XTC, TXT).
- Upstream contribution: this is a fork feature (see "Constraints" on the upstream diff).

## Anti-goals

- An internal link that is not a note changes behaviour: it must still jump to its target.
- A note becomes unreachable: if the popup cannot be built (target not found, file unreadable, not enough memory),
  the tap falls back to today's jump, with a log line.

## Constraints

- ESP32-C3, about 380 KB usable RAM, no PSRAM. Laying out HTML into pages costs about 21 KB with the existing
  dictionary path, which requires 64 KB free heap and a 40 KB largest block up front (`src/util/DictHtmlPages.cpp:21-23`).
  The popup holds its pages only while it is open.
- The note may be in another spine file than the reference: it is read from that file, not from the current page.
- Chapter layout is cached on SD (`lib/Epub/Epub/Section.cpp`, `SECTION_FILE_VERSION = 82` at `:97`). Hiding notes
  changes layout, so the version is bumped.
- Keep the diff with upstream small (fork rule, `docs/reader-xteink/AGENTS.md`): new code goes in new files; the
  touch points in upstream files (`EpubReaderActivity`, `ChapterHtmlSlimParser`, `Section.cpp`) stay a few lines each.
- Device: X4 Pro, 480×800 portrait, GT911 touch, Left, Right and Power buttons, capacitive Home key. Design for touch.

## Approaches

1. **Popup at the bottom of the page; the note is extracted and laid out on demand** — chosen by Gabriel
   (2026-12-19). Reuses the dictionary's HTML-to-pages path and the reader's overlay drawing. One hook in the link
   tap, a contained diff.
2. **Full screen, like the dictionary definition** (`DictionaryDefinitionActivity`): cheaper, but the page is out of
   sight. Rejected: it is not a popup (reader-kobo rejected it for the same reason).
3. **Notes extracted while the chapter is built and stored in the section cache**: instant opening, but needs a
   pass across files (the note is often in another file) and a new cache format, a large diff with upstream.
   Rejected.

## What is decided

**A link is a note when its target is.** The element named by the link's fragment (`#id`) is, or is inside, an
element whose `epub:type` contains one of the tokens `footnote`, `endnote`, `rearnote`, `note`, or whose `role` is
`doc-footnote`, `doc-endnote` or `doc-note`. `epub:type` is a space-separated token list: match tokens, not the whole
value (the existing pagebreak check at `ChapterHtmlSlimParser.cpp:2215-2222` compares the whole value; do not copy
that). The reference's own attributes (`noteref`) are not required: the target decides, which covers books that mark
the note but not the reference. The attribute name is literally `epub:type` (expat runs without namespaces,
`ChapterHtmlSlimParser.cpp:3160`).

**A note without markup** (issue [#194](https://github.com/Crocmagnon/reader-xteink/issues/194)). Many books mark
neither the reference nor the note. Such a target is a note when all hold:

1. the target's block (the target if it is a block, else its innermost block ancestor, never `body`) begins with a
   link: its first non-whitespace content is an `<a href>`;
2. that link (the back link) leads back to the call: it resolves to the chapter being read, and there the element with
   its fragment as id is, contains, or is inside an `<a>` whose href is the tapped one;
3. that call's text is a number (ASCII digits) or only asterisks, spaces and `()[]` around it ignored;
4. the block around the call has letters (a lone number is a table-of-contents entry);
5. the target's block is not a heading and holds none;
6. the target's block has letters or ASCII digits outside the back link (a note may be just "1984.");
7. the back link has no letter ("1", "[1]", "*" or "↩" are fine; "Chapitre 1" would open a whole chapter in the popup).

Marked-up notes win over this rule, and any other link jumps. The popup drops the back link's tag and keeps its text.
These notes stay shown in the text flow, so the link jumps when the popup cannot open (too large, low memory).
"Letters" are those of `isAlphabetic` (Latin and Cyrillic). The call is checked in the chapter's cached HTML
(`<cache>/html/N.html`); without it the link jumps.

**Reading the note.** From the tapped href, resolve the target spine file the way `navigateToHref` does (relative
href → `epub->resolveHrefToSpineIndex`, `#id` alone → current spine item). Read that file's HTML (the inflated copy
`<cache>/html/N.html` when it exists, it survives render-setting changes; otherwise from the zip,
`Epub::readItemContentsToStream`). A small streaming expat pass finds the element with that id, checks the rule
above against it and its ancestors, and copies the note element's subtree into a string in RAM, capped at 16 KB
(my call: a footnote is a few hundred bytes; above the cap, it is a failure, see "When the popup cannot open").
The backlink
(`role="doc-backlink"` or `epub:type` token `referrer`) is dropped from the copy but its text is kept (the "1" in
"1. Lire…" stays). The note is the outermost element carrying the note markers among the target and its ancestors
(target is the `aside` itself in the typical case; a target inside a note yields the whole note).

**Laying out the note.** The note is laid out by `ChapterHtmlSlimParser` the way the dictionary does it
(`buildDictionaryHtmlPages`, `src/util/DictHtmlPages.cpp:194-260`: write the XHTML to a temporary file, parse it
into `Page`s, cap pages and elements), but in a new fork file, because the dictionary passes no `Epub` and suppresses
images (`imageRendering=2`, `:257`). Here the parser gets the book's `Epub`, the note file's directory as image base
path and the reader's image setting (`SETTINGS.imageRendering`), so images in the note are drawn in the popup, scaled
down to its inner area by the parser's existing image sizing (`ChapterHtmlSlimParser.cpp:1876-2040`), where they
stand in the note. Reader's font and size, a viewport the size of the popup's inner area, the book's stylesheet not
applied. The dictionary's heap gate (64 KB free, 40 KB largest block) applies; below it, it is a failure.
`DictHtmlPages.cpp` is not modified. Images in the popup were chosen over reader-kobo's "View image" link by Gabriel
(2026-12-19): the parser already reads and scales book images, and CrossPoint has no full-screen viewer for book
images to reuse.

**Tapping a link** (`EpubReaderActivity.cpp:1060-1069`): before `navigateToHref`, ask for the note; if one is built,
open the popup instead of jumping (no link-stack push). Otherwise, unchanged.

**"Links and footnotes" menu** (`openFootnoteSelect`, `EpubReaderActivity.cpp:739-770`): choosing an entry whose
target is a note opens the popup too; others jump as today (my call: same behaviour whatever the way in).

**The popup:**

- at the bottom of the screen, full width minus the reader's side margins, at most about 40% of the screen height,
  bordered, white background, drawn over the page; a note that fits in one page gets a popup fitted to its height;
- text in the reader's font and size, the reader's left and right margins; the first paragraph's top margin adds no
  blank line, and descenders of the last line (g, ç) are not clipped (both seen on the device in reader-kobo);
- several pages: swipe up shows the next page, swipe down the previous; a "1/2" indicator bottom right;
- buttons while it is open: Right shows the next page, and closes the popup on the last page; Left shows the
  previous page, and does nothing on the first (my call, after reader-kobo's choice for page buttons). The Home key
  keeps its configured actions (they are user-mapped, some handled globally in `main.cpp:1331-1340`); one that leaves
  the reader closes the popup with it;
- tapping outside closes it; tapping inside does nothing (links in the note are inert in this version);
- partial refresh of the popup area on opening and on each page; on closing the page is redrawn as it was.

**Hiding notes in the flow.** Only footnotes are hidden: elements whose `epub:type` contains `footnote` or
`footnotes` (the container, so that its heading does not stay alone), or whose `role` is `doc-footnote`. Endnotes
(`endnote`, `rearnote`, `doc-endnote`, and their containers) stay shown: they often form a "Notes" chapter of the
table of contents; the popup still opens on their references. Boxes marked `epub:type="note"` stay shown: nothing
necessarily references them. CrossPoint's CSS does not support attribute selectors (`CssParser.cpp:120-146`), so the
check goes in the parser, next to the pagebreak one, with the existing `skipUntilDepth` subtree skip. Ids inside a
skipped subtree are not recorded in the anchor map (`ChapterHtmlSlimParser.cpp:1570-1574` returns before the id loop
at `:1590-1617`); nothing needs them, since a jump to a hidden note would show nothing (see "When the popup cannot
open"). Section cache version 82 → 83.

**References in superscript.** Many books mark the reference with `<a epub:type="noteref">` or
`role="doc-noteref"` without `<sup>`, so it renders on the baseline (seen on the device in reader-kobo). The parser
gives such a link the superscript style of `<sup>` (`ChapterHtmlSlimParser.cpp:2447-2462`) unless it is already inside
a `<sup>`; a `<sup>` opening inside an already superscripted reference does not apply the style again (the parser
streams, so "contains a `<sup>`" is handled when the inner one opens). It never shrinks or rises twice (my call, after
reader-kobo's CSS rules).

**When the popup cannot open.** A footnote is hidden from the flow, so jumping to it would show nothing. When the
popup cannot be built for a link whose target is a note (not enough memory, note over the size cap, file unreadable,
note with neither text nor image), a short message replaces the popup, such as "Note unavailable: not enough
memory", and the page does not move (Gabriel, 2026-12-19). When the target is not a note, or the id is not found,
the link jumps as today. One exception (Gabriel, 2026-12-20): with under about 24 KB of contiguous heap, a target file
never opened before cannot be inflated (about 48 KB), so it cannot be classified; the link is followed, and a real note
there jumps to its file as before the feature.

**Observability.** One log line when a popup opens (href, extracted size in bytes, page count) and one when a link
is not treated as a note (href, reason: not a note, id not found, file unreadable, low memory, empty note), to
diagnose a book where the popup does not open.

## Left to the builder

- Where the extraction lives (a new file under `src/util/` or `lib/Epub/`) and its API.
- Child activity (like `EpubReaderFootnoteSelectActivity`, with `ActivityResult`) or in-reader overlay
  (`openOverlay`, `EpubReaderActivity.cpp:2873+`) for the popup.
- Exact heights, border, padding and indicator font; swipe threshold (reuse the reader's).
- Refresh modes, as long as the page is clean after closing.
- Whether the temporary file is reused across openings.

## Verification

- Host unit tests (`test/`, gtest, run by CI): note recognised by its target (footnote, endnote, role, ancestor,
  token list such as `"footnote foo"`); an ordinary internal link not recognised; note in another file; backlink
  dropped with its text kept; id not found; note over the size cap; a note with an image keeps its `<img>` with a
  usable source path; footnote and `footnotes` container hidden in the layout, endnote and `note` box still shown;
  noteref superscript, and not doubled inside or around `<sup>`.
- A small test EPUB with EPUB 3 footnotes (same file and another file, one long note, one endnote, one ordinary
  internal link, one note with an image) and a simulator scenario (`dev/scenarios/`) that taps a reference and checks the popup's screen text.
- On the X4 Pro (Gabriel), a book with EPUB 3 footnotes: tapping a reference opens the popup, the page does not move;
  tapping outside closes it; the notes no longer appear at the end of the chapter; a table-of-contents link still
  jumps; a long note pages with swipes and with Left/Right, and Right on its last page closes it; a note with an
  image shows the image in the popup.

## Later

- A tall image in a note stays small in the popup: a full-screen view on tap if a real book needs it.
- Active links in the popup (a note that refers to another note).
- Books without semantic markup: done only for a note that links back to its call (above). Still jumping: a note
  without a back link; a call anchored by an empty `<a id>` beside its link; notes in scripts other than Latin and
  Cyrillic.
- A note without markup inside a container marked `footnotes` is hidden with it: if its popup cannot open, the link
  jumps to the chapter's file without showing the note, as before.
- A target that is not a block and follows a closed block inside its own block jumps, even if that block is a note.
- A multi-paragraph note without markup whose id is on the first paragraph only shows that paragraph.
- Use the book's stylesheet in the popup.
- A spine file made only of footnotes becomes a blank page.
- A footnote no reference points to disappears from the text (hiding only referenced notes needs a book-wide pass).
- Highlights or bookmarks once placed inside a footnote become invisible (nothing is erased); a reading position
  saved inside a note resolves to the neighbouring page. Accepted, as in reader-kobo.
- Button-only devices (X4 Classic): the same popup should work from the "Links and footnotes" menu; not tested.
- Code layout: the `openNotePopup` body (~95 lines) could move to a fork file (e.g. `src/util/NoteLookup`), leaving three calls in the reader.
- `NoteExtractor.cpp` has two copies of the escape switch and appends byte by byte.
- The inflate copy in `openNotePopup` lacks Section's 3 SD retries.
- `imageKey` sanitising can collide (`n.1` vs `n_1`) and reuse the first note's image.
- Notes on `table`/`tr`/`td` are not hidden; an `<li>` note loses its number in the popup.
- A noteref is raised only through the link branch: `javascript:` and over-long hrefs stay on the baseline, and `<sub><a noteref>` becomes superscript.
- A parse error after `</html>` gives `Unreadable` instead of `IdNotFound`.
- No early exit once the target is found in an overflowed capture.
- Missing extractor tests: the 1 KB read-chunk boundary with exact output, a cap of exactly `maxBytes`, a nested note; no SD read-error test.
- A note nested in the captured note stays hidden in the popup.
- A long press in the popup acts as a page turn.
- No host tests of the image path or of the 64-page / 512-element caps.
- Scenario: the WAITs could anchor on `Entering activity: FootnotePopup`; the tap inside the box, Left on page 1 and the message mode are not scripted.
- The test-book generator depends on Pillow; a literal tiny JPEG would make it stdlib-only and reproducible.
