#!/usr/bin/env python3
"""Over-the-air update end to end in eink-qemu, over HTTPS, against a reader-hub stack serving a fake release
(mise run emu-ota). Usage: dev/e2e_ota.py [ok] [corrupt] [cut] [norange] [rollback]   (default: all five)

Both images are release builds (x4pro-gh_release: the dev env x4pro takes its version from platformio.ini
alone), with the version in platformio.local.ini and dev/tlstest.go's CA (as `mise run build-tls`), each in its
own .pio/build-ota-* directory. The base image boots in the emulator; the offered one is reader-hub's latest.
  ok        install 2099.1.1, it boots and marks itself valid
  corrupt   reader-hub's cached blob altered (same name): "Fichier corrompu", the base version boots again
  cut       dev/slow_proxy.py cut closes the first download at 50 %: the Range resume completes the install
  norange   the same cut, then the Range answered 200 (dev/slow_proxy.py norange): the install fails, base boots
  rollback  a build-crash-test image offered as 2099.1.2: it aborts before its first screen, the bootloader
            goes back to the base version
Environment: OTA_BASE_VERSION (default 2026.1.1); OTA_RELEASE_DIR=<dir> serves that directory's release
(reader-xteink-<version>-x4pro.bin and SHA256SUMS) instead of building 2099.1.1, to every case but rollback;
READER_HUB_REPO (default ~/Projects/github.com/Crocmagnon/reader-hub): the stack is that clone's dev/stack, which
must not be running.
platformio.local.ini is put back and the stacks and proxies stopped at the end.
"""
import hashlib, json, os, re, shutil, signal, subprocess, sys, urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
STACK = Path(os.environ.get("READER_HUB_REPO", Path.home() / "Projects/github.com/Crocmagnon/reader-hub")) / "dev/stack"
BASE = os.environ.get("OTA_BASE_VERSION", "2026.1.1")
OFFER, CRASH = "2099.1.1", "2099.1.2"
CASES = ["ok", "corrupt", "cut", "norange", "rollback"]
LOCAL_INI = ROOT / "platformio.local.ini"
TLS = ROOT / "dev/out/tls"
OUT = ROOT / "dev/out/emu"
sys.stdout.reconfigure(line_buffering=True)


def build(name, version, flags=""):
    """x4pro-gh_release at `version` with the test CA into .pio/build-ota-<name>; returns its build directory."""
    out = ROOT / f".pio/build-ota-{name}"
    LOCAL_INI.write_text(f"[crosspoint]\nversion = {version}\n")
    print(f"--- build {name} ({version})")
    env = {**os.environ, "PLATFORMIO_BUILD_DIR": str(out),
           "PLATFORMIO_BUILD_FLAGS": f"-DREADER_HUB_TEST_CA -I{TLS} {flags}".strip()}
    subprocess.run(["mise", "run", "pio", "--", "run", "-e", "x4pro-gh_release"], cwd=ROOT, env=env, check=True,
                   stdout=subprocess.DEVNULL)
    return out / "x4pro-gh_release"


def release(build_dir, version):
    """A release directory as the fork's workflow publishes it (dev/out/emu/ota-release-<version>, made again)."""
    d = OUT / f"ota-release-{version}"
    shutil.rmtree(d, ignore_errors=True)
    d.mkdir()
    name = f"reader-xteink-{version}-x4pro.bin"
    shutil.copy(build_dir / "firmware.bin", d / name)
    (d / "SHA256SUMS").write_text(f"{hashlib.sha256((d / name).read_bytes()).hexdigest()}  {name}\n")
    return d


class Stack:
    """reader-hub's stack with the release behind the fake GitHub, and dev/tlstest.go's HTTPS proxy in front of it
    (or of a dev/slow_proxy.py in front of it). Stopped on leaving, or as soon as starting it fails."""

    def __init__(self, release_dir):
        if (STACK / "run").exists():
            sys.exit(f"{STACK}/run exists: this stack is running. Use a stack of your own (READER_HUB_REPO).")
        self.release_dir = release_dir
        self.procs = []

    def __enter__(self):
        print(f"--- stack with {self.release_dir.name}")
        self.log = (OUT / "ota-proxies.log").open("a")
        try:
            subprocess.run([str(STACK / "up.sh")], check=True, stdout=subprocess.DEVNULL,
                           env={**os.environ, "FIRMWARE_RELEASE_DIR": str(self.release_dir)})
            self.env = dict(l.split("=", 1) for l in (STACK / "run/env").read_text().splitlines() if "=" in l)
        except BaseException:
            self.__exit__()
            raise
        return self

    def __exit__(self, *_):
        for p in self.procs:  # the whole group: `go run` leaves its program running otherwise
            os.killpg(p.pid, signal.SIGTERM)
            p.wait()
        self.log.close()
        subprocess.run([str(STACK / "down.sh")], check=False, stdout=subprocess.DEVNULL)

    def proxy(self, *cmd):
        """Starts a proxy that prints its URL first; returns that URL."""
        p = subprocess.Popen(cmd, cwd=ROOT, stdout=subprocess.PIPE, stderr=self.log, text=True, start_new_session=True)
        self.procs.append(p)
        return re.search(r"(https?://\S+)", p.stdout.readline())[1]

    def https(self, upstream):
        """dev/tlstest.go's HTTPS proxy; returns its URL as the guest sees it (https://10.0.2.2:<port>)."""
        return self.proxy("go", "run", "dev/tlstest.go", "proxy", upstream)

    def blob(self, sha):
        """Asks for the offer as the device does, so reader-hub caches the blob; returns the cached file."""
        req = urllib.request.Request(self.env["READER_HUB_URL"] + "/api/v1/firmware/latest?board=x4pro",
                                     headers={"Authorization": "Bearer " + self.env["READER_HUB_TOKEN"]})
        offer = json.load(urllib.request.urlopen(req))
        assert offer["sha256"] == sha, offer
        return next(p for p in (STACK / "run/hub-state").rglob("*") if p.is_file() and p.name.startswith(sha))


def emu(steps, url, token, base_build, extra=""):
    """One steps file on the base image, French UI; returns the boot lines (slot, state, version) in order."""
    seed = OUT / "ota-seed"
    shutil.rmtree(seed, ignore_errors=True)
    shutil.copytree(ROOT / "dev/sd", seed)
    (seed / ".crosspoint").mkdir(exist_ok=True)
    (seed / ".crosspoint/settings.json").write_text(json.dumps({"language": "FR"}))
    print(f"--- {Path(steps).stem}")
    subprocess.run([sys.executable, "dev/emu.py", "smoke", steps], cwd=ROOT, check=True,
                   env={**os.environ, "EMU_BUILD": str(base_build), "EMU_SD_SEED": str(seed), "EMU_ARGS": extra,
                        "READER_HUB_URL": url, "READER_HUB_TOKEN": token})
    log = (OUT / Path(steps).stem / "run/log.txt").read_text(errors="replace")
    for line in re.findall(r"\[RHUB\].*(?:heap|firmware download).*", log):
        print("  " + line)
    boots = re.findall(r"Boot slot (\S+), state (\S+), version (\S+)", log)
    print("  boots: " + "; ".join(" ".join(b) for b in boots))
    return boots


def main(cases):
    saved = LOCAL_INI.read_text() if LOCAL_INI.exists() else None
    OUT.mkdir(parents=True, exist_ok=True)
    (OUT / "ota-proxies.log").unlink(missing_ok=True)
    try:
        if not (TLS / "reader_hub_test_ca.h").exists():
            subprocess.run(["go", "run", "dev/tlstest.go", "ca"], cwd=ROOT, check=True)
        base = build("base", BASE)
        if os.environ.get("OTA_RELEASE_DIR"):
            rel = Path(os.environ["OTA_RELEASE_DIR"]).resolve()
            offered = re.match(r"reader-xteink-(.+)-x4pro\.bin$", next(rel.glob("*.bin")).name)[1]
        else:
            rel, offered = release(build("offer", OFFER), OFFER), OFFER
        crash = release(build("crash", CRASH, "-DREADER_XTEINK_OTA_CRASH_TEST"), CRASH) if "rollback" in cases else None
    finally:
        if saved is None:
            LOCAL_INI.unlink(missing_ok=True)
        else:
            LOCAL_INI.write_text(saved)
    sha = (rel / "SHA256SUMS").read_text().split()[0]

    if {"ok", "corrupt", "cut", "norange"} & set(cases):
        with Stack(rel) as s:
            url, token = s.https(s.env["READER_HUB_URL"]), s.env["READER_HUB_TOKEN"]
            if "ok" in cases:
                boots = emu("dev/emu-steps/ota.txt", url, token, base)
                assert boots[0][2] == BASE and boots[-1] == (boots[-1][0], "pending-verify", offered), boots
            if "corrupt" in cases:
                blob = s.blob(sha)
                good = blob.read_bytes()
                bad = bytearray(good)
                bad[len(bad) // 2] ^= 0xFF
                blob.write_bytes(bad)
                try:
                    boots = emu("dev/emu-steps/ota-corrupt.txt", url, token, base)
                finally:
                    blob.write_bytes(good)
                assert len(boots) == 2 and all(b[2] == BASE for b in boots), boots
            for mode in ("cut", "norange"):
                if mode not in cases:
                    continue
                start = (OUT / "ota-proxies.log").stat().st_size
                proxied = s.https(s.proxy(sys.executable, "dev/slow_proxy.py", s.env["READER_HUB_URL"], mode))
                boots = emu(f"dev/emu-steps/ota-{mode}.txt", proxied, token, base)
                s.log.flush()
                with (OUT / "ota-proxies.log").open() as f:
                    f.seek(start)
                    proxy = re.findall(r"^(?:cut|range) .*", f.read(), re.M)
                print("  proxy: " + "; ".join(proxy))
                resumed = 206 if mode == "cut" else 200  # norange: the whole file again, refused by the sink
                assert proxy[0].startswith("cut ") and re.match(rf"range bytes=\d+-: {resumed}$", proxy[1]), proxy
                if mode == "cut":
                    assert boots[-1][1:] == ("pending-verify", offered), boots
                else:
                    assert len(boots) == 2 and all(b[2] == BASE for b in boots), boots
    if "rollback" in cases:
        with Stack(crash) as s:
            url = s.https(s.env["READER_HUB_URL"])
            # The crash image aborts: eink-qemu's crash check would end the run there.
            boots = emu("dev/emu-steps/ota-rollback.txt", url, s.env["READER_HUB_TOKEN"], base, "--no-crash-check")
            assert [b[1:] for b in boots[-2:]] == [("pending-verify", CRASH), ("valid", BASE)], boots
    print(f"PASS emu-ota {' '.join(cases)}")


if __name__ == "__main__":
    cases = sys.argv[1:] or CASES
    if not set(cases) <= set(CASES):
        sys.exit(__doc__)
    main(cases)
