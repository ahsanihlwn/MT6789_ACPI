/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Stock-derived MT6789 (MT6789) Wi-Fi Gen4m AXI HIF ACPI SSDT
 * (ACPI\SANI0007 -> MtkWifi6631.sys).
 *
 * Strictly disjoint from SAN I 033's ACPI\SANI0006 (\_SB.WCN0), which owns
 * 0x18002000, 0x18007000, 0x180B1000, 0x180C0000, 0x180C1000, 0x180C6000,
 * and from ACPI\SANI0005 (\_SB.BAT0: 0x10026000, 0x11017000).
 *
 * Resources:
 *   0: WPDMA + DMASHDL MMIO (0x18004000, len 0x3000 -> covers 0x4000..0x6FFF)
 *   1: Wi-Fi EMI FW Regions 3 & 4 + WPDMA DMA rings (0x7E2F0000, len 0x210000 -> inside LK EMI-MPU Region 27)
 *   IRQ: Wi-Fi AXI HIF (GIC SPI 0x199 + 32 = INTID 441)
 */
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkWIF0 ", 1)
{
    Scope (\_SB)
    {
        Device (WIF0)
        {
            Name (_HID, "SANI0007")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x18004000, 0x00003000)
                Memory32Fixed (ReadWrite, 0x7E2F0000, 0x00210000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 441 }
            })
        }
    }
}
