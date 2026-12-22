/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * MT6789 BootInfo HOB + live LK FDT board contract validation for UsbHostAcpiDxe.
 */
#include <PiDxe.h>
#include <Library/BaseLib.h>
#include <Library/HobLib.h>
#include <libfdt.h>
#include "BootInfo.h"
#include "../../Applications/Fastboot/BootloaderConfig.h"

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

STATIC BOOLEAN NodeEnabled(CONST VOID *Fdt, INT32 Node) {
  INT32 Len;
  CONST CHAR8 *Status = fdt_getprop(Fdt, Node, "status", &Len);
  return Status == NULL ||
         fdt_stringlist_contains(Status, Len, "okay") ||
         fdt_stringlist_contains(Status, Len, "ok");
}

EFI_STATUS MtkMusb20HostDxeBoardCheck(VOID) {
  VOID *Hob = GetFirstGuidHob(&gMt6789BootInfoHobGuid);
  CONST MTK_BOOT_INFO *Info;
  CONST VOID *Fdt;
  MT6789_BOOTLOADER_CONFIG Config;
  INT32 Usb, Phy;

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

  Usb = fdt_path_offset(Fdt, "/soc/usb0@11200000");
  if (Usb < 0 || fdt_node_check_compatible(Fdt, Usb, "mediatek,mt6789-usb20") != 0 ||
      !NodeEnabled(Fdt, Usb) || !RegStartsWith(Fdt, Usb, 0x11200000U, 0x10000U)) {
    return EFI_UNSUPPORTED;
  }

  Phy = fdt_path_offset(Fdt, "/soc/usb-phy@11f40000");
  if (Phy < 0 || fdt_node_check_compatible(Fdt, Phy, "mediatek,generic-tphy-v2") != 0 ||
      !NodeEnabled(Fdt, Phy)) {
    return EFI_UNSUPPORTED;
  }

  return EFI_SUCCESS;
}
