/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Board-specific ReadyToBoot provider for MT6789 (MT6789 + MT6631) ConnSys
 * and Bluetooth 5.4 (ACPI\SANI0006, \_SB.WCN0).
 *
 * - Strictly verifies MT6789 BootInfo HOB + live LK FDT before any MMIO.
 *   Refuses silently on QEMU / foreign boards with zero MMIO or ACPI changes.
 * - Loads stock 1d_1 ROM patches from a separate private FV RAW section
 *   (GUID 9F5B8C3D-1301-4C8A-A4E2-74D108B4A1D1) with exact SHA-256 verification.
 * - Reuses the native-verified ConnSysEfi006 single-reset + LK FDT EMI
 *   (0x7E000000) + BTIF Mandatory STP (seq=0, crc=0x0000) WMT/HCI_RESET flow.
 * - Shares marker GUID with volatile BTACPI.EFI so both are mutually idempotent.
 * - Never writes flash, UFS, or persistent storage; if ConnSys arming fails,
 *   powers ConnSys cleanly off and leaves boot unaffected.
 */
#include <PiDxe.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/DxeServicesLib.h>
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include "PlatformTablesDiag.h"
#include "Sha256.h"
#include "MtkConnSysRegs.h"
#include "MtkConnSysHw.h"
#include "MtkBtif.h"
#include "MtkStp.h"
#include "MtkWmt.h"
#include "ConnSysBtAml.h"

EFI_STATUS Mtk6631BtBoardCheckAndGetEmi(UINT64 *OutEmiPhys);

typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} MTK_BT_ACPI_MARKER;

/* Shared with volatile BTACPI.EFI (ConnSysAcpiLoader.c) for mutual idempotency */
STATIC EFI_GUID mBtMarkerGuid = {
  0x4f91a2c6, 0x7b38, 0x4d1e, { 0x9c, 0x62, 0x15, 0x84, 0xd0, 0x3b, 0x7a, 0x06 }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

/* Private FV RAW payload bundle (16-byte header + stock mcu/bt/wifi 1d_1 ROM patches) */
STATIC EFI_GUID mPayloadGuid = {
  0x9f5b8c3d, 0x1301, 0x4c8a, { 0xa4, 0xe2, 0x74, 0xd1, 0x08, 0xb4, 0xa1, 0xd1 }
};

#define MTK_CONNSYS_BUNDLE_MAGIC     0x31443143U /* "C1D1" */
#define MTK_CONNSYS_BUNDLE_BYTES     1128692U

typedef struct {
  UINT32 Magic;
  UINT32 McuLen;
  UINT32 BtLen;
  UINT32 WifiLen;
} MTK_CONNSYS_BUNDLE_HDR;

STATIC CONST UINT8 mExpectedBundleSha256[32] = {
  0x88, 0x6d, 0xbe, 0xb8, 0x3e, 0xfc, 0xa2, 0x7c,
  0x04, 0xe9, 0xd0, 0x99, 0x36, 0x60, 0x19, 0x5c,
  0x59, 0xeb, 0x60, 0x56, 0xd3, 0x73, 0x11, 0x2f,
  0x4b, 0xd3, 0x9b, 0x4c, 0x18, 0x44, 0xd2, 0x58
};

/* ==================== Low-level MMIO / D-Cache / PWRAP ==================== */

STATIC UINT32 BankBasePa(MTK_CONNSYS_REG_BANK Bank) {
  switch (Bank) {
    case MTK_CONNSYS_REG_INFRACFG_AO:      return MTK_PA_INFRACFG_AO;
    case MTK_CONNSYS_REG_GPIO:             return MTK_PA_GPIO;
    case MTK_CONNSYS_REG_SPM:              return MTK_PA_SPM;
    case MTK_CONNSYS_REG_TOPRGU:           return MTK_PA_TOPRGU;
    case MTK_CONNSYS_REG_IOCFG_CONNSYS:    return MTK_PA_IOCFG_CONNSYS;
    case MTK_CONNSYS_REG_CONSYS_MCU:       return MTK_PA_CONSYS_MCU;
    case MTK_CONNSYS_REG_MCU_TOP_MISC_OFF: return MTK_PA_MCU_TOP_MISC_OFF;
    case MTK_CONNSYS_REG_CONSYS_CHIPID:    return MTK_PA_CONSYS_CHIPID;
    case MTK_CONNSYS_REG_CONSYS_MEM_PDN:   return MTK_PA_CONSYS_MEM_PDN;
    case MTK_CONNSYS_REG_MCU_TOP_MISC_ON:  return MTK_PA_MCU_TOP_MISC_ON;
    case MTK_CONNSYS_REG_CONSYS_RF_SPI:    return MTK_PA_CONSYS_RF_SPI;
    case MTK_CONNSYS_REG_BTIF:             return MTK_PA_BTIF;
    default:                       return 0U;
  }
}

STATIC UINT32 DxeMmioR32(UINTN Addr) {
  UINT32 v = MmioRead32(Addr);
  __asm__ volatile("dsb ld" ::: "memory");
  return v;
}

STATIC VOID DxeMmioW32(UINTN Addr, UINT32 Val) {
  __asm__ volatile("dsb st" ::: "memory");
  MmioWrite32(Addr, Val);
  __asm__ volatile("dsb sy" ::: "memory");
}

STATIC VOID CleanDcacheRange(UINTN Addr, UINTN Len) {
  UINTN p = Addr & ~(UINTN)63U;
  UINTN end = Addr + Len;
  while (p < end) {
    __asm__ volatile("dc cvac, %0" :: "r"(p) : "memory");
    p += 64U;
  }
  __asm__ volatile("dsb sy\nisb" ::: "memory");
}

STATIC bool DxeRead32(void *Ctx, MTK_CONNSYS_REG_BANK Bank, uint32_t Off, uint32_t *Val) {
  UINT32 base = BankBasePa(Bank);
  (VOID)Ctx;
  if (base == 0U || Off >= MTK_MMIO_PAGE_SIZE || (Off & 3U) != 0U || !Val) return false;
  *Val = DxeMmioR32((UINTN)(base + Off));
  return true;
}

STATIC bool DxeWrite32(void *Ctx, MTK_CONNSYS_REG_BANK Bank, uint32_t Off, uint32_t Val) {
  UINT32 base = BankBasePa(Bank);
  (VOID)Ctx;
  if (base == 0U || Off >= MTK_MMIO_PAGE_SIZE || (Off & 3U) != 0U) return false;
  DxeMmioW32((UINTN)(base + Off), Val);
  return true;
}

STATIC void DxeDelayUs(void *Ctx, uint32_t Us) {
  (VOID)Ctx;
  if (Us > 0U) {
    gBS->Stall((UINTN)Us);
  }
}

enum {
  PWRAP_SWINF2_CMD    = 0x880U,
  PWRAP_SWINF2_WDATA  = 0x884U,
  PWRAP_SWINF2_RDATA  = 0x894U,
  PWRAP_SWINF2_VLDCLR = 0x8A4U,
  PWRAP_SWINF2_STATUS = 0x8A8U,
  PWRAP_FSM_IDLE      = 0U,
  PWRAP_FSM_WFVLDCLR  = 6U,
  PWRAP_CMD_WRITE_BIT = 0x20000000U
};

STATIC bool PwrapWait(UINT32 Expected) {
  UINT32 i;
  for (i = 0; i < 1000U; ++i) {
    UINT32 sta = DxeMmioR32((UINTN)(MTK_PA_PWRAP + PWRAP_SWINF2_STATUS));
    if (sta == 0xFFFFFFFFU) return false;
    if (((sta >> 1) & 7U) == Expected) return true;
    gBS->Stall(10U);
  }
  return false;
}

STATIC bool DxePwrapRead16(void *Ctx, uint32_t Addr, uint16_t *Val) {
  UINT32 d;
  (VOID)Ctx;
  if (!Val || !PwrapWait(PWRAP_FSM_IDLE)) return false;
  DxeMmioW32((UINTN)(MTK_PA_PWRAP + PWRAP_SWINF2_CMD), Addr & 0xFFFFU);
  if (!PwrapWait(PWRAP_FSM_WFVLDCLR)) return false;
  d = DxeMmioR32((UINTN)(MTK_PA_PWRAP + PWRAP_SWINF2_RDATA));
  DxeMmioW32((UINTN)(MTK_PA_PWRAP + PWRAP_SWINF2_VLDCLR), 1U);
  if (d == 0xFFFFFFFFU || !PwrapWait(PWRAP_FSM_IDLE)) return false;
  *Val = (uint16_t)(d & 0xFFFFU);
  return true;
}

STATIC bool DxePwrapWrite16(void *Ctx, uint32_t Addr, uint16_t Val) {
  (VOID)Ctx;
  if (!PwrapWait(PWRAP_FSM_IDLE)) return false;
  DxeMmioW32((UINTN)(MTK_PA_PWRAP + PWRAP_SWINF2_WDATA), (UINT32)Val);
  DxeMmioW32((UINTN)(MTK_PA_PWRAP + PWRAP_SWINF2_CMD), (Addr & 0xFFFFU) | PWRAP_CMD_WRITE_BIT);
  return PwrapWait(PWRAP_FSM_IDLE);
}

/* ==================== BTIF Mandatory STP Transaction ==================== */

typedef struct {
  UINT32 Count;
  UINT8  LastCh;
  UINT16 LastLen;
  UINT8  LastPayload[128];
} DXE_STP_CAP;

STATIC void OnDxeStpFrame(void *Ctx, uint8_t Ch, const uint8_t *Data, uint16_t Len, uint8_t Seq, uint8_t Ack) {
  DXE_STP_CAP *c = (DXE_STP_CAP *)Ctx;
  UINT16 copyLen;
  (VOID)Seq;
  (VOID)Ack;
  if (!c) return;
  ++c->Count;
  c->LastCh = Ch;
  copyLen = (Len > sizeof(c->LastPayload)) ? (UINT16)sizeof(c->LastPayload) : Len;
  c->LastLen = copyLen;
  if (copyLen > 0 && Data) {
    CopyMem(c->LastPayload, Data, copyLen);
  }
}

STATIC BOOLEAN DxeBtifStpTransact(
  CONST MTK_CONNSYS_IO_OPS *Ops,
  UINT8                     Channel,
  CONST UINT8              *Cmd,
  UINT16                    CmdLen,
  DXE_STP_CAP              *Cap,
  UINT32                    WaitMs
) {
  UINT8 wire[160];
  size_t wireLen, sent = 0;
  MTK_STP_PARSER parser;
  UINT32 ms;

  Cap->Count = 0;
  Cap->LastCh = 0xFFU;
  Cap->LastLen = 0;

  wireLen = MtkStpEncodeFrame(MTK_STP_MODE_MAND_BTIF, false, Channel, 0u, 0u,
                              Cmd, CmdLen, wire, sizeof(wire));
  if (wireLen == 0) return FALSE;

  if (MtkBtifTxBytes(Ops, wire, wireLen, 2000u, &sent) != MTK_CONNSYS_OK || sent != wireLen) {
    return FALSE;
  }

  MtkStpParserInit(&parser, MTK_STP_MODE_MAND_BTIF, false, OnDxeStpFrame, Cap);
  for (ms = 0; ms < WaitMs; ++ms) {
    UINT8 chunk[64];
    size_t got = 0;
    (void)MtkBtifRxBytes(Ops, chunk, sizeof(chunk), 10u, &got);
    if (got > 0) {
      MtkStpParserFeed(&parser, chunk, got);
      if (Cap->Count > 0) {
        size_t extra = 0;
        (void)MtkBtifRxBytes(Ops, chunk, sizeof(chunk), 20u, &extra);
        return TRUE;
      }
    }
    gBS->Stall(1000U);
  }
  return FALSE;
}

/* ==================== Payload Load & ConnSys Arming ==================== */

STATIC EFI_STATUS CopyRomPatchToEmi(CONST UINT8 *PatchBlob, UINT32 PatchLen, UINT64 EmiPhys) {
  MTK_ROM_PATCH_INFO pinfo;
  UINTN dest;
  if (!MtkWmtParseRomPatchHeader(PatchBlob, PatchLen, &pinfo)) {
    return EFI_COMPROMISED_DATA;
  }
  if ((UINT64)pinfo.EmiOffsetBytes + (UINT64)pinfo.PayloadSize > (UINT64)MTK_CONSYS_EMI_SIZE) {
    return EFI_BUFFER_TOO_SMALL;
  }
  dest = (UINTN)(EmiPhys + (UINT64)pinfo.EmiOffsetBytes);
  CopyMem((VOID *)dest, PatchBlob + pinfo.PayloadOffset, pinfo.PayloadSize);
  CleanDcacheRange(dest, pinfo.PayloadSize);
  return EFI_SUCCESS;
}

STATIC EFI_STATUS ArmConnSysBluetooth(UINT64 EmiPhys) {
  MTK_CONNSYS_IO_OPS ops;
  MTK_CONNSYS_PROBE_INFO info;
  MTK_CONNSYS_STATUS cst;
  uint16_t adie = 0U;
  uint32_t raw6631 = 0, raw6635 = 0, idleReg = 0, cpupcr = 0;
  VOID *bundleRaw = NULL;
  UINTN bundleSize = 0;
  MTK_CONNSYS_BUNDLE_HDR hdr;
  UINT8 digest[32];
  MTK_SHA256 sha;
  UINTN i;
  EFI_STATUS Status;
  UINT8 drain[64];
  size_t drainGot = 0;
  UINT8 cmd[24];
  size_t cmdLen;
  DXE_STP_CAP cap;
  STATIC CONST UINT8 kHciReset[4] = { 0x01U, 0x03U, 0x0CU, 0x00U };

  ZeroMem(&ops, sizeof(ops));
  ops.Read32       = DxeRead32;
  ops.Write32      = DxeWrite32;
  ops.DelayUs      = DxeDelayUs;
  ops.PwrapRead16  = DxePwrapRead16;
  ops.PwrapWrite16 = DxePwrapWrite16;

  /* Fast-path: if already awake at 0x1D1E on this boot, do not re-power */
  if (MtkConnSysReadStatusSnapshot(&ops, &info) == MTK_CONNSYS_OK &&
      info.PwrStatusOn && info.ChipId == MTK_CONSYS_EXPECT_CHIPID &&
      DxeMmioR32((UINTN)(MTK_PA_CONSYS_MCU + MTK_CONSYS_IDLE_STATUS)) == MTK_CONSYS_IDLE_MAGIC) {
    return EFI_SUCCESS;
  }

  /* 1. Load & SHA-256 verify private 1d_1 ROM patch bundle from FV */
  Status = GetSectionFromAnyFv(&mPayloadGuid, EFI_SECTION_RAW, 0, &bundleRaw, &bundleSize);
  if (EFI_ERROR(Status)) {
    return Status;
  }
  if (bundleSize != MTK_CONNSYS_BUNDLE_BYTES) {
    gBS->FreePool(bundleRaw);
    return EFI_BAD_BUFFER_SIZE;
  }
  MtkSha256Init(&sha);
  MtkSha256Update(&sha, (CONST UINT8 *)bundleRaw, (MTK_U32)bundleSize);
  MtkSha256Final(&sha, digest);
  for (i = 0; i < 32U; ++i) {
    if (digest[i] != mExpectedBundleSha256[i]) {
      gBS->FreePool(bundleRaw);
      return EFI_SECURITY_VIOLATION;
    }
  }
  CopyMem(&hdr, bundleRaw, sizeof(hdr));
  if (hdr.Magic != MTK_CONNSYS_BUNDLE_MAGIC ||
      sizeof(hdr) + (UINTN)hdr.McuLen + (UINTN)hdr.BtLen + (UINTN)hdr.WifiLen != bundleSize) {
    gBS->FreePool(bundleRaw);
    return EFI_COMPROMISED_DATA;
  }

  /* 2. Enable PMIC VCN18/28/33_BT + DCXO XO_WCN SW-ON */
  cst = MtkConnSysEnablePmicRails(&ops, true, false);
  if (cst != MTK_CONNSYS_OK) {
    gBS->FreePool(bundleRaw);
    return EFI_DEVICE_ERROR;
  }

  /* 3. Single-reset ConnSys power-on while MCU stays held in TOPRGU reset */
  cst = MtkConnSysPowerOnCore(&ops, EmiPhys, MTK_CONSYS_EMI_SIZE, true);
  if (cst != MTK_CONNSYS_OK) {
    goto FailPowerOff;
  }
  DxeMmioW32((UINTN)(MTK_PA_CONSYS_MCU_CFG + MTK_CONSYS_PDMA_AXI_RREADY),
             DxeMmioR32((UINTN)(MTK_PA_CONSYS_MCU_CFG + MTK_CONSYS_PDMA_AXI_RREADY)) | MTK_CONSYS_PDMA_AXI_BIT);

  if (MtkConnSysPollChipId(&ops, 20u, &info) != MTK_CONNSYS_OK) {
    goto FailPowerOff;
  }
  if (MtkConnSysDetectAdieRaw(&ops, &adie, &raw6631, &raw6635) != MTK_CONNSYS_OK ||
      adie != MTK_ADIE_MT6631) {
    goto FailPowerOff;
  }

  /* 4. Copy stripped MCU/BT/Wi-Fi 1d_1 ROM patches into LK EMI + clean D-cache */
  {
    CONST UINT8 *pMcu  = (CONST UINT8 *)bundleRaw + sizeof(hdr);
    CONST UINT8 *pBt   = pMcu + hdr.McuLen;
    CONST UINT8 *pWifi = pBt + hdr.BtLen;
    if (EFI_ERROR(CopyRomPatchToEmi(pMcu, hdr.McuLen, EmiPhys)) ||
        EFI_ERROR(CopyRomPatchToEmi(pBt, hdr.BtLen, EmiPhys)) ||
        EFI_ERROR(CopyRomPatchToEmi(pWifi, hdr.WifiLen, EmiPhys))) {
      goto FailPowerOff;
    }
  }
  gBS->FreePool(bundleRaw);
  bundleRaw = NULL;

  /* 5. Select MT6631, init BTIF PIO, release MCU reset ONCE, wait idle 0x1D1E */
  (void)MtkConnSysSelectAdie(&ops, MTK_ADIE_MT6631);
  (void)MtkBtifInitPio(&ops, false);
  if (MtkConnSysReleaseResetAndPollChipId(&ops, 20u, &info) != MTK_CONNSYS_OK) {
    goto FailPowerOff;
  }
  if (MtkConnSysPollGotoIdle(&ops, 60u, &idleReg, &cpupcr) != MTK_CONNSYS_OK ||
      idleReg != MTK_CONSYS_IDLE_MAGIC) {
    goto FailPowerOff;
  }

  /* 6. Wake ConnSys BTIF & bring up BT over BTIF Mandatory STP (seq=0, crc=0) */
  DxeMmioW32((UINTN)(MTK_PA_CONN_HIF_WAKE + MTK_CONN_HIF_WAKE_BTIF), 1U);
  gBS->Stall(1000U);
  (void)MtkBtifWakeupConnSys(&ops);
  gBS->Stall(10000U);
  (void)MtkBtifRxBytes(&ops, drain, sizeof(drain), 50u, &drainGot);

  cmdLen = MtkWmtBuildResetCmd(cmd, sizeof(cmd));
  if (!DxeBtifStpTransact(&ops, MTK_STP_CH_WMT, cmd, (UINT16)cmdLen, &cap, 500U) ||
      cap.LastLen < 5U || cap.LastPayload[0] != MTK_WMT_PKT_EVT || cap.LastPayload[4] != 0U) {
    goto FailPowerOff;
  }

  cmdLen = MtkWmtBuildCoClockCmd(cmd, sizeof(cmd));
  if (!DxeBtifStpTransact(&ops, MTK_STP_CH_WMT, cmd, (UINT16)cmdLen, &cap, 500U) ||
      cap.LastLen < 5U || cap.LastPayload[0] != MTK_WMT_PKT_EVT || cap.LastPayload[4] != 0U) {
    goto FailPowerOff;
  }

  cmdLen = MtkWmtBuildFuncCtrlCmd(MTK_WMT_DRV_BT, true, cmd, sizeof(cmd));
  if (!DxeBtifStpTransact(&ops, MTK_STP_CH_WMT, cmd, (UINT16)cmdLen, &cap, 2000U) ||
      cap.LastLen < 5U || cap.LastPayload[0] != MTK_WMT_PKT_EVT || cap.LastPayload[4] != 0U) {
    goto FailPowerOff;
  }

  if (!DxeBtifStpTransact(&ops, MTK_STP_CH_BT, kHciReset, sizeof(kHciReset), &cap, 1000U) ||
      cap.LastLen < 7U || cap.LastPayload[0] != 0x04U || cap.LastPayload[1] != 0x0EU ||
      cap.LastPayload[6] != 0x00U) {
    goto FailPowerOff;
  }

  return EFI_SUCCESS;

FailPowerOff:
  if (bundleRaw) gBS->FreePool(bundleRaw);
  (void)MtkConnSysPowerOffCore(&ops);
  return EFI_DEVICE_ERROR;
}

/* ==================== ReadyToBoot Callback & Entry ==================== */

STATIC VOID EFIAPI InstallConnSysBtTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK_BT_ACPI_MARKER *Marker;
  VOID *Existing;
  UINT64 EmiPhys = 0;

  (VOID)Context;
  gBS->CloseEvent(Event);

  Status = Mtk6631BtBoardCheckAndGetEmi(&EmiPhys);
  if (EFI_ERROR(Status)) {
    return;
  }

  Status = EfiGetSystemConfigurationTable(&mDiagGuid, (VOID **)&Diag);
  if (EFI_ERROR(Status) || !Diag || Diag->Version != 1 || Diag->Size != sizeof(*Diag) ||
      EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || Diag->AcpiCount != 4) {
    return;
  }

  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mBtMarkerGuid, &Existing))) {
    return;
  }

  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) {
    return;
  }

  Status = ArmConnSysBluetooth(EmiPhys);
  if (EFI_ERROR(Status)) {
    DEBUG((DEBUG_ERROR, "Mtk6631ConnSysBtDxe: ArmConnSysBluetooth failed (%r)\n", Status));
    return;
  }

  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) {
    return;
  }

  Marker->Signature = 0x36304E4357333150ULL; /* 'MtkWCN06' */
  Status = Acpi->InstallAcpiTable(Acpi, (VOID *)mConnSysBtAml, sizeof(mConnSysBtAml), &Marker->TableKey);
  if (EFI_ERROR(Status)) {
    FreePool(Marker);
    return;
  }

  Status = gBS->InstallConfigurationTable(&mBtMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    if (!EFI_ERROR(Acpi->UninstallAcpiTable(Acpi, Marker->TableKey))) {
      FreePool(Marker);
    }
    return;
  }

  DEBUG((DEBUG_INFO, "Mtk6631ConnSysBtDxe: MT6631 BT5.4 armed (EMI=0x%lx) + ACPI\\SANI0006 installed\n", EmiPhys));
}

EFI_STATUS EFIAPI ConnSysBtDxeEntry(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable) {
  EFI_EVENT Event = NULL;
  (VOID)ImageHandle;
  (VOID)SystemTable;

  return gBS->CreateEventEx(
           EVT_NOTIFY_SIGNAL,
           TPL_CALLBACK,
           InstallConnSysBtTable,
           NULL,
           &gEfiEventReadyToBootGuid,
           &Event
           );
}
