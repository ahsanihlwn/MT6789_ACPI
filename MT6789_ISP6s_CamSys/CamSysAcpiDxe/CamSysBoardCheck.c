/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 BootInfo HOB + live LK FDT board contract validation for CamSysAcpiDxe.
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

EFI_STATUS MtkCamSysDxeBoardCheck(VOID) {
  VOID *Hob = GetFirstGuidHob(&gMt6789BootInfoHobGuid);
  CONST MTK_BOOT_INFO *Info;
  CONST VOID *Fdt;
  MT6789_BOOTLOADER_CONFIG Config;
  INT32 CamIsp, CamSv2, I2c4, I2c8;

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

  CamIsp = fdt_path_offset(Fdt, "/camisp_legacy@1a000000");
  if (CamIsp < 0 || !RegStartsWith(Fdt, CamIsp, 0x1A000000U, 0x10000U)) {
    return EFI_UNSUPPORTED;
  }

  CamSv2 = fdt_path_offset(Fdt, "/camsv2_legacy@1a092000");
  if (CamSv2 < 0 || !RegStartsWith(Fdt, CamSv2, 0x1A092000U, 0x1000U)) {
    return EFI_UNSUPPORTED;
  }

  I2c4 = fdt_path_offset(Fdt, "/soc/i2c@11eb1000");
  I2c8 = fdt_path_offset(Fdt, "/soc/i2c@11eb2000");
  if (I2c4 < 0 || I2c8 < 0) {
    return EFI_UNSUPPORTED;
  }

  return EFI_SUCCESS;
}
