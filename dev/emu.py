#!/usr/bin/env python3
"""Run the X4 Pro firmware (.pio/build/x4pro/) in eink-qemu. Use through mise:
  mise run emu-install            download, verify and unpack the pinned eink-qemu
  mise run emu                    window (SDL), SD card = fresh copy of dev/sd/
  mise run smoke-emu              headless steps file -> dev/out/emu/<steps name>/
  mise run emu-compare <base-build-dir>   base vs current build, same steps -> dev/out/emu/compare/compare.md
Stdlib only; needs no host packages beyond the release archives (the CLI makes the flash and SD images).
"""
import hashlib, json, os, re, shutil, signal, subprocess, sys, tarfile, urllib.error, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
VERSION = "0.9.3"
BASE = f"https://github.com/serialx/eink-qemu/releases/download/{VERSION}/"
CACHE = ROOT / ".cache/eink-qemu" / VERSION
CHECKSUMS = f"eink-qemu-{VERSION}-checksum.sha256"
ASSETS = [
    f"eink-qemu-cli-{VERSION}-x86_64-unknown-linux-gnu.tar.xz",
    f"eink-qemu-xtensa-softmmu-{VERSION}-x86_64-linux-gnu.tar.xz",
]
UNPACKED = CACHE / "unpacked/qemu"
BUILD = ROOT / (os.environ.get("EMU_BUILD") or ".pio/build/x4pro")  # .pio/build-tls/x4pro: mise run build-tls
OUT = ROOT / "dev/out/emu"
TIMEOUT = 300  # seconds, whole run (about 10 s when it passes; each wait has its own 60 s limit)


def fetch(name: str) -> Path:
    dest = CACHE / name
    if not dest.exists():
        print(f"downloading {name}")
        part = CACHE / (name + ".part")
        try:
            with urllib.request.urlopen(BASE + name, timeout=60) as r, part.open("wb") as f:
                shutil.copyfileobj(r, f)
        except (urllib.error.URLError, OSError) as e:
            part.unlink(missing_ok=True)
            sys.exit(f"download of {BASE + name} failed: {e}")
        part.rename(dest)
    return dest


def run_cli(cmd, records: Path):
    """Run the CLI in its own process group, records on stdout to `records`; killed whole (qemu too) on timeout. Returns rc (124 on timeout)."""
    with records.open("w") as f:
        proc = subprocess.Popen(cmd, stdout=f, start_new_session=True)
        try:
            return proc.wait(timeout=TIMEOUT)
        except subprocess.TimeoutExpired:
            os.killpg(proc.pid, signal.SIGKILL)
            proc.wait()
            return 124
        except BaseException:  # Ctrl-C does not reach the new session: kill qemu ourselves
            os.killpg(proc.pid, signal.SIGKILL)
            proc.wait()
            raise


def _json(line: str) -> dict:
    try:
        return json.loads(line)
    except ValueError:
        return {}


def failure(name: str, rc: int, records: Path, run: Path) -> None:
    """Name the failing step, its error, the log and the last screenshot (stderr)."""
    recs = list(map(_json, records.read_text().splitlines() if records.exists() else []))
    bad = next((r for r in recs if r.get("ok") is False), None) or next((r for r in recs if r.get("type") == "end"), {})
    step = bad.get("text") or (f"(whole run exceeded {TIMEOUT} s)" if rc == 124 else f"(no failed step recorded: the CLI exited with {rc}, see the log)")
    shot = run / "fail/last.png"
    print(f"FAIL {name} (exit {rc})\n  failed step: {step}\n  error: {bad.get('error') or '-'}\n  log: {run}/log.txt\n"
          f"  last screenshot: {shot if shot.exists() else 'none'}\n  report: {run}/report.html, records: {records}", file=sys.stderr)


def install() -> Path:
    """Idempotent. Refuses (exit 1, nothing unpacked or run) when an archive does not match the release's checksum file."""
    CACHE.mkdir(parents=True, exist_ok=True)
    sums = {}
    for line in fetch(CHECKSUMS).read_text().splitlines():
        if not line.startswith("#") and line.strip():
            h, n = line.split(None, 1)
            sums[n.lstrip("*").strip()] = h
    marker = CACHE / "unpacked/.ok"
    ok = []
    for name in ASSETS:
        path = fetch(name)
        h = hashlib.sha256(path.read_bytes()).hexdigest()
        if h != sums.get(name):
            marker.unlink(missing_ok=True)
            path.unlink()  # never keep a bad archive: the next run downloads it again
            sys.exit(f"CHECKSUM MISMATCH for {path}\n  expected {sums.get(name)}\n  actual   {h}\narchive deleted, refusing to run it; re-run to download it again")
        ok.append(h)
    if not (marker.exists() and marker.read_text() == "\n".join(ok)):
        shutil.rmtree(CACHE / "unpacked", ignore_errors=True)
        for name in ASSETS:
            with tarfile.open(CACHE / name) as t:
                t.extractall(CACHE / "unpacked", filter="data")
        marker.write_text("\n".join(ok))
        print(f"unpacked to {UNPACKED}")
    return UNPACKED


def sd_image(out: Path) -> Path:
    """Fresh SD image from dev/sd/, or EMU_SD_SEED (e.g. a simulator run's SD), with the CLI's `sd` command (stock
    2050 MiB card with 32 KiB clusters)."""
    img = out / "sd.img"
    cli = str(UNPACKED / "bin/eink-qemu")
    img.unlink(missing_ok=True)
    subprocess.run([cli, "sd", "new", str(img)], check=True, stdout=subprocess.DEVNULL)
    for p in sorted(Path(os.environ.get("EMU_SD_SEED") or ROOT / "dev/sd").iterdir()):
        subprocess.run([cli, "sd", "put", str(img), str(p)], check=True, stdout=subprocess.DEVNULL)  # hidden .crosspoint included
    return img


def reader_hub(img: Path, out: Path) -> list:
    """With READER_HUB_URL and READER_HUB_TOKEN set (a URL the guest reaches: the host's 127.0.0.1 is 10.0.2.2
    through the NAT), the card gets /.reader-hub/config.json and eink-qemu's open network PICSimLabWifi saved,
    and the run gets Wi-Fi and the host's clock (the state's sync times are real ones). Returns CLI args.
    eink-qemu 0.9.3's Wi-Fi model keeps writing beacons into the RX buffers the driver freed when Wi-Fi went
    off (hw/misc/esp32s3_wifi.c, Esp32_sendFrame): the heap breaks seconds after a sync, so put syncs last."""
    cli = str(UNPACKED / "bin/eink-qemu")
    url, token = os.environ.get("READER_HUB_URL"), os.environ.get("READER_HUB_TOKEN")
    if not (url and token):
        return []
    files = {".reader-hub/config.json": {"url": url, "token": token},
             ".crosspoint/wifi.json": {"lastConnectedSsid": "PICSimLabWifi",
                                       "credentials": [{"ssid": "PICSimLabWifi", "password": ""}]}}
    for name, content in files.items():
        f = out / "rhub" / Path(name).name
        f.parent.mkdir(exist_ok=True)
        f.write_text(json.dumps(content))
        subprocess.run([cli, "sd", "put", "--to", "/" + str(Path(name).parent), str(img), str(f)], check=True,
                       stdout=subprocess.DEVNULL)
    return ["--wifi", "--rtc", "now"]


def need_build():
    if not (BUILD / "firmware.bin").exists():
        sys.exit(f"{BUILD}/firmware.bin missing: build it first (`mise run build`, or `mise run build-tls` for .pio/build-tls)")


def window():
    install(); need_build()
    out = OUT / "window"
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    flash = out / "flash.bin"
    subprocess.run([str(UNPACKED / "bin/eink-qemu"), "flash", "--machine", "x4pro", str(BUILD), str(flash)], check=True)
    sys.exit(subprocess.call(["sh", str(UNPACKED / "eink-qemu/run.sh"), str(flash), str(sd_image(out))]))


def smoke(steps: Path):
    install(); need_build()
    if not steps.is_file():
        sys.exit(f"steps file not found: {steps}")
    out = OUT / steps.stem
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    # the CLI's own run directory is `out`: log.txt, shots/*.png, heaps/, run.jsonl, report.html
    img = sd_image(out)
    cmd = [str(UNPACKED / "bin/eink-qemu"), "run", str(BUILD), "--machine", "x4pro", "--sd", str(img),
           "--out", str(out / "run"), "--script", str(steps), "--quiet", *reader_hub(img, out),
           *os.environ.get("EMU_ARGS", "").split()]  # more CLI options, e.g. --no-crash-check
    rc = run_cli(cmd, out / "records.jsonl")
    (out / "sd.img").unlink(missing_ok=True)  # 2 GiB sparse, not worth keeping
    run = out / "run"
    if rc == 0:
        recs = [json.loads(l) for l in (out / "records.jsonl").read_text().splitlines() if l.startswith("{")]
        home = re.search(r"^\[(\d+)\].*Entering activity: Home", (run / "log.txt").read_text(), re.M)
        boot = next(r["boot_s"] for r in recs if r.get("step") == "ready")
        heaps = ", ".join(f"{r['name']} free={r['free']} dram_free={r['dram_free']}" for r in recs if r.get("step") == "heap")
        print(f"boot: Home at firmware {home and home[1]} ms (emulated), {boot} s host; heap: {heaps}")
        print(f"PASS {steps.stem}: log {run}/log.txt, report {run}/report.html, screenshots {sorted(str(p) for p in (run / 'shots').glob('*.png'))}")
    else:
        failure(steps.stem, rc, out / "records.jsonl", run)
    return rc


def compare(base: Path):
    """Boot time, heap and screens of <base build dir> (a copy of an earlier .pio/build/x4pro) against the current build."""
    install(); need_build()
    out = OUT / "compare"
    shutil.rmtree(out, ignore_errors=True)
    out.mkdir(parents=True)
    cmd = [str(UNPACKED / "bin/eink-qemu"), "compare", str(base), str(BUILD), "--machine", "x4pro", "--sd", str(sd_image(out)),
           "--script", str(ROOT / "dev/emu-steps/smoke.txt"), "--names", "base,new", "--out", str(out / "run"), "--quiet"]
    rc = run_cli(cmd, out / "records.jsonl")
    (out / "sd.img").unlink(missing_ok=True)
    if rc == 0:
        print(f"DONE compare: {out}/run/compare.md, {out}/run/report.html")
    else:
        failed = False
        for side in ("base", "new"):
            d = out / "run" / side
            jl = d / "run.jsonl"
            if jl.exists() and any(r.get("ok") is False for r in map(_json, jl.read_text().splitlines())):
                failure(f"compare {side}", rc, jl, d)
                failed = True
        if not failed:
            failure("compare", rc, out / "records.jsonl", out / "run")
    return rc


if __name__ == "__main__":
    if sys.argv[1:2] == ["install"]:
        install()
    elif sys.argv[1:2] == ["window"]:
        window()
    elif sys.argv[1:2] == ["smoke"] and len(sys.argv) == 3:
        sys.exit(smoke(Path(sys.argv[2])))
    elif sys.argv[1:2] == ["compare"] and len(sys.argv) == 3:
        sys.exit(compare(Path(sys.argv[2])))
    else:
        sys.exit(__doc__)
