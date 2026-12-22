/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Disjoint stock-derived ACPI SSDT for MT6789 Display Power, Backlight &
 * Physical Buttons (ACPI\SANI000B, \_SB.DPW0).
 *
 * Resources derived strictly from stock MT6789 DTB / DTBO:
 *   - 0x1100E000 / 0x1000 : /soc/disp_pwm0@1100e000 (MT6789 DISP_PWM0 backlight)
 *   - 0x10010000 / 0x1000 : /soc/kp@10010000        (MT6789 SoC Keypad Vol Up)
 *
 * Zero overlap with SANI0001 (SPI0), SANI0004/0062 (Mali/OVL0/DSI0/M4U/GCE),
 * SANI0005 (PWRAP/I2C5), SANI0006 (BT/GPIO), SANI0007 (Wi-Fi), SANI0008 (Audio),
 * SANI0009 (Modem), SANI000A (MUSB/PHY), or MSFT0101 (fTPM).
 * PMIC TOPSTATUS (0x0028) for Power & Volume Down is read strictly read-only
 * through Mtk6366Sc89890hBat.sys's serialized PWRAP proxy (IOCTL_MTK_BAT_READ_PMIC_KEYS).
 */
DefinitionBlock ("", "SSDT", 2, "SAN I ", "MTKDSPPW", 1)
{
    Scope (\_SB)
    {
        Device (DPW0)
        {
            Name (_HID, "SANI000B")
            Name (_UID, Zero)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x1100E000, 0x00001000)
                Memory32Fixed (ReadWrite, 0x10010000, 0x00001000)
            })
        }
    }
}
