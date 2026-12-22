/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Stock-derived MT6789 (MT6789) ConnSys + BTIF ACPI SSDT for Windows ARM64
 * Bluetooth Extensible Transport (ACPI\SANI0006 -> MtkBt6631.sys).
 *
 * Strictly disjoint from ACPI\SANI0005 (\_SB.BAT0) which exclusively owns
 * PWRAP (0x10026000/0x1000) and I2C5 (0x11017000/0x1000), and from MUSB
 * (0x11200000) / USB2 PHY (0x11F40000).
 *
 * Sources: MT6789/vendor_boot/dtb/0.dts (consys@18002000, btif@1100c000) and
 * stock wmt_drv.ko (g_mapped_reg_table_mt6789).
 */
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MtkWCN0 ", 1)
{
    Scope (\_SB)
    {
        Device (WCN0)
        {
            Name (_HID, "SANI0006")
            Name (_UID, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                /* 0: BTIF PIO (0x1100C000) */
                Memory32Fixed (ReadWrite, 0x1100C000, 0x00001000)
                /* 1: CONSYS_MCU (0x18002000) */
                Memory32Fixed (ReadWrite, 0x18002000, 0x00001000)
                /* 2: MCU_TOP_MISC_OFF (0x18007000) */
                Memory32Fixed (ReadWrite, 0x18007000, 0x00001000)
                /* 3: CONSYS_CHIPID (0x180B1000) */
                Memory32Fixed (ReadWrite, 0x180B1000, 0x00001000)
                /* 4: CONSYS_MEM_PDN (0x180C0000) */
                Memory32Fixed (ReadWrite, 0x180C0000, 0x00001000)
                /* 5: MCU_TOP_MISC_ON (0x180C1000) */
                Memory32Fixed (ReadWrite, 0x180C1000, 0x00001000)
                /* 6: CONSYS_RF_SPI (0x180C6000) */
                Memory32Fixed (ReadWrite, 0x180C6000, 0x00001000)
                /* 7: INFRACFG_AO (0x10001000) */
                Memory32Fixed (ReadWrite, 0x10001000, 0x00001000)
                /* 8: SPM / SCPSYS (0x10006000) */
                Memory32Fixed (ReadWrite, 0x10006000, 0x00001000)
                /* 9: TOPRGU (0x10007000) */
                Memory32Fixed (ReadWrite, 0x10007000, 0x00001000)
                /* 10: GPIO (0x10005000) */
                Memory32Fixed (ReadWrite, 0x10005000, 0x00001000)
                /* 11: IOCFG_CONNSYS (0x11EA0000) */
                Memory32Fixed (ReadWrite, 0x11EA0000, 0x00001000)
                /* BTIF IRQ (SPI 0xBE + 32 = 222) and BGF IRQ (SPI 0x198 + 32 = 440) */
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 222, 440 }
            })
        }
    }
}
