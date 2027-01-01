/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MT6789_PLATFORM_TABLES_DIAG_H
#define MT6789_PLATFORM_TABLES_DIAG_H
#include <Uefi.h>
#define MT6789_PLATFORM_TABLES_GUID {0x65e82129,0x4690,0x4de6,{0x85,0x31,0x5e,0xde,0xe8,0xb3,0xf2,0x28}}
typedef struct {
  UINT32 Version, Size;
  EFI_STATUS Contract, Acpi, Smbios;
  UINT64 Mpidr, Frequency, Midr;
  UINT32 AcpiCount, SmbiosCount;
} MT6789_PLATFORM_TABLES_DIAG;
#endif
