/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Permanent ReadyToBoot DXE provider for MT6789 ISP 6s Camera Subsystem
 * (ACPI\SANI000E, \_SB.CAM0 -> MtkIsp6sCamSys.sys).
 *
 * - Strictly verifies MT6789 BootInfo HOB + live LK FDT (/camisp_legacy@1a000000,
 *   /camsv2_legacy@1a092000, /soc/i2c@11eb1000, /soc/i2c@11eb2000) + PlatformTablesDiag
 *   before touching any MMIO or ACPI. Refuses silently on QEMU / foreign boards.
 * - Pre-configures TOPCKGEN camera/SENINF/MCLK muxes, I2C2/4/8 pins & IMP_IIC_WRAP_S
 *   clock gates, powers ON SCPSYS POWER_DOMAIN_CAM (0x1000635C bit 23) + releases
 *   INFRACFG CAM bus protect, un-gates CAMSYS_MAIN CGs, and sets SMI_LARB13 (0x1A001380)
 *   to physical bypass (MMU_EN=0) for contiguous < 4 GiB CAMSV DMA.
 * - Keeps all external sensor LDOs (GPIO 156..159), MCLKs (126/128), and sensor
 *   RST/PDN (16/17/19/20) OFF (0 mW idle) until the Windows camera driver opens a sensor.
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
#include "CamSysAml.h"

EFI_STATUS MtkCamSysDxeBoardCheck(VOID);

#define PA_TOPCKGEN         0x10000000ULL
#define PA_INFRACFG_AO      0x10001000ULL
#define PA_GPIO             0x10005000ULL
#define PA_SCPSYS           0x10006000ULL
#define PA_IMP_IIC_WRAP_S   0x11EB4000ULL
#define PA_CAMSYS_MAIN      0x1A000000ULL
#define PA_SMI_LARB13       0x1A001000ULL
#define PA_SMI_LARB14       0x1A002000ULL

#define GPIO_DIR_BASE       0x0000U
#define GPIO_DOUT_BASE      0x0100U
#define GPIO_MODE_BASE      0x0300U

typedef struct {
  UINT64 Signature;
  UINTN  TableKey;
} MTK_CAMSYS_ACPI_MARKER;

STATIC EFI_GUID mCamSysMarkerGuid = {
  0xa1c4f920, 0x6789, 0x4c8a, { 0xa4, 0xe2, 0x1a, 0x00, 0x00, 0x00, 0x00, 0x0e }
};
STATIC EFI_GUID mDiagGuid = MT6789_PLATFORM_TABLES_GUID;

STATIC UINT32 CamR32(UINT64 Pa) {
  UINT32 v = MmioRead32((UINTN)Pa);
  __asm__ volatile("dsb sy" ::: "memory");
  return v;
}

STATIC VOID CamW32(UINT64 Pa, UINT32 Val) {
  __asm__ volatile("dsb st" ::: "memory");
  MmioWrite32((UINTN)Pa, Val);
  __asm__ volatile("dsb sy" ::: "memory");
}

STATIC VOID CamU32(UINT64 Pa, UINT32 Mask, UINT32 Val) {
  CamW32(Pa, (CamR32(Pa) & ~Mask) | (Val & Mask));
}

STATIC VOID CamGpioMode(UINT32 Pin, UINT32 Mode) {
  UINT32 Reg = GPIO_MODE_BASE + (Pin / 8U) * 0x10U;
  UINT32 Shift = (Pin % 8U) * 4U;
  CamU32(PA_GPIO + Reg, 0xFU << Shift, (Mode & 0x7U) << Shift);
}

STATIC VOID CamGpioOutputLow(UINT32 Pin) {
  UINT32 DirReg = GPIO_DIR_BASE + (Pin / 32U) * 0x10U;
  UINT32 OutReg = GPIO_DOUT_BASE + (Pin / 32U) * 0x10U;
  UINT32 Bit = 1U << (Pin % 32U);
  CamGpioMode(Pin, 0U);
  CamU32(PA_GPIO + OutReg, Bit, 0U);
  CamU32(PA_GPIO + DirReg, Bit, Bit);
}

STATIC VOID CamTopMuxSet(UINT32 SetOff, UINT32 ClrOff, UINT32 PdnBit,
                         UINT32 SelMask, UINT32 SelVal, UINT32 UpdOff, UINT32 UpdBit) {
  CamW32(PA_TOPCKGEN + ClrOff, PdnBit | SelMask);
  if ((SelVal & SelMask) != 0U) {
    CamW32(PA_TOPCKGEN + SetOff, SelVal & SelMask);
  }
  CamW32(PA_TOPCKGEN + UpdOff, UpdBit);
}

STATIC VOID PrepareCamSysHardware(VOID) {
  UINT32 Polls;
  UINT32 Port;

  /* 1. Ensure all camera sensor rails, resets, power-downs & MCLKs start cleanly OFF (0 mW idle) */
  CamGpioOutputLow(16U);  /* Front RST */
  CamGpioOutputLow(17U);  /* Front PDN */
  CamGpioOutputLow(19U);  /* Rear PDN */
  CamGpioOutputLow(20U);  /* Rear RST */
  CamGpioOutputLow(126U); /* Front MCLK GPIO (Mode 0 LOW until open) */
  CamGpioOutputLow(128U); /* Rear MCLK GPIO (Mode 0 LOW until open) */
  CamGpioOutputLow(156U); /* VCAMAF */
  CamGpioOutputLow(157U); /* VCAMA */
  CamGpioOutputLow(158U); /* VCAMD */
  CamGpioOutputLow(159U); /* VCAMIO */

  /* 2. Ungate Camera I2C2/4/8 clocks (TOPCKGEN i2c_sel + INFRACFG I2C_PSEUDO + IMP_IIC_WRAP_S) */
  CamW32(PA_TOPCKGEN + 0x00B8U, 1U << 15);
  CamW32(PA_TOPCKGEN + 0x0008U, 1U << 10);
  CamW32(PA_INFRACFG_AO + 0x0084U, 1U << 11);
  CamW32(PA_IMP_IIC_WRAP_S + 0x0E04U, 0x0007U);

  /* Configure I2C2 (134/135), I2C4 (138/139), I2C8 (146/147) pins to Mode 1 */
  CamGpioMode(134U, 1U); CamGpioMode(135U, 1U);
  CamGpioMode(138U, 1U); CamGpioMode(139U, 1U);
  CamGpioMode(146U, 1U); CamGpioMode(147U, 1U);

  /* 3. Enable TOPCKGEN camera/SENINF/MCLK muxes (verified from clk-mt6789.ko)
   *    camtg_sel/camtg3_sel = parent 1 (univpll_192m_d8 = 24.0 MHz MCLK)
   *    cam_sel = parent 1, seninf/1/2/3_sel = parent 2, camtm_sel = parent 1 */
  CamTopMuxSet(0x0034U, 0x0038U, 1U << 23, 0xFU << 16, 1U << 16, 0x0004U, 1U << 10); /* cam_sel */
  CamTopMuxSet(0x0054U, 0x0058U, 1U << 31, 0x7U << 24, 1U << 24, 0x0004U, 1U << 19); /* camtg_sel */
  CamTopMuxSet(0x0064U, 0x0068U, 1U << 15, 0x7U << 8,  1U << 8,  0x0004U, 1U << 21); /* camtg3_sel */
  CamTopMuxSet(0x00B4U, 0x00B8U, 1U << 23, 0x7U << 16, 2U << 16, 0x0008U, 1U << 11); /* seninf_sel */
  CamTopMuxSet(0x00B4U, 0x00B8U, 1U << 31, 0x7U << 24, 2U << 24, 0x0008U, 1U << 12); /* seninf1_sel */
  CamTopMuxSet(0x00C4U, 0x00C8U, 1U << 7,  0x7U << 0,  2U << 0,  0x0008U, 1U << 13); /* seninf2_sel */
  CamTopMuxSet(0x00C4U, 0x00C8U, 1U << 15, 0x7U << 8,  2U << 8,  0x0008U, 1U << 14); /* seninf3_sel */
  /* camtm_sel: 0x00F0 [17:16], gate=23, upd=0x0008 bit 27 (NEVER touch [31:24] pwm_sel!) */
  CamTopMuxSet(0x00F4U, 0x00F8U, 1U << 23, 0x3U << 16, 1U << 16, 0x0008U, 1U << 27); /* camtm_sel */

  /* 4. Power ON SCPSYS POWER_DOMAIN_CAM (0x1000635C, bit 23) + release INFRACFG CAM bus protect */
  if (((CamR32(PA_SCPSYS + 0x016CU) & (1U << 23)) == 0U) ||
      ((CamR32(PA_SCPSYS + 0x0170U) & (1U << 23)) == 0U)) {
    CamU32(PA_SCPSYS + 0x035CU, 1U << 2, 1U << 2); /* PWR_ON */
    CamU32(PA_SCPSYS + 0x035CU, 1U << 3, 1U << 3); /* PWR_ON_2ND */
    for (Polls = 0; Polls < 1000U; ++Polls) {
      if ((CamR32(PA_SCPSYS + 0x016CU) & (1U << 23)) &&
          (CamR32(PA_SCPSYS + 0x0170U) & (1U << 23))) {
        break;
      }
      gBS->Stall(10);
    }
    gBS->Stall(100);
    CamU32(PA_SCPSYS + 0x035CU, 1U << 4, 0U);      /* PWR_CLK_DIS=0 */
    CamU32(PA_SCPSYS + 0x035CU, 1U << 1, 0U);      /* PWR_ISO=0 */
    CamU32(PA_SCPSYS + 0x035CU, 1U << 0, 1U << 0); /* PWR_RST_B=1 */
    CamU32(PA_SCPSYS + 0x035CU, 1U << 8, 0U);      /* SRAM_PDN=0 */
    for (Polls = 0; Polls < 1000U; ++Polls) {
      if ((CamR32(PA_SCPSYS + 0x035CU) & (1U << 12)) == 0U) break;
      gBS->Stall(10);
    }
  }
  CamW32(PA_INFRACFG_AO + 0x02D8U, 0x00000005U); /* Release CAM MM bus protect */

  /* 5. Ungate CAMSYS_MAIN clocks & set SMI_LARB13/14 ports to direct physical DMA (MMU_EN=0) */
  if ((CamR32(PA_SCPSYS + 0x016CU) & (1U << 23)) &&
      ((CamR32(PA_SCPSYS + 0x035CU) & (1U << 12)) == 0U)) {
    CamW32(PA_CAMSYS_MAIN + 0x0008U, 0xFFFFFFFFU);
    for (Port = 0; Port < 16U; ++Port) {
      CamW32(PA_SMI_LARB13 + 0x0380U + Port * 4U, 0U);
      CamW32(PA_SMI_LARB14 + 0x0380U + Port * 4U, 0U);
    }
  }
}

STATIC VOID EFIAPI InstallCamSysTable(EFI_EVENT Event, VOID *Context) {
  EFI_STATUS Status;
  EFI_ACPI_TABLE_PROTOCOL *Acpi;
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  MTK_CAMSYS_ACPI_MARKER *Marker;
  VOID *Existing;

  (VOID)Context;
  gBS->CloseEvent(Event);

  if (EFI_ERROR(MtkCamSysDxeBoardCheck())) return;

  Status = EfiGetSystemConfigurationTable(&mDiagGuid, (VOID **)&Diag);
  if (EFI_ERROR(Status) || !Diag || Diag->Version != 1 || Diag->Size != sizeof(*Diag) ||
      EFI_ERROR(Diag->Contract) || EFI_ERROR(Diag->Acpi) || Diag->AcpiCount != 4) {
    return;
  }

  if (!EFI_ERROR(EfiGetSystemConfigurationTable(&mCamSysMarkerGuid, &Existing))) return;

  PrepareCamSysHardware();

  Status = gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (EFI_ERROR(Status)) return;

  Marker = AllocateZeroPool(sizeof(*Marker));
  if (!Marker) return;
  Marker->Signature = 0x45304D41434B544DULL; /* 'MTKCAM0E' */

  Status = Acpi->InstallAcpiTable(Acpi, (VOID *)mCamSysAml, sizeof(mCamSysAml), &Marker->TableKey);
  if (EFI_ERROR(Status)) { FreePool(Marker); return; }

  Status = gBS->InstallConfigurationTable(&mCamSysMarkerGuid, Marker);
  if (EFI_ERROR(Status)) {
    if (!EFI_ERROR(Acpi->UninstallAcpiTable(Acpi, Marker->TableKey))) FreePool(Marker);
    return;
  }

  DEBUG((DEBUG_INFO, "MtkCamSysAcpiDxe: Disjoint ACPI\\SANI000E (\\_SB.CAM0) installed.\n"));
}

EFI_STATUS EFIAPI CamSysAcpiDxeEntry(IN EFI_HANDLE ImageHandle, IN EFI_SYSTEM_TABLE *SystemTable) {
  EFI_EVENT Event;
  (VOID)ImageHandle;
  (VOID)SystemTable;
  return gBS->CreateEventEx(
    EVT_NOTIFY_SIGNAL, TPL_CALLBACK, InstallCamSysTable, NULL,
    &gEfiEventReadyToBootGuid, &Event
  );
}
