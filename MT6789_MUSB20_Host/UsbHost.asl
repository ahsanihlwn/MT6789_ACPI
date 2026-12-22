/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Stock-derived MT6789 (MT6789) USB2 OTG Host Controller (MUSB20 + Generic T-PHY v2)
 * ACPI SSDT for Windows 11 ARM64 KMDF 1.33 + UCX 1.6 driver
 * (ACPI\SANI000A, \_SB.USB0 -> MtkMusb20Host.sys).
 *
 * Strictly disjoint from all existing SAN I ACPI devices:
 *   - SANI0001 (\_SB.TCH0): SPI0 0x1100A000
 *   - SANI0004/0062 (\_SB.GPU0): Mali 0x13000000, IRQs 428..432
 *   - SANI0005 (\_SB.BAT0): PWRAP 0x10026000, I2C5 0x11017000 (SC89890H OTG via IOCTL)
 *   - SANI0006 (\_SB.WCN0): BTIF 0x1100C000, ConnSys 0x18002000.., INFRACFG 0x10001000,
 *                           GPIO 0x10005000, SCPSYS 0x10006000, TOPRGU 0x10007000, IRQs 222, 440
 *   - SANI0007 (\_SB.WIF0): Wi-Fi WPDMA 0x18004000/0x3000, EMI 0x7E2F0000, IRQ 441
 *   - SANI0008 (\_SB.AUD0): AFE 0x11210000, SRAM 0x11212000, TOPCKGEN 0x10000000,
 *                           APMIXEDSYS 0x1000C000, I2C6 0x1101A000, IMP_C 0x1101B000, IRQ 266
 *   - SANI0009 (\_SB.MDM0): CCIF0 0x10209000/0x1020A000, MD1_CFG 0x1020E000,
 *                           MD_RGU 0x0D0CF000, DPMAIF 0x10014000/0x1022C000, IRQs 142,258,259,273
 *
 * Sources:
 *   - MT6789/vendor_boot/dtb/0.dts (/soc/usb0@11200000, /soc/usb-phy@11f40000)
 *   - recovery-usb-resources-20261116-001..002 (GICv3 SPI 128 + 32 = INTID 160, Level High)
 */
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkUSB0 ", 1)
{
    Scope (\_SB)
    {
        Device (USB0)
        {
            Name (_HID, "SANI000A")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                /* 0: MT6789 MUSB20 + QMU Controller (0x11200000, 64 KiB) */
                Memory32Fixed (ReadWrite, 0x11200000, 0x00010000)
                /* 1: MT6789 USB2 Generic T-PHY v2 (0x11F40000, 64 KiB) */
                Memory32Fixed (ReadWrite, 0x11F40000, 0x00010000)
                /* 0: MUSB MC IRQ: GIC SPI 128 (0x80) + 32 = INTID 160 (0.dts: 0x04 Level High) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 160 }
            })
        }
    }
}
