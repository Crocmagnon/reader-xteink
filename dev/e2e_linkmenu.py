#!/usr/bin/env python3
"""Link screen end to end on the simulator against reader-hub's local stack (READER_HUB_REPO, default
~/Projects/github.com/Crocmagnon/reader-hub): tap a web link in a book, the screen shows the QR code and
"Add to Readeck", the link is queued, the next sync saves it, the bookmark exists in the stack's Readeck.
  mise run e2e-linkmenu
Starts the stack if it is not running and stops it at the end only then.
links-test.epub is generated for the stack's articles URL (random port) into a copy of dev/sd/, not into
dev/sd/ itself: other scenarios assume that card holds one book.
"""
import json, os, shutil, subprocess, sys, time, uuid, zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "dev"))
import e2e_readerhub as hub  # noqa: E402  stack helpers
from e2e_readerhub import stack  # noqa: E402

CH1 = """<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE html>
<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head><title>One</title></head><body>
<h1>Links</h1>
<p>Read the <a href="{web}">orchard article</a> online.</p>
<p>Then go to the <a href="ch2.xhtml">second chapter</a> of this book.</p>
<p>A note<a epub:type="noteref" href="ch2.xhtml#n1">1</a> and a dead link <a href="{dead}">elsewhere</a>.</p>
</body></html>
"""
CH2 = """<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE html>
<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head><title>Two</title></head><body>
<h1>Second chapter</h1><p>You arrived here.</p>
<aside epub:type="footnote" id="n1"><p>1. The note.</p></aside>
</body></html>
"""
NAV = """<?xml version="1.0" encoding="utf-8"?>
<!DOCTYPE html>
<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops"><head><title>Links</title></head>
<body><nav epub:type="toc"><ol><li><a href="ch1.xhtml">One</a></li><li><a href="ch2.xhtml">Two</a></li></ol></nav></body></html>
"""
OPF = """<?xml version="1.0" encoding="utf-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">urn:uuid:5d0e1b0c-3b1e-4a64-9a35-0f6c2f1d7a01</dc:identifier>
<dc:title>Links test</dc:title><dc:creator>Dev</dc:creator><dc:language>en</dc:language>
<meta property="dcterms:modified">2026-01-01T00:00:00Z</meta></metadata>
<manifest><item id="ch1" href="ch1.xhtml" media-type="application/xhtml+xml"/>
<item id="ch2" href="ch2.xhtml" media-type="application/xhtml+xml"/>
<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/></manifest>
<spine><itemref idref="ch1"/><itemref idref="ch2"/></spine></package>
"""
CONTAINER = """<?xml version="1.0" encoding="utf-8"?>
<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>
<rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>
"""


def make_epub(out, web, dead):
    with zipfile.ZipFile(out, "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr(zipfile.ZipInfo("mimetype"), "application/epub+zip", zipfile.ZIP_STORED)
        z.writestr("META-INF/container.xml", CONTAINER)
        z.writestr("OEBPS/content.opf", OPF)
        z.writestr("OEBPS/nav.xhtml", NAV)
        z.writestr("OEBPS/ch1.xhtml", CH1.format(web=web, dead=dead))
        z.writestr("OEBPS/ch2.xhtml", CH2)


def run(env):
    marker = uuid.uuid4().hex[:8]
    web = f"{env['ARTICLES_URL']}/orchard.html?link-menu={marker}"
    dead = f"{env['ARTICLES_URL']}/missing-{marker}.html"
    seed = ROOT / "dev/out/seed-linkmenu"
    shutil.rmtree(seed, ignore_errors=True)
    shutil.copytree(ROOT / "dev/sd", seed)
    make_epub(seed / "links-test.epub", web, dead)
    landscape = ROOT / "dev/out/seed-linkmenu-landscape"
    shutil.rmtree(landscape, ignore_errors=True)
    shutil.copytree(seed, landscape)
    (landscape / ".crosspoint").mkdir(exist_ok=True)
    (landscape / ".crosspoint/settings.json").write_text(json.dumps({"orientation": 1}))
    hub.sim("dev/scenarios/readerhub-link-landscape.txt", env, SIM_SD_SEED=str(landscape))
    readeck = stack.readeck_from_env(env)
    hub.sim("dev/scenarios/readerhub-link-save.txt", env, SIM_SD_SEED=str(seed))
    log = (seed.parent / "sim/readerhub-link-save/log.txt").read_text()
    before_save = log.split("link queued to save")[0]
    assert "Link kept" not in before_save, "the notice showed although nothing was saved"
    # The scenario ends on the reader-hub screen: its sync sent the queued link.
    def bookmarks():
        found, offset = [], 0
        while page := readeck._call("GET", f"?limit=100&offset={offset}")[2]:  # no public listing helper in stack.py
            found += [b for b in page if marker in b["url"]]
            offset += len(page)
        return found if len(found) == 2 else None
    found = hub.wait_for(bookmarks, f"the two Readeck bookmarks for {marker}")
    print(f"readeck: both links saved ({', '.join(b['url'] for b in found)})")
    for b in found:
        readeck.archive(b["id"])
    log = (seed.parent / "sim/readerhub-link-save/sd/.reader-hub/sync.log").read_text()
    print(log[-400:])


def main():
    started = hub.stack_up()
    try:
        run(stack.read_env())
        print("PASS e2e-linkmenu")
    finally:
        if started:
            subprocess.run([str(hub.STACK / "down.sh")], check=False, stdout=subprocess.DEVNULL)


if __name__ == "__main__":
    main()
