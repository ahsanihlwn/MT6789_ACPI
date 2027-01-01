/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * UEFI Dual-Mode Backing Store Binding for SanINvramStore:
 *   Tier 1 (Primary) : 4 MiB GPT partition (Type GUID E9A15A41-1301-4F70-B105-5A4E494E5601)
 *   Tier 2 (Fallback): 4 MiB \EFI\SANI\NVRAM.BIN file on ESP
 *   Tier 3 (Honest)  : Volatile RAM-only
 */
#ifndef SAN_I_UEFI_NVRAM_H_
#define SAN_I_UEFI_NVRAM_H_

#include <Uefi.h>
#include <Protocol/BlockIo.h>
#include <Protocol/SimpleFileSystem.h>
#include "SanINvramStore.h"

typedef struct {
  SANI_NVRAM_BACKEND_KIND Kind;
  EFI_BLOCK_IO_PROTOCOL  *BlockIo;
  EFI_FILE_PROTOCOL      *File;
  EFI_FILE_PROTOCOL      *RootDir;
  UINT32                  BlockSize;
  UINT64                  TotalBytes;
  SANI_NVRAM_IO           Io;
} SANI_UEFI_NVRAM_CTX;

VOID SanIUefiNvramDiscover(SANI_UEFI_NVRAM_CTX *Ctx, EFI_BOOT_SERVICES *Bs);
VOID SanIUefiNvramClose(SANI_UEFI_NVRAM_CTX *Ctx);

#endif /* SAN_I_UEFI_NVRAM_H_ */
