#!/usr/bin/env python3
"""Pack ARM9/ARM11 flat binaries into an (unsigned) FIRM image.
Layout per 3dbrew "FIRM": 0x200-byte header, then section data.
Header: magic, boot priority, ARM11 entry, ARM9 entry, 0x30 reserved,
4 x 0x30 section headers (offset,addr,size,copy method,SHA-256), 0x100 signature.
The signature is left zeroed: Luma3DS/fastboot3DS payload chainloading
does not require a valid RSA signature."""
import argparse, hashlib, struct

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--arm9", required=True); ap.add_argument("--arm9-addr", required=True)
    ap.add_argument("--arm9-entry", required=True)
    ap.add_argument("--arm11", required=True); ap.add_argument("--arm11-addr", required=True)
    ap.add_argument("--arm11-entry", required=True)
    ap.add_argument("-o", "--output", required=True)
    a = ap.parse_args()
    secs = []
    for path, addr in ((a.arm11, a.arm11_addr), (a.arm9, a.arm9_addr)):
        d = open(path, "rb").read()
        d += b"\0" * (-len(d) % 0x200)
        secs.append((d, int(addr, 0)))
    hdr = bytearray(0x200)
    hdr[0:4] = b"FIRM"
    struct.pack_into("<III", hdr, 4, 0, int(a.arm11_entry, 0), int(a.arm9_entry, 0))
    off = 0x200
    for i, (d, addr) in enumerate(secs):
        struct.pack_into("<IIII", hdr, 0x40 + i * 0x30, off, addr, len(d), 2)  # 2 = CPU copy
        hdr[0x40 + i * 0x30 + 0x10: 0x40 + i * 0x30 + 0x30] = hashlib.sha256(d).digest()
        off += len(d)
    with open(a.output, "wb") as f:
        f.write(hdr)
        for d, _ in secs: f.write(d)

if __name__ == "__main__": main()
