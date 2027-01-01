/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Permanent ReadyToBoot DXE provider for MT6789 Path C2 S-EL1 fTPM 2.0
 * (ACPI TPM2 Rev 4 Start Method 11 SMC 0xB2005711 + \_SB.TPM0 MSFT0101).
 *
 * Safety & Compatibility Guarantees:
 *   1. Strictly verifies MT6789 BootInfo HOB + live LK FDT + PlatformTablesDiag.
 *      Refuses silently on QEMU / foreign boards with ZERO SMC and ZERO ACPI changes.
 *   2. Safe auto-detect on stock tee_a: probes SMC 0xB2005713 op=0 GET_STATUS.
 *      If Path C2 S-EL1 fTPM is NOT installed in tee_a, exits silently with ZERO
 *      fake TPM2 ACPI tables installed (100% compatible with stock tee_a!).
 *   3. Honors SAN I BIOS UI v2 NVRAM toggles (`tpm_enable`, `tpm_nv_auto_sync`,
 *      `tpm_clear_pending`) across Tier-1 (4 MiB GPT) and Tier-2 (\EFI\SANI\NVRAM.BIN).
 *   4. Shares marker GUID 5a7f2c11-1301-4b9e-8820-5711aa334c02 with FTPMACPI.EFI.
 */
#include <PiDxe.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include <IndustryStandard/Acpi.h>
#include <IndustryStandard/Tpm2Acpi.h>
#include "PlatformTablesDiag.h"
#include "MtkFtpmSmcAbi.h"
#include "SanIUefiNvram.h"
#include "FtpmAml.h"

#define MTK_FTPM_PLACEHOLDER_PA  0x7FF00000U
#define MTK_FTPM_SEALED_NV_LEN   16440U

EFI_STATUS MtkFtpmDxeBoardCheck(VOID);

typedef struct {
  UINT64 Signature;
  UINT64 CrbPa;
  UINTN  Tpm2TableKey;
  UINTN  SsdtTableKey;
} MTK_FTPM_ACPI_MARKER;

typedef struct {
  UINT64 x0;
  UINT64 x1;
  UINT64 x2;
  UINT64 x3;
} MTK_FTPM_SMC_RET;

#pragma pack(1)
typedef struct {
  EFI_TPM2_ACPI_TABLE                                    Base;
  EFI_TPM2_ACPI_START_METHOD_SPECIFIC_PARAMETERS_ARM_SMC ArmSmc;
} MTK_FTPM_TPM2_ACPI_TABLE_SMC;
#pragma pack()

STATIC EFI_GUID mFtpmMarkerGuid = {
  0x5a7f2c11, 0x1301, 0x4b9e, { 0x88, 0x20, 0x57, 0x11, 0xaa, 0x33, 0x4c, 0x02 }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

STATIC SANI_UEFI_NVRAM_CTX mNvCtx;
STATIC UINT8 mNvScratch[20480];

STATIC MTK_FTPM_SMC_RET DoSmc(UINT64 a0, UINT64 a1, UINT64 a2, UINT64 a3) {
  register UINT64 r0 __asm__("x0") = a0;
  register UINT64 r1 __asm__("x1") = a1;
  register UINT64 r2 __asm__("x2") = a2;
  register UINT64 r3 __asm__("x3") = a3;
  MTK_FTPM_SMC_RET ret;
  __asm__ volatile(
    "smc #0"
    : "+r"(r0), "+r"(r1), "+r"(r2), "+r"(r3)
    :
    : "x4", "x5", "x6", "x7", "x8", "x9", "x10", "x11",
      "x12", "x13", "x14", "x15", "x16", "x17", "memory"
  );
  ret.x0 = r0; ret.x1 = r1; ret.x2 = r2; ret.x3 = r3;
  return ret;
}

STATIC UINT8 ComputeAcpiChecksum(CONST UINT8 *Buf, UINTN Len) {
  UINTN i;
  UINT8 Sum = 0;
  for (i = 0; i < Len; ++i) Sum = (UINT8)(Sum + Buf[i]);
  return (UINT8)(0U - Sum);
}

STATIC VOID BuildTpm2Table(MTK_FTPM_TPM2_ACPI_TABLE_SMC *Tbl, UINT64 CrbPa) {
  STATIC CONST UINT8 kOemId[6]  = { 'P', '1', '3', '0', '0', '1' };
  STATIC CONST UINT8 kOemTbl[8] = { 'P', '1', '3', 'T', 'P', 'M', '2', '0' };
  ZeroMem(Tbl, sizeof(*Tbl));
  Tbl->Base.Header.Signature       = 0x324D5054U;
  Tbl->Base.Header.Length          = (UINT32)sizeof(*Tbl);
  Tbl->Base.Header.Revision        = EFI_TPM2_ACPI_TABLE_REVISION_4;
  CopyMem(Tbl->Base.Header.OemId, kOemId, sizeof(kOemId));
  CopyMem(&Tbl->Base.Header.OemTableId, kOemTbl, sizeof(kOemTbl));
  Tbl->Base.Header.OemRevision     = 1U;
  Tbl->Base.Header.CreatorId       = 0x494E4153U;
  Tbl->Base.Header.CreatorRevision = 1U;
  Tbl->Base.Flags                  = 0U;
  Tbl->Base.AddressOfControlArea   = CrbPa + MTK_FTPM_CRB_CTRL_REQ;
  Tbl->Base.StartMethod            = EFI_TPM2_ACPI_TABLE_START_METHOD_COMMAND_RESPONSE_BUFFER_INTERFACE_WITH_SMC;
  Tbl->ArmSmc.SmcFunctionId        = MTK_FTPM_SMC_FTPM_CRB_START;
  Tbl->Base.Header.Checksum        = ComputeAcpiChecksum((CONST UINT8 *)Tbl, sizeof(*Tbl));
}

STATIC BOOLEAN PatchFtpmAml(UINT8 *Dst, UINTN Len, UINT32 CrbPa32) {
  UINTN i, Hits = 0, HitOff = 0;
  CopyMem(Dst, mFtpmAml, Len);
  for (i = 36; i + 4 <= Len; ++i) {
    UINT32 v = (UINT32)Dst[i] | ((UINT32)Dst[i + 1] << 8) |
               ((UINT32)Dst[i + 2] << 16) | ((UINT32)Dst[i + 3] << 24);
    if (v == MTK_FTPM_PLACEHOLDER_PA) {
      Hits++;
      HitOff = i;
    }
  }
  if (Hits != 1U) return FALSE;
  Dst[HitOff + 0] = (UINT8)(CrbPa32 & 0xFFU);
  Dst[HitOff + 1] = (UINT8)((CrbPa32 >> 8) & 0xFFU);
  Dst[HitOff + 2] = (UINT8)((CrbPa32 >> 16) & 0xFFU);
  Dst[HitOff + 3] = (UINT8)((CrbPa32 >> 24) & 0xFFU);
  Dst[9] = 0U;
  Dst[9] = ComputeAcpiChecksum(Dst, Len);
  return TRUE;
}

STATIC VOID CleanInvDCache(CONST VOID *Addr, UINTN Len) {
  UINT64 Ctr = 0;
  UINTN Line, Cur, End;
  if (!Addr || Len == 0) return;
  __asm__ volatile("mrs %0, ctr_el0" : "=r"(Ctr));
  Line = (UINTN)4U << ((Ctr >> 16) & 0xFU);
  if (Line < 16U) Line = 64U;
  Cur = ((UINTN)Addr) & ~(Line - 1U);
  End = ((UINTN)Addr) + Len;
  __asm__ volatile("dsb sy" ::: "memory");
  while (Cur < End) {
    __asm__ volatile("dc civac, %0" :: "r"(Cur) : "memory");
    Cur += Line;
  }
  __asm__ volatile("dsb sy\n\tisb" ::: "memory");
}

STATIC UINT32 RunCrbCmd(volatile UINT8 *CrbVa, CONST UINT8 *Cmd, UINT32 CmdLen) {
  UINT32 i;
  MTK_FTPM_SMC_RET r;
  for (i = 0; i < CmdLen; ++i) CrbVa[MTK_FTPM_CRB_DATA_BUFFER + i] = Cmd[i];
  CleanInvDCache((CONST VOID *)CrbVa, MTK_FTPM_CRB_PAGE_SIZE);
  *(volatile UINT32 *)(CrbVa + MTK_FTPM_CRB_CTRL_START) = 1U;
  CleanInvDCache((CONST VOID *)CrbVa, MTK_FTPM_CRB_PAGE_SIZE);
  r = DoSmc(MTK_FTPM_SMC_FTPM_CRB_START, 0, 0, 0);
  CleanInvDCache((CONST VOID *)CrbVa, MTK_FTPM_CRB_PAGE_SIZE);
  if (r.x0 != 0ULL || *(volatile UINT32 *)(CrbVa + MTK_FTPM_CRB_CTRL_START) != 0U) return 0xFFFFFFFFU;
  return ((UINT32)CrbVa[MTK_FTPM_CRB_DATA_BUFFER + 6] << 24) |
         ((UINT32)CrbVa[MTK_FTPM_CRB_DATA_BUFFER + 7] << 16) |
         ((UINT32)CrbVa[MTK_FTPM_CRB_DATA_BUFFER + 8] << 8)  |
          (UINT32)CrbVa[MTK_FTPM_CRB_DATA_BUFFER + 9];
}

STATIC VOID EFIAPI InstallFtpmTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK_FTPM_ACPI_MARKER *Marker;
  MTK_FTPM_SMC_RET r;
  EFI_PHYSICAL_ADDRESS CrbPa = 0xFFFFFFFFULL;
  MTK_FTPM_TPM2_ACPI_TABLE_SMC Tpm2Tbl;
  UINT8 PatchedAml[sizeof(mFtpmAml)];
  SANI_BIOS_SETTINGS Cfg;
  SANI_NVRAM_STATUS NvSta;
  VOID *Existing;
  UINTN i;
  BOOLEAN HasNvram = FALSE;
  BOOLEAN ImportedNv = FALSE;

  (VOID)Context;
  gBS->CloseEvent(Event);

  if (EFI_ERROR(MtkFtpmDxeBoardCheck())) return;

  Status = EfiGetSystemConfigurationTable(&mDiagGuid, (VOID **)&Diag);
  if (EFI_ERROR(Status) || !Diag || Diag->Version != 1 || Diag->Size != sizeof(*Diag) ||
      EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || Diag->AcpiCount != 4) {
    return;
  }

  /* Mutual idempotency with volatile FTPMACPI.EFI */
  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mFtpmMarkerGuid, &Existing))) return;

  /* Read SAN I NVRAM (Tier-1 GPT or Tier-2 ESP) if present to honor BIOS toggles */
  SanIBiosSettingsInitDefaults(&Cfg);
  SanIUefiNvramDiscover(&mNvCtx, gBS);
  if (mNvCtx.Kind != SANI_NVRAM_BACKEND_VOLATILE) {
    HasNvram = TRUE;
    (void)SanINvramLoadSettings(&mNvCtx.Io, &Cfg, &NvSta);
  }
  if (Cfg.tpm_enable == 0U) {
    DEBUG((DEBUG_INFO, "MtkTrustKernelFtpmAcpiDxe: fTPM disabled in SAN I BIOS settings; skipping.\n"));
    SanIUefiNvramClose(&mNvCtx);
    return;
  }

  /* Auto-detect live Path C2 S-EL1 fTPM engine (returns cleanly on stock tee_a!) */
  r = DoSmc(MTK_FTPM_SMC_FTPM_NV_SYNC, MTK_FTPM_OP_GET_STATUS, 0, 0);
  if (r.x0 != 0ULL || (UINT32)r.x3 != MTK_FTPM_MAGIC || (r.x1 & MTK_FTPM_STAT_MSTPM_ENGINE) == 0ULL) {
    DEBUG((DEBUG_INFO, "MtkTrustKernelFtpmAcpiDxe: Path C2 S-EL1 fTPM not active in tee_a (x0=0x%lx); skipping.\n", r.x0));
    SanIUefiNvramClose(&mNvCtx);
    return;
  }

  /* Seed 64 B live EL3 HW TRNG into S-EL1 DRBG */
  for (i = 0; i < 4; ++i) {
    MTK_FTPM_SMC_RET tr = DoSmc(MTK_FTPM_SMC_MTK_GET_RND_32, MTK_FTPM_SMC_MTK_GET_RND_MAGIC, 0, 0);
    if (tr.x0 != 0xFFFFFFFFFFFFFFFFULL) {
      UINT64 w0 = (tr.x0 & 0xFFFFFFFFULL) | ((tr.x1 & 0xFFFFFFFFULL) << 32);
      UINT64 w1 = (tr.x2 & 0xFFFFFFFFULL) | ((tr.x3 & 0xFFFFFFFFULL) << 32);
      (void)DoSmc(MTK_FTPM_SMC_FTPM_SEED_ENTROPY, w0, w1, (UINT64)i ^ 0x50313354ULL);
    }
  }

  /* Restore sealed TPM_NV.enc from SAN_I_NVRAM if auto-sync enabled and not pending clear */
  if (HasNvram && Cfg.tpm_nv_auto_sync && !Cfg.tpm_clear_pending) {
    uint32_t blobLen = 0;
    SANI_NVRAM_STATUS tSta;
    if (SanINvramLoadTpmBlob(&mNvCtx.Io, mNvScratch, sizeof(mNvScratch), &blobLen, &tSta) == 0 &&
        blobLen == MTK_FTPM_SEALED_NV_LEN) {
      EFI_PHYSICAL_ADDRESS nvPa = 0xFFFFFFFFULL;
      if (!EFI_ERROR(gBS->AllocatePages(AllocateMaxAddress, EfiBootServicesData, 5, &nvPa))) {
        CopyMem((VOID *)(UINTN)nvPa, mNvScratch, blobLen);
        CleanInvDCache((CONST VOID *)(UINTN)nvPa, 5U * 4096U);
        r = DoSmc(MTK_FTPM_SMC_FTPM_NV_SYNC, MTK_FTPM_OP_NV_IMPORT, (UINT64)nvPa, (UINT64)blobLen);
        if (r.x0 == 0ULL) ImportedNv = TRUE;
        ZeroMem((VOID *)(UINTN)nvPa, 5U * 4096U);
        CleanInvDCache((CONST VOID *)(UINTN)nvPa, 5U * 4096U);
        gBS->FreePages(nvPa, 5);
      }
    }
  }

  /* Allocate 4 KiB EfiACPIMemoryNVS CRB page below 4 GiB & register with S-EL1 */
  Status = gBS->AllocatePages(AllocateMaxAddress, EfiACPIMemoryNVS, 1, &CrbPa);
  if (EFI_ERROR(Status)) {
    SanIUefiNvramClose(&mNvCtx);
    return;
  }
  ZeroMem((VOID *)(UINTN)CrbPa, MTK_FTPM_CRB_PAGE_SIZE);
  CleanInvDCache((CONST VOID *)(UINTN)CrbPa, MTK_FTPM_CRB_PAGE_SIZE);
  r = DoSmc(MTK_FTPM_SMC_FTPM_REGISTER_CRB, (UINT64)CrbPa, MTK_FTPM_CRB_PAGE_SIZE, 0);
  CleanInvDCache((CONST VOID *)(UINTN)CrbPa, MTK_FTPM_CRB_PAGE_SIZE);
  if (r.x0 != 0ULL) {
    gBS->FreePages(CrbPa, 1);
    SanIUefiNvramClose(&mNvCtx);
    return;
  }

  /* Boot-time TPM2_Startup(CLEAR) + TPM2_SelfTest(FULL) */
  {
    STATIC CONST UINT8 kStartup[12]  = { 0x80,0x01, 0x00,0x00,0x00,0x0C, 0x00,0x00,0x01,0x44, 0x00,0x00 };
    STATIC CONST UINT8 kSelfTest[11] = { 0x80,0x01, 0x00,0x00,0x00,0x0B, 0x00,0x00,0x01,0x43, 0x01 };
    UINT32 rc1 = RunCrbCmd((volatile UINT8 *)(UINTN)CrbPa, kStartup, sizeof(kStartup));
    UINT32 rc2 = RunCrbCmd((volatile UINT8 *)(UINTN)CrbPa, kSelfTest, sizeof(kSelfTest));
    if ((rc1 != 0U && rc1 != 0x100U) || rc2 != 0U) {
      DEBUG((DEBUG_ERROR, "MtkTrustKernelFtpmAcpiDxe: TPM2 startup=0x%x selftest=0x%x failed\n", rc1, rc2));
      SanIUefiNvramClose(&mNvCtx);
      return;
    }
  }

  /* Persist initial sealed NV blob if none existed yet (or after queued clear) */
  if (HasNvram && Cfg.tpm_nv_auto_sync && (!ImportedNv || Cfg.tpm_clear_pending)) {
    EFI_PHYSICAL_ADDRESS nvPa = 0xFFFFFFFFULL;
    if (!EFI_ERROR(gBS->AllocatePages(AllocateMaxAddress, EfiBootServicesData, 5, &nvPa))) {
      ZeroMem((VOID *)(UINTN)nvPa, 5U * 4096U);
      CleanInvDCache((CONST VOID *)(UINTN)nvPa, 5U * 4096U);
      r = DoSmc(MTK_FTPM_SMC_FTPM_NV_SYNC, MTK_FTPM_OP_NV_EXPORT, (UINT64)nvPa, (UINT64)MTK_FTPM_SEALED_NV_LEN);
      CleanInvDCache((CONST VOID *)(UINTN)nvPa, 5U * 4096U);
      if (r.x0 == 0ULL && r.x1 == MTK_FTPM_SEALED_NV_LEN) {
        SANI_NVRAM_STATUS tSta;
        (void)SanINvramSaveTpmBlob(&mNvCtx.Io, (CONST VOID *)(UINTN)nvPa, MTK_FTPM_SEALED_NV_LEN, &tSta);
        if (Cfg.tpm_clear_pending) {
          Cfg.tpm_clear_pending = 0U;
          (void)SanINvramSaveSettings(&mNvCtx.Io, &Cfg, &NvSta);
        }
      }
      ZeroMem((VOID *)(UINTN)nvPa, 5U * 4096U);
      gBS->FreePages(nvPa, 5);
    }
  }
  SanIUefiNvramClose(&mNvCtx);

  BuildTpm2Table(&Tpm2Tbl, (UINT64)CrbPa);
  if (!PatchFtpmAml(PatchedAml, sizeof(PatchedAml), (UINT32)CrbPa)) return;

  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) return;

  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) return;
  Marker->Signature = 0x324D5054333150ULL;
  Marker->CrbPa     = (UINT64)CrbPa;

  Status = Acpi->InstallAcpiTable(Acpi, &Tpm2Tbl, sizeof(Tpm2Tbl), &Marker->Tpm2TableKey);
  if (EFI_ERROR(Status)) { FreePool(Marker); return; }

  Status = Acpi->InstallAcpiTable(Acpi, PatchedAml, sizeof(PatchedAml), &Marker->SsdtTableKey);
  if (EFI_ERROR(Status)) {
    (void)Acpi->UninstallAcpiTable(Acpi, Marker->Tpm2TableKey);
    FreePool(Marker);
    return;
  }

  Status = gBS->InstallConfigurationTable(&mFtpmMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    (void)Acpi->UninstallAcpiTable(Acpi, Marker->SsdtTableKey);
    (void)Acpi->UninstallAcpiTable(Acpi, Marker->Tpm2TableKey);
    FreePool(Marker);
    return;
  }

  DEBUG((DEBUG_INFO, "MtkTrustKernelFtpmAcpiDxe: Installed TPM2 + MSFT0101 CRB=0x%lx nv_import=%d\n",
         (UINT64)CrbPa, ImportedNv ? 1 : 0));
}

EFI_STATUS EFIAPI FtpmAcpiDxeEntry(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable) {
  EFI_EVENT Event;
  (VOID)ImageHandle;
  (VOID)SystemTable;
  return gBS->CreateEventEx(
    EVT_NOTIFY_SIGNAL, TPL_CALLBACK, InstallFtpmTable, NULL,
    &gEfiEventReadyToBootGuid, &Event
  );
}
