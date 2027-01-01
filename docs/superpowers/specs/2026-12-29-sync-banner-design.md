# Sync notices in a bottom banner

Date: 2026-12-29 · Issue: https://github.com/Crocmagnon/reader-xteink/issues/96 · Status: accepted (Gabriel, 2026-12-29)

Model: reader-kobo's banner ([page](https://github.com/Crocmagnon/reader-kobo/pull/141),
[sleep screen](https://github.com/Crocmagnon/reader-kobo/pull/142)). "Designer's call" marks a choice Gabriel has not
made himself.

## Intent

The sync notices cover the text being read, and make the whole page flash. The syncs at sleep and at wake say nothing.
Gabriel wants to see what the sync is doing without being disturbed while reading (2026-12-29).

## What the reader sees

A white band along the bottom edge, full width, with a black line on the page side and centered text, cut with "…" if
too long. It covers the status bar.

```
│  ...the last line of the page.       │
├──────────────────────────────────────┤
│         Synchronisé à 11 h 43        │
└──────────────────────────────────────┘
```

- **Manual sync from a book:** "Synchronisation…", then the result, which leaves by itself after the same delay as today.
  The band follows the reader's orientation.
- **Sync at wake, and at a book's opening:** the same band, result included. This replaces the "No notice" rule of
  [the sync design](2026-12-28-sync-open-book-design.md). *(Designer's call: the result too, so that a failure shows.)*
  Nothing shows when no such sync starts (Wi-Fi off, pause, low battery, synced a minute ago or less).
- **Sync at sleep:** the sleep screen appears at once with "Synchronisation…" at its bottom. When the sync ends, the
  screen is drawn again once with the result, which stays while the device sleeps: "Synchronisé à 11 h 43", "Hors
  ligne · 1 en attente", "Interrompue · 1 en attente"… No sync due: no band and no second drawing.
- **Sync at sleep skipped:** the pause, "Éteint" or a battery under 20 % keeps something from being sent (positions,
  read marks, links to save): the band says "En pause · 1 en attente", "Wi-Fi éteint · 1 en attente" or "Batterie
  faible · 1 en attente", drawn with the sleep screen, once. Nothing to send: no band.
- **A key pressed during the sync at sleep:** the sync stops, as today. If the power button is still held, the device
  wakes, without the second drawing. With any other key, or a short press, it stays asleep, as today: the second
  drawing shows "Interrompue · 1 en attente", so that "Synchronisation…" does not stay on the screen. A short press may
  not be seen at all (see "Accepted costs"): the sync then ends as if nothing was pressed.
- **The question** "Y aller / Rester ici" keeps its look and place.
- Neither a notice nor the question flashes the whole page any more, except on a page with a gray image (see "Accepted
  costs").

## Goals

- The text being read stays readable during a sync.
- The state of the sync at sleep and at wake is visible.

## Non-goals

- The reader's other notices (bookmark, dictionary, clipping…): upstream code, they stay as they are, so that the
  difference with upstream stays small. *(Designer's call, told to Gabriel.)*
- The SDK: `freeink-sdk` is not ours and does not change.
- When a sync starts, how long it may take and what it sends: unchanged.

## Approaches for the sleep screen

Gabriel's device shows the cover in grays. After such an image the panel driver cannot update part of the screen: the
next drawing is a complete one (`_needFullClear`, `Uc8279X4Driver::displayGray`). Changing the text means drawing the
cover again.

1. **Cover first, drawn again with the result** (chosen by Gabriel, 2026-12-29). The cover shows at once. Cost: about
   2.8 s more after each sync at sleep (1.4 s of white, 1.3 s of gray, measured in the device's log), with a white flash.
2. Sync first with the band over the page, then the cover drawn once with the result. No second flash, but the page
   stays visible 3 to 22 s longer.
3. Change the driver to update part of a gray image. Rejected: not our code, and the effect on the grays is unknown.

## How it fits

- One function in `src/readerhub/` draws the band into the framebuffer, for the reader and the sleep screen.
- Reader: `BookSync::draw()` uses it instead of `GUI.drawPopup()`. The `quiet` flag of the wake sync goes away.
- Flash: the driver turns the first fast refresh after an antialiased page into a complete one (1354 ms instead of 485)
  unless a `ReaderRefreshScope` is active. The band and the question take one.
- Sleep: `syncOnSleep()` is split in two. The decision (due, allowed, battery) is taken once the reader has closed and
  queued its position, before the screen is drawn; the sync then runs from that decision. The Wi-Fi is off before the
  second drawing.
- The second drawing runs the same code as the first, so the band is part of the image in every gray plane.
- The band shows on the sleep screens that draw the same thing twice: cover, dark, light and blank. The others (random
  image, transparent, last page) sleep as today, without a band. *(Designer's call: Gabriel's device uses the cover.)*
- Log: one line for the second drawing, with its duration and the text shown.

## Accepted costs

- A short press during the sync at sleep may do nothing: the sync goes on and the screen shows its result. The keys are
  read every 100 ms while it joins the Wi-Fi, every 200 ms while it waits for the time, often while it waits for the
  server, and not during the drawing of the cover or a blocking call; the debounce needs two reads. With the SDK's input
  code on a PC, read every 100 ms, a press of 80 ms is never
  seen, one of 300 ms always. Holding the power button wakes the device. (Gabriel, 2026-12-29, after his try on the X4
  Pro; rejected: watching the button all along the sync, more code for a press that would only cut the sync short.)
- During the second drawing, about 2.8 s, a short press on the power button is not seen: it has to be pressed again.
  Holding it wakes the device once asleep.
- The power button held during the sleep sync, then released while the device checks that hold: it goes back to sleep
  with "Synchronisation…" on the screen.
- On the last page sleep screen, which keeps the page as it was shown, a device put back to sleep during the wake sync
  keeps "Synchronisation…" on the screen. (Gabriel, 2026-12-29; rejected: drawing the page again before the sleep.)
- A notice draws the page again, which counts as a page for the reader's periodic cleaning refresh, as today: once in a
  while that one still flashes.
- On a page with a gray image the driver redraws the whole page at each change of the band: about 8 complete refreshes
  of 1.3 s per sync (measured in the emulator), and the image stays in black and white while the band shows. At wake
  too, where nothing showed before. (Gabriel, 2026-12-29; rejected: no band, or only the result, at wake on these
  pages.)
- When the sleep sync deletes the file of the book whose cover shows (read, closed, then sleep from the home screen),
  its cover goes with it: the second drawing shows the CrossPoint logo with the result. Before, the cover stayed until
  the wake. A book left open at sleep is protected. (Gabriel, 2026-12-29; rejected: copying the cover before each sleep
  sync, one more write to the card every time.)

## What shows it works

- Simulator, screenshots: the band in portrait and landscape; at wake, success and server unreachable; sleep screen
  during the sync and after it, for a success and a failure; no band without a sync; none left after a wake.
- `mise run e2e-readerhub` still passes.
- On the X4 Pro, before the merge, with Gabriel's agreement for the flash:
  1. "Synchroniser" from a book: band at the bottom, no flash.
  2. Wake in a book: the band, then the result; with a newer position from the Kobo, the question without a flash.
  3. Sleep near the Wi-Fi: cover with "Synchronisation…", then with the result, clean grays and no trace.
  4. Sleep, then the power button held during the sync: the device wakes. With a short press it stays asleep, and the
     screen says "Interrompue", or the sync's result if the press was not seen.

The flash and the quality of the grays can only be judged on the device.

## Later

- The reader's other notices in the band.
- The band on the random image, transparent and last page sleep screens.
- Seeing every key pressed during the sync at sleep and the second drawing.

## Left to the builder

- The band's exact height: at least the status bar's, one line of text.
- How the sleep screen learns the text to draw, and how the result's words are shared with `bookSyncResult()`.
- In the same PR: update the sync design and `AGENTS.md`, and split the X4 Pro checkbox of
  `docs/superpowers/plans/2026-12-28-wake-sync-plan.md`, checked although part of it was not tried.
