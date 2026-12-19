# Link menu in the reader: QR code and « Ajouter à Readeck » (issue #59)

Design: `docs/superpowers/specs/2026-12-19-external-link-menu-design.md` (accepted, artifact
https://claude.ai/artifact/G1xJ5TiSywfYgfTyL4fwJN). Plan: `docs/superpowers/plans/2026-12-19-external-link-menu-plan.md`
(its boxes are the progress; Tasks 1-4 checked). Branch `feat/external-link-menu`, draft PR
https://github.com/Crocmagnon/reader-xteink/pull/63.

Execution: superpowers:subagent-driven-development, Sonnet implementers, Opus reviewers (told to read the `relecture`
skill), fixes as separate commits. No `progress.md` ledger: this file is the state.

**Next step**: wait for the final whole-branch review (Opus, background), fix what it finds, CI, PR ready + label `à tester`, flash only with Gabriel's agreement,
merge after his device test.

**Decisions** (2026-12-19, Gabriel): all in the fork (upstream contribution maybe later); web links through the
existing link mechanism; save queue in the reader-hub client state; no sync started from the reader (memory rule
while reading: a TLS sync leaves ~41 KB largest block), the link waits for the next sync; Gabriel does not review
the plan. Taken without him: state format 3 still reads format-2 files (no queued position lost on upgrade); one PR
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
- **Final whole-branch review running** (Opus, background) on 369d112d (merge-base origin/main)..b2f586ab, package
  `review-369d112d..b2f586ab.diff`, given the deferred minors below to classify. On its report: fixes as separate
  commits by a Sonnet implementer, then a re-review covering the fixes on the new head; then CI green, `gh pr ready`,
  label `à tester`, ask Gabriel to flash. If lost: relaunch it (relecture skill, spec, plan, package, minors).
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

- Implementation in progress on draft PR https://github.com/Crocmagnon/reader-xteink/pull/63: parser (web links)
  and save queue done and reviewed; device wiring done and reviewed; link menu (last step) implemented, done and reviewed (the Back bug, « Lien gardé » shown with nothing saved, is fixed); final review of the whole branch running. The review found the « Ajout à Readeck refusé »
  message would be erased almost at once (sync downloading files, or screen entered after a background/sleep
  sync); fix: taken only once the running sync ends, kept until the next status change.
- Later, he will be asked to agree to a flash of the X4 Pro and to test (spec "Verification on the X4 Pro").
