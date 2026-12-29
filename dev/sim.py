#!/usr/bin/env python3
"""Run the X4 Pro simulator. Use through mise (it supplies the toolchain shell):
  mise run sim                      window, interactive
  mise run sim-run <scenario-file>  headless scenario, outputs in dev/out/sim/<scenario>/
"""
import json, os, re, shutil, socket, struct, subprocess, sys, zlib
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
PROGRAM = ROOT / ".pio/build/simulator_x4pro/program"
OUT = Path(os.environ.get("SIM_OUT") or ROOT / "dev/out/sim")
TIMEOUT = 120  # seconds, whole scenario; the simulator's own WAIT timeout is 30 s


def fresh_sd(out: Path) -> Path:
    """A copy of dev/sd/ (or of SIM_SD_SEED, e.g. the SD of an earlier run), plus the reader-hub config."""
    sd = out / "sd"
    seed = Path(os.environ.get("SIM_SD_SEED") or ROOT / "dev/sd").resolve()
    if seed == sd.resolve():
        sys.exit("SIM_SD_SEED must not be this run's own SD")
    shutil.rmtree(sd, ignore_errors=True)
    shutil.copytree(seed, sd)
    reader_hub_config(sd)
    if os.environ.get("SIM_LANGUAGE"):  # a language code, e.g. FR
        (sd / ".crosspoint").mkdir(exist_ok=True)
        (sd / ".crosspoint/settings.json").write_text(json.dumps({"language": os.environ["SIM_LANGUAGE"]}))
    return sd


def reader_hub_config(sd: Path):
    """With READER_HUB_URL and READER_HUB_TOKEN set (e.g. sourced from reader-hub's dev/stack/run/env), write
    /.reader-hub/config.json and save the simulator's Wi-Fi network so the sync can join it. Never in dev/sd/."""
    url, token = os.environ.get("READER_HUB_URL"), os.environ.get("READER_HUB_TOKEN")
    if not (url and token):
        return
    (sd / ".reader-hub").mkdir(exist_ok=True)
    (sd / ".reader-hub/config.json").write_text(json.dumps({"url": url, "token": token}))
    ssid = "Simulator WiFi (fake)"
    (sd / ".crosspoint").mkdir(exist_ok=True)
    (sd / ".crosspoint/wifi.json").write_text(
        json.dumps({"lastConnectedSsid": ssid, "credentials": [{"ssid": ssid, "password": ""}]}))


def serve_opds(out: Path, sd: Path):
    """Serve dev/opds/ on a free port (log: out/opds-http.log) and put the port in the SD's OPDS settings."""
    with socket.socket() as s:
        s.bind(("127.0.0.1", 0))
        port = s.getsockname()[1]
    cfg = sd / ".crosspoint/opds.json"
    if cfg.exists():
        cfg.write_text(cfg.read_text().replace("__OPDS_PORT__", str(port)))
    with (out / "opds-http.log").open("w") as log:  # the child keeps its own copy of the descriptor
        return subprocess.Popen(
            [sys.executable, "-m", "http.server", str(port), "--bind", "127.0.0.1", "--directory", str(ROOT / "dev/opds")],
            stdout=log, stderr=subprocess.STDOUT,
        )


def bmp_to_png(bmp: Path) -> Path:
    d = bmp.read_bytes()
    (off,) = struct.unpack_from("<I", d, 10)
    w, h = struct.unpack_from("<ii", d, 18)
    (bpp,) = struct.unpack_from("<H", d, 28)
    assert bpp in (24, 32), f"unsupported BMP depth {bpp}"
    step, rows = bpp // 8, []
    stride = (w * step + 3) // 4 * 4
    for y in range(abs(h)):
        r = d[off + y * stride : off + y * stride + w * step]
        rows.append(b"".join(bytes((r[i + 2], r[i + 1], r[i])) for i in range(0, len(r), step)))
    if h > 0:
        rows.reverse()  # bottom-up
    raw = b"".join(b"\0" + r for r in rows)

    def chunk(t, c):
        return struct.pack(">I", len(c)) + t + c + struct.pack(">I", zlib.crc32(t + c))

    png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", w, abs(h), 8, 2, 0, 0, 0))
    png += chunk(b"IDAT", zlib.compress(raw)) + chunk(b"IEND", b"")
    out = bmp.with_suffix(".png")
    out.write_bytes(png)
    bmp.unlink()
    return out


def window():
    out = OUT / "window"
    out.mkdir(parents=True, exist_ok=True)
    sd = fresh_sd(out)
    http = serve_opds(out, sd)
    # SDL's Wayland window never maps under KDE Plasma; XWayland does.
    env = {"SDL_VIDEODRIVER": "x11", **os.environ, "CROSSPOINT_SIM_SD": str(sd)}
    try:
        rc = subprocess.call([str(PROGRAM)], env=env, cwd=ROOT)
    finally:
        http.terminate()
        http.wait()
    sys.exit(rc)


def run(scenario: Path):
    if not scenario.is_file():
        sys.exit(f"scenario not found: {scenario}")
    name = scenario.stem
    out = OUT / name
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    steps, n, nw, prev = [], 0, 0, 0
    for line in scenario.read_text().splitlines():
        line = line.split("#", 1)[0].strip()
        if not line:
            continue
        if re.fullmatch(r"\d+:SHOT", line):  # bare SHOT: numbered file in the output directory
            n += 1
            line += f":{out}/shot-{n}.bmp"
        t = int(line.split(":", 1)[0])
        if ":WAIT:" in line:
            # screenshot of the screen the wait starts from, so a failing WAIT can point at it
            nw += 1
            steps.append(f"{prev + 300}:SHOT:{out}/prewait-{nw}.bmp")
            prev = 0
        else:
            prev = t
        steps.append(line)
    waits = [s for s in steps if ":WAIT:" in s]
    sd = fresh_sd(out)
    http = serve_opds(out, sd)
    env = {
        **{k: v for k, v in os.environ.items() if k not in ("DISPLAY", "WAYLAND_DISPLAY")},
        "SDL_VIDEODRIVER": "dummy",
        "CROSSPOINT_SIM_SD": str(sd),
        "CROSSPOINT_SIM_SCREEN_TEXT": "1",
        "CROSSPOINT_SIM_INPUT_SCRIPT": ";".join(steps),
    }
    log = out / "log.txt"
    try:
        with log.open("w") as f:
            rc = subprocess.run([str(PROGRAM)], env=env, cwd=ROOT, stdout=f, stderr=subprocess.STDOUT, timeout=TIMEOUT).returncode
        why = ""
    except subprocess.TimeoutExpired:
        rc, why = 124, f"whole scenario exceeded {TIMEOUT} s"
    finally:
        http.terminate()
        http.wait()
    text = log.read_text(errors="replace")
    pngs = {}
    for p in out.glob("*.bmp"):
        try:
            pngs[p.stem] = bmp_to_png(p)
        except Exception as e:  # truncated BMP (simulator killed mid-write): keep the report
            print(f"skipping unreadable screenshot {p}: {e}", file=sys.stderr)
    if rc == 0:
        for p in out.glob("prewait-*.png"):
            p.unlink()
        print(f"PASS {name}: log {log}, screenshots {sorted(str(p) for k, p in pngs.items() if k.startswith('shot-'))}")
        return 0
    done = len(re.findall(r"^\[SIM\] WAIT matched", text, re.M))
    step = waits[done] if done < len(waits) else why or "(no WAIT pending)"
    last_shot = pngs.get(f"prewait-{done + 1}") or (max(pngs.values(), key=lambda p: p.stat().st_mtime) if pngs else "none")
    print(f"FAIL {name} (exit {rc}) at step: {step}\n  log: {log}\n  last screenshot: {last_shot}", file=sys.stderr)
    last = [l for l in text.splitlines() if l.startswith("[SIM] SCREEN")][-1:]
    if last:
        print(f"  last screen text: {last[0]}", file=sys.stderr)
    return rc


if __name__ == "__main__":
    if not PROGRAM.exists():
        sys.exit(f"{PROGRAM} missing: run `mise run sim-build`")
    if sys.argv[1:2] == ["window"]:
        window()
    elif sys.argv[1:2] == ["run"] and len(sys.argv) == 3:
        sys.exit(run(Path(sys.argv[2])))
    else:
        sys.exit(__doc__)
