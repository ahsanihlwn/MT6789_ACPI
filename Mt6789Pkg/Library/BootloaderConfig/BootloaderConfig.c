/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <Uefi.h>
#include <libfdt.h>
#include "BootloaderConfig.h"

STATIC BOOLEAN Word(CONST VOID *Fdt, INT32 Node, CONST CHAR8 *Name, UINT32 *Value) {
  INT32 Size;
  CONST fdt32_t *Prop = fdt_getprop(Fdt,Node,Name,&Size);
  if (Prop == NULL || Size != 4) return FALSE;
  *Value = fdt32_to_cpu(*Prop);
  return TRUE;
}

STATIC BOOLEAN Enabled(CONST VOID *Fdt, INT32 Node) {
  INT32 Length;
  CONST CHAR8 *Status = fdt_getprop(Fdt,Node,"status",&Length);
  return Status == NULL || fdt_stringlist_contains(Status,Length,"okay") ||
         fdt_stringlist_contains(Status,Length,"ok");
}

EFI_STATUS ReadBootloaderConfig(CONST VOID *Fdt, UINT32 Size, MT6789_BOOTLOADER_CONFIG *Config) {
  INT32 Node = -1, Parent, Bus, Length;
  UINT32 Offset, Mask, Value, AddressCells, SizeCells;
  CONST fdt32_t *Reg;
  if (Fdt == NULL || Config == NULL || Size < 40 || Size > 0x400000) return EFI_INVALID_PARAMETER;
  if (fdt_check_header(Fdt) || fdt_totalsize(Fdt) > Size || fdt_totalsize(Fdt) < 40)
    return EFI_COMPROMISED_DATA;
  while ((Node = fdt_node_offset_by_compatible(Fdt,Node,"syscon-reboot-mode")) >= 0) {
    Parent = fdt_parent_offset(Fdt,Node);
    if (Parent < 0 || fdt_node_check_compatible(Fdt,Parent,"mediatek,mt6789-wdt")) continue;
    if (!Enabled(Fdt,Node) || !Enabled(Fdt,Parent)) return EFI_UNSUPPORTED;
    Bus = fdt_parent_offset(Fdt,Parent);
    if (Bus < 0 || !Word(Fdt,Bus,"#address-cells",&AddressCells) ||
        !Word(Fdt,Bus,"#size-cells",&SizeCells) || AddressCells != 2 || SizeCells != 2)
      return EFI_UNSUPPORTED;
    Reg = fdt_getprop(Fdt,Parent,"reg",&Length);
    if (Reg == NULL || Length != 16 || fdt32_to_cpu(Reg[0]) != 0 ||
        fdt32_to_cpu(Reg[1]) != 0x10007000 || fdt32_to_cpu(Reg[2]) != 0 ||
        fdt32_to_cpu(Reg[3]) < 0x28) return EFI_UNSUPPORTED;
    if (!Word(Fdt,Node,"offset",&Offset) || !Word(Fdt,Node,"mask",&Mask) ||
        !Word(Fdt,Node,"mode-bootloader",&Value)) return EFI_NOT_FOUND;
    // Only the compiled MT6789 contract is supported. No foreign MMIO writes.
    if (Offset != 0x24 || Mask != 0x0f || Value != 3) return EFI_UNSUPPORTED;
    Config->Address = 0x10007000 + Offset;
    Config->Mask = Mask; Config->Value = Value;
    return EFI_SUCCESS;
  }
  return EFI_NOT_FOUND;
}
