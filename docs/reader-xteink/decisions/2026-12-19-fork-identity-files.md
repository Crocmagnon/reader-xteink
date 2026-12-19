# Own the fork's identity files, keep upstream's workflows

Date: 2026-12-19 · Status: accepted

## Context

The repository still looked like CrossPoint (issue #61): upstream's README with a funding badge and a purchase
pitch, a funding file, issue templates for upstream's users, and upstream's repository description. The fork rule
"Keep the diff with upstream small" is there to keep merges from upstream cheap, so the files to change were
measured on `upstream/develop` (commits in the last 6 months, in the last 3 in parentheses):

- `README.md`: 22 (11)
- `.github/FUNDING.yml`: 0 (last change May 2026)
- `.github/ISSUE_TEMPLATE/`: 4 (0)
- `.github/PULL_REQUEST_TEMPLATE.md`: 1 (0)
- `.github/workflows/release.yml` and `release_candidate.yml`: about 14 each
- `.github/workflows/ci.yml`: 18 (11), 5 of them adding a board since September
- `USER_GUIDE.md`: 60

## Decision

Relax the rule for these files:

- `README.md` is ours, rewritten: what the fork is and adds, the target device, a quick start, links to upstream
  for reader features.
- `.github/FUNDING.yml`, `.github/ISSUE_TEMPLATE/` and `.github/PULL_REQUEST_TEMPLATE.md` are deleted. Blank
  issues then work by default; issues and PR descriptions here are written by Gabriel or agents.
- The GitHub repository description and homepage are the fork's.
- The build matrix of `.github/workflows/ci.yml` is reduced to `x4pro`: Gabriel flashes only the X4 Pro, and the
  other nine builds cost about 10 minutes of CI per PR. clang-format, cppcheck and unit tests are unchanged.

Conflicts on these files are resolved as described in `docs/reader-xteink/AGENTS.md`, "Merging upstream".

## Rejected options

- **Remove upstream's disabled workflows and scripts.** They change often (`release.yml` and
  `release_candidate.yml` about 14 commits each in 6 months), so each would be a modify/delete conflict. Disabled,
  they cost nothing.
- **Keep upstream's README text under our intro.** The README changes about weekly upstream, so each merge would
  mean hand-merging their edits, instead of a trivial "keep ours".
- **Rewrite `USER_GUIDE.md` and `docs/`.** They describe upstream's firmware, which is still valid here, and they
  change the most (`USER_GUIDE.md`: 60 commits in 6 months).
- **Disable `ci.yml` and write our own workflow.** No conflicts, but we would silently miss upstream's changes to
  clang-format, cppcheck and the unit tests.
- **Change only the GitHub settings.** The README and the templates would still present the repository as
  CrossPoint.

## Consequences

- `README.md` conflicts on most upstream merges; we keep ours.
- The deleted files give modify/delete conflicts when upstream changes them (rare: 0 to 4 commits in 6 months); we keep the
  deletion. Upstream may also add a file at a deleted path with no conflict (it did for the issue templates and
  `FUNDING.yml`), so the merge procedure checks for them with `git ls-files`.
- Each new upstream board conflicts on the build matrix: keep our `x4pro` entry. Other upstream changes to
  `ci.yml`: take theirs, except the parts listed in `2026-12-19-ci-build-cache.md`.
- Upstream's README changes, such as new reader features, are not reflected. Our README links to upstream instead.
