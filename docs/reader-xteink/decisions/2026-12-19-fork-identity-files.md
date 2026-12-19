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
- `USER_GUIDE.md`: 60

## Decision

Relax the rule for these files:

- `README.md` is ours, rewritten: what the fork is and adds, the target device, a quick start, links to upstream
  for reader features.
- `.github/FUNDING.yml`, `.github/ISSUE_TEMPLATE/` and `.github/PULL_REQUEST_TEMPLATE.md` are deleted. Blank
  issues then work by default; issues and PR descriptions here are written by Gabriel or agents.
- The GitHub repository description and homepage are the fork's.

Conflicts on these files are resolved as described in `docs/reader-xteink/AGENTS.md`, "Merging upstream".

## Rejected options

- **Remove upstream's disabled workflows and scripts.** They change often (`release.yml` and
  `release_candidate.yml` about 14 commits each in 6 months), so each would be a modify/delete conflict. Disabled,
  they cost nothing.
- **Keep upstream's README text under our intro.** The README changes about weekly upstream, so each merge would
  mean hand-merging their edits, instead of a trivial "keep ours".
- **Rewrite `USER_GUIDE.md` and `docs/`.** They describe upstream's firmware, which is still valid here, and they
  change the most (`USER_GUIDE.md`: 60 commits in 6 months).
- **Change only the GitHub settings.** The README and the templates would still present the repository as
  CrossPoint.

## Consequences

- `README.md` conflicts on most upstream merges; we keep ours.
- The deleted files give modify/delete conflicts when upstream changes them (rare: 0 to 4 commits in 6 months); we keep the
  deletion. Upstream may also add a file at a deleted path with no conflict (it did for the issue templates and
  `FUNDING.yml`), so the merge procedure checks for them with `git ls-files`.
- Upstream's README changes, such as new reader features, are not reflected. Our README links to upstream instead.
