/* MT6789 ARM64 DSDT: 8x PSCI CPUs + Platform-Coordinated _OSC + safe WFI _LPI (S0ix ready) */
DefinitionBlock ("", "DSDT", 2, "EDK2  ", "MT6789  ", 2)
{
    Scope (\_SB)
    {
        Method (_OSC, 4, Serialized)
        {
            CreateDWordField (Arg3, 0x00, STS0)
            CreateDWordField (Arg3, 0x04, CAP0)
            If (LEqual (Arg0, ToUUID ("0811b06e-4a27-44f9-8d60-3cbbc22e7b48")))
            {
                If (LEqual (Arg1, One))
                {
                    And (STS0, Not (0x1F), STS0)
                    If (And (CAP0, 0x0100))
                    {
                        /* OS-Initiated LPI not supported; keep Platform-Coordinated LPI (bit 7). */
                        And (CAP0, Not (0x0100), CAP0)
                        Or (STS0, 0x10, STS0)
                    }
                }
                Else
                {
                    And (STS0, Not (0x1F), STS0)
                    Or (STS0, 0x0A, STS0)
                }
            }
            Else
            {
                And (STS0, Not (0x1F), STS0)
                Or (STS0, 0x06, STS0)
            }
            Return (Arg3)
        }

        Name (PLPI, Package ()
        {
            0, /* Version */
            0, /* Level Index */
            1, /* Count */
            Package ()
            {
                1, /* Min residency (uS) */
                1, /* Wake latency (uS) */
                1, /* Flags: Enabled */
                0, /* Arch Context Lost Flags: None (WFI retains core state) */
                0, /* Residency Counter Frequency */
                0, /* Enabled Parent State */
                ResourceTemplate ()
                {
                    Register (FFixedHW,
                        32,         /* Bit Width */
                        0,          /* Bit Offset */
                        0xFFFFFFFF, /* ARM64 WFI */
                        3,          /* Access Size (DWord) */
                    )
                },
                ResourceTemplate ()
                {
                    Register (SystemMemory, 0, 0, 0, 0)
                },
                ResourceTemplate ()
                {
                    Register (SystemMemory, 0, 0, 0, 0)
                },
                "LPI0-WFI"
            }
        })

        Device (CP00)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 0)
            Name (_STA, 0x0F)
            Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) }
        }
        Device (CP01)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 1)
            Name (_STA, 0x0F)
            Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) }
        }
        Device (CP02)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 2)
            Name (_STA, 0x0F)
            Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) }
        }
        Device (CP03)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 3)
            Name (_STA, 0x0F)
            Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) }
        }
        Device (CP04)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 4)
            Name (_STA, 0x0F)
            Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) }
        }
        Device (CP05)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 5)
            Name (_STA, 0x0F)
            Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) }
        }
        Device (CP06)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 6)
            Name (_STA, 0x0F)
            Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) }
        }
        Device (CP07)
        {
            Name (_HID, "ACPI0007")
            Name (_UID, 7)
            Name (_STA, 0x0F)
            Method (_LPI, 0, NotSerialized) { Return (\_SB.PLPI) }
        }
    }
}
