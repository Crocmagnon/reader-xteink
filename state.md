# Link menu in the reader: QR code and « Ajouter à Readeck » (issue #59)

Design: `docs/superpowers/specs/2026-12-19-external-link-menu-design.md` (accepted, artifact
https://claude.ai/artifact/G1xJ5TiSywfYgfTyL4fwJN). Plan: `docs/superpowers/plans/2026-12-19-external-link-menu-plan.md`
(its boxes are the progress; Tasks 1-4 checked). Branch `feat/external-link-menu`, draft PR
https://github.com/Crocmagnon/reader-xteink/pull/63.

Execution: superpowers:subagent-driven-development, Sonnet implementers, Opus reviewers (told to read the `relecture`
skill), fixes as separate commits. No `progress.md` ledger: this file is the state.

**Next step**: wait for the final-review fixes (Sonnet implementer, background), then a re-review covering them, CI, PR ready + label `à tester`, flash only with Gabriel's agreement,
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
- Final whole-branch review on b2f586ab: « fusionnable après retouches ». **Fix implementer running** (Sonnet,
  background, report `final-fix-report.md`): (1, Important) save refusals not written to sync.log (SyncRunner.cpp
  193-195, LOG_ERR only; lost at deep sleep after a sleep sync); (2) web link >= 256 B underlined but not tappable
  (ChapterHtmlSlimParser.cpp 2244-2274), reproducer first; (3) failed-save logs tell the cases apart; (4)
  `hubConfigured()` loads the whole state via reload(): read only config.json if an existing helper allows; (5) spec
  « Later »: sleep-sync refusal not shown after wake; server without saver → queue resent and grows. Other deferred
  minors judged non-blocking. On its report: review package 2113996e..HEAD, Opus re-review (relecture skill, verdict
  with SHA) of those 5 findings on the new head; then CI, `gh pr ready`, label `à tester`. If lost: `ListAgents`; if
  not listed and no new commit, relaunch a fresh Sonnet with these 5 findings.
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

- **Question (needs an answer before the merge):** firmware rollback. The client state moves from format 2 to
  format 3 (the save queue). The new firmware reads format 2 fine; but if he reflashes an older firmware after
  this one, the old firmware sees format 3 as « wrong version », sets the state file aside, and the reading
  positions waiting to be sent to reader-hub are lost (the hub keeps what it already received). Options: (a) accept,
  and the `à tester` issue says « sync before flashing an older firmware » (recommended: rollbacks are rare and a
  sync first empties the queue); (b) keep format 2 and add the saves as an optional field, only if the old parser
  ignores unknown fields (to check; more risk of a silent loss of saves instead).
- Implementation done on draft PR https://github.com/Crocmagnon/reader-xteink/pull/63, all four tasks reviewed; the
  final review asked for fixes (main one: a link refused by Readeck must be written in `sync.log`, otherwise a refusal
  during the sleep sync leaves no trace); being fixed.
- Later, he will be asked to agree to a flash of the X4 Pro and to test (spec "Verification on the X4 Pro").
