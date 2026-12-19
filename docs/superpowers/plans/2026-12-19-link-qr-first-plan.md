# Web link: QR code first — implementation plan

**Spec:** `docs/superpowers/specs/2026-12-19-link-qr-first-design.md`. Branch `feat/link-qr-first`, one PR.

## Global constraints

- Fork code in `src/readerhub/`; upstream files touched only to undo PR #63's `QrDisplayActivity` changes and in
  the reader's existing call to the link screen.
- No new heap allocation beyond the activity itself and the wrapped URL lines (as today).
- Strings through `tr(STR_*)` and `python3 scripts/gen_i18n.py lib/I18n/translations lib/I18n/`.
- CI green: clang-format, cppcheck, x4pro build, `ctest`.

## Task 1: the QR-first link screen

- [x] Replace the menu with a screen: header « Lien », QR (full width as in `QrDisplayActivity`, placed right under
  the header), URL up to 3 lines under it, « Ajouter à Readeck » button under the URL when `hubConfigured()`.
- [x] Button tap → `saveLink`, `LinkSavedResult` on success, finish; tap elsewhere, Confirm or Back → finish with no
  result.
- [x] Revert `QrDisplayActivity.{h,cpp}` to their state before PR #63 (`git show 369d112d:<path>`); drop
  `STR_LINK_SHOW_QR` if unused, regenerate i18n.
- [x] Update `dev/scenarios/readerhub-link-save.txt` and `dev/e2e_linkmenu.py` (QR shows at once; tap on QR and
  Back return to the page with no notice; button saves), `mise run e2e-linkmenu` PASS, screenshots checked.
- [x] x4pro build, `ctest`, clang-format, cppcheck.

## Later

- Nothing seen yet.
