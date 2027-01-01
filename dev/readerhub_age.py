#!/usr/bin/env python3
"""Moves the last successful sync of a reader-hub state file back in time, for sleep-sync scenarios.
With `attempt`, sets the date of the last attempt instead, to <seconds> before now, for the sync at a book's opening.

dev/readerhub_age.py <sd dir> <seconds> [attempt]: lastSyncTime -= seconds, checksum rewritten
(layout: lib/ReaderHub/Persistence.cpp, writeState: magic, version, lastSyncTime i64 LE, ...,
FNV-1a 32 over everything before the trailing checksum)."""
import struct
import sys
import time
from pathlib import Path


def fnv1a(data: bytes) -> int:
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


path = Path(sys.argv[1]) / ".reader-hub/state.bin"
data = bytearray(path.read_bytes())
if sys.argv[3:] == ["attempt"]:
    # After lastSyncTime: the outcome, a u32 length and its bytes, then lastAttemptTime.
    offset = 20 + struct.unpack_from("<I", data, 16)[0]
    new = int(time.time()) - int(sys.argv[2])
else:
    offset = 8
    new = struct.unpack_from("<q", data, offset)[0] - int(sys.argv[2])
(last,) = struct.unpack_from("<q", data, offset)
struct.pack_into("<q", data, offset, new)
struct.pack_into("<I", data, len(data) - 4, fnv1a(data[:-4]))
path.write_bytes(data)
print(f"{'lastAttemptTime' if sys.argv[3:] else 'lastSyncTime'} {last} -> {new}")
