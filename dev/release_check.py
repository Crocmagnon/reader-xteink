"""Release checks run by .github/workflows/reader-xteink-release.yml (Python stdlib only).

  release_check.py version <version> <latest-or-empty>
      exit 0 iff <version> is YYYY.M.N and greater than <latest> (an xteink-* tag or a bare version).
  release_check.py image <firmware.bin> <partitions.csv>
      exit 0 iff the image fits in app0 and carries the x4pro board tag (src/network/FirmwareBoardTag.h).
"""

import csv
import os
import re
import sys

VERSION_RE = re.compile(r"[0-9]{4}\.(?:[1-9]|1[0-2])\.[1-9][0-9]*", re.ASCII)
BOARD_TAG = b"CROSSPOINT-BOARD-V1:x4pro;"


def check_version(version, latest):
    if not VERSION_RE.fullmatch(version):
        print(f"version {version!r} is not YYYY.M.N", file=sys.stderr)
        return False
    latest = latest.removeprefix("xteink-")
    if latest and tuple(map(int, version.split("."))) <= tuple(map(int, latest.split("."))):
        print(f"version {version} is not greater than the latest release {latest}", file=sys.stderr)
        return False
    return True


def app0_size(partitions):
    with open(partitions, newline="") as f:
        for row in csv.reader(f):
            if row and row[0].strip() == "app0":
                return int(row[4].strip(), 0)
    raise SystemExit(f"no app0 partition in {partitions}")


def check_image(image, partitions):
    size, limit = os.path.getsize(image), app0_size(partitions)
    if size > limit:
        print(f"image is {size} bytes, app0 holds {limit}", file=sys.stderr)
        return False
    with open(image, "rb") as f:
        if BOARD_TAG not in f.read():
            print(f"image lacks the board tag {BOARD_TAG.decode()}", file=sys.stderr)
            return False
    print(f"image ok: {size} of {limit} bytes, board tag present")
    return True


if __name__ == "__main__":
    args = sys.argv[1:]
    if len(args) == 3 and args[0] == "version":
        sys.exit(0 if check_version(args[1], args[2]) else 1)
    if len(args) == 3 and args[0] == "image":
        sys.exit(0 if check_image(args[1], args[2]) else 1)
    sys.exit(__doc__)
