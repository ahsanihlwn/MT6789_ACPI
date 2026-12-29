/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Stock-derived MT6789 Hardware Video Codec (VDEC + VENC) ACPI SSDT
 * for Windows 11 ARM64 (ACPI\SANI0010, \_SB.VCD0 -> MtkVcodec.sys).
 *
 * Strictly disjoint from all 16 existing SAN I P13001L ACPI devices:
 *   - SANI0001 (\_SB.TCH0): SPI0 0x1100A000
 *   - SANI0004/0062 (\_SB.GPU0): Mali 0x13000000, DISP 0x14000000.., GCE 0x10228000, IRQs 333, 428..432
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
 *   - SANI000E (\_SB.CAM0): ISP6s CamSys 0x1A000000.., CSI 0x11C80000, I2C2/4/8, IRQs 383, 391, 392
 *   - SANI000F (\_SB.POGO): UART2 0x11004000
 *   - SANI0063 (\_SB.GTH0): LVTS Thermal 0x1100B000
 *   - MSFT0101 (\_SB.TPM0): TrustKernel fTPM CRB 0x705FE000
 *   - MTKU0001 (\_SB.UFS0): UFSHCI 0x11270000, IRQ 169
 *
 * Sources:
 *   - P13001L/vendor_boot/dtb/0.dts (/soc/vdec@16000000, /soc/venc@17000000, /soc/vcu@16000000)
 *   - libvcodecdrv_v3a.so (H264_HAL_SetRegBase @ 0x868a0: 0x16000000..0x1602F000)
 *   - libvcodec_utility_v3a.so (VENC_GetHWRegBase @ 0x1d874: 0x17020000 len 0x2000)
 *   - clk-mt6789-vcodec.ko (VDEC_GCON 0x1602F000, VENC_GCON 0x17000000)
 *   - mtk-scpsys-mt6789.ko (POWER_DOMAIN_VDEC 0x10006340, POWER_DOMAIN_VENC 0x10006348)
 */
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkVCD0 ", 1)
{
    Scope (\_SB)
    {
        Device (VCD0)
        {
            Name (_HID, "SANI0010")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                /* 0: VDEC Unified Aperture (0x16000000, 192 KiB):
                 *    +0x00000 VDEC_BASE, +0x20000 VLD, +0x20800 VLD_TOP, +0x21000 MC,
                 *    +0x22000 AVC_VLD, +0x23000 AVC_MV, +0x24000 PP, +0x25000 MISC (16 KiB),
                 *    +0x29800 UFO/CRC, +0x2E000 SMI_LARB4 (ports 0..11), +0x2F000 VDEC_GCON */
                Memory32Fixed (ReadWrite, 0x16000000, 0x00030000)
                /* 1: VENC_GCON Clock Gate Controller (0x17000000, 4 KiB) */
                Memory32Fixed (ReadWrite, 0x17000000, 0x00001000)
                /* 2: SMI_LARB7 (0x17010000, 4 KiB, VENC DMA ports 0..8) */
                Memory32Fixed (ReadWrite, 0x17010000, 0x00001000)
                /* 3: VENC_SYS Single-Core Hardware Encoder (0x17020000, 8 KiB) */
                Memory32Fixed (ReadWrite, 0x17020000, 0x00002000)
                /* 0: VDEC Main IRQ: GIC SPI 458 (0x1CA) + 32 = INTID 490 (Level High) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 490 }
                /* 1: VENC Main IRQ: GIC SPI 342 (0x156) + 32 = INTID 374 (Level High) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 374 }
            })
        }
    }
}
