#!/usr/bin/env python3
"""Validate a FIRM image: magic, section bounds, SHA-256s, entrypoints inside sections."""
import hashlib, struct, sys
d = open(sys.argv[1], "rb").read()
assert d[:4] == b"FIRM", "bad magic"
_, e11, e9 = struct.unpack_from("<III", d, 4)
ranges = []
for i in range(4):
    off, addr, size, copy = struct.unpack_from("<IIII", d, 0x40 + i * 0x30)
    h = d[0x40 + i * 0x30 + 0x10: 0x40 + i * 0x30 + 0x30]
    if size == 0: continue
    assert off + size <= len(d), f"section {i} out of file"
    assert hashlib.sha256(d[off:off + size]).digest() == h, f"section {i} hash mismatch"
    print(f"section {i}: off={off:#x} addr={addr:#x} size={size:#x} copy={copy}")
    ranges.append((addr, addr + size))
for name, e in (("ARM11", e11), ("ARM9", e9)):
    assert any(a <= e < b for a, b in ranges), f"{name} entry {e:#x} not in any section"
    print(f"{name} entry {e:#x} ok")
print("OK", len(d), "bytes")
