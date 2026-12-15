#!/bin/sh
# Builds a 102 MiB MBR + FAT32 image (type 0x0C, partition at LBA 2048) for tests/fat_test.c. Needs dosfstools, mtools, python3.
set -e
out=${1:-build/test.img}
mkdir -p "$(dirname "$out")"
t=$(mktemp -d)
python3 - "$t" <<'PY'
import sys, os
t = sys.argv[1]
open(t + "/big.bin", "wb").write(bytes((((i * 7) ^ (i >> 8)) & 255) for i in range(3000017)))
open(t + "/lower.bin", "wb").write(b"x")
open(t + "/A Long File Name With Spaces.txt", "wb").write(b"long\n")
os.mkdir(t + "/Nintendo 3DS"); os.mkdir(t + "/Nintendo 3DS/sub")
open(t + "/Nintendo 3DS/sub/deep.txt", "wb").write(b"hello\n")
PY
sz=$((64*1024*1024))
dd if=/dev/zero of="$t/part.img" bs=1M count=100 2>/dev/null
mkfs.fat -F 32 -s 2 -n TESSERA "$t/part.img" >/dev/null
export MTOOLS_SKIP_CHECK=1
for f in big.bin lower.bin "A Long File Name With Spaces.txt"; do mcopy -i "$t/part.img" "$t/$f" "::/$f"; done
mcopy -s -i "$t/part.img" "$t/Nintendo 3DS" ::/
python3 - "$t/part.img" "$out" <<'PY'
import sys, struct
part = open(sys.argv[1], "rb").read()
total = 2048 + len(part) // 512
mbr = bytearray(512)
mbr[446 + 4] = 0x0C
struct.pack_into("<II", mbr, 446 + 8, 2048, len(part) // 512)
mbr[510:512] = b"\x55\xAA"
open(sys.argv[2], "wb").write(bytes(mbr) + b"\0" * (2048 * 512 - 512) + part)
PY
rm -rf "$t"
