# Faster CI checks: cppcheck result cache, ccache, clang-format from PyPI

Date: 2026-12-30 · Status: accepted

## Context

The jobs of `CI (build)` run in parallel, so the longest one sets how long a PR waits. On `main`, cppcheck took
5 to 7 minutes, the unit tests 4 to 5 (almost all of it compiling), and installing clang-format from
apt.llvm.org up to 132 s.

`pio check` runs one cppcheck process per source file of `src/` (pioarduino platformio-core 6.1.19,
`platformio/check/tools/cppcheck.py`). The headers a file includes, in `lib/` too, are only checked through it.

## Decision

- **cppcheck**: CI writes a `platformio.local.ini` that adds `--cppcheck-build-dir` to the check flags, and keeps
  that directory in the Actions cache. cppcheck (2.20.1) still preprocesses every file and reuses a file's result
  only when its hash matches: its version, the settings, defines and suppressions, and the tokens of the file and
  of every header it includes. A changed header therefore reanalyses the files that include it.
- That hash ignores a suppression comment in a header, so the header lines containing `cppcheck-suppress` are
  part of the cache key, with `platformio.ini`.
- A pull request starts from the latest results; a push to `main` restores nothing and analyses everything.
- **Unit tests**: ccache, its directory in the Actions cache.
- **clang-format**: `clang-format==21.1.8` from PyPI, the same version as the apt package; no difference on the
  whole tree.

Measured on PR #107. cppcheck analysis: 204 s without cached results (145 to 256 s on `main`), 13 s when the
change touches no code, 22 s with a change to a header that three files include. The step also spends about 80 s
in PlatformIO before the analysis, unchanged. Unit test build: 159 s with an empty ccache, 4 s warm, 1651 tests
run in both. clang-format install: 3 to 5 s. A deliberate defect in a header, no `.cpp` changed, failed the
cppcheck job with cached results restored.

## Rejected options

- **cppcheck on the changed files only.** A change to a header can create a defect in a file the PR does not
  touch, and finding the files that include it would redo, less reliably, what the preprocessor does.
- **Parallel cppcheck.** `pio check` starts one process per file in sequence and has no option for it; splitting
  the sources over several jobs would pay the PlatformIO setup (about 80 s and a 2.7 GB cache) in each.
- **`--cppcheck-build-dir` in `platformio.ini`.** An upstream file, and the directory would have to exist in
  every local checkout.

## Consequences

- A change to a widely included header, to `platformio.ini` or to a suppression comment in a header still costs
  a full analysis.
- The result cache is trusted only on pull requests; `main` checks each merge from scratch. A failed job saves no
  cache, and GitHub keeps a pull request's caches from `main`.
- Renovate does not update the clang-format version.
- The cppcheck and ccache entries are small (under 1 MB and about 15 MB per run).
