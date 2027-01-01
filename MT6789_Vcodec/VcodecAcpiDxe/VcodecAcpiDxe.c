/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Permanent ReadyToBoot DXE provider for MT6789 Hardware Video Codec
 * (VDEC + VENC, ACPI\SANI0010, \_SB.VCD0 -> MtkVcodec.sys).
 *
 * - Strictly verifies MT6789 BootInfo HOB + live LK FDT (/soc/vdec@16000000,
 *   /soc/venc@17000000) + PlatformTablesDiag before touching any MMIO or ACPI.
 *   Refuses silently on QEMU / foreign boards.
 * - Pre-configures TOPCKGEN CLK_CFG_14 venc_sel [3:0] and vdec_sel [11:8]
 *   WITHOUT touching camtm_sel [23:16] or pwm_sel [31:24].
 * - Powers ON SCPSYS POWER_DOMAIN_VDEC (0x10006340, BIT16) + releases
 *   INFRACFG_AO bus protect BIT25 then BIT24, and POWER_DOMAIN_VENC
 *   (0x10006348, BIT18) + releases INFRACFG_AO bus protect BIT27 then BIT26.
 * - Enables VDEC_GCON (0x1602F000) & VENC_GCON (0x17000000) clocks using
 *   verified active-high setclr_inv polarity (from clk-common.ko), configures
 *   SMI_LARB4 ports 0..11 & SMI_LARB7 ports 0..8 to direct physical DMA
 *   (MMU_EN=0), then gates engine clocks back OFF for low idle power until
 *   MtkVcodec.sys runs a hardware job.
 */
#include <PiDxe.h>
#include <Guid/EventGroup.h>
#include <Library/BaseLib.h>
#include <Library/DebugLib.h>
#include <Library/IoLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiTable.h>
#include "PlatformTablesDiag.h"
#include "VcodecAml.h"

EFI_STATUS MtkVcodecDxeBoardCheck(VOID);

#define PA_TOPCKGEN         0x10000000ULL
#define PA_INFRACFG_AO      0x10001000ULL
#define PA_SCPSYS           0x10006000ULL
#define PA_SMI_LARB4        0x1602E000ULL
#define PA_VDEC_GCON        0x1602F000ULL
#define PA_VENC_GCON        0x17000000ULL
#define PA_SMI_LARB7        0x17010000ULL

/* SCPSYS registers (verified from mtk-scpsys-mt6789.ko) */
#define SCPSYS_PWR_STA      0x016CU
#define SCPSYS_PWR_STA_2ND  0x0170U
#define SCPSYS_VDEC_CTL     0x0340U
#define SCPSYS_VENC_CTL     0x0348U
#define SCPSYS_VDEC_STA_BIT (1U << 16)
#define SCPSYS_VENC_STA_BIT (1U << 18)

/* INFRACFG_AO MM bus protect clear & status (verified from mtk-scpsys-mt6789.ko) */
#define INFRA_MM_PROT_CLR   0x02D8U
#define INFRA_MM_PROT_STA   0x02ECU
#define INFRA_VDEC_PROT_0   (1U << 24)
#define INFRA_VDEC_PROT_1   (1U << 25)
#define INFRA_VENC_PROT_0   (1U << 26)
#define INFRA_VENC_PROT_1   (1U << 27)

/* VDEC_GCON (0x1602F000) setclr_inv registers (clk-mt6789-vcodec.ko) */
#define VDEC_GCON_VDEC_SET  0x0000U
#define VDEC_GCON_VDEC_CLR  0x0004U
#define VDEC_GCON_LARB_SET  0x0008U
#define VDEC_GCON_LARB_CLR  0x000CU
#define VDEC_GCON_LAT_SET   0x0200U
#define VDEC_GCON_LAT_CLR   0x0204U
#define VDEC_GCON_ENG_MASK  0x00000111U /* BIT0 cken | BIT4 active | BIT8 cken_eng */

/* VENC_GCON (0x17000000) setclr_inv registers (clk-mt6789-vcodec.ko) */
#define VENC_GCON_CG_SET    0x0004U
#define VENC_GCON_CG_CLR    0x0008U
#define VENC_GCON_ALL_MASK  0x10000011U /* BIT0 larb | BIT4 venc | BIT28 gals */

typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} MTK_VCODEC_ACPI_MARKER;

STATIC EFI_GUID mVcodecMarkerGuid = {
  0xa1c4f920, 0x6789, 0x4c8a, { 0xa4, 0xe2, 0x16, 0x00, 0x17, 0x00, 0x00, 0x10 }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

STATIC UINT32 VcdR32(UINT64 Pa) {
  UINT32 v = MmioRead32((UINTN)Pa);
  __asm__ volatile("dsb sy" ::: "memory");
  return v;
}

STATIC VOID VcdW32(UINT64 Pa, UINT32 Val) {
  __asm__ volatile("dsb st" ::: "memory");
  MmioWrite32((UINTN)Pa, Val);
  __asm__ volatile("dsb sy" ::: "memory");
}

STATIC VOID VcdU32(UINT64 Pa, UINT32 Mask, UINT32 Val) {
  VcdW32(Pa, (VcdR32(Pa) & ~Mask) | (Val & Mask));
}

STATIC VOID VcdTopMuxSet(UINT32 SetOff, UINT32 ClrOff, UINT32 PdnBit,
                         UINT32 SelMask, UINT32 SelVal, UINT32 UpdOff, UINT32 UpdBit) {
  VcdW32(PA_TOPCKGEN + ClrOff, PdnBit | SelMask);
  if ((SelVal & SelMask) != 0U) {
    VcdW32(PA_TOPCKGEN + SetOff, SelVal & SelMask);
  }
  VcdW32(PA_TOPCKGEN + UpdOff, UpdBit);
}

STATIC BOOLEAN VcdPowerOnDomain(UINT32 CtlOff, UINT32 StaMask,
                                UINT32 ProtMask0, UINT32 ProtMask1) {
  UINT32 Polls;

  if (((VcdR32(PA_SCPSYS + SCPSYS_PWR_STA) & StaMask) == 0U) ||
      ((VcdR32(PA_SCPSYS + SCPSYS_PWR_STA_2ND) & StaMask) == 0U)) {
    VcdU32(PA_SCPSYS + CtlOff, 1U << 2, 1U << 2); /* PWR_ON */
    VcdU32(PA_SCPSYS + CtlOff, 1U << 3, 1U << 3); /* PWR_ON_2ND */
    for (Polls = 0; Polls < 1000U; ++Polls) {
      if ((VcdR32(PA_SCPSYS + SCPSYS_PWR_STA) & StaMask) &&
          (VcdR32(PA_SCPSYS + SCPSYS_PWR_STA_2ND) & StaMask)) {
        break;
      }
      gBS->Stall(10);
    }
    gBS->Stall(100);
    VcdU32(PA_SCPSYS + CtlOff, 1U << 4, 0U);      /* PWR_CLK_DIS=0 */
    VcdU32(PA_SCPSYS + CtlOff, 1U << 1, 0U);      /* PWR_ISO=0 */
    VcdU32(PA_SCPSYS + CtlOff, 1U << 0, 1U << 0); /* PWR_RST_B=1 */
    VcdU32(PA_SCPSYS + CtlOff, 1U << 8, 0U);      /* SRAM_PDN=0 */
    for (Polls = 0; Polls < 1000U; ++Polls) {
      if ((VcdR32(PA_SCPSYS + CtlOff) & (1U << 12)) == 0U) break;
      gBS->Stall(10);
    }
  }

  /* Release INFRACFG_AO MM bus protect in reverse step order (step 1 then step 0)
   * and poll INFRA_MM_PROT_STA (0x02EC) until each bus-protect bit clears (matches mtk-scpsys.c) */
  VcdW32(PA_INFRACFG_AO + INFRA_MM_PROT_CLR, ProtMask1);
  for (Polls = 0; Polls < 1000U; ++Polls) {
    if ((VcdR32(PA_INFRACFG_AO + INFRA_MM_PROT_STA) & ProtMask1) == 0U) break;
    gBS->Stall(10);
  }
  VcdW32(PA_INFRACFG_AO + INFRA_MM_PROT_CLR, ProtMask0);
  for (Polls = 0; Polls < 1000U; ++Polls) {
    if ((VcdR32(PA_INFRACFG_AO + INFRA_MM_PROT_STA) & ProtMask0) == 0U) break;
    gBS->Stall(10);
  }

  return ((VcdR32(PA_SCPSYS + SCPSYS_PWR_STA) & StaMask) != 0U) &&
         ((VcdR32(PA_SCPSYS + CtlOff) & (1U << 12)) == 0U) &&
         ((VcdR32(PA_INFRACFG_AO + INFRA_MM_PROT_STA) & (ProtMask0 | ProtMask1)) == 0U);
}

STATIC VOID PrepareVcodecHardware(VOID) {
  UINT32 Port;

  /* 1. Configure TOPCKGEN CLK_CFG_14 (0x00F0/0x00F4/0x00F8, upd1=0x0008):
   *    - venc_sel [3:0], gate=BIT7, upd1=BIT25 -> parent 14 (univpll_d5_d2, 249.6 MHz)
   *    - vdec_sel [11:8], gate=BIT15, upd1=BIT26 -> parent 4 (mainpll_d5_d2, 218.4 MHz)
   *    NEVER touch [23:16] camtm_sel or [31:24] pwm_sel! */
  VcdTopMuxSet(0x00F4U, 0x00F8U, 1U << 7,  0xFU << 0, 14U << 0, 0x0008U, 1U << 25);
  VcdTopMuxSet(0x00F4U, 0x00F8U, 1U << 15, 0xFU << 8,  4U << 8, 0x0008U, 1U << 26);

  /* 2. Power ON MT6789_POWER_DOMAIN_VDEC + bypass SMI_LARB4 ports 0..11 */
  if (VcdPowerOnDomain(SCPSYS_VDEC_CTL, SCPSYS_VDEC_STA_BIT,
                       INFRA_VDEC_PROT_0, INFRA_VDEC_PROT_1)) {
    VcdW32(PA_VDEC_GCON + VDEC_GCON_LARB_SET, 1U);
    VcdW32(PA_VDEC_GCON + VDEC_GCON_VDEC_SET, VDEC_GCON_ENG_MASK);
    VcdW32(PA_VDEC_GCON + VDEC_GCON_LAT_SET,  VDEC_GCON_ENG_MASK);
    for (Port = 0; Port < 12U; ++Port) {
      VcdW32(PA_SMI_LARB4 + 0x0380U + Port * 4U, 0U);
    }
    /* Gate VDEC engine clocks OFF when idle (Windows driver enables on demand) */
    VcdW32(PA_VDEC_GCON + VDEC_GCON_LAT_CLR,  VDEC_GCON_ENG_MASK);
    VcdW32(PA_VDEC_GCON + VDEC_GCON_VDEC_CLR, VDEC_GCON_ENG_MASK);
    VcdW32(PA_VDEC_GCON + VDEC_GCON_LARB_CLR, 1U);
  }

  /* 3. Power ON MT6789_POWER_DOMAIN_VENC + bypass SMI_LARB7 ports 0..8 */
  if (VcdPowerOnDomain(SCPSYS_VENC_CTL, SCPSYS_VENC_STA_BIT,
                       INFRA_VENC_PROT_0, INFRA_VENC_PROT_1)) {
    VcdW32(PA_VENC_GCON + VENC_GCON_CG_SET, VENC_GCON_ALL_MASK);
    for (Port = 0; Port < 9U; ++Port) {
      VcdW32(PA_SMI_LARB7 + 0x0380U + Port * 4U, 0U);
    }
    /* Gate VENC engine clocks OFF when idle (Windows driver enables on demand) */
    VcdW32(PA_VENC_GCON + VENC_GCON_CG_CLR, VENC_GCON_ALL_MASK);
  }
}

STATIC VOID EFIAPI InstallVcodecTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK_VCODEC_ACPI_MARKER *Marker;
  VOID *Existing;

  (VOID)Context;
  gBS->CloseEvent(Event);

  if (EFI_ERROR(MtkVcodecDxeBoardCheck())) return;

  Status = EfiGetSystemConfigurationTable(&mDiagGuid, (VOID **)&Diag);
  if (EFI_ERROR(Status) || !Diag || Diag->Version != 1 || Diag->Size != sizeof(*Diag) ||
      EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || Diag->AcpiCount != 4) {
    return;
  }

  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mVcodecMarkerGuid, &Existing))) return;

  PrepareVcodecHardware();

  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) return;

  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) return;
  Marker->Signature = 0x3031304443564B54ULL; /* 'TKVCD010' */

  Status = Acpi->InstallAcpiTable(Acpi, (VOID *)mVcodecAml, sizeof(mVcodecAml), &Marker->TableKey);
  if (EFI_ERROR(Status)) { FreePool(Marker); return; }

  Status = gBS->InstallConfigurationTable(&mVcodecMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    if (!EFI_ERROR(Acpi->UninstallAcpiTable(Acpi, Marker->TableKey))) FreePool(Marker);
    return;
  }

  DEBUG((DEBUG_INFO, "MtkVcodecAcpiDxe: Disjoint ACPI\\SANI0010 (\\_SB.VCD0) installed.\n"));
}

EFI_STATUS EFIAPI VcodecAcpiDxeEntry(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable) {
  EFI_EVENT Event;
  (VOID)ImageHandle;
  (VOID)SystemTable;
  return gBS->CreateEventEx(
    EVT_NOTIFY_SIGNAL, TPL_CALLBACK, InstallVcodecTable, NULL,
    &gEfiEventReadyToBootGuid, &Event
  );
}
