#!/usr/bin/env python3
"""reader-hub end to end against reader-hub's local stack (READER_HUB_REPO, default
~/Projects/github.com/Crocmagnon/reader-hub; its dev/stack). Use through mise:
  mise run e2e-readerhub [group...]  simulator, all groups (GROUPS, at the end) or the named ones, side by side, each
                                     on its own stack; checks the server and the card's sync.log. Output of a group:
                                     dev/out/e2e/<group>/ (run.log, sim/<scenario>/)
  E2E_HOST=1 python3 dev/e2e_readerhub.py sim [group...]
                                     the same with the host's toolchain instead of mise and Nix (CI): pio, gcc, SDL2,
                                     OpenSSL and curl headers
E2E_JOBS=<n> runs at most n groups at once.
  mise run emu-readerhub             eink-qemu: the journey on the real binary through its Wi-Fi NAT (heap). Reuses a
                                     running stack, leaving the server as it found it, else starts and stops one
"""
import contextlib, fcntl, hashlib, json, os, re, shutil, signal, socket, struct, subprocess, sys, time, urllib.error, uuid, zipfile, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = Path(os.environ.get("E2E_OUT") or ROOT / "dev/out")
STACK = Path(os.environ.get("READER_HUB_REPO", Path.home() / "Projects/github.com/Crocmagnon/reader-hub")) / "dev/stack"
sys.path.insert(0, str(STACK))
sys.stdout.reconfigure(line_buffering=True)  # in order with the children's output
import stack  # noqa: E402  reader-hub's helpers: its device API and the sources' APIs

BOOK = "Three Stories"
HOST = os.environ.get("E2E_HOST") == "1"
SHELL = [] if HOST else ["mise", "run", "shell", "--"]


def stack_up() -> bool:
    """Reuses a running stack; else starts one. True when this run started it."""
    if Path(stack.ENV_FILE).exists():
        url = stack.read_env().get("READER_HUB_URL", "")
        if not (url and stack.answers(url + "/")):
            sys.exit(f"{stack.RUN} exists but reader-hub does not answer: run {STACK}/down.sh first")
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
    subprocess.run([*SHELL, "python3", "dev/sim.py", "run", scenario], cwd=ROOT, check=True,
                   env={**os.environ, **env, "SIM_OUT": str(OUT / "sim"), **extra})
    return (OUT / f"sim/{name}/log.txt").read_text()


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
    return (OUT / f"sim/{name}/sd/.reader-hub/sync.log").read_text()


def check_log(text, pattern, count, what):
    found = len(re.findall(pattern, text, re.M))
    assert found == count, f"{what}: {found} lines match {pattern!r}, expected {count}\n{text}"
    print(f"sync.log: {what}")


def seeded(name, settings):
    """A copy of dev/sd/ with /.reader-hub/settings.json, for SIM_SD_SEED."""
    seed = OUT / f"seed-{name}"
    shutil.rmtree(seed, ignore_errors=True)
    shutil.copytree(ROOT / "dev/sd", seed)
    (seed / ".reader-hub").mkdir(exist_ok=True)
    (seed / ".reader-hub/settings.json").write_text(json.dumps(settings))
    return str(seed)


def home_key_seed():
    """Part 1's SD with the Home key's tap set to reader-hub (HomeButtonAction::ReaderHub), French UI."""
    seed = OUT / "seed-home-key"
    shutil.rmtree(seed, ignore_errors=True)
    shutil.copytree(OUT / "sim/readerhub-e2e/sd", seed)
    (seed / ".crosspoint/settings.json").write_text(json.dumps({"language": "FR", "homeButtonTapAction": 13}))
    return str(seed)


def wake_on_screen(env, closed, seed):
    """Sleep on the reader-hub screen, wake there without a sync; sleep from Home, nothing left for the next wake."""
    sim("dev/scenarios/readerhub-wake-sleep.txt", env, READER_HUB_URL=closed, SIM_LANGUAGE="FR", **seed)
    slept = OUT / "seed-wake"
    shutil.rmtree(slept, ignore_errors=True)
    shutil.copytree(OUT / "sim/readerhub-wake-sleep/sd", slept)
    log = sim("dev/scenarios/readerhub-wake.txt", env, READER_HUB_URL=closed, SIM_LANGUAGE="FR", SIM_SD_SEED=str(slept))
    assert "automatic sync:" not in log, "a sync started at the wake"
    assert not (OUT / "sim/readerhub-wake/sd/.reader-hub/wake-screen").exists(), "wake file left after Home"
    log = sim("dev/scenarios/readerhub-wake-back.txt", env, READER_HUB_URL=closed, SIM_SD_SEED=str(slept))
    assert "woke on the reader-hub screen" not in log, "Back held, yet woke on the reader-hub screen"
    assert not (OUT / "sim/readerhub-wake-back/sd/.reader-hub/wake-screen").exists(), "wake file left, Back held"
    print("wake: the reader-hub screen, no sync; none after sleeping from Home or waking with Back held")


def triggers(env):
    """reader-kobo's triggers of an automatic sync."""
    with slow_proxy(env["READER_HUB_URL"], "sync") as url:
        sim("dev/scenarios/readerhub-triggers.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
    log = sync_log("readerhub-triggers")
    # The tap during the back trigger's pass (marked meanwhile) and the one held while the book opened; the pass
    # asked meanwhile never started.
    check_log(log, r"sync manual$", 2, "Sync during a pass stays manual; no pass starts with a book in front")


def wifi(env):
    """The pause and the Wi-Fi position."""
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
    settings = json.loads((OUT / "sim/readerhub-wifi-popup/sd/.reader-hub/settings.json").read_text())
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


def queued_page(log, why="synced while open"):
    """The position of the last page queued for that reason."""
    spine, fraction = re.findall(why + r": spine (\d+) fraction ([0-9.]+), \d+ queued", log)[-1]
    return int(spine), float(fraction)


def position_rev():
    """Goes up with each position write the server takes."""
    return manifest_doc(BOOK)["state"]["position_rev"]


def server_position():
    pos = manifest_doc(BOOK)["state"]["position"]
    return pos.get("spine", 0), pos.get("fraction", 0)


def same_position(a, b):
    """The device logs its fraction with 4 decimals."""
    return a[0] == b[0] and abs(a[1] - b[1]) < 1e-4


def screens(log):
    return re.findall(r"^\[SIM\] SCREEN: (.*)$", log, re.M)


def band_drawn(log, result):
    """The sleep screen with "Synchronisation…" while the sync runs, then drawn again with the result."""
    order = (rf"(?s)SCREEN: [^\n]*Synchronisation….*sync outcome.*SCREEN: [^\n]*{result}"
             r".*sleep screen drawn again in \d+ ms: .*Entering deep sleep")
    assert re.search(order, log), f"no band, or no second drawing with {result!r}"
    assert log.count("sleep screen drawn again") == 1, "drawn more than twice"


def black_at_bottom(png, rows=26):
    """Black pixels in the last rows of a dev/sim.py screenshot (8-bit RGB, no filter): the band's line and text."""
    data = png.read_bytes()
    width, height = struct.unpack_from(">II", data, 16)
    start = data.index(b"IDAT") + 4
    size, = struct.unpack_from(">I", data, start - 8)
    pixels, stride = zlib.decompress(data[start:start + size]), width * 3 + 1
    return sum(pixels[y * stride + 1:(y + 1) * stride:3].count(0) for y in range(height - rows, height))


def no_band(log):
    """From the reader's closing on: no band, one drawing."""
    asleep = log[log.index("Entering activity: Sleep"):]
    shown = next((s for s in screens(asleep) if re.search(r"Synchronis|Hors ligne|Interrompue|En pause", s)), None)
    assert not shown and "sleep screen drawn again" not in asleep, f"a band on the sleep screen: {shown}"


def give_cover(sd):
    """The stack's book has none: its image becomes its cover."""
    path = next(p for p in sd.glob(".reader-hub/*.epub") if b"<dc:title>" + BOOK.encode() in epub_opf(p))
    times = path.stat()
    with zipfile.ZipFile(path) as z:
        files = [(i, z.read(i)) for i in z.infolist()]
    with zipfile.ZipFile(path, "w") as z:
        for info, data in files:
            z.writestr(info, data.replace(b'<item id="img0"', b'<item id="img0" properties="cover-image"'))
    os.utime(path, ns=(times.st_atime_ns, times.st_mtime_ns))
    for cache in sd.glob(".crosspoint/epub_*"):
        shutil.rmtree(cache)


def epub_opf(path):
    with zipfile.ZipFile(path) as z:
        return z.read("OEBPS/content.opf")


def sleep_band(env):
    """The sleep screen's band, per screen and when no sync runs. Without a cover, "cover" shows the default screen."""
    card = read_book(env)
    aged = card_copy("band-aged", card)
    subprocess.run([sys.executable, "dev/readerhub_age.py", str(aged), "7200"], cwd=ROOT, check=True)

    def run(sd, mode, scenario="readerhub-sleep-band", wifi=None, **extra):
        seed = card_copy("band", sd)
        # A sync attempted just now: opening the book starts none, which would leave nothing due at sleep.
        subprocess.run([sys.executable, "dev/readerhub_age.py", str(seed), "0", "attempt"], cwd=ROOT, check=True)
        (seed / ".crosspoint/settings.json").write_text(json.dumps({"language": "FR", "sleepScreen": mode}))
        if wifi:
            (seed / ".reader-hub/settings.json").write_text(json.dumps({"wifi": wifi}))
        return sim(f"dev/scenarios/{scenario}.txt", env, SIM_SD_SEED=str(seed), **extra)

    # CrossPointSettings::SLEEP_SCREEN_MODE
    dark, light, custom, cover, blank = 0, 1, 2, 3, 5
    for mode in (cover, dark, light, blank):
        band_drawn(run(aged, mode), "Synchronisé à")
    covered = card_copy("band-covered", aged)
    give_cover(covered)
    log = run(covered, cover)
    assert log.count("Rendering sleep cover") == 2, "the cover, both times"
    band_drawn(log, "Synchronisé à")
    # The screen's text does not tell the gray planes, drawn last. This cover is white at the bottom.
    assert black_at_bottom(OUT / "sim/readerhub-sleep-band/shot-1.png"), "no band in the cover's grays"
    log = run(aged, custom)
    assert "sync outcome: ok" in log
    no_band(log)
    log = run(card, cover)
    assert "sleep sync not due" in log
    no_band(log)
    log = run(aged, cover, wifi="off")
    assert "sleep sync skipped: network not allowed" in log
    no_band(log)
    with slow_proxy(env["READER_HUB_URL"], "sync", "5") as url:  # the reply held, so that the key lands during the sync
        after_wake = {"CROSSPOINT_SIM_INPUT_SCRIPT_AFTER_WAKE": "0:WAIT:Entering activity: EpubReader;1000:QUIT"}
        key = run(aged, cover, scenario="readerhub-sleep-key", READER_HUB_URL=url, **after_wake)
        held = run(aged, cover, scenario="readerhub-sleep-power", READER_HUB_URL=url, **after_wake)
    for log in key, held:
        assert "stopped by a key" in log, "the key did not stop the sync"
    band_drawn(key, "Interrompue")
    assert re.search(r"SCREEN: [^\n]*Synchronisation…", held), "no band before the key"
    assert "sleep screen drawn again" not in held, "drawn again although the held power button wakes the device"
    print("sleep screen: the band then the result; none without a sync or on a custom screen")


def sleep_cut(env, seed):
    """A sleep sync cut after the server took the position: the page back read next still replaces it there."""
    before = server_position()
    with slow_proxy(env["READER_HUB_URL"], "sync", "30") as url:
        log = sim("dev/scenarios/readerhub-sleep-cut.txt", env, READER_HUB_URL=url,
                  CROSSPOINT_SIM_WAIT_TIMEOUT_MS="40000", SIM_LANGUAGE="FR", **seed)
    band_drawn(log, "Interrompue")
    cut = queued_page(log, "closed")
    text = sync_log("readerhub-sleep-cut")
    check_log(text, r"sync sleep: stopped", 1, "the reply held 30 s, the sleep sync stops")
    check_log(text, r"automatic syncs paused", 0, "a stopped sync sets no pause")
    assert same_position(server_position(), cut), (server_position(), cut)

    slept = card_copy("sleep-cut", OUT / "sim/readerhub-sleep-cut/sd")
    log = sim("dev/scenarios/readerhub-sleep-resume.txt", env, SIM_SD_SEED=str(slept))
    back = queued_page(log, "closed")
    print(f"server before {before}, cut sync {cut}, page back {back}, server after {server_position()}")
    assert not any(same_position(a, b) for a, b in ((before, cut), (cut, back), (before, back))), \
        "the three positions must differ"
    assert same_position(server_position(), back), f"server at {server_position()}, the page back closed at {back}"
    assert "sync request: HTTP 200, 2 updates sent" in log, "the cut sync's position did not stay queued"


def sleep_short(env, seed):
    """A queued position makes a short sleep sync: it sends it and downloads nothing. Not during the pause."""
    planted = card_copy("sleep-short", seed["SIM_SD_SEED"])
    removed = removed_book(planted)

    log = sim("dev/scenarios/readerhub-sleep.txt", env, SIM_SD_SEED=str(planted))
    assert re.search(r"closed: spine \d+ fraction [0-9.]+, 1 queued", log), "one update must be queued"
    closed = queued_page(log, "closed")
    assert same_position(server_position(), closed), (server_position(), closed)
    print(f"server: {BOOK} at spine {closed[0]} fraction {closed[1]}, sent at sleep")
    text = sync_log("readerhub-sleep")
    check_log(text, r"sync sleep \(queue, no downloads\)$", 1, "the sleep sync is short")
    check_log(text, r"sync sleep: ok", 1, "it succeeds")
    sd = OUT / "sim/readerhub-sleep/sd"
    assert not (sd / ".reader-hub" / removed).exists(), "the short sync downloaded a file"
    assert last_sync_time(sd) == last_sync_time(planted), "the short sync, a file missing, counted as the last sync"

    sleep_cut(env, seed)

    log = sim("dev/scenarios/readerhub-sleep-paused.txt", env, SIM_LANGUAGE="FR", CROSSPOINT_SIM_WIFI_CONNECT="fail",
              **seed)
    assert "sleep screen drawn again" not in log, "a second drawing without a sync"
    text = sync_log("readerhub-sleep-paused")
    check_log(text, r"sync sleep(:| \()", 0, "paused: a queued position starts no sleep sync")
    check_log(text, r"sync sleep skipped: automatic syncs paused, 1 to send$", 1, "the skipped sleep sync's cause")


def mark_new(env, seed):
    """The book in progress marked unread from the list stays unread once reopened and closed; a footnote's way back,
    left by closing the book on a note, is forgotten too (Back then leaves the reader)."""
    planted = OUT / "seed-mark-new"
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
    with zipfile.ZipFile(Path(stack.RUN) / "books/three-stories/three-stories.epub") as z:
        opf = z.read("OEBPS/content.opf").decode()
        hrefs = dict(re.findall(r'<item id="([^"]+)" href="([^"]+)"', opf))
        sizes = [z.getinfo("OEBPS/" + hrefs[i]).file_size for i in re.findall(r'<itemref idref="([^"]+)"', opf)]
    return round((sum(sizes[:spine]) + fraction * sizes[spine]) * 100 / sum(sizes))


def move_elsewhere(env, spine, fraction):
    """Another device moves the book there."""
    d = manifest_doc(BOOK)
    s = d["state"]
    update = {"id": str(uuid.uuid4()), "document_id": d["id"], "cycle": s["cycle"], "kind": "set_position",
              "position": {"format": 1, "file": d["file"], "spine": spine, "fraction": fraction, "approximate": True},
              "new_cycle_token": "", "base_rev": s["position_rev"], "prev_write_id": s["position_write_id"]}
    stack.request("POST", env["READER_HUB_URL"] + "/api/v1/sync", env["READER_HUB_TOKEN"],
                  {"updates": [update], "held": {}})
    wait_for(lambda: same_position(server_position(), (spine, fraction)), "the other device's position")


def list_progress(env, seed):
    """Another device moves the book; once synced, the list shows that position's percentage."""
    spine, fraction = 2, 0.5
    move_elsewhere(env, spine, fraction)
    log = sim("dev/scenarios/readerhub-list-progress.txt", env, **seed)
    shown = int(re.findall(r"Three Stories \| Reading (\d+)%", log)[-1])
    expected = book_percent(spine, fraction)
    assert shown == expected, f"list shows {shown}%, the other device's position is {expected}%"
    print(f"list: {BOOK} at {shown}%, the other device's position")


def removed_book(sd):
    """Removes from that card a held EPUB other than the book: a sync with downloads would fetch it again."""
    book = manifest_doc(BOOK)["id"]
    removed = next(p for p in sorted(sd.glob(".reader-hub/*.epub")) if not p.name.startswith(book + "-"))
    removed.unlink()
    return removed.name


def card_copy(name, sd):
    seed = OUT / f"seed-{name}"
    shutil.rmtree(seed, ignore_errors=True)
    shutil.copytree(sd, seed)
    return seed


class Card:
    """The card the book scenarios hand on to each other, so that it knows what the server holds."""

    def __init__(self, env, sd):
        self.env, self.sd = env, sd

    def run(self, scenario, proxy=None, settings=None, keep=True, files=None, synced=0, **env):
        """files: written on the card first, {path: content}; env: added to the simulator's. synced: seconds since
        the card's last sync attempt; 0, opening the book starts none (the scenarios ask for theirs)."""
        seed = card_copy("book", self.sd)
        subprocess.run([sys.executable, "dev/readerhub_age.py", str(seed), str(synced), "attempt"], cwd=ROOT,
                       check=True)
        for path, content in (files or {}).items():
            (seed / path).parent.mkdir(exist_ok=True)
            (seed / path).write_text(json.dumps(content))
        language = {"SIM_LANGUAGE": "FR"}
        if settings is not None:  # SIM_LANGUAGE would overwrite them
            (seed / ".crosspoint/settings.json").write_text(json.dumps({"language": "FR", **settings}))
            language = {}
        with slow_proxy(self.env["READER_HUB_URL"], "sync", proxy) if proxy else contextlib.nullcontext() as url:
            log = sim(f"dev/scenarios/{scenario}.txt", self.env, SIM_SD_SEED=str(seed), **language,
                      **({"READER_HUB_URL": url} if url else {}), **env)
        if keep:
            self.sd = OUT / f"sim/{scenario}/sd"
        return log


def answers_logged(log):
    """The firmware's lines only, not the simulator echoing the one a WAIT matched."""
    return re.findall(r"^\[\d+\] .*received position, rev \d+: (.*)$", log, re.M)


def status_after_sleep(env):
    """Issue 92: a book never started, read and put to sleep open, shows "En cours" out of network."""
    sim("dev/scenarios/readerhub-book-status-sleep.txt", env)
    assert manifest_doc(BOOK)["state"]["status"] == "reading", "the sleep sync sent no position"
    slept = card_copy("book-status", OUT / "sim/readerhub-book-status-sleep/sd")
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        sim("dev/scenarios/readerhub-book-status.txt", env, SIM_SD_SEED=str(slept), SIM_LANGUAGE="FR",
            READER_HUB_URL=f"http://127.0.0.1:{s.getsockname()[1]}")
    print('list out of network: "En cours"')


def book_sync(env):
    card = Card(env, card_copy("book-start", read_book(env)))
    book_asked(env, card)
    book_unsaved(env, card)
    book_during_sync(env, card)


def book_asked(env, card):
    """The sync asked from the open book, in both menu styles: the page is sent, nothing is downloaded."""
    removed = removed_book(card.sd)
    for scenario, settings in (("readerhub-book-sync", None), ("readerhub-book-sync-list", {"readerMenuStyle": 0})):
        before = position_rev()  # the server may hold that page already
        log = card.run(scenario, settings=settings)
        assert position_rev() > before, f"{scenario}: the server took no write"
        sent = queued_page(log)
        assert same_position(server_position(), sent), (server_position(), sent)
        assert "1 updates sent" in log and "1 to download" in log, "no page sent, or no file was missing"
        assert not (card.sd / ".reader-hub" / removed).exists(), "the sync from the book downloaded a file"
        text = (card.sd / ".reader-hub/sync.log").read_text()
        check_log(text, r"sync manual \(book open, no downloads\)$", 1 if scenario == "readerhub-book-sync" else 2,
                  f"{scenario}: a sync without downloads")
        assert "PositionQuestion" not in log, "a question about this device's own page"


def book_unsaved(env, card):
    """The received position is the page shown: adopted only once that page is saved."""
    before = position_rev()
    move_elsewhere(env, *server_position())
    assert position_rev() > before, "the other device's write was not taken"
    (progress,) = card.sd.glob(".crosspoint/epub_*/progress.bin")
    blocker = progress.with_name("progress.bin.tmp")
    blocker.mkdir()  # reading progress.bin still works, writing it does not
    log = card.run("readerhub-book-unsaved", keep=False)
    blocker.rmdir()
    assert "saving progress to" in log, "the save did not fail"
    assert "PositionQuestion" not in log and "position shown" not in log, "an unsaved position was adopted"
    log = card.run("readerhub-book-unsaved")
    assert re.search(r"position shown, rev \d+ adopted", log), "the saved position was not adopted"
    print("unsaved page: the received position adopted only once it was saved")


def book_during_sync(env, card):
    """While the sync waits for its reply: pages turn, the book closes, another book opens."""
    log = card.run("readerhub-book-turns", proxy="8")
    first = log[:log.index("sync request: HTTP 200")]
    held = first[first.index("joining"):]
    pages = re.findall(r"synced while open: spine \d+ fraction [0-9.]+", held)
    assert len(pages) == 1, "the page turned to was not queued while the sync waited"
    assert queued_page(first) != queued_page(log[:log.index("joining")]), "pages did not turn during the sync"
    assert "PositionQuestion" not in log and "newer position" not in log, "a question about the page sent"
    assert "sync worker: stop" not in log
    assert same_position(server_position(), queued_page(log)), (server_position(), queued_page(log))

    log = card.run("readerhub-book-close", proxy="8")
    assert "sync worker: stop" not in log, "closing the book stopped its sync"
    assert same_position(server_position(), queued_page(log)), (server_position(), queued_page(log))
    print("server: the page of the book closed during its sync")

    log = card.run("readerhub-book-other", proxy="8", keep=False)  # its card would continue with the other book
    assert "sync worker: stop (another book)" in log
    assert same_position(server_position(), queued_page(log)), (server_position(), queued_page(log))
    print("another book opened: the sync stopped")


def book_question(env):
    """The question about a position written by another device, and its three answers."""
    card = Card(env, card_copy("book-start", read_book(env)))
    other = (2, 0.5)
    move_elsewhere(env, *other)
    log = card.run("readerhub-book-go")
    assert answers_logged(log) == ["go there"]
    landed = log[log.index("position shown"):log.index("Entering activity: Home", log.index("position shown"))]
    assert "queued" not in landed, f"closing on the received page queued it:\n{landed}"
    back = queued_page(log)
    assert back[0] == other[0] and back[1] < other[1], f"not a page before the received one: {back}"
    assert same_position(server_position(), back), f"server at {server_position()}, not sent on the new base: {back}"
    print(f"go: there, then a page back at {back} taken by the server")

    other = (2, 0.9)
    move_elsewhere(env, *other)
    log = card.run("readerhub-book-stay")
    assert answers_logged(log) == ["stay here"]
    here = re.search(r"stayed on spine (\d+) fraction ([0-9.]+), queued", log).groups()
    here = (int(here[0]), float(here[1]))
    assert here[1] < other[1] and same_position(server_position(), here), (server_position(), here)
    print(f"stay: the server back at {here}")

    other = (0, 0.5)
    move_elsewhere(env, *other)
    log = card.run("readerhub-book-dismiss")
    assert answers_logged(log) == ["dismissed", "dismissed"]
    closing = log.index("Entering activity: Home", log.index("dismissed"))
    pages = re.findall(r"^\[SIM\] SCREEN: (.*\| \d+/\d+ +\d+%)$", log[:closing], re.M)
    assert pages[0] == pages[-1], "the page changed"
    assert " queued," not in log and "position shown" not in log, "a dismissed question moved or queued"
    assert same_position(server_position(), other), server_position()
    print("dismiss: nothing queued, the server unchanged, asked again")

    other = (1, 0.5)
    move_elsewhere(env, *other)
    log = card.run("readerhub-book-reopen", proxy="8")
    received = re.findall(r"^\[\d+\] .*newer position from another device", log, re.M)
    assert len(received) == 2, "not one position received by the first sync, one by the reopening's"
    assert answers_logged(log) == ["dismissed"]
    assert log.index("sync outcome: stopped") < log.index("Entering activity: PositionQuestion")
    assert same_position(server_position(), other), server_position()
    print("reopened during the list's sync: its own sync asks")

    other = (1, 0.8)
    move_elsewhere(env, *other)
    history = (card.sd / ".reader-hub/sync.log").read_text()
    log = card.run("readerhub-book-open", synced=120, keep=False)
    added = sync_log("readerhub-book-open")[len(history):]
    check_log(added, r"sync open \(book open, no downloads\)$", 1, "a sync at the opening, from Home")
    check_log(added, r"wifi off: open", 1, "the radio goes off once the opening sync ended")
    assert answers_logged(log) == ["dismissed"]
    assert same_position(server_position(), other), server_position()
    print("opened from Home: the question")

    other = (2, 1.0)  # the last page, for book_end
    move_elsewhere(env, *other)
    log = card.run("readerhub-book-held", proxy="8", settings={"touchReaderControls": 0})
    opened = log_ms(log, r"Entering activity: PositionQuestion") - log_ms(log, r"joining")
    assert opened < 11000, f"the question opened {opened} ms after the join, maybe after the finger was lifted"
    assert answers_logged(log) == ["go there"]
    assert same_position(server_position(), other), server_position()
    print("held finger: its release answered nothing, the next tap did")
    book_end(env, card)


class SleptCard:
    """A card asleep in the book: every run() starts from it, a wake unless said otherwise."""

    def __init__(self, env):
        card = Card(env, card_copy("book-start", read_book(env)))
        before = position_rev()
        log = card.run("readerhub-book-wake-sleep", keep=False)
        assert position_rev() > before and same_position(server_position(), queued_page(log, "closed")), \
            "the sleep sync sent no page"
        self.card = Card(env, card_copy("book-wake", OUT / "sim/readerhub-book-wake-sleep/sd"))
        self.history = (self.card.sd / ".reader-hub/sync.log").read_text()

    def run(self, scenario, woken=True, **options):
        """The serial log and the lines this run added to sync.log."""
        reason = {"CROSSPOINT_SIM_WAKE_REASON": "power"} if woken else {}
        log = self.card.run(scenario, keep=False, **reason, **options)
        added = sync_log(scenario)
        assert added.startswith(self.history), "sync.log was rotated or rewritten"
        return log, added[len(self.history):]


# Either the "syncing" notice or a result (SyncText.cpp), in French.
NOTICE = (r"Synchronis|Hors ligne|Serveur injoignable|Jeton refusé|Échec de la synchro|Interrompue|Wi-Fi éteint"
          r"|En pause")


def no_notice(log):
    shown = next((s for s in screens(log) if re.search(NOTICE, s)), None)
    assert not shown, f"a notice without a wake sync: {shown}"


def noticed(log, result):
    """The band: "Synchronisation…", then the result."""
    shown = screens(log)
    syncing = next((i for i, s in enumerate(shown) if "Synchronisation…" in s), None)
    assert syncing is not None, "no notice during the wake sync"
    assert any(result in s for s in shown[syncing + 1:]), f"no {result!r} after the sync"


def synced(log, added, question=False):
    check_log(added, r"sync wake \(book open, no downloads\)$", 1, "a sync without downloads at wake")
    check_log(added, r"sync wake: ok", 1, "it succeeds")
    if not question:
        noticed(log, "Synchronisé à")
        return
    # The question takes the result's place, over a page without the band.
    before = screens(log[:log.index("Entering activity: PositionQuestion")])
    assert any("Synchronisation…" in s for s in before), "no notice during the wake sync"
    assert not re.search(NOTICE, before[-1]), f"the question opened over a notice: {before[-1]}"


def switched_off(log):
    gap = log_ms(log, r"wifi off: wake") - log_ms(log, r"sync outcome: ok")
    assert 0 <= gap <= 4000, f"radio off {gap} ms after the wake sync"
    print(f"radio off {gap} ms after the wake sync")


def book_wake(env):
    """The sync a wake in the book starts, with nothing new on the server."""
    run = SleptCard(env).run
    log, added = run("readerhub-book-wake")
    synced(log, added)
    switched_off(log)
    assert "PositionQuestion" not in log, "a question, with nothing new on the server"
    assert not re.search(NOTICE, screens(log)[-1]), "the result did not leave by itself"

    log, added = run("readerhub-book-wake-quiet", woken=False)
    assert "Entering activity: EpubReader" in log
    check_log(added, r"sync wake|sync open|wifi on", 0, "not a wake: no sync")
    assert "wake sync" not in log
    no_notice(log)

    log, added = run("readerhub-book-wake-quiet", files={".reader-hub/settings.json": {"wifi": "off"}})
    assert "wake sync skipped: network not allowed" in log
    check_log(added, r"sync wake(:| \()|wifi on", 0, '"off": no wake sync')
    check_log(added, r"sync wake skipped: Wi-Fi off$", 1, "the skipped wake sync's cause")
    no_notice(log)

    log, added = run("readerhub-book-wake-fail", CROSSPOINT_SIM_WIFI_CONNECT="fail")
    check_log(added, r"sync wake: offline", 1, "no network at wake")
    check_log(added, r"automatic syncs paused: no network", 1, "the pause")
    check_log(added, r"sync sleep", 0, "paused: the sleep that follows skips its sync")
    noticed(log, "En pause")

    log, added = run("readerhub-book-wake-browse", CROSSPOINT_SIM_WIFI_CONNECT="fail")
    check_log(added, r"sync wake: stopped", 1, "the file browser stops the sync")
    check_log(added, r"(?s)sync wake: stopped.*wifi off: wake", 1, "the radio goes off once the sync stopped")
    check_log(added, r"automatic syncs paused", 0, "no pause")
    print("the file browser opened during the join: the radio goes off")

    # Held past the 20 s budget, but not to 21 s, where the simulator's curl gives up on a silent socket: the 15 s HTTP
    # timeout, plus about 6 s before curl notices.
    log, added = run("readerhub-book-wake-slow", proxy="20.3")
    on = log_ms(log, r"wifi on: auto")
    replied = log_ms(log, r"sync request: HTTP 200", on)
    stopped = log_ms(log, r"sync outcome: stopped", replied)
    assert 20000 <= stopped - on <= 21000, f"the wake sync stopped {stopped - on} ms after the radio went on"
    print(f"the reply past the budget: stopped {stopped - on} ms after the radio went on")
    check_log(added, r"sync wake: stopped", 1, "the outcome")
    check_log(added, r"automatic syncs paused", 0, "no pause")
    noticed(log, "Interrompue")
    held = log[log.index("joining"):log.index("sync outcome: stopped")]
    pages = re.findall(r"^\[SIM\] SCREEN: .*\| (\d+/\d+) +\d+%$", held, re.M)
    assert len(set(pages)) > 1, f"pages did not turn during the wake sync: {pages}"
    log_ms(held, r"Rendered page", log_ms(log, r"joining") + 7000)  # the turn 8 s into the sync
    last = screens(held)[-1]
    assert "Synchronisation…" in last and f"| {pages[-1]} " in last, f"no notice on the page turned to: {last}"


def book_wake_during(env):
    """What happens during that sync, then its question about a position written by another device."""
    run = SleptCard(env).run
    log, added = run("readerhub-book-wake-suspend", proxy="8")
    check_log(added, r"sync wake: stopped", 1, "sleep stops the wake sync")
    assert "sync worker: stop (asked to stop)" in log
    assert log.index("sync worker stopped in") < log.index("Entering deep sleep")

    log, added = run("readerhub-book-wake-ask", proxy="8")
    order = r"(?s)sync wake: ok.*sync manual \(book open, no downloads\).*sync manual: ok"
    assert re.search(order, added), added
    print("sync.log: the entry chosen during the wake sync, a manual sync after it")
    noticed(log, "Synchronisé à")
    result = re.search(r"^\[SIM\] SCREEN: .*Synchronisé à", log, re.M).start()
    assert result > log.index("sync worker: one more pass\n"), "the wake sync's result before the manual sync's"
    assert "wifi off" not in log, "the radio went off with a sync asked meanwhile"

    log, added = run("readerhub-book-wake-network", proxy="8")
    assert "Entering activity: WifiSelection" in log
    assert "sync worker: stop (another screen in front)" in log
    assert "wifi off" not in log, "the radio went off under the Wi-Fi screen"
    print("a network screen opened during the wake sync: the radio stays on")

    log, added = run("readerhub-book-wake-always", files={".reader-hub/settings.json": {"wifi": "always"}})
    check_log(added, r"(?s)wifi on: boot.*sync wake: ok", 1, '"always": the join, then the wake sync')
    check_log(added, r"wifi off", 0, '"always": the radio stays on')
    print("wake, nothing to ask: no question, and no sync where none may run")

    move_elsewhere(env, 0, 0.5)
    log, added = run("readerhub-book-wake-go")
    synced(log, added, question=True)
    switched_off(log)
    assert answers_logged(log) == ["go there"]
    assert " queued," not in log[log.index("position shown"):], "not on the received page: closing queued it"
    print("wake, go: on the received page")

    move_elsewhere(env, 1, 0.5)
    log, added = run("readerhub-book-wake-stay")
    synced(log, added, question=True)
    assert answers_logged(log) == ["stay here"]
    here = re.search(r"stayed on spine (\d+) fraction ([0-9.]+), queued", log).groups()
    here = (int(here[0]), float(here[1]))
    assert same_position(server_position(), here), (server_position(), here)
    print(f"wake, stay: the sleep sends the page here, {here}")


def book_end(env, card):
    before = position_rev()
    log = card.run("readerhub-book-end")
    assert position_rev() == before, "a position was written from the end screen"
    panel = re.findall(r"SCREEN: Fin du livre \| Plus \|.*$", log, re.M)[-1]
    assert "Synchroniser avec reader-hub" not in panel, panel
    print("end screen: no sync entry")


def read_book(env):
    """The journey's first part, on a server where the book is unread; returns its card, the book in progress."""
    sim("dev/scenarios/readerhub-e2e.txt", env)
    return OUT / "sim/readerhub-e2e/sd"


def cache_clear(env):
    """Clearing the reading cache loses CrossPoint's position of a reader-hub book, not reader-hub's."""
    card = read_book(env)
    before = position_rev(), server_position()
    log = sim("dev/scenarios/readerhub-cache-clear.txt", env, SIM_SD_SEED=str(card))
    # No wait for the server's sources: the scenario's sync was answered.
    after = position_rev(), server_position()
    assert after == before, f"server position (rev, place) {before} became {after}"
    assert not re.search(r"closed: spine \d+", log), "closing the reopened book queued a position"
    print(f"cache cleared: the server keeps spine {before[1][0]} fraction {before[1][1]:.4f}")
    cache_unplaced(env, card)


def cache_unplaced(env, card):
    """The position read here cannot be shown: the start is not sent until a page is turned, however often reopened."""
    seed = card_copy("unplaced", card)
    for progress in seed.glob(".crosspoint/epub_*/progress.bin"):
        progress.unlink()
    misplace(seed, manifest_doc(BOOK)["file"])
    rev = position_rev()
    log = sim("dev/scenarios/readerhub-cache-unplaced.txt", env, SIM_SD_SEED=str(seed))
    closed = re.findall(r"closed: spine (\d+) fraction ([0-9.]+), \d+ queued", log)
    assert len(closed) == 1, f"only the close after the page turn queues a position: {closed}"
    assert position_rev() == rev + 1 and same_position(server_position(), queued_page(log, "closed")), \
        (server_position(), closed)
    print(f"unplaced position: nothing sent until the page turn, then spine {closed[0][0]} fraction {closed[0][1]}")


def misplace(sd, file):
    """Moves state.bin's positions in that file version past the book's end, checksum (FNV-1a) redone."""
    path = sd / ".reader-hub/state.bin"
    data = bytearray(path.read_bytes())
    # A position: format 1, the file version, then the spine.
    head = struct.pack("<iI", 1, len(file)) + file.encode()
    found = [m.end() for m in re.finditer(re.escape(head), bytes(data))]
    assert found, "no position of this file in state.bin"
    for at in found:
        struct.pack_into("<i", data, at, 99)
    checksum = 2166136261
    for byte in data[:-4]:
        checksum = ((checksum ^ byte) * 16777619) & 0xFFFFFFFF
    struct.pack_into("<I", data, len(data) - 4, checksum)
    path.write_bytes(data)


def add_series_book():
    """Adds "Le Phare", second of the series "Saga", to BookOrbit and waits for reader-hub to list it so."""
    folder = Path(stack.RUN) / "books/le-phare"
    folder.mkdir(exist_ok=True)
    book = folder / "le-phare.epub"
    stack.epub(str(book), "Le Phare", "Tomas Ferrand", "fr", [str(STACK / "articles/orchard.html")])
    # stack.epub writes no series: rewrite the package with the metadata Calibre writes.
    with zipfile.ZipFile(book) as z:
        files = [(i, z.read(i)) for i in z.infolist()]
    meta = b'<meta name="calibre:series" content="Saga"/><meta name="calibre:series_index" content="2"/>'
    with zipfile.ZipFile(book, "w") as z:
        for info, data in files:
            if info.filename.endswith(".opf"):
                data = data.replace(b"</metadata>", meta + b"</metadata>")
            z.writestr(info, data)
    env = stack.read_env()
    stack.bookorbit_from_env(env).scan(env["BOOKORBIT_USER"], env["BOOKORBIT_PASSWORD"])
    doc = wait_for(lambda: manifest_doc("Le Phare"), "the added book", timeout=60)
    assert (doc["series"], doc["series_index"]) == ("Saga", 2), doc


def series(env):
    """A book of a series is listed with it and found by it."""
    add_series_book()
    sim("dev/scenarios/readerhub-series.txt", env, SIM_LANGUAGE="FR")


def journey(env):
    card = read_book(env)
    log = (card.parent / "log.txt").read_text()
    spine, fraction = re.search(r"closed: spine (\d+) fraction ([0-9.]+), 1 queued", log).groups()
    d = wait_for(lambda: manifest_doc(BOOK), f"{BOOK} on the server")
    pos = d["state"]["position"]
    print(f"server: {BOOK} {d['state']['status']}, spine {pos['spine']} fraction {pos['fraction']:.4f}, "
          f"file {pos['file'][:12]} (device: spine {spine} fraction {fraction})")
    assert d["state"]["status"] == "reading", d["state"]
    assert pos["spine"] == int(spine) and abs(pos["fraction"] - float(fraction)) < 1e-4, pos
    assert pos["file"] == d["file"], "position written for another version"

    seed = {"SIM_SD_SEED": str(card)}
    sleep_short(env, seed)  # before the server's book is moved and its cycle changed
    list_progress(env, seed)
    mark_new(env, seed)
    # From the card that knows the new cycle: part 1's would send mark_read in a stale cycle.
    sim("dev/scenarios/readerhub-e2e-read.txt", env, SIM_SD_SEED=str(OUT / "sim/readerhub-mark-new/sd"))
    wait_for(lambda: manifest_doc(BOOK) is None, f"{BOOK} read on the server")
    wait_for(lambda: (bookorbit_book(BOOK)["readStatus"] or {}).get("status") == "read", "BookOrbit's book read")
    print(f"server: {BOOK} read (left the not-read libraries; BookOrbit says read)")


def refused_token(env):
    sim("dev/scenarios/readerhub-token.txt", env, SIM_LANGUAGE="FR", READER_HUB_TOKEN="wrong")
    held = list((OUT / "sim/readerhub-token/sd").glob(".reader-hub/*.epub"))
    assert not held, f"downloaded with a refused token: {held}"
    check_log(sync_log("readerhub-token"), r"sync request failed: HTTP 401$", 2,
              "a refused token leaves its HTTP code, at entering and at Sync")
    print("refused token: said so, nothing downloaded")


def file_missing(env):
    """A file the server does not give leaves the sync a success: it is counted, and the update check runs."""
    with slow_proxy(env["READER_HUB_URL"], "missing") as url:
        sim("dev/scenarios/readerhub-file-missing.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
    log = sync_log("readerhub-file-missing")
    check_log(log, r"download of \S+ failed: HTTP 404", 1, "the cause of the missing file")
    check_log(log, r"sync auto: ok", 1, "one sync, a success")


def update_refused(env):
    """reader-hub's update errors each have their text."""
    for status, text in (("503", "reader-hub prépare la mise à jour"), ("502", "reader-hub n.a pas pu joindre"),
                         ("500", "Erreur de reader-hub")):
        with slow_proxy(env["READER_HUB_URL"], "firmware", status) as url:
            log = sim("dev/scenarios/readerhub-ota-refused.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
        assert f"firmware check: HTTP {status}" in log, f"{status}: the check did not get it"
        assert re.search(rf"SCREEN: .*Échec de la mise à jour \| {text}", log), f"{status}: no {text!r}"


def offline(env):
    refused_token(env)
    file_missing(env)
    update_refused(env)
    status_after_sleep(env)
    reset()
    seed = {"SIM_SD_SEED": str(read_book(env))}
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        closed = f"http://127.0.0.1:{s.getsockname()[1]}"  # bound, never listening: refused
        sim("dev/scenarios/readerhub-offline.txt", env, READER_HUB_URL=closed, SIM_LANGUAGE="FR", **seed)
        sim("dev/scenarios/readerhub-end-of-book.txt", env, READER_HUB_URL=closed, SIM_LANGUAGE="FR", **seed)
        broken = card_copy("broken-book", seed["SIM_SD_SEED"])
        for book in broken.glob(".reader-hub/*.epub"):
            book.write_bytes(book.read_bytes()[: book.stat().st_size // 2])
        sim("dev/scenarios/readerhub-broken-book.txt", env, READER_HUB_URL=closed, SIM_LANGUAGE="FR",
            SIM_SD_SEED=str(broken))
        sim("dev/scenarios/readerhub-home.txt", env, READER_HUB_URL=closed, SIM_SD_SEED=home_key_seed())
        wake_on_screen(env, closed, seed)

    sim("dev/scenarios/readerhub-nowifi.txt", env, SIM_LANGUAGE="FR", CROSSPOINT_SIM_WIFI_CONNECT="fail")
    log = sync_log("readerhub-nowifi")
    assert re.search(r"sync manual: offline after \d+ s", log), log
    print("sync.log: manual sync offline")


def browse(env):
    stack.main(["hub", "group", "articles", "Articles", "readeck", "flux"])
    with slow_proxy(env["READER_HUB_URL"], "sync") as url:
        sim("dev/scenarios/readerhub-browse.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
    reset()
    open_during_sync(env)


def view(env):
    """The reader-hub screen reopens on the collection shown last: after Home, a document, a restart, then what is
    left of it with its files missing or once removed."""
    stack.main(["hub", "group", "articles", "Articles", "readeck", "flux"])
    sim("dev/scenarios/readerhub-view.txt", env, SIM_LANGUAGE="FR")
    card = OUT / "sim/readerhub-view/sd"
    kept = card / ".reader-hub/view"
    assert kept.read_text() == "articles\nflux\n", kept.read_text()
    flux = {d["id"] for d in stack.hub_sync()["documents"] if "flux" in d["ranks"]}
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        closed = f"http://127.0.0.1:{s.getsockname()[1]}"
        offline_env = {"READER_HUB_URL": closed, "SIM_LANGUAGE": "FR"}
        sim("dev/scenarios/readerhub-view-again.txt", env, SIM_SD_SEED=str(card), **offline_env)
        missing = OUT / "seed-view-missing"
        shutil.rmtree(missing, ignore_errors=True)
        shutil.copytree(card, missing)
        removed = [f for f in (missing / ".reader-hub").glob("*.epub") if f.name.rsplit("-", 1)[0] in flux]
        assert removed, "no file of Flux on the card"
        for f in removed:
            f.unlink()
        sim("dev/scenarios/readerhub-view-missing.txt", env, SIM_SD_SEED=str(missing), **offline_env)
    sim("dev/scenarios/readerhub-view-missing-sync.txt", env, SIM_LANGUAGE="FR", SIM_SD_SEED=str(missing))
    kept = (OUT / "sim/readerhub-view-missing-sync/sd/.reader-hub/view").read_text()
    assert kept == "articles\nflux\n", kept
    gone = OUT / "seed-view-gone"
    shutil.rmtree(gone, ignore_errors=True)
    shutil.copytree(card, gone)
    (gone / ".reader-hub/view").write_text("articles\n*\n")
    stack.main(["hub", "ungroup", "articles"])
    sim("dev/scenarios/readerhub-view-gone.txt", env, SIM_LANGUAGE="FR", SIM_SD_SEED=str(gone))
    kept = (OUT / "sim/readerhub-view-gone/sd/.reader-hub/view").read_text()
    assert kept == "\n*\n", kept
    print("view: reopened after Home, a document, a restart and without its files; gone, everything")


def position(env):
    """A position sent, then another device's one received at the opening from Home; the end of an article."""
    sim("dev/scenarios/readerhub-position.txt", env)
    assert server_position() == (1, 0), server_position()
    print("server: the second chapter's first page")
    other = (2, 0.5)
    move_elsewhere(env, *other)
    before = position_rev()
    card = card_copy("position-in", OUT / "sim/readerhub-position/sd")
    log = sim("dev/scenarios/readerhub-position-in.txt", env, SIM_SD_SEED=str(card))
    assert re.search(r"position from another device: spine 2,", log), "did not open on the other device's position"
    assert "closed: spine" not in log and position_rev() == before, "closing on the received page wrote it"
    sim("dev/scenarios/readerhub-finish.txt", env)


def downloads(env):
    """What happens while a sync downloads or waits for its reply, on fresh cards."""
    with slow_proxy(env["READER_HUB_URL"]) as url:
        sim("dev/scenarios/readerhub-cancel.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
        log = sim("dev/scenarios/readerhub-sleep-during-sync.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
    assert log.index("sync worker stopped in") < log.index("Entering deep sleep")
    with slow_proxy(env["READER_HUB_URL"], "sync") as url:
        sim("dev/scenarios/readerhub-slow-request.txt", env, READER_HUB_URL=url, SIM_LANGUAGE="FR")
    # Each download held past the 60 s ceiling of the sleep sync.
    with slow_proxy(env["READER_HUB_URL"], "70") as url:
        sim("dev/scenarios/readerhub-sleep-budget.txt", env, READER_HUB_URL=url,
            CROSSPOINT_SIM_WAIT_TIMEOUT_MS="90000")


def dummy_release():
    """A release as reader-hub's fake GitHub wants it (dev/stack/README.md), version 2099.1.1."""
    directory = OUT / "firmware-release"
    directory.mkdir(parents=True, exist_ok=True)
    name = "reader-xteink-2099.1.1-x4pro.bin"
    (directory / name).write_bytes(bytes(300_000))
    (directory / "SHA256SUMS").write_text(f"{hashlib.sha256(bytes(300_000)).hexdigest()}  {name}\n")
    return directory


def daily_check(env):
    """The daily update check after the list's sync, and the one from Settings."""
    log = sim("dev/scenarios/readerhub-update.txt", env, SIM_LANGUAGE="FR")
    checks = re.findall(r"^\[\d+\] .*firmware check: HTTP (\d+)", log, re.M)
    assert checks == ["200", "200"], f"not one check after the syncs and one from Settings: {checks}"
    assert log.count("daily firmware check") == 1
    checked, latest, installed = (OUT / "sim/readerhub-update/sd/.reader-hub/firmware-check").read_text().split("\n")[:3]
    assert int(checked) > 0 and latest == "2099.1.1" and not installed, (checked, latest, installed)
    print("2099.1.1 announced after the sync, asked again at once from Settings")


def ota(env):
    """Settings, Check for updates: no release, no configuration, then one offered (on a second stack)."""
    sim("dev/scenarios/ota-uptodate.txt", env, SIM_LANGUAGE="FR")
    sim("dev/scenarios/ota-unconfigured.txt", env, SIM_LANGUAGE="FR", READER_HUB_URL="")
    subprocess.run([str(STACK / "down.sh")], check=True, stdout=subprocess.DEVNULL)
    subprocess.run([str(STACK / "up.sh")], check=True, stdout=subprocess.DEVNULL,
                   env={**os.environ, "FIRMWARE_RELEASE_DIR": str(dummy_release())})
    env = stack.read_env()
    # The first check answers 503 while reader-hub downloads the image.
    def offered():
        with contextlib.suppress(urllib.error.HTTPError):
            return stack.request("GET", env["READER_HUB_URL"] + "/api/v1/firmware/latest?board=x4pro",
                                 env["READER_HUB_TOKEN"])

    wait_for(offered, "reader-hub to offer the release")
    sim("dev/scenarios/ota-check.txt", env, SIM_LANGUAGE="FR")
    daily_check(env)


def links(env):
    """The link screen (dev/e2e_linkmenu.py)."""
    import e2e_linkmenu
    e2e_linkmenu.run(env)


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
    shutil.copytree(OUT / "sim/readerhub-e2e/sd/.reader-hub", seed / ".reader-hub")
    (seed / ".reader-hub/config.json").unlink()  # emu.py writes the guest's
    shutil.copy(Path(stack.RUN) / "books/three-stories/three-stories.epub", seed)  # the same book outside reader-hub
    emu_run("dev/emu-steps/readerhub.txt", env, seed)
    wait_for(lambda: manifest_doc(BOOK) is None, f"{BOOK} read on the server")
    wait_for(lambda: (bookorbit_book(BOOK)["readStatus"] or {}).get("status") == "read", "BookOrbit's book read")
    print(f"server: {BOOK} read")
    subprocess.run([sys.executable, "dev/readerhub_age.py", str(seed), "7200"], cwd=ROOT, check=True)
    emu_run("dev/emu-steps/readerhub-sleep.txt", env, seed)
    reset()


def book_annotations(env):
    """Highlights and bookmarks made on a version of a document follow it to the next one."""
    card = card_copy("annotations", read_book(env))
    d = manifest_doc(BOOK)
    older = f"{d['id']}-{'0' * 64}.epub"
    (card / f".reader-hub/{d['id']}-{d['file']}.epub").rename(card / ".reader-hub" / older)
    (card / ".reader-hub/settings.json").write_text(json.dumps({"wifi": "off"}))
    sim("dev/scenarios/readerhub-annotations.txt", env, SIM_SD_SEED=str(card), SIM_LANGUAGE="FR")
    sd = OUT / "sim/readerhub-annotations/sd"
    current = f"{d['id']}-{d['file']}"
    assert not (sd / ".reader-hub" / older).exists(), "the older version is still on the card"
    # The reader draws it again once the new version is open (the store's name is a hash of the path).
    log = (sd.parent / "log.txt").read_text()
    reopened = log.partition("bookmarks carried to")[2]
    assert "highlighted_words=1" in reopened, "no highlight on the new version"
    marks = sd / f".crosspoint/bookmarks/.reader-hub_{current}.json"
    assert marks.exists() and json.loads(marks.read_text())["bookmarks"], "no bookmark on the new version"
    print("annotations: the highlight and the bookmark are on the new version")


# Each runs on its own stack: scenarios that need what another left, card or server, go in the same group. The suite
# lasts as long as the longest group plus a stack's start (about 35 s).
GROUPS = {"journey": journey, "offline": offline, "browse": browse, "triggers": triggers, "wifi": wifi,
          "view": view, "cache": cache_clear, "series": series, "sleep-band": sleep_band,
          "book-sync": book_sync, "book-question": book_question, "book-wake": book_wake,
          "book-annotations": book_annotations, "book-wake-during": book_wake_during, "position": position,
          "downloads": downloads, "ota": ota, "links": links}


def group(name):
    """One group on its stack (STACK_RUN), in the process suite() starts for it."""
    try:
        subprocess.run([str(STACK / "up.sh")], check=True, stdout=subprocess.DEVNULL)
        GROUPS[name](stack.read_env())
    finally:
        subprocess.run([str(STACK / "down.sh")], check=False, stdout=subprocess.DEVNULL)


def kill_left(out):
    """Kills the group's processes still there: the toolchain shell puts an interrupted simulator out of reach of its
    parent, but it keeps the environment."""
    for process in Path("/proc").glob("[0-9]*"):
        with contextlib.suppress(OSError):  # ended meanwhile, or another user's
            if f"\0E2E_OUT={out}\0".encode() in b"\0" + (process / "environ").read_bytes():
                os.kill(int(process.name), signal.SIGKILL)


def clean(out, env):
    """What a group left, if it could not stop its stack or a simulator itself."""
    kill_left(out)
    subprocess.run([str(STACK / "down.sh")], check=True, stdout=subprocess.DEVNULL, env=env)


def suite(names):
    """Runs the groups side by side; returns those that failed."""
    out = ROOT / "dev/out/e2e"
    out.mkdir(parents=True, exist_ok=True)
    lock = (out / "lock").open("w")
    try:
        fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)  # the groups inherit it: held until the last one ends
    except BlockingIOError:
        sys.exit("another e2e-readerhub is running, or stopping, in this worktree")

    def group_env(name):
        return {**os.environ, "STACK_RUN": str(out / name / "stack"), "E2E_OUT": str(out / name)}

    jobs = int(os.environ.get("E2E_JOBS") or len(names))
    if jobs < 1:  # no group would ever start
        sys.exit("E2E_JOBS must be at least 1")
    start, waiting, running, failed = time.monotonic(), list(names), {}, []
    try:
        for name in GROUPS:  # all of them: a run killed with SIGKILL may have had others
            clean(out / name, group_env(name))
        print(f"{len(names)} groups, {min(jobs, len(names))} at once, output in {out}/<group>/run.log")
        while waiting or running:
            while waiting and len(running) < jobs:
                name = waiting.pop(0)
                shutil.rmtree(out / name, ignore_errors=True)
                (out / name).mkdir()
                with (out / name / "run.log").open("w") as log:
                    running[name] = subprocess.Popen([sys.executable, __file__, "group", name], env=group_env(name),
                                                     stdout=log, stderr=subprocess.STDOUT, start_new_session=True,
                                                     pass_fds=[lock.fileno()])
            time.sleep(0.5)
            for name in [n for n, p in running.items() if p.poll() is not None]:
                process = running.pop(name)
                print(f"{'FAIL' if process.returncode else 'PASS'} {name} after {time.monotonic() - start:.0f} s")
                if process.returncode:
                    failed.append(name)
                    print("".join((out / name / "run.log").read_text().splitlines(keepends=True)[-30:]))
    finally:
        for process in running.values():
            process.terminate()
        for name, process in running.items():
            process.wait()
            kill_left(out / name)
    return failed


def stop(*_):
    """Exits through the `finally` blocks, which stop what was started. `mise` passes a Ctrl-C on a second time: it must
    not cut them short."""
    signal.signal(signal.SIGINT, signal.SIG_IGN)
    signal.signal(signal.SIGTERM, signal.SIG_IGN)
    sys.exit("stopped")


def main(mode, names):
    signal.signal(signal.SIGINT, stop)
    signal.signal(signal.SIGTERM, stop)
    if mode == "group":
        group(*names)
        return
    if mode == "sim":
        if HOST:  # else mise's sim-build, which the task depends on
            subprocess.run(["pio", "run", "-e", "simulator_x4pro"], cwd=ROOT, check=True)
        if failed := suite(names or GROUPS):
            sys.exit(f"FAIL e2e-readerhub sim: {', '.join(failed)}")
    else:
        started = stack_up()
        try:
            emu(stack.read_env())
        finally:
            if started:
                subprocess.run([str(STACK / "down.sh")], check=False, stdout=subprocess.DEVNULL)
    print(f"PASS e2e-readerhub {mode}")


if __name__ == "__main__":
    mode, *names = sys.argv[1:] or [""]
    if mode not in ("sim", "group", "emu") or not set(names) <= set(GROUPS):
        sys.exit(f"{__doc__}\nGroups: {', '.join(GROUPS)}")
    main(mode, names)
