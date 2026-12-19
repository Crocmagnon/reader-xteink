# Link menu in the reader: QR code and « Ajouter à Readeck » (issue #59)

Design: `docs/superpowers/specs/2026-12-19-external-link-menu-design.md` (accepted, artifact
https://claude.ai/artifact/G1xJ5TiSywfYgfTyL4fwJN). Plan: `docs/superpowers/plans/2026-12-19-external-link-menu-plan.md`
(its boxes are the progress; Tasks 1-3 checked). Branch `feat/external-link-menu`, draft PR
https://github.com/Crocmagnon/reader-xteink/pull/63.

Execution: superpowers:subagent-driven-development, Sonnet implementers, Opus reviewers (told to read the `relecture`
skill), fixes as separate commits. No `progress.md` ledger: this file is the state.

**Next step**: wait for the Task 4 implementer (link menu in the reader), then its Opus review, then the final whole-branch review, CI, PR ready + label `à tester`, flash only with Gabriel's agreement,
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
- **Task 4 implementer running** (Sonnet, background), brief `task-4-brief.md`, report `task-4-report.md`; told to
  intercept web links in both EpubReaderActivity and EpubReaderFootnoteSelectActivity `performJump`, call
  `hubConfigured()` only when the menu opens, show the refusal line in the scenario if cheap. On its report:
  `review-package PLAN f7b7a3ea HEAD`, Opus task review with `task-reviewer-instructions.md`, then check Task 4's
  boxes. If lost: `ListAgents`; if not listed and no Task 4 commit, relaunch a fresh Sonnet implementer with the
  brief and these points.
- Deferred minors for the final review: Task 1, a grid table holding a web link now falls back to stacked layout
  (as with internal links; link ids are block-relative); Task 1, code written before tests (RED shown by revert);
  Task 2, `writeState` comment (Persistence.h ~250) omits saves; truncation test has no saves; no in-memory cap on
  the save queue (Later item); `out.reserve` in WireJson ignores saves; Task 3, a refusal never shown is overwritten
  by the next sync's refusal; Task 3 has no host test (logic is firmware-only);
  Task 3, the refusal line hides a later « Wi-Fi off » / « not configured » line until the next pass (could be cleared
  on the Wi-Fi popup path), and a Wi-Fi join with no sync clears it (`running()` vs `syncing()`, accepted).
- Reader-hub local stack: subagents start it only if down and stop it only if they started it. 2026-12-19: session
  « Issue 120 » (worktree ../reader-hub-i18n) holds it ~20 min; it will message us after down.sh; the Task 4
  implementer was told to wait for it (BLOCKED after 40 min).

## Pour l'utilisateur, non lu

- Implementation in progress on draft PR https://github.com/Crocmagnon/reader-xteink/pull/63: parser (web links)
  and save queue done and reviewed; device wiring done and reviewed; link menu (last step) being implemented. The review found the « Ajout à Readeck refusé »
  message would be erased almost at once (sync downloading files, or screen entered after a background/sleep
  sync); fix: taken only once the running sync ends, kept until the next status change.
- Later, he will be asked to agree to a flash of the X4 Pro and to test (spec "Verification on the X4 Pro").
