/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Disjoint ACPI SSDT for MT6789 Path C2 S-EL1 fTPM 2.0 (\_SB.TPM0, MSFT0101).
 *
 * The placeholder CRB base 0x7FF00000 is patched dynamically at boot by
 * FTPMACPI.EFI to the exact 4 KiB EfiACPIMemoryNVS CRB page registered with
 * S-EL1 TrustKernel via SMC 0xB2005710, and the SSDT checksum is updated.
 */
DefinitionBlock (
  "Ftpm.aml",
  "SSDT",
  2,
  "MTK   ",
  "MtkFTPM0",
  0x00000001
)
{
  Scope (\_SB)
  {
    Device (TPM0)
    {
      Name (_HID, "MSFT0101")
      Name (_CID, "MSFT0101")
      Name (_UID, 0)
      Name (_STR, Unicode ("MT6789 S-EL1 fTPM 2.0"))

      Method (_STA, 0, NotSerialized)
      {
        Return (0x0F)
      }

      Name (_CRS, ResourceTemplate ()
      {
        Memory32Fixed (ReadWrite, 0x7FF00000, 0x00001000)
      })

      Method (_DSM, 4, Serialized)
      {
        /* TCG Physical Presence Interface UUID */
        If (LEqual (Arg0, ToUUID ("3dddfaa6-361b-4eb4-a424-8d10089d1653")))
        {
          If (LEqual (Arg2, 0))
          {
            Return (Buffer () { 0x03 }) /* Functions 0 and 1 supported */
          }
          If (LEqual (Arg2, 1))
          {
            Return ("1.3")
          }
          Return (0)
        }
        /* TCG Memory Overwrite Request UUID */
        If (LEqual (Arg0, ToUUID ("376054ed-cc13-4675-901c-4756d7f2d45d")))
        {
          If (LEqual (Arg2, 0))
          {
            Return (Buffer () { 0x01 })
          }
          Return (0)
        }
        Return (Buffer () { 0x00 })
      }
    }
  }
}
