/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Permanent ReadyToBoot DXE provider for MT6789 MT6789 Integrated LTE Modem
 * & Dual-SIM (ACPI\SANI0009, \_SB.MDM0 -> MtkGen97Modem.sys).
 *
 * - Strictly verifies MT6789 BootInfo HOB + live LK FDT (/soc/ccifdriver@10209000)
 *   + PlatformTablesDiag before touching ACPI. Refuses silently on QEMU / foreign
 *   boards with ZERO MMIO, ZERO SMC, and ZERO ACPI changes.
 * - Installs strictly disjoint Modem.aml (ACPI\SANI0009, passive — zero power-rail
 *   writes at boot so Touch, Mali, Battery, BT5.4, Wi-Fi, Audio, and OS boot are
 *   100% unaffected; MD1 power domain can be armed explicitly via MODEMACPI.EFI
 *   --arm-modem once MDPROBE.EFI confirms live silicon state).
 * - Shares marker GUID 9e5c2b14-3a87-4d62-a419-7150bc8e2f09 with MODEMACPI.EFI.
 */
#include <PiDxe.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include "PlatformTablesDiag.h"
#include "ModemAml.h"

EFI_STATUS MtkGen97ModemDxeBoardCheck(VOID);

typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} MTK_GEN97MD_ACPI_MARKER;

STATIC EFI_GUID mModemMarkerGuid = {
  0x9e5c2b14, 0x3a87, 0x4d62, { 0xa4, 0x19, 0x71, 0x50, 0xbc, 0x8e, 0x2f, 0x09 }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

STATIC VOID EFIAPI InstallModemTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK_GEN97MD_ACPI_MARKER *Marker;
  VOID *Existing;

  (VOID)Context;
  gBS->CloseEvent(Event);

  if (EFI_ERROR(MtkGen97ModemDxeBoardCheck())) return;

  Status = EfiGetSystemConfigurationTable(&mDiagGuid, (VOID **)&Diag);
  if (EFI_ERROR(Status) || !Diag || Diag->Version != 1 || Diag->Size != sizeof(*Diag) ||
      EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || Diag->AcpiCount != 4) {
    return;
  }

  /* Mutual idempotency with volatile MODEMACPI.EFI */
  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mModemMarkerGuid, &Existing))) return;

  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) return;

  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) return;
  Marker->Signature = 0x39304D444D333150ULL; /* 'MTKMDM09' */

  Status = Acpi->InstallAcpiTable(Acpi, (VOID *)mModemAml, sizeof(mModemAml), &Marker->TableKey);
  if (EFI_ERROR(Status)) { FreePool(Marker); return; }

  Status = gBS->InstallConfigurationTable(&mModemMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    if (!EFI_ERROR(Acpi->UninstallAcpiTable(Acpi, Marker->TableKey))) FreePool(Marker);
    return;
  }

  DEBUG((DEBUG_INFO, "MtkGen97ModemAcpiDxe: Disjoint ACPI\\SANI0009 (\\_SB.MDM0) installed.\n"));
}

EFI_STATUS EFIAPI ModemAcpiDxeEntry(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable) {
  EFI_EVENT Event;
  (VOID)ImageHandle;
  (VOID)SystemTable;
  return gBS->CreateEventEx(
    EVT_NOTIFY_SIGNAL, TPL_CALLBACK, InstallModemTable, NULL,
    &gEfiEventReadyToBootGuid, &Event
  );
}
