# Keep the fork rather than an SD-card plugin on stock CrossPoint

Date: 2026-12-18 · Status: accepted

## Context

The fork carries about 5,500 lines of firmware C++ (`src/readerhub/`, `lib/ReaderHub/`), about 7,200 with its
tests and hooks in about 20 upstream files, about 14,000 lines in all with docs and dev tooling, plus its upstream
merges, releases and CI. Stock CrossPoint offers SD-card plugins
(`docs/sd-plugins.md`, `docs/plugin-events.md`): a declarative `device.json` catalog (lists, rows, download,
per-book `.meta.json` sidecar, multi-file "bundle" install), plugin events sent over HTTP (`reader.exit`,
`reader.session`, `sleep.enter`), and CrossPoint Sync (KOSync-compatible). reader-hub would have to serve all
three, and the X4 Pro would run stock firmware.

What a plugin would keep: the documents per collection (one catalog list each, server order, status as the row
subtitle), positions sent to reader-hub (Sync On Sleep; reader-hub would convert the KOReader XPath to its
own position), "read" from `end_percent = 100`, and upstream's OTA in place of the fork's.

What it would lose:

- Positions from another device applied by themselves at opening: stock firmware waits for a manual
  "Sync Progress".
- Whole collections synced in the background, with removed documents cleaned up. A catalog "bundle" entry could
  download a whole collection on one tap (`PluginCatalogActivity::downloadBundle`), but by hand, re-downloading
  every file each time, without cleanup, without the catalog's auth headers (the files would be served without
  auth or with a token in the path) and without `.meta.json` sidecars; not tried on the device.
- The reader-hub screen: groups and collections dropdowns, opening a book from its list
  (with a plugin, books open from the Library, sorted by name, not by rank), statuses, search,
  long-press mark read or unread, Home entry and tab, Home key action, waking on that screen. A plugin only has
  the generic catalog screen, which only downloads.
- The Wi-Fi model copied from reader-kobo: three-position setting, indicator, background sync, pause after a
  failed join, sync log on the SD card.

And it would cost reader-hub a KOSync-compatible endpoint, which its design rejected as a non-goal ("they cost
more than the rest of the reconciliation put together": reader-hub
`docs/superpowers/specs/2026-11-28-reader-hub-design.md`). KOSync carries no "finished" flag, no client time and
no base revision, so the reconciliation of positions would lose its base revision for this device.

## Decision

Keep the fork. Gabriel (2026-12-18): applying the position by hand would be acceptable, downloading book by
book is not, and the reader-hub screen cannot be rebuilt in a plugin.

## Rejected options

- **SD-card plugin on stock CrossPoint**, with downloads book by book: loses the bulk offline download, which
  the vision needs (everything readable offline).
- **The same, with "bundle" entries per collection**: bulk download by hand, but the reader-hub screen and the
  automatic sync are gone. Not tried.

## Consequences

The fork's maintenance stays (upstream merges, releases, CI). Revisit if upstream adds what the plugin route
lacks: positions applied at opening, a catalog that syncs a folder (skips held files, removes stale ones), or
plugin-defined screens.
