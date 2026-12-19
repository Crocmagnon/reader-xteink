# Fork identity: README, GitHub config (issue #61)

Issue https://github.com/Crocmagnon/reader-xteink/issues/61. Branch `docs/fork-identity` (main clone, from `main`
9d64230e). Docs-only: merge after independent review and green CI, no device test.

- [x] README.md rewritten as a short reader-xteink README (links to upstream for reader features)
- [x] `.github/FUNDING.yml`, `.github/ISSUE_TEMPLATE/` and `.github/PULL_REQUEST_TEMPLATE.md` deleted
- [x] ADR `docs/reader-xteink/decisions/2026-12-19-fork-identity-files.md`
- [x] `docs/reader-xteink/AGENTS.md`: owned files listed, conflict handling in "Merging upstream"
- [x] Independent review (Opus): « fusionnable » on 739ceff3 after two fix rounds (2026-12-19)
- [ ] Green CI, merge
- [ ] After merge: GitHub description and homepage (`gh repo edit`), close #61

**Next step**: green CI on the PR head, then merge (`--match-head-commit`, reviewed 739ceff3, later commits only state.md).

Done 2026-12-19 in 11bbbddc, af6556d6, a136ce1e.

**Decisions** (Gabriel, 2026-12-19): targeted scope. Delete FUNDING, issue and PR templates (PR template: Gabriel, after the first plan), short README of ours,
repo description/homepage; leave upstream's disabled workflows, USER_GUIDE.md and docs in place; document conflict
handling. Measured upstream churn (6 months): README 22 commits, release workflows ~14 each, FUNDING 0, issue
templates 4, PR template 1. Taken without him: issue templates deleted rather than rewritten (blank issues).

**Blocked**: nothing.

## En cours

- Background watch of PR #65's CI (`gh pr checks 65 --watch`). On green: `gh pr ready 65`, merge, `gh repo edit`
  description/homepage, close #61. Relaunch: `gh pr checks 65 --repo Crocmagnon/reader-xteink --watch`.

## Pour l'utilisateur, non lu

- Issue and PR templates deleted (blank issues; agents write PR descriptions).
- `docs/contributing/development-workflow.md:35` (upstream file) still says to fill the PR template: left as is.
