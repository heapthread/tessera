#!/bin/sh
# Builds a small MBR + FAT32 image with the SD layout the launcher scans (tessera apps, 3DSX homebrew with and without SMDH, installed
# titles) for tests/apps_test.c. Needs dosfstools, mtools, python3. Usage: mkimg_apps.sh out.img [hello.elf]
set -e
out=${1:-build/test_apps.img}
hello=${2:-build/apps/hello.elf}
mkdir -p "$(dirname "$out")"
t=$(mktemp -d)
python3 - "$t" "$hello" <<'PY'
import sys, os, struct
t, hello = sys.argv[1], sys.argv[2]
def mk(p, data=b""):
    os.makedirs(os.path.dirname(p), exist_ok=True); open(p, "wb").write(data)
mk(t + "/tessera/apps/hello.elf", open(hello, "rb").read())
mk(t + "/tessera/apps/Zeta.ELF", b"not really an elf")
mk(t + "/tessera/apps/notes.txt", b"ignored")
mk(t + "/tessera/apps/sub/inner.elf", b"nested apps are not listed")

def tiled_icon(fn):
    out = bytearray(24 * 24 * 2)
    k = 0
    for ty in range(3):
        for tx in range(3):
            for i in range(64):
                x = (i & 1) | ((i >> 1) & 2) | ((i >> 2) & 4)
                y = ((i >> 1) & 1) | ((i >> 2) & 2) | ((i >> 3) & 4)
                struct.pack_into("<H", out, k, fn(tx * 8 + x, ty * 8 + y)); k += 2
    return bytes(out)
def smdh(name):
    b = bytearray(0x36C0)
    b[0:4] = b"SMDH"
    for lang in range(12):
        b[8 + lang * 0x200: 8 + lang * 0x200 + 0x80] = ("JP name" if lang == 0 else name).encode("utf-16-le").ljust(0x80, b"\0")
    b[0x2040:0x2040 + 0x480] = tiled_icon(lambda x, y: (x * 31 // 23) << 11 | (y * 63 // 23) << 5 | ((x ^ y) & 31))
    return bytes(b)
def x3dsx(name=None, junk=False):
    if junk: return b"garbage" * 10
    h = bytearray(0x40)
    h[0:4] = b"3DSX"
    struct.pack_into("<HH", h, 4, 44 if name else 32, 4)
    if name:
        struct.pack_into("<III", h, 0x20, 0x40, 0x36C0, 0)
        return bytes(h) + smdh(name) + b"code" * 100
    return bytes(h[:32]) + b"code" * 100
mk(t + "/3ds/Tool.3dsx", x3dsx("My Tool\nsecond line"))
mk(t + "/3ds/zz_plain.3dsx", x3dsx())
mk(t + "/3ds/broken.3dsx", x3dsx(junk=True))
mk(t + "/3ds/readme.txt", b"x")
mk(t + "/3ds/GameDir/game.3dsx", x3dsx("Game"))
mk(t + "/3ds/GameDir/data.bin", b"x")
mk(t + "/3ds/GameDir/deeper/too_deep.3dsx", x3dsx("Too deep"))
base = t + "/Nintendo 3DS/" + "0123456789abcdef0123456789abcdef" + "/" + "fedcba9876543210fedcba9876543210" + "/title"
mk(base + "/00040000/0004a000/content/00000000.app", b"ncch")
mk(base + "/00040000/0004a001/content/00000000.app", b"ncch")
os.makedirs(base + "/00040000/0004a002")                       # no content dir: not installed
mk(base + "/00040000/notatitle/content/x", b"x")                # not 8 hex digits
mk(base + "/00040002/0001b000/content/00000000.app", b"demo")
mk(base + "/0004000e/0004a000/content/00000001.app", b"update patches are not listed")
mk(t + "/Nintendo 3DS/Private/readme", b"x")
PY
dd if=/dev/zero of="$t/part.img" bs=1M count=40 2>/dev/null
mkfs.fat -F 32 -s 1 -n TESSERA "$t/part.img" >/dev/null
export MTOOLS_SKIP_CHECK=1
for d in tessera 3ds "Nintendo 3DS"; do mcopy -s -i "$t/part.img" "$t/$d" "::/"; done
python3 - "$t/part.img" "$out" <<'PY'
import sys, struct
part = open(sys.argv[1], "rb").read()
mbr = bytearray(512)
mbr[446 + 4] = 0x0C
struct.pack_into("<II", mbr, 446 + 8, 2048, len(part) // 512)
mbr[510:512] = b"\x55\xAA"
open(sys.argv[2], "wb").write(bytes(mbr) + b"\0" * (2048 * 512 - 512) + part)
PY
rm -rf "$t"
