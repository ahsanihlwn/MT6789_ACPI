/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Stock-derived MT6789 (MT6789 Helio G99 Gen97 MD1) Integrated LTE Modem
 * & Dual-SIM ACPI SSDT for Windows 11 ARM64 MbbCx 1.0 driver
 * (ACPI\SANI0009 -> MtkGen97Modem.sys).
 *
 * Strictly disjoint from all existing SAN I ACPI devices:
 *   - SANI0001 (\_SB.TCH0): SPI0 0x1100A000
 *   - SANI0004/0062 (\_SB.GPU0): Mali 0x13000000, IRQs 428..432
 *   - SANI0005 (\_SB.BAT0): PWRAP 0x10026000, I2C5 0x11017000
 *   - SANI0006 (\_SB.WCN0): BTIF 0x1100C000, ConnSys 0x18002000.., INFRACFG 0x10001000,
 *                           GPIO 0x10005000, SCPSYS 0x10006000, TOPRGU 0x10007000, IRQs 222, 440
 *   - SANI0007 (\_SB.WIF0): Wi-Fi WPDMA 0x18004000/0x3000, EMI 0x7E2F0000, IRQ 441
 *   - SANI0008 (\_SB.AUD0): AFE 0x11210000, SRAM 0x11212000, TOPCKGEN 0x10000000,
 *                           APMIXEDSYS 0x1000C000, I2C6 0x1101A000, IMP_C 0x1101B000, IRQ 266
 *   - MUSB (0x11200000) / USB2 PHY (0x11F40000): untouched
 *
 * MT6366 vmodem/vsram rails, SPM SRCLKEN_O1, SCPSYS MD1 PD, and INFRACFG CCIF/DPMAIF
 * clocks are pre-configured in UEFI (MODEMACPI.EFI --arm-modem) prior to ExitBootServices.
 * LK reserved DRAM (ccci_tag_mem 0xBFDF0000 & md_mem_usage 0xDE000000) is preserved as
 * EfiReservedMemoryType by PlatformMemoryMapLib.c and mapped directly by MtkGen97Modem.sys.
 *
 * Sources: MT6789/vendor_boot/dtb/0.dts (mddriver, ccifdriver@10209000, dpmaif@10014000).
 */
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkMDM0 ", 1)
{
    Scope (\_SB)
    {
        Device (MDM0)
        {
            Name (_HID, "SANI0009")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                /* 0: AP_CCIF0 Mailbox & 512B SRAM (0x10209000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x10209000, 0x00001000)
                /* 1: MD_CCIF0 Mailbox & 512B SRAM (0x1020A000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x1020A000, 0x00001000)
                /* 2: MD1_CFG / Boot Config (0x1020E000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x1020E000, 0x00001000)
                /* 3: MD_RGU Watchdog (0x0D0CF000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x0D0CF000, 0x00001000)
                /* 4: DPMAIF v1 UL/DL Control (0x10014000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x10014000, 0x00001000)
                /* 5: DPMAIF v1 AO Config/MD (0x1022C000, 12 KiB) */
                Memory32Fixed (ReadWrite, 0x1022C000, 0x00003000)
                /* 0: AP_CCIF0 IRQ0: GIC SPI 226 (0xE2) + 32 = INTID 258 (0.dts: 0x04 Level High) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 258 }
                /* 1: AP_CCIF0 IRQ1: GIC SPI 227 (0xE3) + 32 = INTID 259 (0.dts: 0x04 Level High) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 259 }
                /* 2: MD_WDT IRQ: GIC SPI 110 (0x6E) + 32 = INTID 142 (0.dts: 0x01 Edge Rising) */
                Interrupt (ResourceConsumer, Edge, ActiveHigh, Exclusive) { 142 }
                /* 3: DPMAIF IRQ: GIC SPI 241 (0xF1) + 32 = INTID 273 (0.dts: 0x04 Level High) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 273 }
            })
        }
    }
}
