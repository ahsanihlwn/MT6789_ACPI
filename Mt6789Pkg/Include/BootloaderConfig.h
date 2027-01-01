/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MT6789_BOOTLOADER_CONFIG_H
#define MT6789_BOOTLOADER_CONFIG_H
#include <Uefi.h>
typedef struct {
  UINTN Address;
  UINT32 Mask;
  UINT32 Value;
} MT6789_BOOTLOADER_CONFIG;
typedef MT6789_BOOTLOADER_CONFIG MTK_BOOTLOADER_CONFIG;
EFI_STATUS ReadBootloaderConfig(CONST VOID *Fdt, UINT32 Size, MT6789_BOOTLOADER_CONFIG *Config);
STATIC inline UINT32 BootloaderMarker(UINT32 Original, CONST MT6789_BOOTLOADER_CONFIG *Config) {
  return (Original & ~Config->Mask) | (Config->Value & Config->Mask);
}
#endif
