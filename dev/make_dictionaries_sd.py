#!/usr/bin/env python3
"""Makes the SD seeds of the dictionary scenarios: three one-chapter books (two in French, `fr-FR` and `FR`, one in
English) and two StarDict dictionaries that define the same word differently, so the definition shown names the
dictionary used. The second French book writes the word elided (l’nova). The French one also has a .syn saying that word is a form of another one, shown after it. In dev/out/seed-dictionaries/ (list reader menu, global setting "Glossaire-EN") and
dev/out/seed-dictionaries-toolbar/ (toolbar, no global setting). Not kept in dev/sd/, whose single book the other scenarios assume.
Run by `mise run sim-dictionaries`.
"""
import json
import shutil
import struct
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "dev/out"

BOOKS = {"ane": "fr-FR", "boa": "FR", "cat": "en"}
DICTIONARIES = {"Glossaire-EN": "Definition from the English glossary.",
                "Glossaire-FR": "Definition du glossaire francais."}
WORD = "nova"
IN_TEXT = {"boa": f"l’{WORD}"}  # elided: the lookup has to find WORD behind the apostrophe
BASE_FORMS = {"Glossaire-FR": ("astre", "Forme de base trouvee par le syn.")}  # sorts before WORD

CONTAINER = """<?xml version="1.0"?>
<container version="1.0" xmlns="urn:oasis:names:tc:opendocument:xmlns:container"><rootfiles>
<rootfile full-path="content.opf" media-type="application/oebps-package+xml"/></rootfiles></container>
"""


def book(path: Path, name: str, language: str) -> None:
    opf = f"""<?xml version="1.0" encoding="UTF-8"?>
<package xmlns="http://www.idpf.org/2007/opf" version="3.0" unique-identifier="id">
<metadata xmlns:dc="http://purl.org/dc/elements/1.1/"><dc:identifier id="id">dict-{name}</dc:identifier>
<dc:title>Book {name}</dc:title><dc:language>{language}</dc:language></metadata>
<manifest><item id="c" href="c.xhtml" media-type="application/xhtml+xml"/></manifest>
<spine><itemref idref="c"/></spine></package>
"""
    # The word alone on its own paragraphs: every tap position of the scenarios lands on it.
    shown = IN_TEXT.get(name, WORD)
    body = f"<p>{' '.join([shown] * (6 if shown == WORD else 5))}</p>" * 8  # one line each
    chapter = f"""<?xml version="1.0" encoding="UTF-8"?>
<html xmlns="http://www.w3.org/1999/xhtml"><head><title>{name}</title></head><body><h1>Book {name}</h1>{body}</body></html>
"""
    with zipfile.ZipFile(path, "w") as z:
        z.writestr(zipfile.ZipInfo("mimetype", (2026, 12, 30, 0, 0, 0)), "application/epub+zip")
        for entry, data in [("META-INF/container.xml", CONTAINER), ("content.opf", opf), ("c.xhtml", chapter)]:
            z.writestr(zipfile.ZipInfo(entry, (2026, 12, 30, 0, 0, 0)), data)


def dictionary(folder: Path, name: str, definition: str) -> None:
    folder.mkdir(parents=True)
    entries = [(WORD, definition)]
    if name in BASE_FORMS:
        entries.insert(0, BASE_FORMS[name])
    data = index = b""
    for headword, text in entries:
        index += headword.encode() + b"\0" + struct.pack(">II", len(data), len(text.encode()))
        data += text.encode()
    if name in BASE_FORMS:  # WORD is also a form of the first entry
        (folder / f"{name}.syn").write_bytes(WORD.encode() + b"\0" + struct.pack(">I", 0))
    (folder / f"{name}.dict").write_bytes(data)
    (folder / f"{name}.idx").write_bytes(index)
    (folder / f"{name}.ifo").write_text(
        f"StarDict's dict ifo file\nversion=2.4.2\nbookname={name}\nwordcount={len(entries)}\nidxfilesize={len(index)}\n"
        + ("synwordcount=1\n" if name in BASE_FORMS else "") + "sametypesequence=m\n")


def seed(sd: Path, menu_style: int, global_dictionary: str) -> None:
    shutil.rmtree(sd, ignore_errors=True)
    for name, language in BOOKS.items():
        sd.mkdir(parents=True, exist_ok=True)
        book(sd / f"{name}.epub", name, language)
    for name, definition in DICTIONARIES.items():
        dictionary(sd / ".dictionaries" / name, name, definition)
    (sd / ".crosspoint").mkdir()
    (sd / ".crosspoint/settings.json").write_text(
        json.dumps({"language": "FR", "dictionaryName": global_dictionary, "readerMenuStyle": menu_style}))
    print(f"wrote {sd}")


if __name__ == "__main__":
    seed(OUT / "seed-dictionaries", 0, "Glossaire-EN")
    seed(OUT / "seed-dictionaries-toolbar", 1, "")
