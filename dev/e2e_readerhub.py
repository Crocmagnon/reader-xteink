#!/usr/bin/env python3
"""reader-hub end to end against reader-hub's local stack (READER_HUB_REPO, default
~/Projects/github.com/Crocmagnon/reader-hub; its dev/stack). Use through mise:
  mise run e2e-readerhub   simulator: read, sync, mark read, sync, browse, offline, open a book during a sync,
                           automatic syncs and the Wi-Fi position; checks the server and the card's sync.log
  mise run emu-readerhub   eink-qemu: the journey on the real binary through its Wi-Fi NAT (heap)
Starts the stack if it is not running and stops it at the end only then. Each run leaves the server
as it found it (Three Stories unread, Readeck bookmarks unarchived, no group), so it can run again.
"""
import contextlib, json, os, re, shutil, socket, struct, subprocess, sys, time, uuid, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STACK = Path(os.environ.get("READER_HUB_REPO", Path.home() / "Projects/github.com/Crocmagnon/reader-hub")) / "dev/stack"
sys.path.insert(0, str(STACK))
sys.stdout.reconfigure(line_buffering=True)  # in order with the children's output
import stack  # noqa: E402  reader-hub's helpers: its device API and the sources' APIs

BOOK = "Three Stories"


def stack_up() -> bool:
    """Reuses a running stack; else starts one. True when this run started it."""
    env = STACK / "run/env"
    if env.exists():
        url = stack.read_env(str(env)).get("READER_HUB_URL", "")
        if not (url and stack.answers(url + "/")):
            sys.exit(f"{STACK}/run exists but reader-hub does not answer: run {STACK}/down.sh first")
        print(f"reusing the running stack ({url})")
        return False
    print("starting reader-hub's local stack")
    subprocess.run([str(STACK / "up.sh")], check=True, stdout=subprocess.DEVNULL)
    return True


def wait_for(check, what, timeout=30):
    """The reader-hub poller and the sources' pushes run every 2 s: retry `check` until it is truthy."""
    end = time.time() + timeout
    while not (value := check()):
        if time.time() > end:
            raise AssertionError(f"timed out waiting for {what}")
        time.sleep(1)
    return value


def manifest_doc(title):
    """The empty sync's (held {} and no updates) document with that title, or None."""
    m = stack.hub_sync()
    assert m["complete"] and m["count"] == len(m["documents"]), "manifest incomplete"
    return next((d for d in m["documents"] if d["title"] == title), None)


def sim(scenario, env, **extra):
    """One simulator scenario through mise's toolchain shell; returns its log."""
    name = Path(scenario).stem
    print(f"--- {name}")
    subprocess.run(["mise", "run", "shell", "--", "python3", "dev/sim.py", "run", scenario], cwd=ROOT, check=True,
                   env={**os.environ, **env, **extra})
    return (ROOT / f"dev/out/sim/{name}/log.txt").read_text()


@contextlib.contextmanager
def slow_proxy(url, *mode):
    """dev/slow_proxy.py in front of the stack; yields its URL."""
    proxy = subprocess.Popen([sys.executable, "dev/slow_proxy.py", url, *mode], cwd=ROOT, stdout=subprocess.PIPE,
                             text=True)
    try:
        yield proxy.stdout.readline().strip()
    finally:
        proxy.terminate()
        proxy.wait()


def log_ms(log, pattern, after=0):
    """The firmware timestamp ([ms]) of the first log line matching pattern at or after `after` ms."""
    for m in re.finditer(r"^\[(\d+)\] .*$", log, re.M):
        if int(m.group(1)) >= after and re.search(pattern, m.group(0)):
            return int(m.group(1))
    raise AssertionError(f"no log line matches {pattern!r} after {after} ms")


def open_during_sync(env):
    """A document opened while the sync downloads opens at once; the sync stops."""
    with slow_proxy(env["READER_HUB_URL"]) as url:
        log = sim("dev/scenarios/readerhub-open-during-sync.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
    # The tap comes 300 ms after its WAIT matched a screen line, which has no timestamp: the last firmware line
    # before it is a lower bound of its time, so the delays below are upper bounds.
    matched = re.search(r"^\[SIM\] WAIT matched: \[SIM\] SCREEN: .*Non lu.*Téléchargement", log, re.M).start()
    tap = int(re.findall(r"^\[(\d+)\] ", log[:matched], re.M)[-1]) + 300
    entered = log_ms(log, r"Entering activity: EpubReader", tap)
    rendered = log_ms(log, r"\[ERS\] Page render", entered)
    print(f"tap at {tap} ms: reader entered after {entered - tap} ms, first page after {rendered - tap} ms")
    assert rendered - tap <= 1000, f"first page {rendered - tap} ms after the tap"


def sync_log(name):
    return (ROOT / f"dev/out/sim/{name}/sd/.reader-hub/sync.log").read_text()


def check_log(text, pattern, count, what):
    found = len(re.findall(pattern, text, re.M))
    assert found == count, f"{what}: {found} lines match {pattern!r}, expected {count}\n{text}"
    print(f"sync.log: {what}")


def seeded(name, settings):
    """A copy of dev/sd/ with /.reader-hub/settings.json, for SIM_SD_SEED."""
    seed = ROOT / f"dev/out/seed-{name}"
    shutil.rmtree(seed, ignore_errors=True)
    shutil.copytree(ROOT / "dev/sd", seed)
    (seed / ".reader-hub").mkdir(exist_ok=True)
    (seed / ".reader-hub/settings.json").write_text(json.dumps(settings))
    return str(seed)


def home_key_seed():
    """Part 1's SD with the Home key's tap set to reader-hub (HomeButtonAction::ReaderHub), French UI."""
    seed = ROOT / "dev/out/seed-home-key"
    shutil.rmtree(seed, ignore_errors=True)
    shutil.copytree(ROOT / "dev/out/sim/readerhub-e2e/sd", seed)
    (seed / ".crosspoint/settings.json").write_text(json.dumps({"language": "FR", "homeButtonTapAction": 13}))
    return str(seed)


def wake_on_screen(env, closed, seed):
    """Sleep on the reader-hub screen, wake there without a sync; sleep from Home, nothing left for the next wake."""
    sim("dev/scenarios/readerhub-wake-sleep.txt", env, READER_HUB_URL=closed, SIM_LANGUAGE="FR", **seed)
    slept = ROOT / "dev/out/seed-wake"
    shutil.rmtree(slept, ignore_errors=True)
    shutil.copytree(ROOT / "dev/out/sim/readerhub-wake-sleep/sd", slept)
    log = sim("dev/scenarios/readerhub-wake.txt", env, READER_HUB_URL=closed, SIM_LANGUAGE="FR", SIM_SD_SEED=str(slept))
    assert "automatic sync:" not in log, "a sync started at the wake"
    assert not (ROOT / "dev/out/sim/readerhub-wake/sd/.reader-hub/wake-screen").exists(), "wake file left after Home"
    log = sim("dev/scenarios/readerhub-wake-back.txt", env, READER_HUB_URL=closed, SIM_SD_SEED=str(slept))
    assert "woke on the reader-hub screen" not in log, "Back held, yet woke on the reader-hub screen"
    assert not (ROOT / "dev/out/sim/readerhub-wake-back/sd/.reader-hub/wake-screen").exists(), "wake file left, Back held"
    print("wake: the reader-hub screen, no sync; none after sleeping from Home or waking with Back held")


def automatic(env):
    """reader-kobo's triggers, the pause and the Wi-Fi position."""
    try:
        with slow_proxy(env["READER_HUB_URL"], "sync") as url:
            sim("dev/scenarios/readerhub-triggers.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
    finally:
        reset()  # the marked document
    log = sync_log("readerhub-triggers")
    # The tap during the back trigger's pass (marked meanwhile) and the one held while the book opened; the pass
    # asked meanwhile never started.
    check_log(log, r"sync manual$", 2, "Sync during a pass stays manual; no pass starts with a book in front")

    sim("dev/scenarios/readerhub-pause.txt", env, SIM_LANGUAGE="FR", CROSSPOINT_SIM_WIFI_CONNECT="fail")
    log = sync_log("readerhub-pause")
    check_log(log, r"sync auto: offline", 1, "one automatic join attempt")
    check_log(log, r"sync auto: not-allowed", 1, "entering again while paused joins nothing")
    check_log(log, r"sync manual: offline after \d+ s, Wi-Fi asked", 1, "Sync joins again")

    sim("dev/scenarios/readerhub-wifi-off.txt", env, SIM_LANGUAGE="FR",
        SIM_SD_SEED=seeded("wifi-off", {"wifi": "off", "wifi-idle-off": 0.05}))
    log = sync_log("readerhub-wifi-off")
    check_log(log, r"sync auto: not-allowed", 1, '"off": entering joins nothing')
    check_log(log, r"sync sleep", 0, '"off": no sleep sync')

    log = sim("dev/scenarios/readerhub-wifi-popup.txt", env, SIM_LANGUAGE="FR")
    settings = json.loads((ROOT / "dev/out/sim/readerhub-wifi-popup/sd/.reader-hub/settings.json").read_text())
    assert settings["wifi"] == "off", settings
    print('settings.json: "off"')
    check_log(log, r"^\[\d+\] .*wifi position off$", 2, "the same position chosen again writes nothing")
    log = sync_log("readerhub-wifi-popup")
    check_log(log, r"wifi off: setting$", 2, "Éteint switches the radio off")
    check_log(log, r"sync auto: ok", 2, "entering, then Autorisé, sync")

    log = sim("dev/scenarios/readerhub-always-off.txt", env, SIM_LANGUAGE="FR", CROSSPOINT_SIM_WIFI_CONNECT="fail",
              SIM_SD_SEED=seeded("always-off", {"wifi": "always"}))
    gap = log_ms(log, r"join \(boot\) stopped") - log_ms(log, r"wifi position off$")
    assert gap <= 1000, f"join stopped {gap} ms after Éteint"
    print(f"join stopped {gap} ms after Éteint")

    log = sim("dev/scenarios/readerhub-idle-off.txt", env,
              SIM_SD_SEED=seeded("idle-off", {"wifi": "on-demand", "wifi-idle-off": 0.05}))
    gap = log_ms(log, r"wifi off: idle") - log_ms(log, r"sync outcome: ok")
    # The manager checks the radio every 3 s.
    assert 2500 <= gap <= 7000, f"radio off {gap} ms after the sync"
    print(f"radio off {gap} ms after the sync (idle 3 s)")


def bookorbit_book(title):
    return next(b for b in stack.bookorbit_from_env().books() if b["title"] == title)


def reset():
    """Puts back what the scenarios change: the book unread, Readeck's bookmarks unarchived, no group."""
    stack.main(["hub", "ungroup", "articles"])
    b = bookorbit_book(BOOK)
    if (b["readStatus"] or {}).get("status") != "unread":
        stack.bookorbit_from_env().set_status(b["id"], "unread")
    env = stack.read_env()
    _, _, bookmarks = stack.request("GET", env["READECK_URL"] + "/api/bookmarks?is_archived=true&limit=100", env["READECK_TOKEN"])
    readeck = stack.readeck_from_env()
    for bm in bookmarks:
        readeck.patch(bm["id"], is_archived=False)
    wait_for(lambda: (d := manifest_doc(BOOK)) and d["state"]["status"] == "unread", f"{BOOK} unread on the server")
    wait_for(lambda: stack.hub_sync()["count"] == 7, "the stack's 7 documents back on the server")


def last_sync_time(sd):
    """lastSyncTime of the card's state file (layout: dev/readerhub_age.py)."""
    return struct.unpack_from("<q", (sd / ".reader-hub/state.bin").read_bytes(), 8)[0]


def closed_position(log):
    spine, fraction = re.search(r"closed: spine (\d+) fraction ([0-9.]+), \d+ queued", log).groups()
    return int(spine), float(fraction)


def server_position():
    pos = manifest_doc(BOOK)["state"]["position"]
    return pos.get("spine", 0), pos.get("fraction", 0)


def same_position(a, b):
    """The device logs its fraction with 4 decimals."""
    return a[0] == b[0] and abs(a[1] - b[1]) < 1e-4


def sleep_cut(env, seed):
    """A sleep sync cut after the server took the position: the page back read next still replaces it there."""
    before = server_position()
    with slow_proxy(env["READER_HUB_URL"], "sync", "30") as url:
        log = sim("dev/scenarios/readerhub-sleep-cut.txt", env, READER_HUB_URL=url,
                  CROSSPOINT_SIM_WAIT_TIMEOUT_MS="40000", **seed)
    cut = closed_position(log)
    text = sync_log("readerhub-sleep-cut")
    check_log(text, r"sync sleep: stopped", 1, "the reply held 30 s, the sleep sync stops")
    check_log(text, r"automatic syncs paused", 0, "a stopped sync sets no pause")
    assert same_position(server_position(), cut), (server_position(), cut)

    slept = ROOT / "dev/out/seed-sleep-cut"
    shutil.rmtree(slept, ignore_errors=True)
    shutil.copytree(ROOT / "dev/out/sim/readerhub-sleep-cut/sd", slept)
    log = sim("dev/scenarios/readerhub-sleep-resume.txt", env, SIM_SD_SEED=str(slept))
    back = closed_position(log)
    print(f"server before {before}, cut sync {cut}, page back {back}, server after {server_position()}")
    assert not any(same_position(a, b) for a, b in ((before, cut), (cut, back), (before, back))), \
        "the three positions must differ"
    assert same_position(server_position(), back), f"server at {server_position()}, the page back closed at {back}"
    assert "sync request: HTTP 200, 2 updates sent" in log, "the cut sync's position did not stay queued"


def sleep_short(env, seed):
    """A queued position makes a short sleep sync: it sends it and downloads nothing. Not during the pause."""
    planted = ROOT / "dev/out/seed-sleep-short"
    shutil.rmtree(planted, ignore_errors=True)
    shutil.copytree(seed["SIM_SD_SEED"], planted)
    book = manifest_doc(BOOK)["id"]
    removed = next(p for p in sorted(planted.glob(".reader-hub/*.epub")) if not p.name.startswith(book + "-"))
    removed.unlink()

    log = sim("dev/scenarios/readerhub-sleep.txt", env, SIM_SD_SEED=str(planted))
    assert re.search(r"closed: spine \d+ fraction [0-9.]+, 1 queued", log), "one update must be queued"
    closed = closed_position(log)
    assert same_position(server_position(), closed), (server_position(), closed)
    print(f"server: {BOOK} at spine {closed[0]} fraction {closed[1]}, sent at sleep")
    text = sync_log("readerhub-sleep")
    check_log(text, r"sync sleep \(queue, no downloads\)$", 1, "the sleep sync is short")
    check_log(text, r"sync sleep: ok", 1, "it succeeds")
    sd = ROOT / "dev/out/sim/readerhub-sleep/sd"
    assert not (sd / ".reader-hub" / removed.name).exists(), "the short sync downloaded a file"
    assert last_sync_time(sd) == last_sync_time(planted), "the short sync, a file missing, counted as the last sync"

    sleep_cut(env, seed)

    sim("dev/scenarios/readerhub-sleep-paused.txt", env, SIM_LANGUAGE="FR", CROSSPOINT_SIM_WIFI_CONNECT="fail", **seed)
    check_log(sync_log("readerhub-sleep-paused"), r"sync sleep", 0, "paused: a queued position starts no sleep sync")


def mark_new(env, seed):
    """The book in progress marked unread from the list stays unread once reopened and closed; a footnote's way back,
    left by closing the book on a note, is forgotten too (Back then leaves the reader)."""
    planted = ROOT / "dev/out/seed-mark-new"
    shutil.rmtree(planted, ignore_errors=True)
    shutil.copytree(seed["SIM_SD_SEED"], planted)
    (progress,) = planted.glob(".crosspoint/epub_*/progress.bin")
    # EpubReaderActivity::saveLinkStack: depth 1, back to spine 0 page 0.
    (progress.parent / "links.bin").write_bytes(bytes([1, 0, 0, 0, 0]))
    log = sim("dev/scenarios/readerhub-mark-new.txt", env, SIM_SD_SEED=str(planted))
    reopened = log[log.index("Entering activity: EpubReader"):]
    assert "closed: spine" not in reopened, "closing the reopened book queued a position"
    d = wait_for(lambda: (d := manifest_doc(BOOK)) and d["state"]["status"] == "unread" and d, f"{BOOK} unread")
    pos = d["state"]["position"]
    assert pos.get("spine", 0) == 0 and pos.get("fraction", 0) == 0, pos
    print(f"server: {BOOK} unread, at the start, after reopening it")


def book_percent(spine, fraction):
    """The percentage CrossPoint shows for that position in the stack's book (Epub::calculateProgress)."""
    with zipfile.ZipFile(STACK / "run/books/three-stories/three-stories.epub") as z:
        opf = z.read("OEBPS/content.opf").decode()
        hrefs = dict(re.findall(r'<item id="([^"]+)" href="([^"]+)"', opf))
        sizes = [z.getinfo("OEBPS/" + hrefs[i]).file_size for i in re.findall(r'<itemref idref="([^"]+)"', opf)]
    return round((sum(sizes[:spine]) + fraction * sizes[spine]) * 100 / sum(sizes))


def list_progress(env, seed):
    """Another device moves the book; once synced, the list shows that position's percentage."""
    d = manifest_doc(BOOK)
    s = d["state"]
    spine, fraction = 2, 0.5
    update = {"id": str(uuid.uuid4()), "document_id": d["id"], "cycle": s["cycle"], "kind": "set_position",
              "position": {"format": 1, "file": d["file"], "spine": spine, "fraction": fraction, "approximate": True},
              "new_cycle_token": "", "base_rev": s["position_rev"], "prev_write_id": s["position_write_id"]}
    stack.request("POST", env["READER_HUB_URL"] + "/api/v1/sync", env["READER_HUB_TOKEN"],
                  {"updates": [update], "held": {}})
    wait_for(lambda: manifest_doc(BOOK)["state"]["position"].get("spine") == spine, "the other device's position")
    log = sim("dev/scenarios/readerhub-list-progress.txt", env, **seed)
    shown = int(re.findall(r"Three Stories \| Reading (\d+)%", log)[-1])
    expected = book_percent(spine, fraction)
    assert shown == expected, f"list shows {shown}%, the other device's position is {expected}%"
    print(f"list: {BOOK} at {shown}%, the other device's position")


def e2e(env):
    reset()  # a previous run stopped half-way
    log = sim("dev/scenarios/readerhub-e2e.txt", env)
    spine, fraction = re.search(r"closed: spine (\d+) fraction ([0-9.]+), 1 queued", log).groups()
    d = wait_for(lambda: manifest_doc(BOOK), f"{BOOK} on the server")
    pos = d["state"]["position"]
    print(f"server: {BOOK} {d['state']['status']}, spine {pos['spine']} fraction {pos['fraction']:.4f}, "
          f"file {pos['file'][:12]} (device: spine {spine} fraction {fraction})")
    assert d["state"]["status"] == "reading", d["state"]
    assert pos["spine"] == int(spine) and abs(pos["fraction"] - float(fraction)) < 1e-4, pos
    assert pos["file"] == d["file"], "position written for another version"

    seed = {"SIM_SD_SEED": str(ROOT / "dev/out/sim/readerhub-e2e/sd")}
    sleep_short(env, seed)  # before the server's book is moved and its cycle changed
    list_progress(env, seed)
    mark_new(env, seed)
    # From the card that knows the new cycle: part 1's would send mark_read in a stale cycle.
    sim("dev/scenarios/readerhub-e2e-read.txt", env, SIM_SD_SEED=str(ROOT / "dev/out/sim/readerhub-mark-new/sd"))
    wait_for(lambda: manifest_doc(BOOK) is None, f"{BOOK} read on the server")
    wait_for(lambda: (bookorbit_book(BOOK)["readStatus"] or {}).get("status") == "read", "BookOrbit's book read")
    print(f"server: {BOOK} read (left the not-read libraries; BookOrbit says read)")

    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        closed = f"http://127.0.0.1:{s.getsockname()[1]}"  # bound, never listening: refused
        sim("dev/scenarios/readerhub-offline.txt", env, READER_HUB_URL=closed, SIM_LANGUAGE="FR", **seed)
        sim("dev/scenarios/readerhub-home.txt", env, READER_HUB_URL=closed, SIM_SD_SEED=home_key_seed())
        wake_on_screen(env, closed, seed)

    sim("dev/scenarios/readerhub-nowifi.txt", env, SIM_LANGUAGE="FR", CROSSPOINT_SIM_WIFI_CONNECT="fail")
    log = sync_log("readerhub-nowifi")
    assert re.search(r"sync manual: offline after \d+ s", log), log
    print("sync.log: manual sync offline")

    stack.main(["hub", "group", "articles", "Articles", "readeck", "flux"])
    with slow_proxy(env["READER_HUB_URL"], "sync") as url:
        sim("dev/scenarios/readerhub-browse.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
    reset()

    open_during_sync(env)
    automatic(env)
    print("server reset: the book unread, bookmarks unarchived, no group")


def emu_run(steps, env, seed):
    # eink-qemu's NAT (slirp) reaches the host's 127.0.0.1 at 10.0.2.2.
    # EMU_READER_HUB_URL: the emulator only, e.g. dev/tlstest.go's proxy (the simulator stays on plain http).
    url = os.environ.get("EMU_READER_HUB_URL") or env["READER_HUB_URL"].replace("127.0.0.1", "10.0.2.2")
    print(f"--- {Path(steps).stem}")
    subprocess.run([sys.executable, "dev/emu.py", "smoke", steps], cwd=ROOT, check=True,
                   env={**os.environ, **env, "READER_HUB_URL": url, "EMU_SD_SEED": str(seed)})


def emu(env):
    """The simulator's part 1 makes the card (books held, state); the emulator reads, marks read and syncs."""
    reset()
    sim("dev/scenarios/readerhub-e2e.txt", env)
    seed = ROOT / "dev/out/emu/readerhub-seed"
    shutil.rmtree(seed, ignore_errors=True)
    shutil.copytree(ROOT / "dev/sd", seed)
    shutil.copytree(ROOT / "dev/out/sim/readerhub-e2e/sd/.reader-hub", seed / ".reader-hub")
    (seed / ".reader-hub/config.json").unlink()  # emu.py writes the guest's
    shutil.copy(STACK / "run/books/three-stories/three-stories.epub", seed)  # the same book outside reader-hub
    emu_run("dev/emu-steps/readerhub.txt", env, seed)
    wait_for(lambda: manifest_doc(BOOK) is None, f"{BOOK} read on the server")
    wait_for(lambda: (bookorbit_book(BOOK)["readStatus"] or {}).get("status") == "read", "BookOrbit's book read")
    print(f"server: {BOOK} read")
    subprocess.run([sys.executable, "dev/readerhub_age.py", str(seed), "7200"], cwd=ROOT, check=True)
    emu_run("dev/emu-steps/readerhub-sleep.txt", env, seed)
    reset()


def main(mode):
    started = stack_up()
    try:
        env = stack.read_env()
        {"sim": e2e, "emu": emu}[mode](env)
        print(f"PASS e2e-readerhub {mode}")
    finally:
        if started:
            subprocess.run([str(STACK / "down.sh")], check=False, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    if sys.argv[1:] not in (["sim"], ["emu"]):
        sys.exit(__doc__)
    main(sys.argv[1])
