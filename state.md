# Link menu in the reader: QR code and « Ajouter à Readeck » (issue #59)

Design: `docs/superpowers/specs/2026-12-19-external-link-menu-design.md` (accepted, artifact
https://claude.ai/artifact/G1xJ5TiSywfYgfTyL4fwJN). Plan: `docs/superpowers/plans/2026-12-19-external-link-menu-plan.md`
(its boxes are the progress; Tasks 1-2 checked). Branch `feat/external-link-menu`, draft PR
https://github.com/Crocmagnon/reader-xteink/pull/63.

Execution: superpowers:subagent-driven-development, Sonnet implementers, Opus reviewers (told to read the `relecture`
skill), fixes as separate commits. No `progress.md` ledger: this file is the state.

**Next step**: wait for Task 3 fix round 1 (implementer resumed), then its scoped re-review, then Task 4 (link menu in
the reader), then the final whole-branch review, CI, PR ready + label `à tester`, flash only with Gabriel's agreement,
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
- Task 3 implemented (c6ec474e..f4237ba5); review on f4237ba5: needs fixes. **Fix round 1/5 running** (Task 3
  implementer subagent resumed, background): (1, Important) refusal taken only when no sync runs, and kept on the
  line until the next status change; (2) `STR_RH_UNKNOWN_ERROR` fallback moved back to the activity, one-shot as
  `std::optional<std::string>`, SyncRunner free of I18n; (3) ReaderHooks.h comment (saveState rewrites the whole
  state file). On its report: review package FIX_BASE f4237ba5..HEAD, scoped Opus re-review with
  `re-review-instructions.md` and these 3 findings; then check Task 3's boxes in the plan, commit state.md, Task 4.
  If lost: `ListAgents`; if not listed and no new commit on top of f4237ba5, relaunch a fresh Sonnet implementer
  with the brief, the report file and these findings.
- Carry to Task 4 dispatch: intercept web links before `navigateToHref` in BOTH EpubReaderActivity.cpp ~1046-1049
  and EpubReaderFootnoteSelectActivity.cpp ~74-77 (`performJump`): `resolveHrefToSpineIndex` matches file names
  only, so a web URL could jump into a chapter; footnote-select highlights (~189) now include web links. Call
  `hubConfigured()` (reads config.json via reload) only when the link menu opens, never per page or render.
  Task 4 is the first to exercise `saveLink`; its scenario should also make the refusal visible if cheap.
- Deferred minors for the final review: Task 1, a grid table holding a web link now falls back to stacked layout
  (as with internal links; link ids are block-relative); Task 1, code written before tests (RED shown by revert);
  Task 2, `writeState` comment (Persistence.h ~250) omits saves; truncation test has no saves; no in-memory cap on
  the save queue (Later item); `out.reserve` in WireJson ignores saves; Task 3, a refusal never shown is overwritten
  by the next sync's refusal; Task 3 has no host test (logic is firmware-only).
- Reader-hub local stack: subagents start it only if down and stop it only if they started it.

## Pour l'utilisateur, non lu

- Implementation in progress on draft PR https://github.com/Crocmagnon/reader-xteink/pull/63: parser (web links)
  and save queue done and reviewed; device wiring in fix round 1: the review found the « Ajout à Readeck refusé »
  message would be erased almost at once (sync downloading files, or screen entered after a background/sleep
  sync); fix: taken only once the running sync ends, kept until the next status change.
- Later, he will be asked to agree to a flash of the X4 Pro and to test (spec "Verification on the X4 Pro").
