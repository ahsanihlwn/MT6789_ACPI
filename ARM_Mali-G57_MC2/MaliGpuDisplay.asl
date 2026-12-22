/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Opt-in replacement for MtkMALI in a display bring-up boot. The adapter
 * retains the tested GPU resources and owns the initial display register
 * windows used by the MT6789 WDDM video path. Keep a single GPU0 definition.
 * The display windows come from the MT6789 vendor DTS.
 */
#ifdef MT6789_MALI_FHCTL_PROBE
#ifndef MT6789_MALI_COLD_TRIAL
#error The FHCTL probe requires the MT6789 display bring-up device
#endif
#endif
#ifdef MT6789_MALI_FHCTL_POSTDIV
#ifndef MT6789_MALI_FHCTL_PROBE
#error The MFGPLL divider profile requires FHCTL
#endif
#ifndef MT6789_MALI_REQUESTERS
#error The MFGPLL divider profile requires the display resources
#endif
#endif
#ifdef MT6789_MALI_REQUESTERS
#define MT6789_MALI_DISPLAY_GSI
#ifdef MT6789_MALI_COLD_TRIAL
#ifdef MT6789_MALI_FHCTL_PROBE
#ifdef MT6789_MALI_FHCTL_POSTDIV
DefinitionBlock ("", "SSDT", 2, "MTK   ", "MtkMPD  ", 1)
#else
DefinitionBlock ("", "SSDT", 2, "MTK   ", "MtkMFH  ", 1)
#endif
#else
DefinitionBlock ("", "SSDT", 2, "MTK   ", "MtkMCLD ", 1)
#endif
#else
DefinitionBlock ("", "SSDT", 2, "MTK   ", "MtkMOWN ", 1)
#endif
#else
#ifdef MT6789_MALI_DSI_IRQ
#define MT6789_MALI_DISPLAY_GSI
DefinitionBlock ("", "SSDT", 2, "MTK   ", "MtkMIRQ ", 1)
#else
DefinitionBlock ("", "SSDT", 2, "MTK   ", "MtkMDISP", 1)
#endif
#endif
{
    Scope (\_SB)
    {
        Device (GPU0)
        {
#ifdef MT6789_MALI_COLD_TRIAL
            Name (_HID, "SANI0062")
#else
            Name (_HID, "SANI0004")
#endif
            Name (_UID, Zero)
            Name (_CCA, Zero)
            Name (_CRS, ResourceTemplate ()
            {
                Memory32Fixed (ReadWrite, 0x13000000, 0x00004000) // Mali GPU
                Memory32Fixed (ReadWrite, 0x14000000, 0x00001000) // MMSYS
                Memory32Fixed (ReadWrite, 0x14003000, 0x00001000) // LARB0
                Memory32Fixed (ReadWrite, 0x14005000, 0x00001000) // OVL0
                Memory32Fixed (ReadWrite, 0x14013000, 0x00001000) // DSI0
                Memory32Fixed (ReadWrite, 0x14016000, 0x00001000) // Display M4U
                Memory32Fixed (ReadWrite, 0x10228000, 0x00004000) // GCE
#ifdef MT6789_MALI_REQUESTERS
                /* Read-only requester status. The shared SPM resource stays on the ConnSys device. */
                Memory32Fixed (ReadOnly, 0x14004000, 0x00001000) // LARB1
                Memory32Fixed (ReadOnly, 0x1F000000, 0x00001000) // MDP clock status
                Memory32Fixed (ReadOnly, 0x1F002000, 0x00001000) // LARB2
#endif
#ifdef MT6789_MALI_FHCTL_PROBE
                // The stock MCUPM pin table supplies the nine-word TX and
                // one-word RX. The four doorbells are stock DT resources.
                Memory32Fixed (ReadWrite, 0x0C55FC40, 0x24) // TX
                Memory32Fixed (ReadOnly,  0x0C55FC90, 0x04) // RX
                Memory32Fixed (ReadOnly,  0x0C562000, 0x04) // TX pending
                Memory32Fixed (ReadWrite, 0x0C562004, 0x04) // TX trigger
                Memory32Fixed (ReadWrite, 0x0C560074, 0x04) // RX acknowledge
                Memory32Fixed (ReadOnly,  0x0C560078, 0x04) // RX pending
#ifdef MT6789_MALI_FHCTL_POSTDIV
                // Pair this profile with the split APLL resources on AUD0.
                Memory32Fixed (ReadWrite, 0x1000C26C, 0x04) // MFGPLL CON1
#endif
#endif
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 428 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 429 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 430 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 431 }
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 432 }
#ifdef MT6789_MALI_DISPLAY_GSI
                // MT6789 DSI0 GIC SPI 301, plus the 32 private GIC IDs.
                Interrupt (ResourceConsumer, Level, ActiveHigh, Exclusive) { 333 }
#endif
            })
#ifdef MT6789_MALI_FHCTL_PROBE
            // Snapshot shared registers without claiming their full apertures.
            OperationRegion (TOPC, SystemMemory, 0x10000050, 0x04)
            Field (TOPC, DWordAcc, NoLock, Preserve) { TOP4, 32 }
            OperationRegion (MFGP, SystemMemory, 0x1000C268, 0x10)
            Field (MFGP, DWordAcc, NoLock, Preserve)
            {
                CON0, 32,
                CON1, 32,
                Offset (0x0C),
                CON3, 32
            }
            OperationRegion (SPMS, SystemMemory, 0x1000616C, 0x08)
            Field (SPMS, DWordAcc, NoLock, Preserve) { PWS0, 32, PWS1, 32 }
            OperationRegion (FHHP, SystemMemory, 0x1000CE00, 0x04)
            Field (FHHP, DWordAcc, NoLock, Preserve) { HPEN, 32 }
            OperationRegion (FHCF, SystemMemory, 0x1000CEB4, 0x04)
            Field (FHCF, DWordAcc, NoLock, Preserve) { FHCG, 32 }
            OperationRegion (SEGF, SystemMemory, 0x11C10078, 0x04)
            Field (SEGF, DWordAcc, NoLock, Preserve) { SEGB, 32 }

            // Version 1 returns 11 LE DWORDs. Read the mux on either side
            // so the caller can discard an unstable clock route.
            Method (GPCK, 0, Serialized)
            {
                Local0 = Buffer (0x2C) {}
                CreateDWordField (Local0, 0x00, RVNO)
                CreateDWordField (Local0, 0x04, MUX0)
                CreateDWordField (Local0, 0x08, PLL0)
                CreateDWordField (Local0, 0x0C, PLL1)
                CreateDWordField (Local0, 0x10, PLL3)
                CreateDWordField (Local0, 0x14, PWR0)
                CreateDWordField (Local0, 0x18, PWR1)
                CreateDWordField (Local0, 0x1C, OWN0)
                CreateDWordField (Local0, 0x20, MODE)
                CreateDWordField (Local0, 0x24, SEGC)
                CreateDWordField (Local0, 0x28, MUX1)
                RVNO = One
                MUX0 = TOP4
                PLL0 = CON0
                PLL1 = CON1
                PLL3 = CON3
                PWR0 = PWS0
                PWR1 = PWS1
                OWN0 = HPEN
                MODE = FHCG
                SEGC = SEGB & 0xFF
                MUX1 = TOP4
                Return (Local0)
            }
#endif
        }
    }
}
