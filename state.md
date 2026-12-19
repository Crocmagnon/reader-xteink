# Link menu in the reader: QR code and « Ajouter à Readeck » (issue #59)

Design: `docs/superpowers/specs/2026-12-19-external-link-menu-design.md` (accepted, artifact
https://claude.ai/artifact/G1xJ5TiSywfYgfTyL4fwJN). Plan: `docs/superpowers/plans/2026-12-19-external-link-menu-plan.md`
(its boxes are the progress; Tasks 1-4 checked). Branch `feat/external-link-menu`, draft PR
https://github.com/Crocmagnon/reader-xteink/pull/63.

Execution: superpowers:subagent-driven-development, Sonnet implementers, Opus reviewers (told to read the `relecture`
skill), fixes as separate commits. No `progress.md` ledger: this file is the state.

**Next step**: retest 2 (2026-12-19, code 79ee0893, CI green on 52232fd7): all OK (title « Lien », URL 3 lines,
notice fits) except one change: on the QR screen, the header back arrow (and Back) must return to the link menu, a
tap on the QR closes everything (back to the page); the reader's « Show page as QR » unchanged. Done: aabe4e2a (e2e PASS with both paths;
shot-4 menu after arrow, shot-5 page after QR tap, checked). Opus review on aabe4e2a: « fusionnable »,
minors left (scenario does not press the Back button, header comment omits the swipe). CI green on fbfe9c60. Flashed 2026-12-19 (aabe4e2a) for retest 3. Then retest 3 (Back button, swipe, Confirm on the
QR screen too), push, CI, `gh pr ready 63`, merge per
docs/reader-xteink/AGENTS.md. If lost: `ListAgents`; else relaunch with this change.

**Decisions** (2026-12-19, Gabriel): all in the fork (upstream contribution maybe later); web links through the
existing link mechanism; save queue in the reader-hub client state; no sync started from the reader (memory rule
while reading: a TLS sync leaves ~41 KB largest block), the link waits for the next sync; Gabriel does not review
the plan. 2026-12-19, Gabriel: firmware rollback losing
the format-3 state accepted (option a); the `à tester` issue says « sync before flashing an older firmware »; the fix
implementer adds it to the spec's Decisions. Taken without him: state format 3 still reads format-2 files (no queued position lost on upgrade); one PR
for the whole issue; spec/plan under `docs/superpowers/` (repo convention).

**Blocked**: nothing.

## En cours

SDD workspace (git-ignored): `.superpowers/sdd/2026-12-19-external-link-menu-plan/`: briefs `task-N-brief.md`
(made by the SDD skill's `scripts/task-brief PLAN N`), reports `task-N-report.md`, review packages
(`scripts/review-package PLAN BASE HEAD`), reusable `implementer-instructions.md`, `task-reviewer-instructions.md`,
`re-review-instructions.md`, `global-constraints.md`. Skill scripts:
`~/.claude/plugins/cache/claude-plugins-official/superpowers/7.0.2/skills/subagent-driven-development/scripts/`.

- Task 1 complete (554b004f..4cd9ce6b, review clean after fix round 1).
- Task 2 complete (4d2043b5..4ad0e12b, review clean).
- Task 3 complete (c6ec474e..270391c6; re-review of fix round 1 clean on 270391c6).
- Task 4 complete (30bbe61b..b2f586ab; re-review of fix round 1 clean on b2f586ab, one minor left: failed-save
  LOG_ERR claims « not configured or state unusable » even when only the state write failed).
- Final whole-branch review on b2f586ab: « fusionnable après retouches ». Fixes done (pushed): 239369e3 (long web link plain text,
  reproducer), bb839de8 (refusals in sync.log), 6c558e89 (save logs per case; `hubConfigured()` reads only
  config.json, `saveLink` reloads first), fc1ef66e (spec Later + rollback decision); ctest 1445/1445, build OK,
  e2e-linkmenu PASS. Re-review on fc1ef66e: all 5 fixed, one doc
  retouch (spec Rollback pointed to a device-check line that did not exist): fixed in c6a72d8e (device check says
  sync before a rollback; Later line: a server refusal text with a line break would break a `sync.log` line), docs
  only, not re-reviewed (two lines). **CI running** on c6a72d8e (`gh pr checks 63 --watch` in background; relaunch the
  same if lost). If green: `gh pr ready 63`, label `à tester` with the spec's « Verification on the X4 Pro » (+ sync
  before a rollback, + the refusal line was never seen), then ask Gabriel to agree to flash. If red: diagnose.
- Deferred minors for the final review: Task 1, a grid table holding a web link now falls back to stacked layout
  (as with internal links; link ids are block-relative); Task 1, code written before tests (RED shown by revert);
  Task 2, `writeState` comment (Persistence.h ~250) omits saves; truncation test has no saves; no in-memory cap on
  the save queue (Later item); `out.reserve` in WireJson ignores saves; Task 3, a refusal never shown is overwritten
  by the next sync's refusal; Task 3 has no host test (logic is firmware-only); Task 4, failed-save log wording, link left in memory
  queue when the state write fails, `- 140` title margin, e2e uses stack.py's private `_call`;
  Task 3, the refusal line hides a later « Wi-Fi off » / « not configured » line until the next pass (could be cleared
  on the Wi-Fi popup path), and a Wi-Fi join with no sync clears it (`running()` vs `syncing()`, accepted).
- Reader-hub local stack: subagents start it only if down and stop it only if they started it. On 2026-12-19 the
  Task 4 implementer's first start overlapped Issue 120's run (killed at once, down.sh); no harm on Issue 120's side, it no longer needs it.

## Pour l'utilisateur, non lu

- Implementation done on draft PR https://github.com/Crocmagnon/reader-xteink/pull/63, all four tasks reviewed; the
  final review's fixes done and re-reviewed (refusals now in `sync.log`); CI running.
- X4 Pro flashed (c6a72d8e); test steps in https://github.com/Crocmagnon/reader-xteink/pull/63#issuecomment-7864522959.
