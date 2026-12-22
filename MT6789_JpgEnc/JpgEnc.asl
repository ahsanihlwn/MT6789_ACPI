/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Disjoint ACPI SSDT for MT6789 Hardware JPEG Encoder (jpgenc@17030000).
 * Hardware contract from stock mt6789.dts & mtk_jpeg.ko:
 *   - Bank 0: venc_gcon_clk  0x17000000 (4 KiB)
 *   - Bank 1: smi_larb7      0x17010000 (4 KiB)  [ports 9..12]
 *   - Bank 2: jpgenc         0x17030000 (64 KiB)
 *   - IRQ:    GIC_SPI 343 -> INTID 375 (Level, ActiveHigh)
 * Strictly disjoint from GPU, Display, Battery, Audio, Camera, Wi-Fi/BT, UFS, USB.
 */
DefinitionBlock ("JpgEnc.aml", "SSDT", 2, "RENNS ", "MTJPGENC", 1)
{
    External (\_SB, DeviceObj)

    Scope (\_SB)
    {
        Device (JPG0)
        {
            Name (_HID, "SANI000F")
            Name (_UID, 0)
            Name (_CCA, 0)

            Method (_STA, 0, NotSerialized)
            {
                Return (0x0F)
            }

            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x17000000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x17010000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x17030000, 0x00010000)
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive, , , )
                {
                    375
                }
            })
        }
    }
}
