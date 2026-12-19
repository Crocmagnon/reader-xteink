# Cache the PlatformIO build output in CI

Date: 2026-12-19 · Status: accepted

## Context

The `Build x4pro` job of `.github/workflows/ci.yml` compiled all 833 objects on every run: a build step of 4 to
7.5 minutes depending on the runner and on the packages cache. It is the longest job of `CI (build)`, so it
decides how long a PR waits. The repository's Actions cache is limited to 10 GiB, and the packages caches
(`~/.platformio`, about 1.9 GB for the build, 2.8 GB for cppcheck) already take half of it per branch.

Two PlatformIO details decide what must be cached (pioarduino platformio-core 6.1.19):

- Without `.pio/build/project.checksum`, PlatformIO wipes the build directory before building
  (`platformio/run/helpers.py`, `clean_build_dir`). The checksum also changes, and wipes it, when
  `platformio.ini` changes or a `.c`/`.h` file is added or removed under `src/`, `include/` or `lib/`.
- `platformio.ini` sets `build_cache_dir = .cache` (upstream). PlatformIO then keeps the SCons signature database
  in `.cache/.sconsign<python version>.dblite`, not in `.pio/build` (`platformio/builder/main.py`), and makes
  `.cache` a SCons `CacheDir`, which keeps a copy of every object ever built and is never pruned.

## Decision

- The build job caches `.pio/build` and `.cache/.sconsign*.dblite`, with the key
  `pio-build-v4-<os>-<env>-<sha>` and the restore key `pio-build-v4-<os>-<env>-`: every run saves its own entry
  (about 130 MB) and the next one restores the latest.
- `CI (build)` also runs on push to `main`, so that PRs (which can restore their base branch's caches) start
  from a warm cache.
- `actions/cache` moves from v4 to v6 (v4 runs on the deprecated Node 20). Like every action of the fork's
  workflows, it is pinned by commit digest, the version in a comment, and Renovate keeps it current.

Measured on PR #66 (same commit, run 50497129824): cold, 833 objects compiled and a 3m53s build step; warm, 0
compiled, 52 s, the cache restored in 2 s, and a byte-identical firmware.

## Rejected options

- **Cache `.pio/build` only.** Without the signatures, SCons treats every object as out of date: 833 recompiled
  after a successful restore (run 50494118146).
- **Cache `.pio/build` and all of `.cache`.** Works, but the entry doubles (255 MB) and grows with every commit,
  since each run restores the previous `CacheDir` and adds its new objects; a local `.cache` holds 11 GB of
  objects (the rest of it is the local PlatformIO toolchain). With the 10 GiB repository limit, this would evict
  the packages caches.
- **Cache `.cache` only** (SCons retrieves objects from its `CacheDir`). Survives the `project.checksum` wipe, but
  grows without bound like the option above, and would need a periodic key bump or a prune step.
- **Remove `build_cache_dir` from `platformio.ini`.** Puts the signatures back in `.pio/build`, but it is an
  upstream setting that speeds up local builds, and a change there would conflict on upstream merges.

## Consequences

- A commit that changes `platformio.ini` or adds or removes a source or header file rebuilds everything (about 4
  minutes), then the following commits are incremental again.
- The first run of a PR restores the base branch's latest entry, so it only rebuilds what differs from `main`.
- Each push adds a cache entry of about 130 MB; GitHub evicts the least recently used past 10 GiB, and entries
  unused for 7 days.
- Changing the Python version of `setup-python` changes the signature file name: one full rebuild.
- On upstream merges, the `push` trigger line, this cache step and the digest-pinned `uses:` lines are ours (see
  `docs/reader-xteink/AGENTS.md`, "Merging upstream"). This narrows the "take theirs" rule for `ci.yml` of
  `2026-12-19-fork-identity-files.md`.
