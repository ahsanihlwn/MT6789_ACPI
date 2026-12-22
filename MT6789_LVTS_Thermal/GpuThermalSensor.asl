/* SPDX-License-Identifier: BSD-2-Clause-Patent */
DefinitionBlock ("", "SSDT", 2, "MTK   ", "MTKGLVTS", 2)
{
    Scope (\_SB)
    {
        Device (GTH0)
        {
            Name (_HID, "SANI0063")
            Name (_UID, Zero)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadOnly, 0x1100B200, 0x00000100)
            })

            OperationRegion (IGAT, SystemMemory, 0x10001090, 4)
            Field (IGAT, DWordAcc, NoLock, Preserve) { GATE, 32 }

            // Patched from the native LK-calibrated controller's eFuse.
            Name (GREF, 0xD5236789)
            Method (TGST, 0, Serialized)
            {
                Local0 = Buffer (12) {}
                CreateDWordField (Local0, Zero, TVER)
                CreateDWordField (Local0, 4, TGAT)
                CreateDWordField (Local0, 8, TGOL)
                TVER = One
                TGAT = GATE
                TGOL = GREF
                Return (Local0)
            }
        }
    }
}
