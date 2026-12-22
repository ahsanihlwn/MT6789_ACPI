/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Stock-derived MT6789 ISP 6s Camera Subsystem (SENINF + MIPI CSI-2 D-PHY +
 * CAMSV2..7 RAW DMA + Camera I2C2/4/8 & IMP_IIC_WRAP_S) ACPI SSDT for Windows 11 ARM64
 * (ACPI\SANI000E, \_SB.CAM0 -> MtkIsp6sCamSys.sys).
 *
 * Strictly disjoint from all existing SAN I ACPI devices:
 *   - SANI0001 (\_SB.TCH0): SPI0 0x1100A000
 *   - SANI0004/0062 (\_SB.GPU0): Mali 0x13000000, DISP 0x14000000.., IRQs 333, 428..432
 *   - SANI0005 (\_SB.BAT0): PWRAP 0x10026000, I2C5 0x11017000
 *   - SANI0006 (\_SB.WCN0): BTIF 0x1100C000, ConnSys 0x18002000.., INFRACFG 0x10001000,
 *                           GPIO 0x10005000, SCPSYS 0x10006000, TOPRGU 0x10007000
 *   - SANI0007 (\_SB.WIF0): Wi-Fi WPDMA 0x18004000/0x3000, EMI 0x7E2F0000, IRQ 441
 *   - SANI0008 (\_SB.AUD0): AFE 0x11210000, SRAM 0x11212000, TOPCKGEN 0x10000000,
 *                           APMIXEDSYS 0x1000C000, I2C6 0x1101A000, IMP_C 0x1101B000, IRQ 266
 *   - SANI0009 (\_SB.MDM0): CCIF0/DPMAIF/MD_RGU, IRQs 142, 258, 259, 273
 *   - SANI000A (\_SB.USB0): MUSB20 0x11200000, T-PHY 0x11F40000, IRQ 160
 *   - SANI000B (\_SB.PWR0): DISP_PWM 0x1100E000, KEYPAD 0x10010000
 *   - SANI000D (\_SB.CPUF): CPUFreq DVFS SRAM/APMIXEDSYS slices
 *   - MTKU0001 (\_SB.UFS0): UFSHCI 0x11270000, IRQ 169
 *
 * Sources:
 *   - vendor_boot/dtb/0.dts (/soc/i2c@11eb0000..11eb2000, /soc/syscon@11eb4000,
 *     /camisp_legacy@1a000000, /camsv2_legacy@1a092000../camsv7_legacy@1a097000)
 *   - libcam.halsensor.so (MIPI_RX_ANA 0x11C80000/0x10000, SENINF 0x1A004000..0x1A00BFFF)
 *   - Live silicon CAMPROBE v3 verified: Rear HI1333 (0x1333 @ I2C8 0x20),
 *     Front S5K4HAYX (0x48AB @ I2C4 0x10), SCPSYS POWER_DOMAIN_CAM + CAMSYS/SENINF/CAMSV2.
 */
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkCAM0 ", 1)
{
    Scope (\_SB)
    {
        Device (CAM0)
        {
            Name (_HID, "SANI000E")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                /* 0: Camera I2C2 Controller (0x11EB0000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x11EB0000, 0x00001000)
                /* 1: Camera I2C4 Controller — Front S5K4HAYX @ 0x10 (0x11EB1000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x11EB1000, 0x00001000)
                /* 2: Camera I2C8 Controller — Rear HI1333 @ 0x20 (0x11EB2000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x11EB2000, 0x00001000)
                /* 3: IMP_IIC_WRAP_S Clock Gates (0x11EB4000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x11EB4000, 0x00001000)
                /* 4: MIPI_RX_ANA CSI0/1/2 D-PHY & Analog Front-End (0x11C80000, 64 KiB) */
                Memory32Fixed (ReadWrite, 0x11C80000, 0x00010000)
                /* 5: CAMSYS_MAIN (CG 0x0000, SMI_LARB13/14 0x1000/0x2000, SENINF 0x4000..0xBFFF, SUB_COMM 0xC000..0xDFFF) */
                Memory32Fixed (ReadWrite, 0x1A000000, 0x00010000)
                /* 6: CAMSV2..7 MIPI CSI-2 Direct RAW DMA Engines (0x1A092000, 24 KiB) */
                Memory32Fixed (ReadWrite, 0x1A092000, 0x00006000)
                /* 0: SENINF_TOP IRQ: GIC SPI 351 (0x15F) + 32 = INTID 383 (Level High) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 383 }
                /* 1: CAMSV2 IRQ: GIC SPI 359 (0x167) + 32 = INTID 391 (Level High) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 391 }
                /* 2: CAMSV3 IRQ: GIC SPI 360 (0x168) + 32 = INTID 392 (Level High) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 392 }
            })
        }
    }
}
