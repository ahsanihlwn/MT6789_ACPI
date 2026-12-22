/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Explicit opt-in test device. MTKU0001 is a project-local experimental ID;
 * no generic CC_010901 CID: Windows cannot silently bind storufs at startup.
 * The physical resources are from MT6789's compiled stock DT, not Xiaomi's.
 */
DefinitionBlock ("", "SSDT", 2, "MTK   ", "UFSTEST", 0x00000038)
{
    Scope (\_SB)
    {
        Device (UFS0)
        {
            Name (_HID, "MTKU0001")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_STA, 0x0F)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x11270000, 0x00002300)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive)
                { 169 }
            })
        }
    }
}
