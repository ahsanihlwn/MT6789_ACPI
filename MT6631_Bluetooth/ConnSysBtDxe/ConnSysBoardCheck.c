/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Isolated FDT/BootInfo board check for Mtk6631ConnSysBtDxe (avoids mixing
 * EmbeddedPkg libfdt_env.h typedefs with freestanding <stdint.h>/<stddef.h>).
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

EFI_STATUS Mtk6631BtBoardCheckAndGetEmi(UINT64 *OutEmiPhys) {
  VOID *Hob = GetFirstGuidHob(&gMt6789BootInfoHobGuid);
  CONST MTK_BOOT_INFO *Info;
  CONST VOID *Fdt;
  CONST fdt32_t *Prop;
  MT6789_BOOTLOADER_CONFIG Config;
  INT32 Pwrap, Consys, Btif, Len;
  UINT64 EmiAddr = 0;

  if (!OutEmiPhys) return EFI_INVALID_PARAMETER;
  *OutEmiPhys = 0;

  if (!Hob || GET_GUID_HOB_DATA_SIZE(Hob) != sizeof(*Info)) {
    return EFI_NOT_FOUND;
  }

  Info = GET_GUID_HOB_DATA(Hob);
  if (Info->Magic != MTK_BOOT_INFO_MAGIC ||
      Info->Version != MTK_BOOT_INFO_VERSION ||
      Info->Size != sizeof(*Info)) {
    return EFI_COMPROMISED_DATA;
  }

  Fdt = (CONST VOID *)(UINTN)Info->FdtAddress;
  if (EFI_ERROR(ReadBootloaderConfig(Fdt, Info->FdtSize, &Config)) ||
      fdt_node_check_compatible(Fdt, 0, "mediatek,MT6789") != 0) {
    return EFI_UNSUPPORTED;
  }

  Pwrap = fdt_path_offset(Fdt, "/soc/pwrap@10026000");
  if (Pwrap < 0 ||
      fdt_node_check_compatible(Fdt, Pwrap, "mediatek,mt6789-pwrap") != 0 ||
      !NodeEnabled(Fdt, Pwrap) ||
      !RegStartsWith(Fdt, Pwrap, 0x10026000U, 0x1000U)) {
    return EFI_UNSUPPORTED;
  }

  Btif = fdt_path_offset(Fdt, "/soc/btif@1100c000");
  if (Btif < 0 ||
      !NodeEnabled(Fdt, Btif) ||
      !RegStartsWith(Fdt, Btif, 0x1100C000U, 0x1000U)) {
    return EFI_UNSUPPORTED;
  }

  Consys = fdt_path_offset(Fdt, "/soc/consys@18002000");
  if (Consys < 0 ||
      !NodeEnabled(Fdt, Consys) ||
      !RegStartsWith(Fdt, Consys, 0x18002000U, 0x1000U)) {
    return EFI_UNSUPPORTED;
  }

  Prop = fdt_getprop(Fdt, Consys, "emi-addr", &Len);
  if (!Prop) return EFI_NOT_READY;
  if (Len == 4) {
    EmiAddr = (UINT64)fdt32_to_cpu(Prop[0]);
  } else if (Len == 8) {
    EmiAddr = ((UINT64)fdt32_to_cpu(Prop[0]) << 32) | (UINT64)fdt32_to_cpu(Prop[1]);
  } else {
    return EFI_UNSUPPORTED;
  }

  /* Must be 16 MiB-aligned within low DRAM (< 2 GiB) */
  if (EmiAddr < 0x40000000ULL || EmiAddr >= 0x80000000ULL ||
      (EmiAddr & 0x00FFFFFFULL) != 0ULL) {
    return EFI_UNSUPPORTED;
  }

  *OutEmiPhys = EmiAddr;
  return EFI_SUCCESS;
}
