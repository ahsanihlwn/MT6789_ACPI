/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 BootInfo HOB + live LK FDT board contract validation for VcodecAcpiDxe.
 * Strictly refuses QEMU / foreign boards with ZERO MMIO and ZERO ACPI modifications.
 */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/HobLib.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "BootloaderConfig.h"

extern EFI_GUID gMt6789BootInfoHobGuid;

STATIC BOOLEAN RegStartsWith(CONST VOID *Fdt, INT32 Node, UINT32 Base, UINT32 MinSize) {
  INT32 Len;
  CONST fdt32_t *Prop = fdt_getprop(Fdt, Node, "reg", &Len);
  return Prop != NULL &&
         Len >= 16 &&
         fdt32_to_cpu(Prop[0]) == 0 &&
         fdt32_to_cpu(Prop[1]) == Base &&
         fdt32_to_cpu(Prop[2]) == 0 &&
         fdt32_to_cpu(Prop[3]) >= MinSize;
}

EFI_STATUS MtkVcodecDxeBoardCheck(VOID) {
  VOID *Hob = GetFirstGuidHob(&gMt6789BootInfoHobGuid);
  CONST MTK_BOOT_INFO *Info;
  CONST VOID *Fdt;
  MT6789_BOOTLOADER_CONFIG Config;
  INT32 VdecNode, VencNode;

  if (!Hob || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*Info)) return EFI_NOT_FOUND;
  Info = GET_GUID_HOB_DATA(Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC || Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) {
    return EFI_COMPROMISED_DATA;
  }

  Fdt = (CONST VOID *)(UINTN)Info->FdtAddress;
  if (EFI_ERROR(ReadBootloaderConfig(Fdt, Info->FdtSize, &Config)) ||
      fdt_node_check_compatible(Fdt, 0, "mediatek,MT6789") != 0) {
    return EFI_UNSUPPORTED;
  }

  VdecNode = fdt_path_offset(Fdt, "/soc/vdec@16000000");
  if (VdecNode < 0 || !RegStartsWith(Fdt, VdecNode, 0x16000000U, 0x1000U)) {
    return EFI_UNSUPPORTED;
  }

  VencNode = fdt_path_offset(Fdt, "/soc/venc@17000000");
  if (VencNode < 0 || !RegStartsWith(Fdt, VencNode, 0x17020000U, 0x2000U)) {
    return EFI_UNSUPPORTED;
  }

  return EFI_SUCCESS;
}
