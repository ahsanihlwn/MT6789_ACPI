/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Permanent ReadyToBoot ACPI provider for MT6789 Display Power, Backlight
 * and physical buttons (ACPI\SANI000B, \_SB.DPW0: DISP_PWM0 0x1100E000 and
 * SoC keypad 0x10010000). Replaces the RAM-loaded DISPPWR.EFI.
 * Performs no MMIO access and no storage writes. Shares the DISPPWR.EFI
 * marker GUID so both stay mutually idempotent (no duplicate SSDT).
 * Refuses on any board whose boot-info FDT lacks the exact stock nodes.
 */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "PlatformTablesDiag.h"
#include "../../Applications/Fastboot/BootloaderConfig.h"
#include "MtkDisplayPowerAml.h"

extern EFI_GUID gMt6789BootInfoHobGuid;

typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} MTK_DISPPWM_ACPI_MARKER;

/* Same marker GUID and signature as DISPPWR.EFI. */
STATIC EFI_GUID mMarkerGuid = {
  0xd15b1301, 0x6789, 0x4c7e, { 0xb2, 0x34, 0x53, 0x41, 0x4e, 0x49, 0x00, 0x0b }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

STATIC BOOLEAN RegStartsWith(CONST VOID *Fdt, INT32 Node, UINT32 Base, UINT32 MinSize) {
  INT32 Len;
  CONST fdt32_t *Prop = fdt_getprop(Fdt, Node, "reg", &Len);
  return Prop != NULL && Len >= 16 &&
         fdt32_to_cpu(Prop[0]) == 0 && fdt32_to_cpu(Prop[1]) == Base &&
         fdt32_to_cpu(Prop[2]) == 0 && fdt32_to_cpu(Prop[3]) >= MinSize;
}

STATIC EFI_STATUS BoardCheck(VOID) {
  VOID *Hob = GetFirstGuidHob(&gMt6789BootInfoHobGuid);
  CONST MTK_BOOT_INFO *Info;
  CONST VOID *Fdt;
  MT6789_BOOTLOADER_CONFIG Config;
  INT32 Pwm, Kp;

  if (!Hob || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*Info)) return EFI_NOT_FOUND;
  Info = GET_GUID_HOB_DATA(Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC || Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) return EFI_COMPROMISED_DATA;
  Fdt = (CONST VOID *)(UINTN)Info->FdtAddress;
  if (EFI_ERROR(ReadBootloaderConfig(Fdt, Info->FdtSize, &Config)) ||
      fdt_node_check_compatible(Fdt, 0, "mediatek,MT6789") != 0) return EFI_UNSUPPORTED;
  Pwm = fdt_path_offset(Fdt, "/soc/disp_pwm0@1100e000");
  if (Pwm < 0 || !RegStartsWith(Fdt, Pwm, 0x1100E000U, 0x1000U)) return EFI_UNSUPPORTED;
  Kp = fdt_path_offset(Fdt, "/soc/kp@10010000");
  if (Kp < 0 || !RegStartsWith(Fdt, Kp, 0x10010000U, 0x1000U)) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}

STATIC VOID EFIAPI InstallDisplayPowerTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK_DISPPWM_ACPI_MARKER *Marker;
  VOID *Existing;

  (VOID)Context;
  gBS->CloseEvent(Event);
  Status = BoardCheck();
  if (EFI_ERROR(Status)) goto Done;
  Status = EfiGetSystemConfigurationTable(&mDiagGuid, (VOID **)&Diag);
  if (EFI_ERROR(Status) || !Diag || Diag->Version != 1 || Diag->Size != sizeof(*Diag) ||
      EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || Diag->AcpiCount != 4) {
    Status = EFI_UNSUPPORTED;
    goto Done;
  }
  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mMarkerGuid, &Existing))) {
    Status = EFI_ALREADY_STARTED;
    goto Done;
  }
  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) goto Done;
  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) { Status = EFI_OUT_OF_RESOURCES; goto Done; }
  Marker->Signature = 0x4230575044333150ULL; /* 'MTKDPW0B' */
  Status = Acpi->InstallAcpiTable(Acpi, (VOID *)mDisplayPowerAml, sizeof(mDisplayPowerAml), &Marker->TableKey);
  if (EFI_ERROR(Status)) { FreePool(Marker); goto Done; }
  Status = gBS->InstallConfigurationTable(&mMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    if (!EFI_ERROR(Acpi->UninstallAcpiTable(Acpi, Marker->TableKey))) FreePool(Marker);
  }
Done:
  DEBUG((DEBUG_INFO, "MT6789 display power ACPI ReadyToBoot: %r\n", Status));
}

EFI_STATUS EFIAPI DisplayPowerAcpiDxeEntry(EFI_HANDLE Image, EFI_SYSTEM_TABLE *Table) {
  EFI_EVENT Event;
  (VOID)Image;
  (VOID)Table;
  return EfiCreateEventReadyToBootEx(TPL_CALLBACK, InstallDisplayPowerTable, NULL, &Event);
}
