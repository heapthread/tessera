# Registers used (M0)

Rule: Tessera never writes a register that is not documented. M0 writes **no** hardware registers; it only reads these and writes pixels to the framebuffer they point at.

| Address (ARM11 phys) | Name | Access | Use | Source |
|---|---|---|---|---|
| 0x10400468 / 0x10400568 | PDC0/PDC1 framebuffer A address 1 | read | where to draw | 3dbrew GPU/External Registers |
| 0x10400470 / 0x10400570 | PDC0/PDC1 framebuffer format | read | bits 2:0 pixel format (0 RGBA8, 1 RGB8, 2 RGB565) | 3dbrew GPU/External Registers |
| 0x10400490 / 0x10400590 | PDC0/PDC1 framebuffer stride | read | bytes per column | 3dbrew GPU/External Registers |
| CP15 c0,c0,5 (MPIDR) | CPU ID | read | park cores 1..3 | ARM11 MPCore TRM |
| CP15 c7,c0,4 | Wait for interrupt | write | ARM9 idle loop | ARM946E-S TRM |

Assumptions to verify on hardware (not 3dbrew-confirmed here): Luma leaves the PDC block programmed with framebuffer A selected; the bottom-screen offsets mirror the top ones (3dbrew documents PDC1 at 0x10400500 with the same layout, but lists init values only for PDC0). The code refuses to draw if the format is unsupported or the stride/address looks implausible.

libctru (gfx) and GodMode9 use the same registers for screen setup; neither was consulted line-by-line for M0.
