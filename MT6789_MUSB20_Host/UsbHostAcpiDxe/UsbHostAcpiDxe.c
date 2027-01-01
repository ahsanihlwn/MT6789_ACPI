/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Permanent ReadyToBoot DXE provider for MT6789 MT6789 USB2 OTG Host Controller
 * (ACPI\SANI000A, \_SB.USB0 -> MtkMusb20Host.sys).
 *
 * - Strictly verifies MT6789 BootInfo HOB + live LK FDT (/soc/usb0@11200000,
 *   /soc/usb-phy@11f40000) + PlatformTablesDiag before touching ACPI. Refuses
 *   silently on QEMU / foreign boards with ZERO MMIO and ZERO ACPI changes.
 * - Installs strictly disjoint UsbHost.aml passively (zero MUSB/PHY/VBUS writes
 *   during boot so UEFI Shell USB console, PC charging, and OS boot are 100%
 *   unaffected).
 * - Shares marker GUID a1c4f920-1301-4a8e-9b77-11200000000a with USBACPI.EFI.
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
#include "UsbHostAml.h"

EFI_STATUS MtkMusb20HostDxeBoardCheck(VOID);

typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} MTK_MUSB20_ACPI_MARKER;

STATIC EFI_GUID mUsbMarkerGuid = {
  0xa1c4f920, 0x1301, 0x4a8e, { 0x9b, 0x77, 0x11, 0x20, 0x00, 0x00, 0x00, 0x0a }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

STATIC VOID EFIAPI InstallUsbHostTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK_MUSB20_ACPI_MARKER *Marker;
  VOID *Existing;

  (VOID)Context;
  gBS->CloseEvent(Event);

  if (EFI_ERROR(MtkMusb20HostDxeBoardCheck())) return;

  Status = EfiGetSystemConfigurationTable(&mDiagGuid, (VOID **)&Diag);
  if (EFI_ERROR(Status) || !Diag || Diag->Version != 1 || Diag->Size != sizeof(*Diag) ||
      EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || Diag->AcpiCount != 4) {
    return;
  }

  /* Mutual idempotency with volatile USBACPI.EFI */
  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mUsbMarkerGuid, &Existing))) return;

  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) return;

  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) return;
  Marker->Signature = 0x4130425355333150ULL; /* 'MTKUSB0A' */

  Status = Acpi->InstallAcpiTable(Acpi, (VOID *)mUsbHostAml, sizeof(mUsbHostAml), &Marker->TableKey);
  if (EFI_ERROR(Status)) { FreePool(Marker); return; }

  Status = gBS->InstallConfigurationTable(&mUsbMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    if (!EFI_ERROR(Acpi->UninstallAcpiTable(Acpi, Marker->TableKey))) FreePool(Marker);
    return;
  }

  DEBUG((DEBUG_INFO, "MtkMusb20AcpiDxe: Disjoint ACPI\\SANI000A (\\_SB.USB0) installed.\n"));
}

EFI_STATUS EFIAPI UsbHostAcpiDxeEntry(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable) {
  EFI_EVENT Event;
  (VOID)ImageHandle;
  (VOID)SystemTable;
  return gBS->CreateEventEx(
    EVT_NOTIFY_SIGNAL, TPL_CALLBACK, InstallUsbHostTable, NULL,
    &gEfiEventReadyToBootGuid, &Event
  );
}
