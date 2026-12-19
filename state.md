# Web link: QR code first, « Ajouter à Readeck » on the QR screen

Spec `docs/superpowers/specs/2026-12-19-link-qr-first-design.md` (accepted by Gabriel 2026-12-19: QR keeps its size,
moved up rather than shrunk). Plan `docs/superpowers/plans/2026-12-19-link-qr-first-plan.md` (its boxes are the
progress). Branch `feat/link-qr-first`, draft PR https://github.com/Crocmagnon/reader-xteink/pull/64.

**Next step**: wait for the Opus review of e0ed840f and CI; fix findings (separate commits, re-review); then
`gh pr ready 64`, `à tester` label with the spec's « Verification on the X4 Pro », ask Gabriel to agree to flash.

**Decisions**: see the spec. Taken without him: fork activity rather than a button on upstream's QrDisplayActivity,
which goes back to upstream.

**Blocked**: nothing.

## En cours

- Task 1 done: e0ed840f (LinkQrActivity replaces LinkMenuActivity, QrDisplayActivity back to 369d112d,
  STR_LINK_SHOW_QR removed). Build OK, ctest 1445/1445, e2e-linkmenu PASS, shot-1 checked (QR full width under the
  header, URL, button). cppcheck not run as CI does locally (CI is the check).
- Opus reviewer on e0ed840f (background agent). If lost: relaunch with the relecture brief on `git diff 0b036e7e e0ed840f`.
- CI watch: `gh pr checks 64 --watch` in background; relaunch the same if lost.

## Pour l'utilisateur, non lu

- Implementation done, screenshot OK; review and CI running.
