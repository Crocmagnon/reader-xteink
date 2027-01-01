#!/usr/bin/env python3
"""The simulator scenarios that need no reader-hub: `mise run smoke-sim`, `sim-plugins`, `sim-footnotes`,
`sim-dictionaries`, and all of them as the `no-server` group of dev/e2e_readerhub.py (CI).

  python3 dev/e2e_noserver.py [smoke|plugins|footnotes|dictionaries ...]    all by default; the simulator is built
"""
import os, re, shutil, subprocess, sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = Path(os.environ.get("E2E_OUT") or ROOT / "dev/out")
HOST = os.environ.get("E2E_HOST") == "1"
SHELL = [] if HOST else ["mise", "run", "shell", "--"]


def sim(scenario, env=(), **extra):
    """One simulator scenario through mise's toolchain shell; returns its log."""
    name = Path(scenario).stem
    print(f"--- {name}")
    subprocess.run([*SHELL, "python3", "dev/sim.py", "run", scenario], cwd=ROOT, check=True,
                   env={**os.environ, **dict(env), "SIM_OUT": str(OUT / "sim"), **extra})
    return (OUT / f"sim/{name}/log.txt").read_text(errors="replace")


def generate(script):
    """A seed SD generator, in the shell too: the footnotes' one needs Pillow."""
    subprocess.run([*SHELL, "python3", script], cwd=ROOT, check=True)


def smoke():
    sim("dev/scenarios/smoke.txt")
    sim("dev/scenarios/menus.txt")
    sim("dev/scenarios/usb-drive.txt")
    sim("dev/scenarios/highlight-delete.txt")


def plugins():
    """A plugin left on the card does not run."""
    seed = OUT / "seed-plugin"
    shutil.rmtree(seed, ignore_errors=True)
    shutil.copytree(ROOT / "dev/sd", seed)
    shutil.copytree(ROOT / "dev/plugin-sd", seed, dirs_exist_ok=True)
    log = sim("dev/scenarios/plugin-on-card.txt", SIM_SD_SEED=str(seed))
    ran = [line for line in log.splitlines() if re.search(r"PEVT|PHTP|Joining|wifi on", line)]
    assert not ran, f"the plugin ran: {ran}"
    events = ".plugins/probe/events.jsonl"
    left = (OUT / "sim/plugin-on-card/sd" / events).read_bytes()
    assert left == (ROOT / "dev/plugin-sd" / events).read_bytes(), "the plugin's event queue changed"


def footnotes():
    generate("dev/make_footnotes_epub.py")
    sim("dev/scenarios/footnotes.txt", SIM_SD_SEED=str(ROOT / "dev/out/seed-footnotes"))


def dictionaries():
    generate("dev/make_dictionaries_sd.py")
    sim("dev/scenarios/dictionaries.txt", SIM_SD_SEED=str(ROOT / "dev/out/seed-dictionaries"))
    sim("dev/scenarios/dictionaries-toolbar.txt", SIM_SD_SEED=str(ROOT / "dev/out/seed-dictionaries-toolbar"))


def main(names):
    sys.stdout.reconfigure(line_buffering=True)  # in order with the children's output
    parts = {"smoke": smoke, "plugins": plugins, "footnotes": footnotes, "dictionaries": dictionaries}
    if not set(names) <= set(parts):
        sys.exit(__doc__)
    for name in names or parts:
        parts[name]()


if __name__ == "__main__":
    main(sys.argv[1:])
