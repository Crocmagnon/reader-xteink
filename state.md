# Link menu in the reader: QR code and « Ajouter à Readeck » (issue #59)

Design: `docs/superpowers/specs/2026-12-19-external-link-menu-design.md` (accepted, artifact
https://claude.ai/artifact/G1xJ5TiSywfYgfTyL4fwJN). Plan: `docs/superpowers/plans/2026-12-19-external-link-menu-plan.md`
(its boxes are the progress). Branch `feat/external-link-menu`.

**Next step**: subagent-driven execution of the plan, Task 1 (web links in the EPUB parser).

**Decisions** (2026-12-19, Gabriel): all in the fork; web links through the existing link mechanism; save queue in
the reader-hub client state; no sync from the reader; Gabriel does not review the plan.
Taken without him: state format 3 still reads format-2 files (no queued position lost on upgrade); one PR for the
whole issue.

**Blocked**: nothing.

## En cours

Nothing.

## Pour l'utilisateur, non lu

- Plan written, not to be reviewed (his choice); implementation starting.
