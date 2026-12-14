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

## M1 additions (Tessera choices, unverified on hardware)

| Item | Value | Why |
|---|---|---|
| ARM9 stacks | svc top 0x08100000, irq 0x080FF000, abt 0x080FE000, und 0x080FD000 (4 KiB each) | inside ARM9 RAM, above the 0xF0000-byte image area |
| ARM9 vectors | copied to 0x00000000 (ITCM), low vectors selected | see docs/registers.md |
| ARM11 stacks | svc top 0x1FFF0000, irq 0x1FFEC000, abt 0x1FFEB000, und 0x1FFEA000 | below the 0x1FFF4000 vector page of Luma/kernel |
| ARM11 vector page | 4 KiB-aligned in the image, mapped at virtual 0 | MMU is now on (identity map) |
| PXI shared region | 0x1FFE0000, 4 KiB | in AXIWRAM, both CPUs can reach it |
| ARM11 page tables | L1 16 KiB + L2 1 KiB in .bss | `arm11/mmu.c` |
