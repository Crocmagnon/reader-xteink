# reader-xteink: reader-hub client, first slice

> PR #18 replaced the first drill-down reader-hub screen with the Library-style screen described below.
> Sync triggers and Wi-Fi: `docs/superpowers/specs/2026-12-02-sync-wifi-design.md` replaces what this document says.

## Intent

The vision (`docs/superpowers/specs/2026-11-30-vision-and-dev-env-design.md`) in one line: on the
X4 Pro, Gabriel reads his reader-hub documents in short bursts, offline, and his positions follow
him between the X4 Pro and the Kobo. This first slice brings reader-hub's documents and reading
state to the device, next to CrossPoint's own library.

The behavioural reference is the Kobo client's design (`Crocmagnon/reader-kobo`,
`docs/superpowers/specs/2026-11-29-reader-kobo-design.md`, sections "Sync", "Reading state" and
"Positions"): same protocol, same rules, same anti-goals. This document says what the X4 Pro does
the same, what it does differently, and why. The server side is reader-hub's spec
(`docs/superpowers/specs/2026-11-28-reader-hub-design.md`, "Device protocol", "Reading state and
reconciliation", "Positions") and its wire format (`internal/adapters/httpapi/wire.go`).

## Goals

- A **"reader-hub" screen**, reached from CrossPoint's home screen, next to the existing Library
  *(Gabriel's decision: alongside, not instead)*, laid out like the Library and Plato: reader-hub's
  groups and collections picked from dropdowns in the server's display order, a collection's
  documents in the server's rank order; opening one opens it in CrossPoint's reader. A search looks
  in the group or collection shown; with every document shown, in all of them.
- **Documents offline**: files downloaded to the SD card by the sync, readable without network.
- **Reading state both ways**: positions, "read" and "unread" sent to reader-hub; what the server
  reconciled applied on the device.
- **Sync triggers** *(Gabriel's decision)*: a Sync button always on the reader-hub screen, with the
  sync status always shown there, and an automatic sync when the device goes to sleep, only if a known Wi-Fi network is in range and the
  last successful sync is more than one hour old.
- **Resuming** stays CrossPoint's: the home screen's "continue reading" opens the last book,
  reader-hub's or not, with no network.

## Non-goals (this slice)

- The link menu of the Kobo client (QR code, save to Readeck), covers, label filters on the device.
- Scheduled syncs, "sync every N minutes while charging": with battery figures, later.
- The normative text count shared with the Kobo: positions are sent `approximate: true`, as the
  Kobo's are (see "Positions"). Validating the count on both engines is its own slice, touching
  reader-kobo too.
- The X4 Pro's sleep drain and a device debug command: they need the device.
- Any change to CrossPoint's local library, OPDS, KOSync: they keep working as upstream.

## Anti-goals

- A sync that blocks reading or the screen, or shows a dialog for a failure: a failure is a status
  line on the reader-hub screen, as on the Kobo.
- A position on the Kobo older than the one read on the X4 Pro after both synced.
- Losing a reading position or a queued update because of a power cut, a full SD card or a
  truncated reply.
- Waking the Wi-Fi more than the triggers say (battery).

## Constraints

- ESP32-S3, 8 MB PSRAM, Wi-Fi only; upstream's memory and HAL guidance (`.agents/rules/`) applies.
  The manifest (every document of every collection, with descriptions) can be large: it is parsed
  as a stream (`lib/JsonParser`), never held whole in RAM.
- Our code lives in its own directories (`src/readerhub/`, `lib/ReaderHub/` or similar) and touches
  upstream files only where a hook is needed (home screen entry, reader close and sleep hooks,
  settings): small, commented hunks, so upstream merges stay easy.
- The device reaches reader-hub over HTTPS at its device URL (the same as the Kobo's,
  `https://reader-hub.srv-1-pub.augendre.info`, a Let's Encrypt certificate), with the certificate
  verified against the embedded ISRG Root X1 and X2 certificates *(designer's call: upstream's
  network code uses `setInsecure()`; our token deserves better)*. An `http://` URL is accepted as
  written, for the local test stack.
- Tested without the device: the simulator against a local reader-hub (`dev/stack` of reader-hub,
  real Readeck, Miniflux and BookOrbit), then the emulator on the real binary.

## Approaches considered

- **Our own sync module beside upstream's KOSync engine (picked).** reader-hub's protocol
  (manifest, update queue, cycles, write IDs) shares nothing with KOSync's per-book progress; only
  the moment (sleep) and the HTTP and Wi-Fi plumbing are shared, and those are reused.
- **Extending upstream's `syncEngine` (KOSync + CrossPoint extensions)**: it is built around one
  book and its KOSync document hash; bending it to a library manifest would rewrite it and conflict
  with every upstream change to it.
- **Materialising collections as SD folders browsed by CrossPoint's file browser**: no new screen,
  but a document in two collections would be stored twice (FAT has no links), the order would be
  alphabetical, and the server's display order and ranks would be lost.

## Design

### Configuration and storage *(designer's call)*

- `/.reader-hub/config.json` on the SD card: `url` (the device URL) and `token` (a device token
  created in reader-hub's web UI, client "CrossPoint"). Without it, the reader-hub screen says how
  to set it and nothing else changes. Editing it through CrossPoint's web settings is a later
  convenience.
- `/.reader-hub/` (hidden from CrossPoint's Library and file browser, as other dot directories)
  holds:
  - the files, flat, named `<document-id>-<version-prefix>.epub`, as on the Kobo;
  - the client's state, written atomically (temp file, then rename): the outbound queue, the
    adopted state per document, the last complete manifest in a compact form for display offline
    (collections, groups, order, per document: title, authors or site, file, ranks), the last sync
    time and outcome.

### The reader-hub screen

Laid out like CrossPoint's Library and Plato's home *(Gabriel's decision, PR #18)*.

- **Header**, as the Library's: back arrow, title, then a Sync icon and a Search icon.
- **Bar** under it, two dropdowns:
  - "Bibliothèque" ("Library"): "Tous" ("All", every document), then the groups and the ungrouped
    collections in the manifest's order (the `libraries` array order is the display order). A group
    opens on its first collection with documents on the card.
  - "Collection": "Toutes" ("All", every document of the group), then the group's collections.
    Shown only when a group is chosen.
  Each entry shows how many documents are on the card. The menus open as upstream's
  `OptionPopup`, centred on the screen.
- **List**: the documents of the choice. A collection's are sorted by rank. "All" lists each
  document once, where it first appears: collections in manifest order, each by rank.
- A document line: title, then authors (books) or site (articles), and its state (unread, reading
  with a percentage, read). Only documents whose file is on the card are listed.
- **Bottom bar**, as Plato's: the **status line**, always visible on this screen: "Synchronisé à
  7 h 42", "Synchronisation…", "Téléchargement 3/12", "Hors ligne, 3 en attente", or one short error
  ("Serveur injoignable", "Jeton refusé"). During a sync the screen is redrawn for the first and last
  download and at most every 5 s in between: a refresh holds the sync about 0.5 s.
- **Buttons** walk one ring: Sync, Search, the dropdowns, then the documents. Sync has the focus on
  entry. Long-press (or hold Confirm) on a document: "Ouvrir" / "Marquer comme lu" / "Marquer comme
  non lu". Back goes to the home screen, or out of search results.
- **Search** (#133): upstream's keyboard, then every document of the view shown (group, collection or
  everything) whose title, series, authors or site contain the text, ignoring case and accents (the
  client keeps no labels). Results open like a collection's documents. A document of a series is
  listed as "Title (Series #2)".
- **Back from a book** opened from the list returns to the list (or the search results) with that
  document selected; the screen also keeps the last choice until a reboot.
- Built on upstream's `UiListActivity`, header, dropdown and button components, with their touch
  and button handling, in French and English through upstream's i18n.

### Sync

As the Kobo's "Sync" section, with these X4 Pro specifics:

- **Manual sync runs in the foreground** *(Gabriel's decision)*: on the reader-hub screen, which
  shows "Synchronisation…" and the download count, then the time. Back or Home during it cancels it
  and leaves the screen, cleanly: files already
  downloaded stay (renamed only once complete), updates sent in a request whose reply was not fully
  processed stay queued, the rest waits for the next sync. No background task while reading.
- **Triggers**: the header's Sync icon; going to sleep, when a known network is in range and the
  last successful sync is older than one hour, run in upstream's sleep path (as `syncOnSleep`), after
  the reader has closed and recorded its position. Nothing while reading, nothing periodic.
- **Wi-Fi**: turned on for the sync and off after it, downloads included, through upstream's Wi-Fi
  code and its saved networks; bounded wait, then "Hors ligne". At sleep, the whole sync has a time
  budget (designer's call: 60 s, downloads included; what is not downloaded waits for the next
  sync), so a slow network never keeps the device awake.
- **One request**, the same reply checks (complete, `count`), the same order of effects after a
  complete reply (downloads to a temp file then rename, queue trimmed, tokens recorded, adoption
  field by field, deletion of documents no longer listed, never the open one).
- The manifest is parsed as a stream straight into the compact state and the per-document
  adoption; the raw reply is not kept.

### Reading state

Exactly the Kobo's rules: update IDs, cycles and cycle tokens, `mark_read` when reaching the end of
the document (upstream's end-of-book path) or from the menu, `mark_unread` from the menu,
`set_position` queued on closing a reader-hub document and before sleep, coalescing, adoption only
of fields without queued updates, restored-server handling. A finished document stays on the device
until the next sync says it left its collections.

### Positions

- The protocol position is format 1: file version, spine index, fraction of that spine document's
  visible text, `approximate: true`.
- CrossPoint already keeps, per page, `visibleTextOffset`, the zero-based offset of the page's first
  visible code point in its spine item (`lib/KOReaderSync/CrossPointPosition.h`). Native → protocol:
  fraction = that offset / the spine item's visible code points. Protocol → native: the page whose
  offset range contains fraction × that total. Where the total comes from (the section cache or a
  count at first open) is the builder's call.
- As on the Kobo: when the manifest's `position_write_id` is the device's own last write, CrossPoint
  reopens from its own saved progress; a position written elsewhere is converted and applied at the
  next opening, whatever opens it (the reader-hub screen or the home screen's "continue reading"),
  so reading further on the Kobo moves the X4 Pro along; never to the open document.
- **The book being read at sleep counts as open** for the sleep sync *(designer's call, raised in
  review)*: the sleep sync does not delete it, replace its file or move its position, so resuming
  after wake is intact; those wait for the sync after it is next closed.
- **Percentages in the list** *(designer's call)*: the manifest carries (spine, fraction), not an
  overall percentage. A document opened on the X4 Pro shows CrossPoint's own percentage; one never
  opened here shows "en cours" without a number. An overall percentage in the manifest is a
  possible reader-hub change, later.

### Testing

- Protocol logic (queue, coalescing, adoption, token rewriting, reply checks, manifest streaming,
  position conversion) in a module without UI or hardware dependency, unit-tested on the host with
  upstream's test setup (`test/`), against JSON fixtures in reader-hub's wire format.
- End to end on the simulator against a local reader-hub (`dev/stack`): sync, browse, open, read,
  mark read, sync again, check the server's state; a sync at sleep; offline behaviour (server down:
  status line, reading unaffected). `readerhub-browse` drives the screen with buttons and touch:
  both dropdowns and their "All" entries, an ungrouped collection and a group's, long-press and mark
  read, open and Back, a search typed on the keyboard (open a result, Back to the results), Sync from
  the header. `readerhub-cancel` checks the download progress is drawn.
- The emulator runs the same journey on the real binary, with heap readings before and after a
  sync.

## Left to the builder

- File names, classes, and how the hooks in upstream files are placed.
- The compact state's file format (JSON or upstream's `Serialization`).
- How the reader-hub screen is reached from each home theme.
- The UUID source for update IDs (hardware RNG).
