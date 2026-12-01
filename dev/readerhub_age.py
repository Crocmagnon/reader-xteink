#!/usr/bin/env python3
"""Moves the last successful sync of a reader-hub state file back in time, for sleep-sync scenarios.

dev/readerhub_age.py <sd dir> <seconds>: lastSyncTime -= seconds, checksum rewritten
(layout: lib/ReaderHub/Persistence.cpp, writeState: magic, version, lastSyncTime i64 LE, ...,
FNV-1a 32 over everything before the trailing checksum)."""
import struct
import sys
from pathlib import Path


def fnv1a(data: bytes) -> int:
    h = 2166136261
    for b in data:
        h = ((h ^ b) * 16777619) & 0xFFFFFFFF
    return h


path = Path(sys.argv[1]) / ".reader-hub/state.bin"
data = bytearray(path.read_bytes())
(last,) = struct.unpack_from("<q", data, 8)
struct.pack_into("<q", data, 8, last - int(sys.argv[2]))
struct.pack_into("<I", data, len(data) - 4, fnv1a(data[:-4]))
path.write_bytes(data)
print(f"lastSyncTime {last} -> {last - int(sys.argv[2])}")
