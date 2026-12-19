# Link menu in the reader: QR code and « Ajouter à Readeck » (issue #59)

Design: `docs/superpowers/specs/2026-12-19-external-link-menu-design.md` (accepted, artifact
https://claude.ai/artifact/G1xJ5TiSywfYgfTyL4fwJN). Plan: `docs/superpowers/plans/2026-12-19-external-link-menu-plan.md`
(its boxes are the progress). Branch `feat/external-link-menu`.

**Next step**: Task 3 (saving from the device, refusals on the reader-hub screen), then Task 4.

**Decisions** (2026-12-19, Gabriel): all in the fork; web links through the existing link mechanism; save queue in
the reader-hub client state; no sync from the reader; Gabriel does not review the plan.
Taken without him: state format 3 still reads format-2 files (no queued position lost on upgrade); one PR for the
whole issue.

**Blocked**: nothing.

## En cours

SDD workspace: `.superpowers/sdd/2026-12-19-external-link-menu-plan/` (briefs, reports, review packages, reusable
`task-reviewer-instructions.md`, `global-constraints.md`).

- Task 1 complete (554b004f..4cd9ce6b, review clean after fix round 1).
- Task 2 complete (4d2043b5..4ad0e12b, review clean).
- Task 3 implementer (Sonnet, background), base 4ad0e12b, report `task-3-report.md`; then Opus task review.
- Deferred minors for the final review: Task 1, a grid table holding a web link now falls back to stacked layout
  (as with internal links; link ids are block-relative); Task 1, code written before tests (RED shown by revert);
  Task 2, `writeState` comment (Persistence.h ~250) omits saves; truncation test has no saves; no in-memory cap on the
  save queue (Later item); `out.reserve` in WireJson ignores saves.
- Carry to Task 4: intercept web links before `navigateToHref` in BOTH EpubReaderActivity.cpp ~1046-1049 and
  EpubReaderFootnoteSelectActivity.cpp ~74-77 (`performJump`); `resolveHrefToSpineIndex` matches file names only,
  so a web URL could jump into a chapter. Footnote-select highlights (~189) now include web links.

## Pour l'utilisateur, non lu

- Plan written, not to be reviewed (his choice); implementation started, draft PR https://github.com/Crocmagnon/reader-xteink/pull/63.
