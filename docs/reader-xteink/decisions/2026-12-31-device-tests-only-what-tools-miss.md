# Try on the device only what the tools cannot see

Date: 2026-12-31 · Status: accepted

## Context

Every PR that touched the firmware or the device tooling waited for Gabriel's test on the X4 Pro, including for what
the reader-hub scenarios already check. Since https://github.com/Crocmagnon/reader-xteink/issues/128 CI runs them on
every PR that changes more than documentation. reader-kobo made the same move on 2026-12-28.

The simulator is the firmware built for the host: screens, input, reader, sync and sleep sequence run, but neither the
e-ink panel, the drivers, the real Wi-Fi and TLS, deep sleep, the heap, nor timing. eink-qemu (`mise run smoke-emu`,
`emu-readerhub`, `emu-compare`) runs the real binary and gives heap and boot time, but CI does not run it, and it
knows nothing of the ink.

## Decision

A device test is asked for only when the PR changes what runs on the device, or the device tooling, and touches what
the tools cannot see, the look or felt speed, or nothing fails without the change. The rule is in
`docs/reader-xteink/AGENTS.md`, "Merging". A case not covered that the simulator or the emulator can play becomes a
scenario. It takes effect once the scenarios' `e2e` job is a required check of `main`.

| Checked by the tools | Left for the device |
|---|---|
| Screens' text and navigation, position question, sync at sleep and wake, offline and refused cases, downloads | Look on the ink: refreshes, ghosting, grays, images |
| Host tests of `lib/` | Real Wi-Fi (join, signal), HTTPS to production |
| Heap and boot time in eink-qemu, run by the session | Real sleep and wake, power button, battery, USB |
| OTA end to end in eink-qemu (`mise run emu-ota`) | Drivers and SDK: display, touch, buttons, SD, clock; flashing |
| | Memory when the changed path's allocations change; felt speed |

## Rejected options

- Keep the test for every firmware PR: redoes by hand what CI proves on every run.
- Drop device tests: a defect of the panel, a driver or the radio would reach Gabriel's device unseen.
- Apply it before the scenarios are a required check: nothing but the session's attention would stop a merge before
  their job ends.

## Consequences

- A defect seen only on the device, in a PR that does not seem to touch what is left for it, is found in use.
- The list shrinks as the emulator covers more of it, or if CI runs the emulator.
