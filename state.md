# CI compile cache trial (PR #66)

Branch `ci/build-cache` (main clone), rebased on `main` 3ffab728; PR https://github.com/Crocmagnon/reader-xteink/pull/66 (draft,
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
- [x] Variant (a) approved by Gabriel: cache only `.pio/build` + `.cache/.sconsign*.dblite`, key v4, 0a4dad7f
      pushed. Dead caches deleted on his order (PR #68 ×3, pio-build-v1 ×2, v2); 4 left, ~4.9 GB
- [x] Run 50497129824: cold 833 compiled, 3m53s, 131 MB saved; warm 0 compiled, 52s, 125 MB restored in 2s,
      byte-identical firmware. Re-review of 0a4dad7f: mergeable
- [x] c505cfe1: CI on push to `main`, ADR `docs/reader-xteink/decisions/2026-12-19-ci-build-cache.md`, AGENTS.md
- [x] Re-review of c505cfe1: mergeable after doc fixes (ADRs contradicted on ci.yml merge rules) → 1c75a68d, 941a23e4
- [x] Re-review of 941a23e4: mergeable
- [x] Rebased onto main (3ffab728, Renovate #67) on Gabriel's request; AGENTS.md merge rule conflict resolved
      (digest-pinned `uses:` + our trigger/cache step). d0524c0e pins every action of ci.yml and
      reader-xteink-release.yml by commit digest (`# vX.Y.Z`, same commits as the current major tags)
- [ ] Re-review of d0524c0e, green CI on it, then `gh pr ready 66` and ask Gabriel to merge
- [ ] PR #66 closes the topic: last commit deletes `state.md` (state-only, review holds), then give Gabriel the
      « Later » lines and the unobserved points (first push to `main`, a PR restoring main's cache) in the reply
- [x] Review of 221707f8 (Opus): no stale-firmware risk found; blocker = cache size (repo Actions cache at 10.0 of 10 GiB)

**Next step**: re-review verdict on d0524c0e and its CI; then `gh pr ready 66` and ask Gabriel to merge (merge
rule in `docs/reader-xteink/AGENTS.md`: independent review on the head + green CI; CI-only, no device test).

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

- Opus reviewer "Review CI cache fix" re-reviewing d0524c0e (rebase + pins, SendMessage sent). Fix in-scope findings.
- CI on d0524c0e (push): should restore v4 and compile ~0 (no source change).

## Pour l'utilisateur, non lu

- Correction: local `.cache` = 12 GB PlatformIO toolchain + 168 MB eink-qemu + 11 GB SCons objects (hex dirs `00/`…`FF/`). Only the hex dirs are safe to delete. Not done.
