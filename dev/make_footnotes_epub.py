#!/usr/bin/env python3
"""Makes the SD seed of the footnotes scenario: a copy of dev/sd/ plus footnotes.epub, an EPUB 3 with every kind of
note reference the footnote popup handles (and a lone number that must jump), in dev/out/seed-footnotes/. Not kept in
dev/sd/, whose single book the other scenarios assume. Run by `mise run sim-footnotes`; needs Pillow for the note image.
"""
import io
import shutil
import zipfile
from pathlib import Path

from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
SEED = ROOT / "dev/out/seed-footnotes"
OUT = SEED / "footnotes.epub"

HEAD = ('<?xml version="1.0" encoding="UTF-8"?>\n<!DOCTYPE html>\n'
        '<html xmlns="http://www.w3.org/1999/xhtml" xmlns:epub="http://www.idpf.org/2007/ops">'
        '<head><title>{t}</title></head><body>')
TAIL = "</body></html>"

LONG_NOTE = " ".join(
    f"Sentence {i} of the long note keeps running so that the popup needs a second page to show it all."
    for i in range(1, 5)
)

CHAP1 = HEAD.format(t="Chapter One") + f"""
<h1>Chapter One</h1>
<p>First reference<a epub:type="noteref" role="doc-noteref" href="notes.xhtml#n1">1</a> sits in a paragraph with a non&#160;breaking space.</p>
<p>Second reference<a epub:type="noteref" href="#n2">2</a> points inside this file.</p>
<p>Third reference<a epub:type="noteref" href="notes.xhtml#n3">3</a> opens a long note.</p>
<p>Fourth reference<a epub:type="noteref" href="notes.xhtml#n4">4</a> opens a note with an image.</p>
<p>Fifth reference<a epub:type="noteref" href="endnotes.xhtml#e1">5</a> opens an endnote.</p>
<p>An <a href="chap2.xhtml#c2">ordinary link</a> to the next chapter.</p>
<aside epub:type="footnote" role="doc-footnote" id="n2"><p>p.&#160;12 Betanote same file.</p></aside>
<p id="t1"><a href="chap2.xhtml#t1-call">7</a>. Target of a lone number.</p>
""" + TAIL

CHAP2 = HEAD.format(t="Chapter Two") + """
<h1 id="c2">Chapter Two</h1>
<p>Arrived by an ordinary link.</p>
<p>Sixth reference<a href="chap2.xhtml#u1" id="u1-call">6</a> has no markup.</p>
<p><a href="chap1.xhtml#t1" id="t1-call">7</a></p>
<div id="u1"><p><a href="chap2.xhtml#u1-call">6</a>- Untaggednote without markup.</p></div>
""" + TAIL

NOTES = HEAD.format(t="Notes") + f"""
<section epub:type="footnotes"><h2>Notes</h2>
<aside epub:type="footnote" role="doc-footnote" id="n1"><p><a epub:type="referrer" role="doc-backlink" href="chap1.xhtml">1</a>. Alphanote the first note.</p></aside>
<aside epub:type="footnote" role="doc-footnote" id="n3"><p>Gammanote. {LONG_NOTE}</p></aside>
<aside epub:type="footnote" role="doc-footnote" id="n4"><p>Deltanote with a picture.</p><p><img src="images/pic.jpg" alt="pic"/></p></aside>
</section>
""" + TAIL

ENDNOTES = HEAD.format(t="Endnotes") + """
<section epub:type="endnotes"><h2>Endnotes</h2>
<aside epub:type="endnote" role="doc-endnote" id="e1"><p>Endnotetext stays shown in the flow.</p></aside>
</section>
""" + TAIL

NAV = HEAD.format(t="Contents") + """
<nav epub:type="toc"><ol><li><a href="chap1.xhtml">Chapter One</a></li><li><a href="chap2.xhtml">Chapter Two</a></li>
<li><a href="endnotes.xhtml">Endnotes</a></li></ol></nav>
""" + TAIL

OPF = """<?xml version="1.0" encoding="UTF-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">footnotes-test</dc:identifier>
<dc:title>Footnotes</dc:title><dc:language>en</dc:language><meta property="dcterms:modified">2026-12-19T00:00:00Z</meta></metadata>
<manifest>
<item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>
<item id="ncx" href="toc.ncx" media-type="application/x-dtbncx+xml"/>
<item id="c1" href="chap1.xhtml" media-type="application/xhtml+xml"/>
<item id="c2" href="chap2.xhtml" media-type="application/xhtml+xml"/>
<item id="nt" href="notes.xhtml" media-type="application/xhtml+xml"/>
<item id="en" href="endnotes.xhtml" media-type="application/xhtml+xml"/>
<item id="pic" href="images/pic.jpg" media-type="image/jpeg"/>
</manifest>
<spine toc="ncx"><itemref idref="c1"/><itemref idref="c2"/><itemref idref="nt"/><itemref idref="en"/></spine>
</package>
"""

NCX = """<?xml version="1.0" encoding="UTF-8"?>
<ncx xmlns="http://www.daisy.org/z3986/2005/ncx/" version="2005-1"><head><meta name="dtb:uid" content="footnotes-test"/></head>
<docTitle><text>Footnotes</text></docTitle><navMap>
<navPoint id="n1" playOrder="1"><navLabel><text>Chapter One</text></navLabel><content src="chap1.xhtml"/></navPoint>
<navPoint id="n2" playOrder="2"><navLabel><text>Chapter Two</text></navLabel><content src="chap2.xhtml"/></navPoint>
<navPoint id="n3" playOrder="3"><navLabel><text>Endnotes</text></navLabel><content src="endnotes.xhtml"/></navPoint>
</navMap></ncx>
"""

CONTAINER = """<?xml version="1.0"?>
<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>
<rootfile full-path="OEBPS/content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>
"""


def jpeg() -> bytes:
    img = Image.new("L", (160, 90))
    img.putdata([(x * 255 // 159 + y * 3) % 256 for y in range(90) for x in range(160)])
    buf = io.BytesIO()
    img.save(buf, "JPEG", quality=85)
    return buf.getvalue()


def main() -> None:
    shutil.rmtree(SEED, ignore_errors=True)
    shutil.copytree(ROOT / "dev/sd", SEED)
    with zipfile.ZipFile(OUT, "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype", (2026, 12, 19, 0, 0, 0)), "application/epub+zip")
        for name, data in [
            ("META-INF/container.xml", CONTAINER), ("OEBPS/content.opf", OPF), ("OEBPS/toc.ncx", NCX),
            ("OEBPS/nav.xhtml", NAV), ("OEBPS/chap1.xhtml", CHAP1), ("OEBPS/chap2.xhtml", CHAP2),
            ("OEBPS/notes.xhtml", NOTES), ("OEBPS/endnotes.xhtml", ENDNOTES),
            ("OEBPS/images/pic.jpg", jpeg()),
        ]:
            info = zipfile.ZipInfo(name, (2026, 12, 19, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            z.writestr(info, data)
    print(f"wrote {OUT}")


if __name__ == "__main__":
    main()
