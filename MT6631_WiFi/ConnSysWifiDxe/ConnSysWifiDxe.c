/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Board-specific ReadyToBoot provider for MT6789 (MT6789 + MT6631) Wi-Fi Gen4m
 * AXI HIF (ACPI\SANI0007, \_SB.WIF0).
 *
 * - Strictly verifies MT6789 BootInfo HOB + live LK FDT + PlatformTablesDiag
 *   contract before any MMIO. Refuses silently on QEMU / foreign boards with
 *   zero MMIO and zero ACPI changes.
 * - Placed BEFORE Mtk6631ConnSysBtDxe in FVMAIN.inf because EDK II's
 *   CoreCreateEventInternal() prepends EVT_NOTIFY_SIGNAL events to
 *   gEventSignalQueue (InsertHeadList -> LIFO execution at TPL_CALLBACK),
 *   guaranteeing Mtk6631ConnSysBtDxe powers ConnSys and loads 1d_1 ROM patches
 *   FIRST, and Mtk6631ConnSysWifiDxe arms Wi-Fi handoff SECOND.
 * - Reuses the native-verified ConnSysEfi015 --arm-wifi-handoff sequence:
 *     1. Confirm ConnSys awake (ChipId=0x100C0000, valid EMI remap, BT armed)
 *     2. Enable PMIC VCN33_WIFI (0x1D2A bit 0 = 1) while preserving VCN18/28/33_BT
 *     3. Wake BTIF and send stock MT6789 mtk_wcn_soc_sw_init WMT commands
 *        (SET_CHIPID, GET_ADIE, COEX_WMT, COEX_WF_PATH)
 *     4. Claim Wi-Fi LPCTL Driver-Own (0x18007000 = 2, poll bit 0 == 0,
 *        0x7008 = 1, MDDP bit 23 = 0; fallback WMT_FUNC_CTRL(WIFI, ON))
 *     5. Install strictly disjoint ConnSysWifi.aml (ACPI\SANI0007)
 * - Shares marker GUID 7a3e4d12-9c8b-4f05-b128-6490e27f3c07 with volatile
 *   WIFIACPI.EFI for mutual idempotency.
 * - Never writes flash/UFS and never powers off ConnSys on Wi-Fi failure so
 *   Bluetooth 5.4 (ACPI\SANI0006), Battery (SANI0005), Touch (SANI0001),
 *   Mali (SANI0004), and OS boot remain completely unaffected.
 */
#include <PiDxe.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include "PlatformTablesDiag.h"
#include "MtkConnSysRegs.h"
#include "MtkConnSysHw.h"
#include "MtkBtif.h"
#include "MtkStp.h"
#include "MtkWmt.h"
#include "MtkWifi6631.h"
#include "ConnSysWifiAml.h"

EFI_STATUS Mtk6631BtBoardCheckAndGetEmi(UINT64 *OutEmiPhys);

typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} MTK_WIFI_ACPI_MARKER;

/* Shared with volatile WIFIACPI.EFI (WifiAcpiLoader.c) for mutual idempotency */
STATIC EFI_GUID mWifiMarkerGuid = {
  0x7a3e4d12, 0x9c8b, 0x4f05, { 0xb1, 0x28, 0x64, 0x90, 0xe2, 0x7f, 0x3c, 0x07 }
};
/* Marker published by Mtk6631ConnSysBtDxe once ConnSys + BT5.4 are armed */
STATIC EFI_GUID mBtMarkerGuid = {
  0x4f91a2c6, 0x7b38, 0x4d1e, { 0x9c, 0x62, 0x15, 0x84, 0xd0, 0x3b, 0x7a, 0x06 }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

/* Static (off-stack) MTK_WIFI_DEV instance to keep DXE stack usage minimal */
STATIC MTK_WIFI_DEV mWifiDev;

/* ==================== Low-level MMIO / PWRAP Helpers ==================== */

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

STATIC uint32_t DxeWifiReadBus32(void *Ctx, uint32_t OffFrom18000000) {
  (VOID)Ctx;
  if (OffFrom18000000 >= 0x100000U || (OffFrom18000000 & 3U) != 0U) return 0U;
  return DxeMmioR32((UINTN)(MTK_PA_WIFI_AXI + OffFrom18000000));
}

STATIC void DxeWifiWriteBus32(void *Ctx, uint32_t OffFrom18000000, uint32_t Val) {
  (VOID)Ctx;
  if (OffFrom18000000 >= 0x100000U || (OffFrom18000000 & 3U) != 0U) return;
  DxeMmioW32((UINTN)(MTK_PA_WIFI_AXI + OffFrom18000000), Val);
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
} DXE_WIFI_STP_CAP;

STATIC void OnWifiDxeStpFrame(void *Ctx, uint8_t Ch, const uint8_t *Data,
                              uint16_t Len, uint8_t Seq, uint8_t Ack) {
  DXE_WIFI_STP_CAP *c = (DXE_WIFI_STP_CAP *)Ctx;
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

STATIC BOOLEAN DxeWifiBtifStpTransact(
  CONST MTK_CONNSYS_IO_OPS *Ops,
  UINT8                     Channel,
  CONST UINT8              *Cmd,
  UINT16                    CmdLen,
  DXE_WIFI_STP_CAP         *Cap,
  UINT32                    WaitMs
) {
  UINT8 wire[160];
  size_t wireLen, sent = 0;
  MTK_STP_PARSER parser;
  UINT32 ms;

  Cap->Count   = 0;
  Cap->LastCh  = 0xFFU;
  Cap->LastLen = 0;

  wireLen = MtkStpEncodeFrame(MTK_STP_MODE_MAND_BTIF, false, Channel, 0u, 0u,
                              Cmd, CmdLen, wire, sizeof(wire));
  if (wireLen == 0) return FALSE;

  if (MtkBtifTxBytes(Ops, wire, wireLen, 2000u, &sent) != MTK_CONNSYS_OK || sent != wireLen) {
    return FALSE;
  }

  MtkStpParserInit(&parser, MTK_STP_MODE_MAND_BTIF, false, OnWifiDxeStpFrame, Cap);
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

/* ==================== Wi-Fi Gen4m Handoff Arming ==================== */

STATIC EFI_STATUS ArmConnSysWifiHandoff(VOID) {
  MTK_CONNSYS_IO_OPS ops;
  MTK_CONNSYS_PROBE_INFO info;
  uint32_t remap0;
  uint64_t emiPhys;
  uint16_t wfLdoPre = 0;
  UINT8 drain[64];
  size_t drainGot = 0;
  UINT8 cmd[24];
  size_t cmdLen;
  DXE_WIFI_STP_CAP cap;
  bool ok;

  static const uint8_t kSetChipId[9] = { 0x01u, 0x02u, 0x05u, 0x00u, 0x11u, 0x89u, 0x67u, 0x00u, 0x00u };
  static const uint8_t kGetAdie[5]   = { 0x01u, 0x02u, 0x01u, 0x00u, 0x12u };
  static const uint8_t kCoexWmt[6]   = { 0x01u, 0x10u, 0x02u, 0x00u, 0x01u, 0x01u };
  static const uint8_t kCoexWf[7]    = { 0x01u, 0x10u, 0x03u, 0x00u, 0x1Au, 0x0Fu, 0x00u };

  ZeroMem(&ops, sizeof(ops));
  ops.Read32       = DxeRead32;
  ops.Write32      = DxeWrite32;
  ops.DelayUs      = DxeDelayUs;
  ops.PwrapRead16  = DxePwrapRead16;
  ops.PwrapWrite16 = DxePwrapWrite16;

  /* 1. Verify ConnSys is awake (armed by Mtk6631ConnSysBtDxe) with valid EMI */
  if (MtkConnSysReadStatusSnapshot(&ops, &info) != MTK_CONNSYS_OK) {
    return EFI_NOT_READY;
  }
  remap0  = DxeMmioR32((UINTN)(MTK_PA_INFRACFG_AO + MTK_INFRA_CONSYS_EMI_REMAP0));
  emiPhys = (uint64_t)(remap0 & MTK_INFRA_EMI_REMAP_MASK) << 16;
  if (!info.PwrStatusOn || info.ChipId != MTK_CONSYS_EXPECT_CHIPID ||
      emiPhys < 0x40000000ull || emiPhys + MTK_CONSYS_EMI_SIZE > MTK_CONSYS_EMI_MAX_ADDR) {
    return EFI_NOT_READY;
  }

  /* 2. Enable PMIC VCN33_WIFI (0x1D2A bit 0 = 1) while preserving VCN18/28/33_BT */
  (void)DxePwrapRead16(NULL, MTK_PMIC_VCN33_WF_CON0, &wfLdoPre);
  if (!DxePwrapWrite16(NULL, MTK_PMIC_VCN33_WF_CON0, (uint16_t)(wfLdoPre | 1u))) {
    return EFI_DEVICE_ERROR;
  }
  gBS->Stall(2000U);

  /* 3. Wake BTIF and run stock MT6789 mtk_wcn_soc_sw_init WMT commands */
  DxeMmioW32((UINTN)(MTK_PA_CONN_HIF_WAKE + MTK_CONN_HIF_WAKE_BTIF), 1U);
  gBS->Stall(1000U);
  (void)MtkBtifWakeupConnSys(&ops);
  gBS->Stall(5000U);
  (void)MtkBtifRxBytes(&ops, drain, sizeof(drain), 30u, &drainGot);

  (void)DxeWifiBtifStpTransact(&ops, MTK_STP_CH_WMT, kSetChipId, sizeof(kSetChipId), &cap, 500U);
  (void)DxeWifiBtifStpTransact(&ops, MTK_STP_CH_WMT, kGetAdie,   sizeof(kGetAdie),   &cap, 500U);
  (void)DxeWifiBtifStpTransact(&ops, MTK_STP_CH_WMT, kCoexWmt,   sizeof(kCoexWmt),   &cap, 500U);
  (void)DxeWifiBtifStpTransact(&ops, MTK_STP_CH_WMT, kCoexWf,    sizeof(kCoexWf),    &cap, 500U);

  /* 4. Claim Wi-Fi LPCTL Driver-Own (0x18007000=2, poll bit0==0, 0x7008=1, MDDP bit23=0) */
  ZeroMem(&mWifiDev, sizeof(mWifiDev));
  mWifiDev.Ops.ReadBus32  = DxeWifiReadBus32;
  mWifiDev.Ops.WriteBus32 = DxeWifiWriteBus32;
  mWifiDev.Ops.DelayUs    = DxeDelayUs;

  ok = MtkWifi6631ClaimDriverOwn(&mWifiDev, 400u);
  if (!ok) {
    /* Fallback: explicitly request WMT_FUNC_CTRL(WIFI, ON) and retry Driver-Own */
    cmdLen = MtkWmtBuildFuncCtrlCmd(MTK_WMT_DRV_WIFI, true, cmd, sizeof(cmd));
    if (DxeWifiBtifStpTransact(&ops, MTK_STP_CH_WMT, cmd, (UINT16)cmdLen, &cap, 2000U) &&
        cap.LastLen >= 5U && cap.LastPayload[0] == MTK_WMT_PKT_EVT &&
        cap.LastPayload[1] == MTK_WMT_OP_FUNC_CTRL && cap.LastPayload[4] == 0U) {
      ok = MtkWifi6631ClaimDriverOwn(&mWifiDev, 1000u);
    }
  }

  return ok ? EFI_SUCCESS : EFI_DEVICE_ERROR;
}

/* ==================== ReadyToBoot Callback & Entry ==================== */

STATIC VOID EFIAPI InstallConnSysWifiTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK_WIFI_ACPI_MARKER *Marker;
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

  /* Mutual idempotency with volatile WIFIACPI.EFI */
  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mWifiMarkerGuid, &Existing))) {
    return;
  }

  /* Require Mtk6631ConnSysBtDxe to have armed ConnSys + 1d_1 ROM patches first */
  if (EFI_ERROR(EfiGetSystemConfigurationTable(&mBtMarkerGuid, &Existing))) {
    DEBUG((DEBUG_WARN, "Mtk6631ConnSysWifiDxe: ConnSys BT marker missing, skipping Wi-Fi arm\n"));
    return;
  }

  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) {
    return;
  }

  Status = ArmConnSysWifiHandoff();
  if (EFI_ERROR(Status)) {
    DEBUG((DEBUG_ERROR, "Mtk6631ConnSysWifiDxe: ArmConnSysWifiHandoff failed (%r); BT5.4 preserved\n", Status));
    return;
  }

  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) {
    return;
  }

  Marker->Signature = 0x3730464957333150ULL; /* 'MtkWIF07' */
  Status = Acpi->InstallAcpiTable(Acpi, (VOID *)mConnSysWifiAml, sizeof(mConnSysWifiAml), &Marker->TableKey);
  if (EFI_ERROR(Status)) {
    FreePool(Marker);
    return;
  }

  Status = gBS->InstallConfigurationTable(&mWifiMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    if (!EFI_ERROR(Acpi->UninstallAcpiTable(Acpi, Marker->TableKey))) {
      FreePool(Marker);
    }
    return;
  }

  DEBUG((DEBUG_INFO, "Mtk6631ConnSysWifiDxe: MT6631 Wi-Fi Gen4m armed (EMI=0x%lx) + ACPI\\SANI0007 installed\n", EmiPhys));
}

EFI_STATUS EFIAPI ConnSysWifiDxeEntry(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable) {
  EFI_EVENT Event = NULL;
  (VOID)ImageHandle;
  (VOID)SystemTable;

  return gBS->CreateEventEx(
           EVT_NOTIFY_SIGNAL,
           TPL_CALLBACK,
           InstallConnSysWifiTable,
           NULL,
           &gEfiEventReadyToBootGuid,
           &Event
           );
}
