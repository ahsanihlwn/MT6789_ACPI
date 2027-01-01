/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Install MT6789 UFSHCI ACPI SSDT (ACPI\MTKU0001). No controller/media writes,
 * DMA, or IRQ setup. Requires an active, idle UFSHCI link before invocation.
 */
#include <PiDxe.h>
#include <Library/BaseMemoryLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "BootloaderConfig.h"
#include "MtkUfsAml.h"
#include "UfsIrqContract.h"
extern EFI_GUID gMt6789BootInfoHobGuid;
STATIC EFI_GUID mMarker = {0x4569ae38, 0xd51c, 0x43b1, {0x9b, 0x0c, 0x55, 0x46, 0x53, 0x41, 0x43, 0x50}};
STATIC EFI_STATUS BoardCheck(VOID) {
  VOID *Hob = GetFirstGuidHob(&gMt6789BootInfoHobGuid);
  CONST MTK_BOOT_INFO *I;
  CONST VOID *F;
  INT32 N, L;
  CONST fdt32_t *P;
  MTK_BOOTLOADER_CONFIG C;
  EFI_STATUS S;
  unsigned Gsiv;
  if (!Hob || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*I)) return EFI_NOT_FOUND;
  I = GET_GUID_HOB_DATA(Hob);
  if (I->Magic != MTK_BOOT_INFO_MAGIC || I->Version != MTK_BOOT_INFO_VERSION || I->Size != sizeof(*I)) return EFI_COMPROMISED_DATA;
  F = (CONST VOID *)(UINTN)I->FdtAddress;
  S = ReadBootloaderConfig(F, I->FdtSize, &C);
  if (EFI_ERROR(S)) return S;
  if (fdt_node_check_compatible(F, 0, "mediatek,MT6789")) return EFI_UNSUPPORTED;
  N = fdt_path_offset(F, "/soc/ufshci@11270000");
  if (N < 0 || fdt_node_check_compatible(F, N, "mediatek,mt8183-ufshci")) return EFI_UNSUPPORTED;
  P = fdt_getprop(F, N, "reg", &L);
  if (!P || L != 16 || fdt32_to_cpu(P[0]) || fdt32_to_cpu(P[1]) != 0x11270000 ||
      fdt32_to_cpu(P[2]) || fdt32_to_cpu(P[3]) != 0x2300) return EFI_UNSUPPORTED;
  P = fdt_getprop(F, N, "interrupts", &L);
  if (L < 0 || !MtkUfsIrq((const unsigned char *)P, (unsigned)L, &Gsiv) || Gsiv != 169)
    return EFI_UNSUPPORTED;
  if (fdt_getprop(F, N, "dma-coherent", &L)) return EFI_UNSUPPORTED;
  return EFI_SUCCESS;
}
EFI_STATUS EFIAPI UefiMain(EFI_HANDLE Image, EFI_SYSTEM_TABLE *System) {
  EFI_STATUS S;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  VOID *Existing, *Copy;
  UINTN Key;
  (VOID)Image;
  (VOID)System;
  S = BoardCheck();
  if (EFI_ERROR(S)) { Print(L"UFS ACPI board/DT admission: %r\r\n", S); return S; }
  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mMarker, &Existing))) return EFI_ALREADY_STARTED;
  if (MmioRead32(0x11270008) != 0x200 || !(MmioRead32(0x11270034) & 1) ||
      (MmioRead32(0x11270030) & 15) != 15 || MmioRead32(0x11270058) || MmioRead32(0x11270078)) {
    Print(L"UFS ACPI refused: link not ready/idle.\r\n");
    return EFI_NOT_READY;
  }
  S = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(S)) return S;
  Copy = AllocateCopyPool(sizeof(mMtkUfsAml), mMtkUfsAml);
  if (!Copy) return EFI_OUT_OF_RESOURCES;
  S = Acpi->InstallAcpiTable(Acpi, Copy, sizeof(mMtkUfsAml), &Key);
  if (!EFI_ERROR(S)) {
    S = gBS->InstallConfigurationTable(&mMarker, Copy);
    if (EFI_ERROR(S)) Acpi->UninstallAcpiTable(Acpi, Key);
  }
  if (EFI_ERROR(S)) FreePool(Copy);
  Print(L"MT6789 UFS ACPI %r: MTKU0001, MMIO 0x11270000/0x2300, GSIV 169, CCA 0.\r\n", S);
  return S;
}
