/* Memory map constants. Source: 3dbrew "Memory layout" (Memory_map).
 * Stack/load-address choices are Tessera's own and listed in docs/memory-map.md. */
#ifndef TESSERA_HW_MEM_H
#define TESSERA_HW_MEM_H

#define ARM9_RAM_BASE    0x08000000u  /* 1 MiB ARM9-only internal memory (3dbrew) */
#define ARM9_RAM_SIZE    0x00100000u
#define VRAM_BASE        0x18000000u  /* 6 MiB (3dbrew) */
#define AXIWRAM_BASE     0x1FF80000u  /* 512 KiB (3dbrew) */
#define AXIWRAM_SIZE     0x00080000u
#define FCRAM_BASE       0x20000000u  /* 128 MiB on Old 3DS (3dbrew) */

#endif
