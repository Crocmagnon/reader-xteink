# Web link: QR code first, « Ajouter à Readeck » on the QR screen

Date: 2026-12-19 · Follows: `2026-12-19-external-link-menu-design.md` (issue #59, PR #63) · Status: accepted
(Gabriel, 2026-12-19)

## Intent

Tapping a web link in a book should show the QR code at once, with an « Ajouter à Readeck » button on the same
screen, instead of the « Lien » menu first. The QR code is the common use; the menu was an extra step.

## Today

A tap on a web link opens `LinkMenuActivity` (`src/readerhub/LinkMenuActivity.cpp`): header « Lien », the URL on up
to 3 lines, rows « Afficher le QR code » and, when reader-hub is configured, « Ajouter à Readeck ». The QR row opens
upstream's `QrDisplayActivity`, which PR #63 extended with an optional caption and title (also used by the reader
menu's « Display QR »).

## Design

- One fork screen replaces the menu: header « Lien », the QR code, the URL under it (up to 3 lines), and an
  « Ajouter à Readeck » button under the URL, only when reader-hub is configured.
- The QR keeps its size (the full width minus margins, as `QrDisplayActivity` draws it): it moves up instead of
  shrinking, and the URL and button take the space below it.
- Tapping the button queues the link (`readerhub::saveLink`, unchanged) and closes the screen; the page shows
  « Lien gardé, envoi à la prochaine synchronisation » as today. A failed save closes it with no notice (as today).
- Tapping anywhere else, or Back (button, header arrow), closes it, back to the page, nothing saved.
- `QrDisplayActivity` goes back to upstream's version (caption and title parameters removed): smaller upstream diff.
- The menu-only string « Afficher le QR code » (`STR_LINK_SHOW_QR`) is removed if nothing else uses it.

## Approaches

- **Chosen: a fork activity** (`src/readerhub/`) drawing the QR with `QrUtils::drawQrCode`, header, caption and
  button. Lets `QrDisplayActivity` return to upstream.
- Rejected: an optional action button on `QrDisplayActivity`. Grows the upstream diff for a fork-only need.

## Left to the builder

- The button's look: an existing shared UI component (button or one-row list) if one fits, else a framed label.
- The activity's name (rename `LinkMenuActivity` or a new file); the e2e and scenario follow.

## Verification on the X4 Pro

Tap a web link: the QR shows at once, full size, URL under it, « Ajouter à Readeck » under the URL. The QR scans
to the right URL. A tap on the QR or Back returns to the page with no notice. The button returns to the page with
« Lien gardé… »; the next sync saves it to Readeck. The reader menu's « Display QR » still works.
