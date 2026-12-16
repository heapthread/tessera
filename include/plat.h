/* Platform constants for the ARM11 kernel. TESSERA_QEMU builds the kernel self-test for QEMU's realview-eb-mpcore
 * (an ARM11 MPCore board) so context switching and the MMU permission model can be tested without hardware. */
#ifndef TESSERA_PLAT_H
#define TESSERA_PLAT_H

#ifdef TESSERA_QEMU
#define PLAT_NAME        "QEMU"
#define PLAT_POOL_BASE   0x04000000u    /* page pool (thread stacks etc.) */
#define PLAT_POOL_PAGES  4096u          /* 16 MiB */
#define PLAT_SO_BASE     0x00160000u    /* strongly ordered kernel pages (boot/exception stacks), after the image */
#define PLAT_SO_END      0x00170000u
#else
#define PLAT_NAME        "3DS"
/* FCRAM is 128 MiB on Old 3DS (256 MiB New 3DS). The pool sits 64 MiB in, away from the low FCRAM where the
 * bootloader may leave framebuffers or the FIRM image. 32 MiB is plenty for stacks; it is identical on both models. */
#define PLAT_POOL_PAGES  4096u          /* 16 MiB; base chosen at boot (arm11/main.c) to avoid the framebuffers */
#define PLAT_POOL_BYTES  (PLAT_POOL_PAGES * 4096u)
#define PLAT_SO_BASE     0x1FFE0000u    /* PXI shared region, SD buffer, exception stacks, boot stack */
#define PLAT_SO_END      0x1FFF4000u
#endif

#endif
