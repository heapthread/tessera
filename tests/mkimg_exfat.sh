#!/bin/sh
# Builds a 200 MiB MBR (type 0x07) + exFAT image for tests/fat_test.c using the real exfatprogs/exfat-fuse tools via a loop mount.
# Needs root, /dev/fuse, losetup, exfatprogs, exfat-fuse. Exits 77 when it cannot (callers treat that as "skip").
set -e
out=${1:-build/test_exfat.img}
for c in mkfs.exfat mount.exfat-fuse losetup python3; do command -v $c >/dev/null || { echo "skip: $c missing"; exit 77; }; done
[ -e /dev/fuse ] || { echo "skip: no /dev/fuse"; exit 77; }
mkdir -p "$(dirname "$out")"
t=$(mktemp -d)
truncate -s 200M "$t/part.img"
mkfs.exfat -L TESSERA "$t/part.img" >/dev/null
L=$(losetup -f --show "$t/part.img") || { echo "skip: no loop device"; exit 77; }
mkdir "$t/m"
mount.exfat-fuse "$L" "$t/m" || { losetup -d "$L"; echo "skip: fuse mount failed"; exit 77; }
cleanup() { umount "$t/m" 2>/dev/null || true; losetup -d "$L" 2>/dev/null || true; }
trap cleanup EXIT
python3 - "$t/m" <<'PY'
import sys, os
m = sys.argv[1]
def pat(n): return bytes((((i * 7) ^ (i >> 8)) & 255) for i in range(n))
open(m + "/big.bin", "wb").write(pat(3000017))
open(m + "/lower.bin", "wb").write(b"x")
open(m + "/A Long File Name With Spaces.txt", "wb").write(b"long\n")
os.mkdir(m + "/Nintendo 3DS"); os.mkdir(m + "/Nintendo 3DS/sub")
open(m + "/Nintendo 3DS/sub/deep.txt", "wb").write(b"hello\n")
os.mkdir(m + "/many")
for i in range(300):
    open(m + "/many/file_%03d_with_a_fairly_long_name_to_use_many_directory_entries.txt" % i, "wb").write(b"%d\n" % i)
os.mkdir(m + "/pad")
for i in range(100): open(m + "/pad/p%03d" % i, "wb").write(b"p" * 100000)
for i in range(1, 100, 2): os.remove(m + "/pad/p%03d" % i)
open(m + "/frag.bin", "wb").write(pat(5000011))          # lands in the holes: fragmented, FAT chain required
PY
sync
umount "$t/m"; losetup -d "$L"; trap - EXIT
python3 - "$t/part.img" "$out" <<'PY'
import sys, struct
part = open(sys.argv[1], "rb").read()
mbr = bytearray(512)
mbr[446 + 4] = 0x07
struct.pack_into("<II", mbr, 446 + 8, 2048, len(part) // 512)
mbr[510:512] = b"\x55\xAA"
img = bytearray(bytes(mbr) + b"\0" * (2048 * 512 - 512) + part)
# exFAT stores its own PartitionOffset; mkfs leaves it 0 which readers ignore. Our reader uses the MBR start.
open(sys.argv[2], "wb").write(img)
PY
rm -rf "$t"
