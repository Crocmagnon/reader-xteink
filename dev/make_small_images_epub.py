#!/usr/bin/env python3
"""Makes the SD seed of the small-images emulator steps: small-images.epub alone, in dev/out/seed-small-images/. Six
pages: text, a small separator, text, text, a separator and a large image, text. Run by `mise run emu-small-images`;
needs Pillow.
"""
import io
import shutil
import zipfile
from pathlib import Path

from PIL import Image, ImageDraw

SEED = Path(__file__).resolve().parent.parent / "dev/out/seed-small-images"
TEXT = "<p>" + "Smooth curves show the anti-aliasing of the text on this page. " * 3 + "</p>"
SEPARATOR = '<p style="text-align:center"><img src="separator.png" alt=""/></p>'
LARGE = '<p><img src="large.png" alt=""/></p>'
PAGES = [TEXT, TEXT + SEPARATOR + TEXT, TEXT, TEXT, TEXT + SEPARATOR + LARGE, TEXT]


def gradient(width: int, height: int) -> bytes:
    """An ellipse shaded from black to white, on white."""
    image = Image.new("L", (width, height), 255)
    mask = Image.new("L", (width, height), 0)
    ImageDraw.Draw(mask).ellipse((0, 0, width - 1, height - 1), fill=255)
    image.paste(Image.linear_gradient("L").rotate(90).resize((width, height)), mask=mask)
    out = io.BytesIO()
    image.save(out, "PNG")
    return out.getvalue()


chapter = ('<?xml version="1.0" encoding="UTF-8"?>\n<html xmlns="http://www.w3.org/1999/xhtml"><head><title>Pages</title>'
           "</head><body>" + "".join(
               f'<div style="page-break-before:always"><h2>Page {i}</h2>{body}</div>' for i, body in enumerate(PAGES, 1))
           + "</body></html>")
nav = ('<?xml version="1.0" encoding="UTF-8"?>\n<html xmlns="http://www.w3.org/1999/xhtml" '
       'xmlns:epub="http://www.idpf.org/2007/ops"><head><title>Contents</title></head><body><nav epub:type="toc"><ol>'
       '<li><a href="chapter.xhtml">Pages</a></li></ol></nav></body></html>')
opf = """<?xml version="1.0" encoding="UTF-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">small-images</dc:identifier>
<dc:title>Small images</dc:title><dc:language>en</dc:language></metadata>
<manifest><item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>
<item id="chapter" href="chapter.xhtml" media-type="application/xhtml+xml"/>
<item id="separator" href="separator.png" media-type="image/png"/>
<item id="large" href="large.png" media-type="image/png"/></manifest>
<spine><itemref idref="chapter"/></spine></package>"""
container = """<?xml version="1.0"?>
<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>
<rootfile full-path="content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>"""

if __name__ == "__main__":  # make_highlights_epub.py imports the helpers above
    shutil.rmtree(SEED, ignore_errors=True)
    SEED.mkdir(parents=True)
    with zipfile.ZipFile(SEED / "small-images.epub", "w", zipfile.ZIP_DEFLATED) as z:
        z.writestr("mimetype", "application/epub+zip", zipfile.ZIP_STORED)
        for name, data in {"META-INF/container.xml": container, "content.opf": opf, "nav.xhtml": nav,
                           "chapter.xhtml": chapter, "separator.png": gradient(140, 37),
                           "large.png": gradient(300, 200)}.items():
            z.writestr(name, data)
    print(SEED)
