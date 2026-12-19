# CI compile cache trial (PR #66)

Branch `ci/build-cache` (main clone), from `main`; PR https://github.com/Crocmagnon/reader-xteink/pull/66 (draft,
base `main`). Commits: adf00e51 (cache `.pio/build/x4pro`), afa8e176 (actions/cache v4 → v6, Node 20 deprecation),
3c116bee (cache all of `.pio/build`, key `pio-build-v2-…`), all pushed; the state.md commit is local only.

- [x] Cold run 50492421742: build step 7m31s (packages cache also missed), 833 files compiled
- [x] Warm run 50493427410: cache restored, still 833 compiled; step 4m35 (gain = packages cache only). Cause 1:
      PlatformIO (`platformio/run/helpers.py` `clean_build_dir`) wipes the build dir without
      `.pio/build/project.checksum` → fixed in 3c116bee
- [x] Run 50494118146 attempt 1 (cold for v2): 833 compiled, build step 7m02s; cppcheck step 3m14s
- [x] Attempt 2 (warm v2, both caches restored, build cache 124 MB): still 833 compiled, NimBLE and
      FrameworkArduino included; build step 4m31s (gain = packages cache only)
- [x] Diagnosis (Opus): `platformio.ini:3` `build_cache_dir = .cache` puts the SCons signature db
      (`.sconsign313.dblite`) and CacheDir in `.cache`, not cached → everything out of date. Fix 221707f8 (cache
      `.cache` too, key `pio-build-v3-…`), pushed 2026-12-19
- [x] Run 50495808636: cold 833 compiled, build step 4m36s, cache saved; warm rerun 0 compiled, build step 53s,
      build cache 243 MB restored in 2s (≈ 2× .pio/build: `.cache` duplicates every object, grows forever;
      local clone's `.cache` is 22 GB)
- [ ] If Gabriel agrees: cache only `.pio/build` + `.cache/.sconsign*.dblite` (bounded size), measure cold + warm
- [x] Review of 221707f8 (Opus): no stale-firmware risk found; blocker = cache size (repo Actions cache at 10.0 of 10 GiB)
- [ ] If the cache works: also run ci.yml on push to `main` (approved by Gabriel, after measurements), document the
      ci.yml cache step in `docs/reader-xteink/AGENTS.md` and the 2026-12-19 fork-identity ADR; review; merge

**Next step**: Gabriel's answer on the sconsign-only variant, and the review (see « En cours »). Then: add CI on push to
`main`, document the cache step in `docs/reader-xteink/AGENTS.md` and the fork-identity ADR, re-review, ask
Gabriel to merge. Later: `.cache` grows unbounded (SCons never prunes CacheDir); bump the key prefix if too big. Ruled out: `scripts/git_branch.py` (the version define applies only to files containing
`CROSSPOINT_VERSION`, and a rerun has the same SHA); checkout (runs before the cache restore). Candidates: where
SCons keeps its `.sconsign` signature database; `pre:` scripts in `platformio.ini` (`patch_*`,
`share_builtin_tables.py`, `build_html.py`, `gen_i18n.py`) rewriting framework/library sources each build; the
"Pin pioarduino core" step reinstalling packages. If the diagnosis gets costly: drop the trial, keep only the
actions/cache v6 bump (as its own small PR).

**Decisions** (Gabriel, 2026-12-19): trial approved; run CI on push to `main` if the cache helps; actions/cache v6;
cppcheck keeps its strictness (`--check-level=exhaustive`). `-j 4` dropped: `pio check` runs cppcheck once per
file (`platformio/check/tools/cppcheck.py` `check()`), so `-j` does nothing. Faster cppcheck would need a split
across runners or `--cppcheck-build-dir` + cache: deferred until the build is shorter than cppcheck (jobs run in
parallel; the build is the critical path).

**Blocked**: nothing.

**Later**:
- ADR 2026-12-19 fork-identity nits: "about 10 minutes of CI per PR" is really ~75 runner-minutes; "5 of them
  adding a board since September" means 5 of the 11 in 3 months; ci.yml conflict rule: "keep only the `x4pro`
  entry, as upstream has it"; `uses:` conflict rule: "if upstream changes the step itself, take theirs".
- eink-qemu 0.9.3 pinned in `dev/emu.py` is not tracked by Renovate (would need a regex manager).

Done earlier today: PR #65 (fork identity, issue #61) merged as c9869a03, repo description/homepage set; PR #67
(Renovate: github-actions only, monthly, digest-pinned, limited to ci.yml and reader-xteink-release.yml) merged as
3ffab728 without CI on Gabriel's order, Renovate's onboarding PR #68 closed, its worktree removed.

## En cours

- Opus reviewer "Review CI cache fix" (verdict on 221707f8: mergeable after fixes, cache size). Send it the new SHA
  after the variant change (SendMessage, it compares with range-diff).

## Pour l'utilisateur, non lu

- Question: which build cache variant? (a) `.pio/build` + `.cache/.sconsign*.dblite`: bounded (~130 MB), but a
  full rebuild whenever `platformio.ini` changes or a .c/.h is added/removed under src/include/lib
  (`project.checksum` wipes `.pio/build`); (b) `.cache` only: SCons retrieves objects from its CacheDir, survives
  those wipes, but grows every commit forever (needs periodic key bump). Recommended: (a).
- Question: delete dead Actions caches? PR #68 (closed): pio-v2 2.8 GB + pio-v3 1.86 GB + googletest; PR #66:
  pio-build-v1 ×2 + v2 (390 MB). ~5 GB freed of the 10 GiB, all regenerable. Recommended: yes.
- Optional: delete the local clone's 22 GB `.cache` (regenerable; next local build is a full one). Not done.
