# Memory map (M0)

Hardware facts from 3dbrew "Memory layout": ARM9 internal RAM 0x08000000 (1 MiB), VRAM 0x18000000 (6 MiB), AXIWRAM 0x1FF80000 (512 KiB), FCRAM 0x20000000, ARM11 exception vector page at 0x1FFF4000.

Tessera choices (**unverified on hardware**, may need adjusting if Luma's firmlaunch conflicts):

| Item | Value | Why |
|---|---|---|
| ARM9 load/entry | 0x08000000 | base of ARM9 RAM |
| ARM9 stack top | 0x08100000 | end of ARM9 RAM |
| ARM11 load/entry | 0x1FF80000 | base of AXIWRAM |
| ARM11 stack top | 0x1FFF0000 | below the vector page at 0x1FFF4000 |

FIRM section copy method is 2 (CPU copy). The RSA signature is zeroed (payload chainload does not check it). No MMU or caches are touched; if pixels appear stale on hardware, a data-cache clean is the first thing to add.
