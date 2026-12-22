/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 Mali-G57 resources from the native LK FDT and the Windows ACPI
 * resource probe. The device's function driver manages power and job queues.
 */
DefinitionBlock ("", "SSDT", 2, "MTK   ", "MTKMALI", 1)
{
    Scope (\_SB)
    {
        Device (GPU0)
        {
            Name (_HID, "SANI0004")
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x13000000, 0x00004000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 428 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 429 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 430 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 431 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 432 }
            })
        }
    }
}
