# reader-hub client: memory and TLS benchmarks

Measurements taken on the eink-qemu emulator (0.9.3, X4 Pro machine) on 2026-12-01, with
the real `x4pro` binary, against reader-hub's local stack. Not measured on the device yet (it is here, the measurement is still to do).

How to read them:

- Heap figures are **internal RAM** (the ESP32-S3's ~300 KB; PSRAM is 8 MB and never the limit here), in KB:
  free / largest free block. "Low-water" is the minimum over the whole run (the emulator's figure; the
  firmware's own `[MEM]` line reads about 7 KB higher).
- Durations are guest time in the emulator: network waits follow the emulator's clock, Wi-Fi is simulated and
  the server is local. Use them to compare builds, not as device timings. Heap figures and failure points are
  the firmware's own.
- HTTPS runs use the local TLS test path (`dev/tlstest.go`, `mise run build-tls`): a throwaway CA shaped as
  Let's Encrypt's, behind Go's `crypto/tls` like production's Caddy (16 KB records).
- SNTP never succeeds in eink-qemu: every HTTPS sync waits 5 s for it first; that wait is outside the handshake
  times below.

## Sync memory, before the PSRAM fix (main at 68e7e940)

| case | before | handshake | parse low | after | low-water | sync |
|---|---|---|---|---|---|---|
| 7 docs, http | 162/111 | – | 101/57 | 141/63 | 87 | 4.1 s |
| 7 docs, https (RSA chain) | 162/111 | 86/46 | 95/45 | 141/49 | 72 | 7.6 s |
| 408 docs (286 KB manifest), http, first sync | 165/111 | – | 82/41 | 43/18 | **2** | failed: 347 files, then 61 × HTTP -1 |
| 408 docs, https (RSA), first sync | 165/111 | 92/55 | 76/30 | – | **~3** | failed from the 308th file |
| card already holding 408, http | 136/95 | – | 52/30 | 116/30 | **0** | 7.2 s |
| card already holding 408, https (RSA) | 136/95 | 67/31 | 46/30 | 116/30 | **0** | 12.6 s |

Cause: per-document data allocated from internal RAM during a sync (about 210 B per held document: the held-files
map, the request body, the directory listing, small strings under `PsramFirst`'s former 32-byte threshold).

## After the PSRAM fix (PR #21)

`PsramFirst` (`src/readerhub/Storage.h`) now covers everything the client builds per document, threshold 0,
never around a request. 408 documents, http:

| run | before the fix | fix as first proposed (3 scopes, 32 B threshold) | PR #21 |
|---|---|---|---|
| first sync, 408 downloads: low-water / smallest largest block | 4.6 / 19.4 (63 failures) | 73.0 / 43.0 (0 failures) | **102.3 / 63.5** (0 failures) |
| sync on a full card | 0.1 / 31.7 | 52.4 / 31.7 | **103.6 / 63.5** |
| free before the sync, full card | 140.1 | 140.1 | 169.4 (as on an empty card) |

With the first-proposed fix, a full HTTPS download of 408 documents took 152 s with a 59 KB low-water, and the
next sync kept 29 KB.

## TLS cost and certificate chain

Firmware as shipped (wolfSSL without SHA-384, `WOLFSSL_LOW_MEMORY`, SP math "small"):

- RSA chain (RSA-2048 leaf and intermediate, sha256WithRSAEncryption, root as ISRG X1): handshake **~0.18 s**,
  about 15 KB lower low-water than http. One handshake per sync: the connection stays open for the downloads.
- ECDSA chain as Let's Encrypt's current one (P-256 leaf, P-384 intermediates, every signature
  ecdsa-with-SHA384): **fails** with `-232` (`HASH_TYPE_E`), since SHA-384 is not compiled in.

Hence production's Caddy serves an RSA certificate for `reader-hub.srv-1-pub` (`key_type rsa2048`,
nixos-config #81). ECDSA builds measured for comparison (3-level chain as production's: leaf ← YE1 ← Root YE ←
X2), 7 documents, main at 522d3e53:

| build | ECDSA handshake | heap after handshake | firmware size vs shipped | RSA chain |
|---|---|---|---|---|
| `-DWOLFSSL_SHA384 -DWOLFSSL_SHA512` | 4.34 s (2.97 s on a 2-level chain) | 75.2 / 56.2 | +14.9 KB | OK, 0.18 s |
| + `WOLFSSL_SP_384`, SP "small" | 1.69 s | 83.0 / 56.2 | +24.8 KB | OK, 0.18 s |
| + SP "fast" (`WOLFSSL_SP_SMALL`, `WOLFSSL_LOW_MEMORY`, `RSA_LOW_MEM` removed) | 0.35 s | 83.7 / 56.2 | +96.0 KB | OK, 0.18 s |

Decision: stay with RSA. Even the fastest ECDSA build is twice as slow as RSA on the shipped firmware, and it
needs a change to the wolfSSL configuration that also affects the other crypto (unmeasured). Notes for a later
change: the "fast" variant cannot be reached by build flags alone (Arduino-wolfSSL's `user_settings.h` defines
`WOLFSSL_LOW_MEMORY`, `settings.h` then defines `RSA_LOW_MEM`, which forces `WOLFSSL_SP_SMALL` in `sp_c32.c`);
`WOLFSSL_SP_MATH_ALL` conflicts with the configured `USE_FAST_MATH`; the S3 has no ECC accelerator and
wolfSSL's ESP32 hardware port is not compiled in.

## Other observations

- Opening a reader-hub book costs +15 ms (7 docs) to about +200 ms (408 docs) over the same EPUB outside
  reader-hub, on 2.2 to 3.5 s; closing it costs 70 ms (7 docs) to 562 ms (408 docs), the whole state being
  rewritten. `countVisibleText` takes 77 ms on a 53 KB chapter. A sleep sync with nothing to do takes 3.9 s.
- Per-file time grows with the directory: 156 ms per file over the first 50 downloads, 538 ms over the last 50,
  with about 400 files in `/.reader-hub`.
- A panel refresh takes about 480 ms: redrawing on every downloaded file made a first sync four times slower
  (20 files in 12 s against 90); PR #18 throttles progress redraws.
- The Library-style reader-hub screen (PR #18), 408 documents held, no sync: opening it 130/95 (34 KB internal,
  323 KB PSRAM); the "All" list 26 ms; a search over 408 documents 38 ms.
- eink-qemu 0.9.3 corrupts its heap a few seconds after any Wi-Fi shutdown (its Wi-Fi model keeps writing beacons
  into buffers the driver freed), with upstream's binary too: emulator scripts put syncs last.

## Background sync and the radio left on (sync-wifi phase 3)

eink-qemu 0.9.3, `x4pro` build of the `sync-wifi-3-manager` branch, 2026-12-03, http unless said otherwise. Internal
heap in KB, from the firmware's `[MEM]` "Min Free" (the low point since boot). Steps in `dev/emu-steps/`; cards: the
simulator's `readerhub-e2e` card with the first collection's 3 documents kept and 4 to download again
(`readerhub-open*`), `dev/sd/` otherwise.

| case | tap to first page | internal low point | section build starts at (free / largest) |
|---|---|---|---|
| a document opened during a sync (`readerhub-open-during-sync`, slow proxy, 3 s per file), http: the 87 runs of the crash count below that did not crash (5 builds, which differ around the join and, for two of them, in `main.cpp`'s loop) | 3549-3563 ms | 84.9-85.1 | 100.1-100.2 / 51.2-55.3 |
| the same over HTTPS (TLS test build, `dev/tlstest.go` in front of the slow proxy), 3 runs | 3555-3562 ms | 75.6, the sync's own, reached before the tap | 92.9 / 40.9, TLS session live |
| the same document, no sync, radio off (`readerhub-open`, `"off"`), shipped and TLS test builds | 3534, 3525 ms | 137.5 | 166.4 / 114.7 |
| test EPUB's first chapter, `"on-demand"` right after a sync (`readerhub-layout-radio`) | 3532 ms | 91.6 (the sync's own: 95.7) | 116.6 / 61.4 |
| the same over HTTPS (TLS test build) | | 77.5, the sync's own (layout stayed above it) | |
| the same chapter, `"always"`, joined at boot, no sync (`readerhub-layout-always`) | 3533 ms | 92.6 | 117.6 / 65.5 |
| the same chapter, radio never on (`smoke`) | 3540 ms | 142.3 | 167.3 / 114.7 |

- Opening a book during a sync costs about 20 ms more to the first page (a page render is 2.2 s of it, mostly the
  panel) and about 53 KB more internal heap than with the radio off; no layout failed. The sync stopped about 1 s
  after the tap, once the reader's first loop pass published the screen; its download in flight was dropped.
- With the radio on (connected, no sync running), about 50 KB of internal heap is the Wi-Fi driver's, in
  `"always"` and in `"on-demand"` until the idle switch-off alike.
- For comparison, the simulator's `readerhub-open-during-sync` (`mise run e2e-readerhub`): reader entered 102 ms,
  first page 121 ms after the tap (host timing, no panel).
- The sync worker task's stack (12 KB): never-used bytes after a join and a sync pass 6820-6932 (http), 6532 (HTTPS),
  so about 5.8 KB at most used; a join pass alone ("always" at boot) 9512, a pass not allowed ("off") 9332.
- `emu-readerhub`'s journey: entering the screen and marking read now sync on their own; the internal low point
  over the whole journey is 89.7, the sleep sync's parse low 113.2.
- Over HTTPS the section build starts while the download's TLS session is still open: the screen stop is seen 7 ms
  after it starts, the blocking read returns about 160 ms later, then the session is freed. Its largest free block
  then is 40.9 KB (51-55 over http); the layout did not fail. The run's low point, 75.6 KB, is the HTTPS sync's own,
  reached before the tap; the open did not go below it.
- `readerhub-open-during-sync` sometimes crashes while joining, before the tap: `assert failed: xQueueGenericSend
  queue.c:937` in the Wi-Fi driver's `ppTask` (`ppTask` → `ieee80211_ioctl_process` →
  `esp_coex_common_semphr_give_wrapper`), giving a semaphore that is no longer one. Runs (crashed / runs): the build
  that read the radio from the main task during joins 1/4 then 1/10; reading it only from the joining task 1/10; the
  same plus no `WiFi.getMode()` from the main loop during joins 1/20; with the main loop's `WiFi.getMode()` removed
  0/20; with the join's `WiFi.disconnect(true, true)` (which switches the station off, `STAClass::end()`, right after
  `WiFi.mode(WIFI_STA)`) replaced by `WiFi.disconnect(false, true)` 0/30. A crash with none of our other tasks calling the
  driver during the join rules out the main task's calls as the cause. Switching Wi-Fi off is what breaks eink-qemu's heap
  (see above), which fits the 0/30, but at about 6 % the 0/30 could be luck (p = 0.16). Not seen on a device: none yet.

## A sync behind an open book (manual sync from a book)

### Final build

eink-qemu 0.9.3, TLS test build of 90d74e61, built from empty, 2026-12-28, HTTPS, no patch: the reader menu's "Sync
with reader-hub" asks for the sync, which sends the page turned to. Same books (now both on the server, 9 documents),
same heap walk. Low points over the whole run, KB, next to the earlier figures of the sections below:

| case | runs | DRAM, before | DRAM, final | main heap, before | main heap, final |
|---|---|---|---|---|---|
| sync, the page laid out, nothing else (reply not held) | 1 | 63.1 | 58.1 | 31.1 | 26.1 |
| page turns during the sync (5, over the handshake and the request) | 1 | 63.1-63.2 | 58.1 | 31.1 | 26.0 |
| 53 KB chapter laid out over the TLS handshake | 3 | 37.8-38.2 | **32.8-36.0** | 5.8-6.2 | 1.1-3.9 |
| heavier chapter (216 KB) laid out over the handshake | 3 | 24.0-25.2 | **19.6-20.1** | 0.1-0.3 | 0.2-0.25 |
| newer position: question opened, then "Go there" to the 53 KB chapter | 3 | - | 58.0-58.1 | - | 26.0-26.1 |
| the same, to the heavier chapter | 3 | - | 48.7-49.4 | - | 16.7-17.3 |

- Nothing failed in these 14 runs: every sync ended "ok" with "1 updates sent", every chapter was laid out to its
  last page, no allocation error, no panic.
- DRAM is lower than in the earlier figures in every case measured both times, by 2 to 5.5 KB. Not investigated.
- With the heavier chapter the 32 KB region went down to 19.4-19.9 KB free (23.7-25.0 before).
- The question showed in all 6 runs, not the out-of-memory fallback. Its copy of the screen is in PSRAM (52 KB
  there), not in internal RAM. Right after it opens, the main heap's largest block is 45.2-51.5 KB. The sync has
  ended by then, so the chapter is laid out without a TLS session.
- Page turns during the sync take 636-650 ms. The 53 KB chapter shows its first page in 1.08-1.17 s; the heavier one
  takes 10.60-10.65 s to lay out in full (10.27-10.30 s after "Go there", the sync ended).
- To get a page sent and no question, the card is made anew before each run (see the steps file).
- Not rerun: the jump while the reply is held, the runs without a sync.
- Not measured: what happens once memory runs out, "Stay here", the question over a chapter still being laid out, an
  image page shown during the sync, Bluetooth (the remote's radio takes about 50 KB), a full 408-document manifest,
  the device (below). The largest block was not sampled during the runs, only read at the heap walks.

### On the X4 Pro

d1414e46, 2026-12-28, Gabriel's own book and server (151 documents), HTTPS, from the serial log. "Min Free" is the
firmware's `[MEM]` figure since the boot: it counts the RTC heap (7.7 KB), unlike the tables above.

- Eight syncs asked from the open book, pages turned during the first: all ended "ok". No allocation error, no panic.
- Min Free: 42.3 KB in the first session, 43.6 KB in the second. Both fell during a sync from the book. Smallest
  largest block: 31.7 KB.
- Sync worker's stack: at least 6.2 KB of 12.3 KB never used.
- Pages rendered in 0.71 to 0.83 s around the first sync.
- Not measured: the render task's stack (the firmware does not log it), a chapter laid out during a sync.

### Before it was built

eink-qemu 0.9.3, TLS test build (`mise run build-tls`) of e50261c9, 2026-12-28, HTTPS. A temporary patch, not
committed, stood in for the feature: the sync does not stop for the reader, the second page turn asks for it
(radio off until then, `"on-demand"`), it downloads nothing and protects the open book. Book: the test EPUB held
by reader-hub (8 documents on the server). Steps: `dev/emu-steps/readerhub-sync-in-book.txt` as of 51862f9a, run with
`--sleep on` (guest time paced, so the reply held 12 s by `dev/slow_proxy.py` stays under the 15 s timeout).

Low points over the whole run, KB, from the emulator's heap walk:

- **DRAM**: internal RAM without the RTC heap. The firmware's `[MEM]` "Min Free" also counts that heap (7.7 KB,
  never used here), so it reads 7.7 KB higher.
- **Main heap**: DRAM without the 32 KB region at 0x3fcf0000. In the first table that region stayed untouched.
- Both add each region's own low point, which need not be reached at the same time.
- Without a sync, the whole-run low point need not come from the page turns or the jump themselves.

| case (3 runs; no failed sync or layout) | DRAM | main heap |
|---|---|---|
| sync, the page laid out, nothing else (reply not held) | 63.1 | 31.1 |
| page turns during the sync (5 while the request is in flight) | 63.1-63.2 | 31.1 |
| jump to the other chapter (53 KB, not laid out) while the reply is held | 54.1 | 22.0 |
| the same jump just after asking, the layout over the TLS handshake (3 overlaps of 4 runs) | **37.8-38.2** | 5.8-6.2 |
| the same, the run without overlap | 63.1 | 31.1 |
| no sync, radio connected: the same page turns | 81.4 | 49.3-49.4 |
| no sync, radio connected: the same jump | 81.2 | 49.1-49.2 |

A heavier second chapter, made for this and not committed: 216 KB of XHTML, 155 CSS rules, 189 paragraphs (some
long), lists, tables, 8 images (400x600 at most), footnotes; 342 pages. Same jump just after asking:

| case (no failed sync or layout) | DRAM | main heap | main heap's largest block |
|---|---|---|---|
| heavier chapter, sync, 3 runs | **24.0-25.2** | **0.1-0.3** | 56-88 bytes |
| heavier chapter, no sync, radio connected, 1 run | 54.8 | 22.7 | 19.4 |

- The worst cases are under 40 KB of DRAM. Nothing failed: no crash, every chapter laid out to its last page, every
  sync ended "ok". The heavier chapter's runs also had a heap callback, which reported no allocation failure.
- With the heavier chapter the main heap ran out to within a few hundred bytes, after the handshake, while the reply
  was held and the layout went on. Allocations then used the 32 KB region (down to 23.7-25.0 KB free).
- Largest internal block, sampled every 20 ms: 31.7 KB at its smallest in the sync runs of the first table, 22.5 to
  25.6 KB with the heavier chapter. It is the 32 KB region's, and says nothing of the main heap.
- The handshake takes about 17 KB more than the open TLS session.
- Page turns are not slowed (650 ms against 640 without a sync), nor is the 53 KB chapter (1.08-1.11 s to its first
  page in both). The heavier one takes 10.5 s to lay out in full, 10.2 s without a sync.
- Three earlier trials are not counted: their requests timed out with eink-qemu's default `--sleep off`, not for
  lack of memory.
- In these paced runs SNTP answered (no "clock not synced" line), unlike in the runs above.

## The sync at wake

eink-qemu 0.9.3, TLS test build of 2d1d732d, built from empty, 2026-12-29, HTTPS, no patch. A real wake from deep
sleep: the device slept in the second 53 KB chapter and the Power button wakes it (`rst:0x5 (DSLEEP)`, no splash,
the reader first, then `sync wake` in `sync.log`). The chapter is read from the cache made before the sleep, not laid
out. 8 documents on the server, nothing new for the device. Pages are turned from the first one shown until the radio
goes off. Steps: `dev/emu-steps/readerhub-sync-wake.txt`. Low points over the wake boot, KB, same heap walk and
definitions as above:

| reply | runs | DRAM | main heap | page turns during the sync | sync start to radio off |
|---|---|---|---|---|---|
| held 8 s by `dev/slow_proxy.py` | 3 | 63.4 | 31.3-31.4 | 10-14 | 12.0-16.3 s |
| not held | 1 | 63.4 | 31.3 | 8 | 9.0 s |

- Nothing failed: every sync ended "ok" and was followed by `wifi off: wake` (23 to 55 ms later), no question, no
  allocation error, no panic. An earlier trial with the reply held, not counted above, gave the same figures (63.4 and
  31.4); its steps file looked for a `sync wake` line in the serial log, which does not have it.
- With the reply held, 6 or 7 of the pages were rendered between the handshake and the reply. Page turns take
  637 to 777 ms. The first page shows 3.9 s after the wake boot starts (firmware time), before the sync starts.
- The smallest largest internal block logged is 34.8 KB; it was not sampled.
- The time before the handshake (Wi-Fi join included) varies between runs: the 16.3 s run is under 4 s from the wake
  sync's 20 s. Not investigated.
- Not measured: a wake that has to lay the chapter out (after a change of font or layout setting for instance), a
  newer position received at wake, the "always" Wi-Fi position, Bluetooth, the device.
