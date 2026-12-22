/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#ifndef MT6789_TABLE_BOARD_CONTRACT_H
#define MT6789_TABLE_BOARD_CONTRACT_H
#include <Uefi.h>
EFI_STATUS ValidateTableBoard(CONST VOID *Fdt,UINT32 Size,UINT64 Mpidr,UINT64 Frequency);
EFI_STATUS ValidateMaliGpuFdt(CONST VOID *Fdt);
#endif
