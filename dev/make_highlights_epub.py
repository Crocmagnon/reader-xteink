#!/usr/bin/env python3
"""Makes the SD seed of the highlights emulator steps in dev/out/seed-highlights/: highlights.epub and its saved
highlights. Three one-page chapters: text only, a small image, a large image; on each the second paragraph is
highlighted. Run by `mise run emu-highlights`; needs Pillow.
"""
import shutil
import struct
import zipfile

from make_small_images_epub import SEED, container, gradient

SEED = SEED.with_name("seed-highlights")
BOOK = "highlights.epub"
PLAIN = "<p>" + "Plain words of the first paragraph, without any highlight on them. " * 2 + "</p>"
MARKED = "<p>" + "Highlighted words of the second paragraph, with a gray pattern behind. " * 2 + "</p>"
CHAPTERS = ["", '<p style="text-align:center"><img src="small.png" alt=""/></p>', '<p><img src="large.png" alt=""/></p>']
HIGHLIGHT_FROM = 145  # source offset in each chapter: past the heading and the first paragraph


def std_hash(data: bytes) -> int:
    """std::hash<std::string> of the 32-bit libstdc++, which names the book's highlight file."""
    m, h = 0x5BD1E995, 0xC70F6907 ^ len(data)
    end = len(data) - len(data) % 4
    for (k,) in struct.iter_unpack("<I", data[:end]):
        k = k * m & 0xFFFFFFFF
        k = (k ^ k >> 24) * m & 0xFFFFFFFF
        h = (h * m & 0xFFFFFFFF) ^ k
    if data[end:]:
        h = (h ^ int.from_bytes(data[end:], "little")) * m & 0xFFFFFFFF
    h = (h ^ h >> 13) * m & 0xFFFFFFFF
    return h ^ h >> 15


def string(s: str) -> bytes:
    return struct.pack("<I", len(s)) + s.encode()


def clippings() -> bytes:
    """ClippingStore's format, version 4 (src/ClippingStore.cpp): one highlight per chapter, anchored by offsets."""
    out = struct.pack("<BH", 4, len(CHAPTERS)) + string("Highlights") + string("") + string("/" + BOOK)
    for spine in range(len(CHAPTERS)):
        # spine, start/end page, page count, start/end word, word count, paragraph; time, layout, offsets, revision,
        # pending upload, id, chapter title, text length
        out += struct.pack("<8H4IQ?65s48sH", spine, 0, 0, 1, 0, 0, 1, 0xFFFF, 0, 0, HIGHLIGHT_FROM, 100000, 0, False,
                           b"", b"", 0)
    return out


def xhtml(body: str) -> str:
    return ('<?xml version="1.0" encoding="UTF-8"?>\n<html xmlns="http://www.w3.org/1999/xhtml" '
            f'xmlns:epub="http://www.idpf.org/2007/ops"><head><title>Pages</title></head><body>{body}</body></html>')


ids = [f"c{i}" for i in range(1, len(CHAPTERS) + 1)]
opf = ('<?xml version="1.0" encoding="UTF-8"?>\n<package xmlns="http://www.idpf.org/2007/opf" version="3.0" '
       'unique-identifier="id"><metadata xmlns:dc="http://purl.org/dc/elements/1.1/">'
       '<dc:identifier id="id">highlights</dc:identifier><dc:title>Highlights</dc:title><dc:language>en</dc:language>'
       '</metadata><manifest><item id="nav" href="nav.xhtml" media-type="application/xhtml+xml" properties="nav"/>'
       + "".join(f'<item id="{i}" href="{i}.xhtml" media-type="application/xhtml+xml"/>' for i in ids)
       + '<item id="small" href="small.png" media-type="image/png"/>'
       '<item id="large" href="large.png" media-type="image/png"/></manifest><spine>'
       + "".join(f'<itemref idref="{i}"/>' for i in ids) + "</spine></package>")
files = {"META-INF/container.xml": container, "content.opf": opf,
         "nav.xhtml": xhtml('<nav epub:type="toc"><ol><li><a href="c1.xhtml">Pages</a></li></ol></nav>'),
         "small.png": gradient(140, 37), "large.png": gradient(300, 200)}
files |= {f"{i}.xhtml": xhtml(f"<h2>Page {n}</h2>{PLAIN}{MARKED}{image}")
          for n, (i, image) in enumerate(zip(ids, CHAPTERS), 1)}

shutil.rmtree(SEED, ignore_errors=True)
store = SEED / ".crosspoint/clippings"
store.mkdir(parents=True)
with zipfile.ZipFile(SEED / BOOK, "w", zipfile.ZIP_DEFLATED) as z:
    z.writestr("mimetype", "application/epub+zip", zipfile.ZIP_STORED)
    for name, data in files.items():
        z.writestr(name, data)
(store / f"epub_{std_hash(('/' + BOOK).encode())}.bin").write_bytes(clippings())
print(SEED)
