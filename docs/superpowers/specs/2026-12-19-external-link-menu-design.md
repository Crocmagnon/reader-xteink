# Link menu in the reader: QR code and « Ajouter à Readeck »

Date: 2026-12-19 · Issue: [#59](https://github.com/Crocmagnon/reader-xteink/issues/59) · Status: accepted (Gabriel, 2026-12-19)

## Intent

While reading an EPUB on the X4 Pro, tapping a web link (`http://`, `https://`) opens a menu that shows the URL
and offers two actions: show it as a QR code (to open it on a phone) and save it to Readeck through reader-hub.
Same feature as reader-kobo (commits `cb1d4f5`, `4965670`, `9f2edd1`, `a44c814`), adapted to the X4 Pro's memory.

Everything stays in the fork; an upstream contribution of the generic part (web links and QR) may come later.

## Today

- The EPUB parser keeps only internal links: `isInternalEpubLink` rejects `http(s)://`
  (`lib/Epub/Epub/parsers/ChapterHtmlSlimParser.cpp:249`), so a web link is plain, untappable text.
- Internal links are underlined, stored per page as `PageLink` (href up to 255 bytes, `FOOTNOTE_HREF_LEN`), and a
  tap navigates (`src/activities/reader/EpubReaderActivity.cpp:1041-1049`).
- A full-screen QR code exists: `QrDisplayActivity`, `QrUtils` (used by the reader menu's "Display QR").
- The sync request already carries `"saves":[]` (`lib/ReaderHub/WireJson.cpp:129`); reader-hub answers saves since
  reader-kobo's feature.

## Goals

- Web links in EPUB text are underlined and tappable, like internal links.
- A tap opens a menu: the URL (its start if long), « Afficher le QR code », « Ajouter à Readeck ».
- The QR screen shows the URL under the code; a tap or Back closes it, back to the page.
- « Ajouter à Readeck » queues the link on the SD card and says « Lien gardé, envoi à la prochaine
  synchronisation ». The queue goes with the next sync, and entries leave it when the reply answers them.
- Without reader-hub configured, the menu offers only the QR code.

## Non-goals

- No sync started from the reader, no Wi-Fi switched on for a link (see Decisions).
- No links in XTC books (pre-rendered pages, no link data).
- No browser, no "open on the device".
- No button-only way to reach web links (the X4 Pro is a touch device; internal links are touch-only today too).

## Approaches

1. Where web links live in the page:
   - **Chosen: the existing link mechanism.** Remove the `http(s)` exclusion so web links get a link target, the
     underline and a `PageLink`; the tap handler branches on the scheme (web → menu, else navigate). Web links must
     not become footnote entries (the footnote list and the "Footnotes" action stay internal-only). Small diff in
     upstream files, no new cache field.
   - Rejected: a separate per-page list of web links. More code in upstream files and a new cache field, for no
     gain.
2. Where the queue lives:
   - **Chosen: the reader-hub client state** already persisted on the SD card (`lib/ReaderHub/Persistence`), as on
     the Kobo, with a state version bump.
   - Rejected: a separate queue file. A second persistence to maintain for a few URLs.

## Decisions

- **No sync from the reader** (Gabriel, 2026-12-19). The client design forbids background work while reading
  (`docs/superpowers/specs/2026-12-01-reader-hub-client-design.md:139`) and the worker stops on a `Reading` screen:
  a TLS sync takes free heap down to about 76 KB with a largest block of about 41 KB
  (`docs/reader-xteink/benchmarks.md:97-98`), which a section build may need. The link goes with the next sync
  (entering the reader-hub screen, sleep when the last sync is older than one hour, the Sync button), usually soon
  after leaving the book.
- Wire format as reader-kobo: request `"saves":[{"id","url"}]`, left out when empty; reply
  `"saves":[{"id","ok","error"?}]`. Entries not in the reply are sent again next time.
- A URL already queued is not queued twice (reader-kobo `9f2edd1`).
- A refused save shows once, « Ajout à Readeck refusé : … » (« erreur inconnue » without a text), where the
  reader-hub screen shows the sync status, and is dropped from the queue; it is logged to `sync.log`.
- URLs of 256 bytes or more stay plain text (the existing `FOOTNOTE_HREF_LEN` limit), rather than a truncated,
  wrong link.
- `SECTION_FILE_VERSION` is bumped so cached chapters are rebuilt and their web links appear.
- Strings in French and English through the translation workflow.
- **Rollback** (2026-12-19, Gabriel): an older firmware reads the format-3 client state as wrong version and sets it
  aside, losing queued positions and saves not yet sent; accepted. The device check says to sync before flashing an
  older firmware.

## Left to the builder

- The menu's look: reuse an existing list/popup component of the reader (shared UI), URL truncated with an
  ellipsis to fit.
- Where the QR caption is added (`QrDisplayActivity` optional caption, or a small fork activity reusing `QrUtils`):
  the smaller upstream diff wins.
- The id of a save (any unique string; reader-kobo uses a random id).
- Tests: host tests for the parser (web link kept, not a footnote, too long → plain), the queue (dedup, persisted,
  dropped on reply, kept when missing from the reply) and the wire JSON; a simulator scenario that taps a web link
  in a test EPUB, opens the QR, queues a save, then syncs against reader-hub's local stack and checks the bookmark
  in Readeck.

## Verification on the X4 Pro

Open a book with web links: they are underlined; tapping one shows the menu; the QR scans on a phone to the right
URL; « Ajouter à Readeck », leave the book, the reader-hub screen syncs and the article appears in Readeck. An
internal link and the footnote list still work as before. Before flashing an older firmware afterwards, sync
first (see Rollback).

## Later

- Long URLs (256 bytes or more) clickable: needs a larger href or a separate store.
- Web links in XTC books, if the format ever carries them.
- Offer an upstream PR for web links and the QR menu.
- Show the number of links waiting on the reader-hub screen.
- A save refusal received during the sleep sync is only in `sync.log`: it is not persisted, so not shown on screen after wake.
- A reader-hub server without a saver returns no result for saves, so the queue is resent and grows at each sync (no cap).
- A refusal text with a line break, from the server, would break a line of `sync.log` (written as is).
