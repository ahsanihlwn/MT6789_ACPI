/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * UEFI Tier-1 (4 MiB GPT Partition) + Tier-2 (\EFI\SANI\NVRAM.BIN) NVRAM Binding.
 */
#include "SanIUefiNvram.h"
#include <Protocol/PartitionInfo.h>
#include <Guid/FileInfo.h>

static EFI_GUID gBlockIoGuid  = EFI_BLOCK_IO_PROTOCOL_GUID;
static EFI_GUID gPartInfoGuid = EFI_PARTITION_INFO_PROTOCOL_GUID;
static EFI_GUID gSfsGuid      = EFI_SIMPLE_FILE_SYSTEM_PROTOCOL_GUID;
static EFI_GUID gNvramTypeGuid = SANI_NVRAM_PART_TYPE_GUID_INIT;

static int SameGuid(const EFI_GUID *a, const EFI_GUID *b) {
  const UINT8 *x = (const UINT8 *)a;
  const UINT8 *y = (const UINT8 *)b;
  UINTN i;
  for (i = 0; i < sizeof(EFI_GUID); ++i) {
    if (x[i] != y[i]) return 0;
  }
  return 1;
}

static int BlockReadAt(void *ctx, uint32_t offset, void *buf, uint32_t len) {
  SANI_UEFI_NVRAM_CTX *c = (SANI_UEFI_NVRAM_CTX *)ctx;
  EFI_STATUS s;
  if (!c || !c->BlockIo || !c->BlockIo->Media || c->BlockSize == 0) return -1;
  if ((offset % c->BlockSize) != 0 || (len % c->BlockSize) != 0) return -2;
  if ((UINT64)offset + len > c->TotalBytes) return -3;
  s = c->BlockIo->ReadBlocks(c->BlockIo, c->BlockIo->Media->MediaId,
                             (EFI_LBA)(offset / c->BlockSize), (UINTN)len, buf);
  return EFI_ERROR(s) ? -4 : 0;
}

static int BlockWriteAt(void *ctx, uint32_t offset, const void *buf, uint32_t len) {
  SANI_UEFI_NVRAM_CTX *c = (SANI_UEFI_NVRAM_CTX *)ctx;
  EFI_STATUS s;
  if (!c || !c->BlockIo || !c->BlockIo->Media || c->BlockSize == 0) return -1;
  if (c->BlockIo->Media->ReadOnly) return -5;
  if ((offset % c->BlockSize) != 0 || (len % c->BlockSize) != 0) return -2;
  if ((UINT64)offset + len > c->TotalBytes) return -3;
  s = c->BlockIo->WriteBlocks(c->BlockIo, c->BlockIo->Media->MediaId,
                              (EFI_LBA)(offset / c->BlockSize), (UINTN)len, (VOID *)buf);
  if (EFI_ERROR(s)) return -4;
  (VOID)c->BlockIo->FlushBlocks(c->BlockIo);
  return 0;
}

static int FileReadAt(void *ctx, uint32_t offset, void *buf, uint32_t len) {
  SANI_UEFI_NVRAM_CTX *c = (SANI_UEFI_NVRAM_CTX *)ctx;
  UINTN sz = (UINTN)len;
  EFI_STATUS s;
  if (!c || !c->File) return -1;
  s = c->File->SetPosition(c->File, (UINT64)offset);
  if (EFI_ERROR(s)) return -2;
  s = c->File->Read(c->File, &sz, buf);
  return (EFI_ERROR(s) || sz != (UINTN)len) ? -3 : 0;
}

static int FileWriteAt(void *ctx, uint32_t offset, const void *buf, uint32_t len) {
  SANI_UEFI_NVRAM_CTX *c = (SANI_UEFI_NVRAM_CTX *)ctx;
  UINTN sz = (UINTN)len;
  EFI_STATUS s;
  if (!c || !c->File) return -1;
  s = c->File->SetPosition(c->File, (UINT64)offset);
  if (EFI_ERROR(s)) return -2;
  s = c->File->Write(c->File, &sz, (VOID *)buf);
  if (EFI_ERROR(s) || sz != (UINTN)len) return -3;
  (VOID)c->File->Flush(c->File);
  return 0;
}

VOID SanIUefiNvramDiscover(SANI_UEFI_NVRAM_CTX *Ctx, EFI_BOOT_SERVICES *Bs) {
  EFI_HANDLE *handles = NULL;
  UINTN count = 0, i;
  EFI_STATUS s;

  if (!Ctx || !Bs) return;
  for (i = 0; i < sizeof(*Ctx); ++i) ((UINT8 *)Ctx)[i] = 0;
  Ctx->Kind = SANI_NVRAM_BACKEND_VOLATILE;

  /* ---- Tier 1: Dedicated 4 MiB GPT Partition (SAN_I_NVRAM Type GUID) ---- */
  s = Bs->LocateHandleBuffer(ByProtocol, &gPartInfoGuid, NULL, &count, &handles);
  if (!EFI_ERROR(s) && handles) {
    for (i = 0; i < count; ++i) {
      EFI_PARTITION_INFO_PROTOCOL *pi = NULL;
      EFI_BLOCK_IO_PROTOCOL *bio = NULL;
      if (EFI_ERROR(Bs->HandleProtocol(handles[i], &gPartInfoGuid, (VOID **)&pi)) || !pi) continue;
      if (pi->Type != PARTITION_TYPE_GPT) continue;
      if (!SameGuid(&pi->Info.Gpt.PartitionTypeGUID, &gNvramTypeGuid)) continue;
      if (EFI_ERROR(Bs->HandleProtocol(handles[i], &gBlockIoGuid, (VOID **)&bio)) || !bio || !bio->Media) continue;
      if (!bio->Media->LogicalPartition || bio->Media->BlockSize == 0) continue;
      {
        UINT64 total = ((UINT64)bio->Media->LastBlock + 1ULL) * (UINT64)bio->Media->BlockSize;
        if (total < SANI_NVRAM_TOTAL_BYTES) continue;
        if ((SANI_NVRAM_BLOCK_SIZE % bio->Media->BlockSize) != 0) continue;
        Ctx->Kind       = SANI_NVRAM_BACKEND_GPT_PARTITION;
        Ctx->BlockIo    = bio;
        Ctx->BlockSize  = bio->Media->BlockSize;
        Ctx->TotalBytes = total;
        Ctx->Io.read_at  = BlockReadAt;
        Ctx->Io.write_at = BlockWriteAt;
        Ctx->Io.ctx      = Ctx;
        Bs->FreePool(handles);
        return;
      }
    }
    Bs->FreePool(handles);
  }

  /* ---- Tier 2: Existing-Tablet Fallback (\EFI\SANI\NVRAM.BIN on ESP) ---- */
  handles = NULL;
  count = 0;
  s = Bs->LocateHandleBuffer(ByProtocol, &gSfsGuid, NULL, &count, &handles);
  if (!EFI_ERROR(s) && handles) {
    for (i = 0; i < count; ++i) {
      EFI_SIMPLE_FILE_SYSTEM_PROTOCOL *sfs = NULL;
      EFI_FILE_PROTOCOL *root = NULL, *f = NULL;
      if (EFI_ERROR(Bs->HandleProtocol(handles[i], &gSfsGuid, (VOID **)&sfs)) || !sfs) continue;
      if (EFI_ERROR(sfs->OpenVolume(sfs, &root)) || !root) continue;
      s = root->Open(root, &f, L"\\EFI\\SANI\\NVRAM.BIN",
                     EFI_FILE_MODE_READ | EFI_FILE_MODE_WRITE, 0);
      if (!EFI_ERROR(s) && f) {
        Ctx->Kind       = SANI_NVRAM_BACKEND_ESP_FILE;
        Ctx->RootDir    = root;
        Ctx->File       = f;
        Ctx->BlockSize  = SANI_NVRAM_BLOCK_SIZE;
        Ctx->TotalBytes = SANI_NVRAM_TOTAL_BYTES;
        Ctx->Io.read_at  = FileReadAt;
        Ctx->Io.write_at = FileWriteAt;
        Ctx->Io.ctx      = Ctx;
        Bs->FreePool(handles);
        return;
      }
      root->Close(root);
    }
    Bs->FreePool(handles);
  }
}

VOID SanIUefiNvramClose(SANI_UEFI_NVRAM_CTX *Ctx) {
  if (!Ctx) return;
  if (Ctx->File) { Ctx->File->Close(Ctx->File); Ctx->File = NULL; }
  if (Ctx->RootDir) { Ctx->RootDir->Close(Ctx->RootDir); Ctx->RootDir = NULL; }
  Ctx->BlockIo = NULL;
}
