# reader-xteink: Wi-Fi and reader-hub sync, as on reader-kobo

## Why

Gabriel finds reader-kobo's Wi-Fi and sync behaviour very smooth (reader-kobo
`docs/superpowers/specs/2026-12-01-sync-wifi-battery-design.md`, PRs #30 to #35): syncs start by
themselves at natural moments, the radio stays on a few minutes between them, a three-position
setting says what the radio may do ("Éteint" for a walk), and an indicator shows its real state. He
wants the X4 Pro to behave the same: "fais vraiment comme le grand frère". When in doubt, this
design copies reader-kobo. Where the X4 Pro differs, the priority is a fluid interface and reading:
a sync never delays opening or rendering a book.

The X4 Pro today (`docs/superpowers/specs/2026-12-01-reader-hub-client-design.md`): a manual sync
that blocks the reader-hub screen, an automatic sync on the way into sleep (a known network in
range, last sync over one hour old), the radio switched on for each sync and off right after it.
Two defects come with it:

- An offline sleep sync records nothing (`SyncStatus` is saved only on success), so away from home
  every sleep scans or spends about 10 s trying to join (`lib/ReaderHub/Persistence.cpp`,
  `sleepSyncDue`), and the reader-hub screen still says "Synchronisé à …".
- Sync traces go to the serial port only: without a USB cable, nothing tells what happened.

## Goals

- reader-kobo's model: one Wi-Fi manager owns the radio, a three-position setting says what is
  allowed, an indicator shows the real state.
- reader-kobo's sync triggers on the reader-hub screen, run in the background: the screen stays
  usable during a sync.
- No repeated attempts that drain the battery away from home, and a status line that says so.
- A long sync shows that it progresses and whether it waits for Wi-Fi or for the server.
- Every sync leaves a trace on the SD card.

## Non-goals

- Choosing or adding a Wi-Fi network: upstream's Wi-Fi screen (Settings) does it.
- Routing upstream's network screens (Wi-Fi selection, OPDS, web server, KOSync, OTA, clock sync,
  font download, plugin hub) through the manager: they are explicit gestures. Most join themselves
  or reuse a connection already up (`CatalogActivity.cpp:32`, `KOReaderSyncActivity.cpp:356`,
  `ClockSyncActivity.cpp:23`), and most reboot the device when they exit (`silentRestart`). The
  manager and the sync stay out of their way instead (see "Other screens").
- Changing the protocol, the sleep sync's budget (60 s), or the reader.

## Anti-goals

- A sync that delays opening a book or turning a page.
- Any automatic action that turns the radio on in "Éteint".
- An automatic sync that waits in silence: a pause must show in the status line.
- Losing a queued update or a reading position (a stopped sync keeps everything queued, as today).
- Starting a sync while a book is open.

## Constraints

- ESP32-S3, about 300 KB internal RAM, 8 MB PSRAM. A sync's internal-heap low point is already
  59 KB on a 408-document library (`docs/reader-xteink/benchmarks.md`). Wi-Fi on costs internal RAM
  (driver and lwIP buffers) for as long as it is on.
- A deep-sleep wake is a reboot: nothing in RAM survives it except `RTC_NOINIT` variables, which
  also survive `ESP.restart()` but not a power loss.
- Upstream's network screens reboot the device on exit; the sleep path turns the radio off.
- Keep the diff with upstream small: our code in `src/readerhub/` and `lib/ReaderHub/`, one-line
  hooks in upstream files.
- Tests without the device: host tests, the simulator (fake Wi-Fi), the emulator (eink-qemu 0.9.3,
  whose heap breaks a few seconds after any Wi-Fi shutdown: a radio switched off ends the run).

## Approaches considered

- **reader-kobo's model, adapted to the X4's sleep (picked).** A Wi-Fi manager in our code owns the
  radio for reader-hub and the sleep path; upstream's network screens stay as they are. Everything
  reader-kobo does is kept, except where the X4's hardware makes it meaningless (listed below).
- **Keep the X4's own model and add only a back-off** (proposed first): one automatic attempt per
  hour after a failure, no setting, no indicator. Smaller, but not what Gabriel wants.
- **A manager for every upstream Wi-Fi use**, as reader-kobo routes all of Plato through it: a
  dozen upstream files touched, for screens that are explicit gestures anyway and reboot on exit.

## What does not carry over from reader-kobo, and why

| reader-kobo | X4 Pro |
|---|---|
| A thread polls the radio every 3 s, parked while it is off (#35) | The manager ticks in `loop()` only while the radio is on; in sleep nothing runs at all (deep sleep). |
| Adopt a radio left connected by Nickel at startup | Nothing leaves the radio on across a boot. |
| `wpa_cli scan` for a new search on a manual sync | Every join with two saved networks or more scans already (`pickSleepNetworks`); a single saved network is tried directly. |
| Wait up to 45 s for `NetUp` | The X4's bounded join: a scan, then at most two saved networks, 10 s each, as today. |
| Pause lifted by a restart of Plato | The pause survives a wake (see "The pause"). |
| Fetchers (hooks), Wikipédia, translation | No equivalent. The automatic joins of upstream's sleep path (plugin events, KOSync sync on sleep) are the X4's "automatic actions" outside reader-hub. |

## Design

### The setting

`/.reader-hub/settings.json`, written only by the choice of position *(designer's call: a file of
ours, not upstream's `settings.json`, to keep upstream untouched; the keys are reader-kobo's)*:

```json
{"wifi": "on-demand", "wifi-idle-off": 3.0}
```

- `"always"` ("Toujours allumé"): the radio is on while the device is awake. It is switched on at
  boot (every wake is a boot), off in sleep. The boot join runs in the sync worker, never in
  `loop()`, so it never delays a book; it is a radio action, not a sync, so the screen rule that
  stops a sync does not stop it (it touches neither the card nor the client state), and it runs even
  while automatic syncs are paused, since the position says the radio is on. A successful boot join
  lifts the pause *(designer's call: the X4's equivalent of `wpa_supplicant` finding the home network
  on reader-kobo)*. A failed join leaves the radio on and not connected, with no further scan on its
  own (battery); the next sync, manual or automatic, joins again. A lost connection is left to the
  driver's auto-reconnect.
- `"on-demand"` ("Autorisé"): off at rest; explicit gestures and automatic actions may switch it on.
  Default, and the value when the file is missing or unreadable.
- `"off"` ("Éteint"): off at rest; only explicit gestures may switch it on.
- `wifi-idle-off`: minutes without network use before a radio switched on on demand goes off
  (default 3.0). Used by tests with a small value.

### Who may switch the radio on

As reader-kobo:

- **Explicit gesture**: the Sync icon on the reader-hub screen. Allowed in all three positions.
  Upstream's network screens are explicit gestures too and handle the radio themselves.
- **Automatic action**: the reader-hub screen's triggers (below), the sleep sync, and upstream's
  sleep-path join (`joinWifiForSleep` in `src/main.cpp`, one hook). Switches the radio on only in
  `"on-demand"` (in `"always"` it already is).
- Any action may use a radio that is already connected, whatever the position.
- A radio switched on on demand goes off after `wifi-idle-off` minutes without use (last start or
  end of a sync), and in sleep. Choosing "Éteint" switches it off at once, or when the running sync
  ends.
- **Other screens** *(designer's call, raised in review)*: the idle countdown only runs while the
  current screen is Home, the reader-hub screen or the reader. On any other screen (an upstream
  network screen, which may be using the manager's connection) the radio counts as in use, and in
  `"always"` the manager does not switch back on a radio that such a screen switched off. Both are
  read from the current activity in the manager's tick: no hook in those screens. One exception, as
  reader-kobo during USB sharing: the USB drive screen switches the radio off in every position
  *(designer's call)*.

### The Wi-Fi manager

`src/readerhub/` (hardware side) over a pure state machine in `lib/ReaderHub/` (host-tested with an
injected clock and radio actions), the only owner of the radio outside upstream's network screens:

- It knows the position, the real state (off, on and not connected, connected with a signal level),
  the last use, and whether a sync is using the radio.
- Real state is read from the Arduino Wi-Fi API (`WiFi.getMode()`, `WiFi.status()`, `WiFi.RSSI()`),
  checked in `loop()` every few seconds while the radio is on, and at each state change it requests
  a redraw of the current screen (for the indicator).
- Switching on means joining a saved network as today (`pickSleepNetworks`, bounded); switching off
  is `WiFi.disconnect(true)` + `WIFI_OFF`. It logs every switch with its reason (gesture, automatic
  sync, idle, sleep, setting).
- A connection it did not make (an upstream screen joined) counts as "connected for another reason"
  (see "The pause").

### Sync triggers and the background sync

reader-kobo's triggers, on the reader-hub screen:

- entering the screen (from Home or the menu);
- coming back to it from a reader-hub document;
- marking a document read or unread;
- the Sync icon (explicit).

The sleep sync stays (an X4 addition, automatic), unchanged except that it obeys the position and
the pause. No sync starts while a book is open, and none starts at boot *(designer's call: a boot is
every wake, usually straight into a book)*.

Every sync but the sleep sync runs in **one worker task**:

- At most one sync at a time; a trigger during a sync schedules one more pass after it (reader-kobo).
- The reader-hub screen stays usable: browse, search, mark read (queued while the sync runs, sent by
  the next pass). Back and Home no longer cancel the sync; going Home does not stop it
  (Gabriel's answer).
- **Other screens stop the running sync** *(designer's call, from Gabriel's "fluidity first";
  raised in review; broader than his answer, which named only opening a book: to confirm with him)*:
  a book (it needs the SD card and internal RAM a sync holds), and screens that need the network or
  the card (upstream network screens drop or share the connection and reboot on exit; the USB drive
  hands the SD card to the computer). The worker's stop check reads the current activity against an
  allow-list, safer than a list of upstream screens that grows with each merge: Home, the reader-hub
  screen, the Library and the Settings list keep it running; anything else stops it.
- **A stop never makes the user wait** *(designer's call, raised in review)*: the new screen opens
  at once. Once stopped, the worker starts no request, writes nothing more to the card (a partial
  download's `.part` is removed, as today) and frees its TLS session when the blocking call
  returns. Some waits cannot be interrupted today (HTTP connect and read, up to 15 s; the scan,
  about 2 s); the SNTP wait (5 s) is cut into short waits that check the stop. The emulator
  measures the internal-heap low point when a book opens during a sync; if a book's layout then
  fails for memory, the plan adds interruptible HTTP waits (`SecureHttpClient`) before going on.
  A stopped sync keeps everything as today: queued updates stay queued, finished downloads stay,
  the rest waits for the next trigger.
- Going to sleep stops and joins the worker before the sleep sync.
- Auto-sleep is held while a sync runs on any screen: a one-line hook next to `preventAutoSleep()`
  in `src/main.cpp` (today only the reader-hub screen holds it, while it is shown).
- The client state (`ReaderHubClient`, `SyncStatus`) has one owner, shared by the screen, the reader
  hooks and the worker under a mutex; the worker holds it only to build the request, adopt the reply
  and save, never during network waits. The screen rebuilds its rows after an adoption.

### The sync itself

- **Request first, equivalently.** A sync starts with the request when the radio is connected. The
  radio is off at rest on the X4, so the request cannot work otherwise: "not connected" is the
  X4's "no network" (`Offline` today), without trying the request. A request that fails on a
  connected radio stays "server unreachable", as today.
- **No network**: if the sync may switch the radio on (manual, or automatic in `"on-demand"`, or
  automatic in `"always"` with the radio on but not connected), it asks the manager to join and
  retries; a failed join ends the sync as "no network", shown `Hors ligne · N en attente`
  *(designer's call: reader-kobo says "Serveur injoignable" there, but on the X4 a failed join means
  no network was joined)*. Otherwise (automatic in `"off"`) it ends at once, without trying.
- The radio a sync switched on follows the common rule (idle switch-off, sleep), instead of being
  switched off at the end of the sync.

### The pause

As reader-kobo, for `"on-demand"` and `"always"`:

- After an automatic sync (the sleep sync included), or upstream's sleep-path join (plugin events,
  KOSync sync on sleep), ends as "no network" (no saved network in range, or every join timed out;
  not a skip for low battery), every automatic action is paused, upstream's sleep-path join
  included: no attempt, so no radio switched on, until:
  - a manual sync (which lifts the pause first);
  - the radio connecting for another reason (an upstream network screen): the pause is lifted, no
    sync is started *(designer's call: those screens hold the network and reboot on exit; the next
    trigger syncs)*;
  - any change of position (lifted; towards `"on-demand"` or `"always"` a sync is started if the
    reader-hub screen is shown; towards `"off"` nothing starts and the status line says
    `Wi-Fi éteint · N en attente`);
  - four hours, by the wall clock, sleep included: the next automatic action tries again, and a new "no network" starts
    another four hours. The pause keeps its date next to it; a clock set back since restarts the count from there, and a
    clock never set still counts, as it runs through deep sleep;
  - a power loss.
- **The pause survives a wake** *(designer's call)*: kept in an `RTC_NOINIT` variable with a magic
  value checked at boot, as upstream's silent-restart flags (`src/main.cpp`), so it lasts across deep sleep and upstream's reboots and ends with a power
  loss, the X4's equivalent of restarting Plato. Without it, every wake would retry.
- Other failures (unreachable, token refused) do not pause, nor does the boot join in `"always"`
  (the radio stays on; the first automatic sync's join decides).
- reader-kobo's sleep never pauses (it only interrupts the wait); on the X4 the sleep sync is an
  automatic sync like the others, so it pauses *(designer's call: this is the X4's battery defect)*.
- No timer wakes the device or starts a sync when the four hours end: the pause is only looked at.

### Status line

The reader-hub screen's bottom line, as reader-kobo's (French; English through i18n):

| Situation | Text |
|---|---|
| Sync running | `Synchronisation…`, after 10 s `Synchronisation… 14 s` |
| Waiting for the radio | `Connexion au Wi-Fi…`, after 10 s `Connexion au Wi-Fi… 12 s` |
| Download | `Téléchargement 3/12` (unchanged) |
| Pause | `En pause · 3 en attente` |
| Automatic sync in `"off"` without network | `Wi-Fi éteint · 3 en attente` |
| Manual sync, no network | `Hors ligne · 3 en attente` |
| Sync stopped (book opened, sleep) | `Interrompue · 3 en attente` |
| Others | unchanged (`Synchronisé à 19 h 26`, `Serveur injoignable`, `Jeton refusé`, …) |

- The counter is redrawn every 2 s, never during downloads (which keep their current redraw rule),
  never after the final status.
- "En attente" counts queued updates (the X4 has no saved links).
- During the pause the Sync icon lifts it, with no label change *(designer's call: the X4 has an icon,
  not reader-kobo's "Synchroniser et reprendre" menu entry)*.
- The last attempt (time and outcome) is kept with the state in a field of its own, so the line is
  right after a sleep sync or a reboot. `SyncStatus.outcome` keeps its meaning (last complete sync,
  and the `SLEEP_DOWNLOADS_LEFT` marker `sleepSyncDue` reads); the state format's version is bumped.
- "Wi-Fi" is written with an ASCII hyphen.

### Indicator

reader-kobo's indicator, as 1-bit icons (Lucide, generated like the other header icons by the SDK's
`gen_icons.py`): connected with a level of 1 to 3 (or full when the level is unknown), on and not
connected (a distinct "searching" glyph), off (crossed out).

- **Where**: left of the battery, in the header's status strip, drawn after `fui::header` (the
  SDK's `HeaderStatusProps` has no slot for it, and `freeink-sdk/` stays untouched): in headers drawn
  by `BaseTheme::drawHeader` (Home, Settings, …), the Library's (`LibraryListActivity.cpp:977`) and
  the reader-hub screen's, one hook each. Other headers (the OPDS catalogue) go without it. Not in
  the reader, as Plato hides its top bar there. The builder checks it never overlaps a title or a
  right label, at both orientations.
- **Touch** *(designer's call)*: on the reader-hub screen, touching it (or selecting it in the button
  ring) opens the three positions as an `OptionPopup`. Elsewhere it is shown, not touchable: a touch
  target in every passive header would need hooks in upstream's input code. It is the only control
  of the setting: reader-kobo also has a menu entry, the X4's reader-hub screen has no menu.
- Redrawn on state changes only.

### Log

`/.reader-hub/sync.log`, one line at the start and one at the end of every sync, local time
(`clockTimezone` applies), as reader-kobo's `info.log` lines:

```
2026-12-02 19:03:48 sync auto
2026-12-02 19:04:12 sync auto: offline after 24 s, Wi-Fi asked
```

Plus one line per radio switch from the manager, with its reason. Over 64 KB, the file is renamed
`sync.log.1` (replacing the previous one) and a new one starts. The serial `[RHUB]` lines stay.

## Phases

One draft PR per phase, each useful alone:

1. **Sync log and status line**: `sync.log`, the last attempt kept with the state, the counter and
   "Connexion au Wi-Fi…" phase, `Hors ligne · N en attente` and `Interrompue · N en attente` (the
   pause and "Wi-Fi éteint" texts come with phase 3). The sync still runs in the foreground.
2. **Background sync**: the worker, the shared client state, stop on other screens and at sleep,
   auto-sleep held during a sync. Manual trigger only, Wi-Fi still switched off after each sync.
3. **Wi-Fi manager and automatic triggers**: the setting, the manager, rights, idle switch-off,
   `"always"` at boot, the pause and its texts, the sleep-path hook, reader-kobo's triggers on the
   reader-hub screen (they come with the pause, so no phase retries at every screen entry), and the
   indicator on the reader-hub screen, touchable, which opens the three positions.
4. **Indicator elsewhere**: the header hooks (`BaseTheme::drawHeader`, the Library).

## Testing

- Host tests: the manager's state machine (positions, rights, idle, pause and its lifting) with an
  injected clock and radio; the status line's text from a state; log rotation.
- Simulator, against reader-hub's local stack: each trigger, a sync running while browsing, a book
  opened during a sync (stopped, then resumed by the next trigger), the pause and its lifting,
  `"off"`, the idle switch-off (with a small `wifi-idle-off`), the log content.
- Emulator, real binary: the internal-heap low point and the stop latency when a book opens during a
  sync; the heap while laying out a large chapter with the radio on (`"always"`, and `"on-demand"`
  just after a sync). Runs end with the radio on (the emulator's Wi-Fi-off bug). **Fallback**
  *(designer's call)*: if a layout fails for memory with the radio on, the manager switches the radio
  off when a book opens, in every position, and `"always"` switches it back on when the book closes.
- On the device, later with Gabriel: real join times, battery in `"always"` and `"on-demand"`, the
  pause away from home, the log on a real card.

## Other boards

The reader-hub code already builds for every CI board without a flag; the new code follows it
*(designer's call)*. CI's nine builds must stay green; gating reader-hub to the X4 Pro is a separate
change if flash on the small boards ever matters.

## Left to the builder

- Class and file names, the worker's stack size (measured with `uxTaskGetStackHighWaterMark()`),
  the mutex and how the screen learns that the state changed.
- The level thresholds and the radio check interval (a few seconds, radio on only).
- The exact icons, as long as the four states are distinct at header size.
- How the 2 s counter redraw is scheduled.
