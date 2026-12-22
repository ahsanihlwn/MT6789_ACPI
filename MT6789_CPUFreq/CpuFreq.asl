/* SPDX-License-Identifier: BSD-2-Clause-Patent */
DefinitionBlock ("", "SSDT", 2, "MTK   ", "MTKCPUFQ", 1)
{
    Scope (\_SB)
    {
        Device (CPUP)
        {
            Name (_HID, "SANI000D")
            Name (_UID, Zero)
            Name (_CRS, ResourceTemplate ()
            {
                /* Domain 0 (Cortex-A55 CPUs 0..5) MCUPM CPUFREQ HW LUT + ctrl */
                Memory32Fixed (ReadWrite, 0x0011BC10, 0x00000120)
                /* Domain 1 (Cortex-A76 CPUs 6..7) MCUPM CPUFREQ HW LUT + ctrl */
                Memory32Fixed (ReadWrite, 0x0011BD30, 0x00000120)
                /* APMIXEDSYS ARMPLL_LL_CON1 (read-only telemetry) */
                Memory32Fixed (ReadOnly, 0x1000C20C, 0x00000004)
                /* APMIXEDSYS ARMPLL_BL_CON1 (read-only telemetry) */
                Memory32Fixed (ReadOnly, 0x1000C21C, 0x00000004)
                /* MCUCFG CPU0/CPU1 clock dividers (read-only telemetry) */
                Memory32Fixed (ReadOnly, 0x0C52A3A0, 0x00000008)
            })
        }
    }
}
