/* SPDX-License-Identifier: BSD-2-Clause-Patent */
#include <PiDxe.h>
#ifdef MT6789_M4U_BANK_PROBE
#include <Guid/DxeServices.h>
#endif
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#ifdef MT6789_MALI_PERSISTENT_DXE
#include <Library/DebugLib.h>
#endif
#include <Library/HobLib.h>
#include <Library/IoLib.h>
#include <Library/TimerLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Library/UefiLib.h>
#include <Protocol/AcpiSystemDescriptionTable.h>
#include <Protocol/AcpiTable.h>
#ifndef MT6789_MALI_PERSISTENT_DXE
#include <Protocol/ShellParameters.h>
#endif
#ifndef MTK_BOOTINFO_EDK2
#define MTK_BOOTINFO_EDK2
#endif
#include "BootInfo.h"
extern EFI_GUID gMt6789BootInfoHobGuid;
#include "PlatformTablesDiag.h"
#include "../../MT6789_CPU_Topology/PlatformTablesDxe/MaliGpuAml.h"
#include "MaliDisplayAml.h"
#include "MaliDisplayIrqAml.h"
#ifdef MT6789_MALI_FHCTL_PROBE
#include "MaliDisplayFhctlAml.h"
#ifdef MT6789_MALI_FHCTL_POSTDIV
#include "MaliDisplaySplitAudioAml.h"
#define MALI_FHCTL_COMMAND L"postdiv"
#define MALI_FHCTL_NAME L"MTKMPD"
#else
#define MALI_FHCTL_COMMAND L"fhctl"
#define MALI_FHCTL_NAME L"MTKMFH"
#endif
#endif
#ifdef MT6789_M4U_OWNER_ACPI
#ifdef MT6789_M4U_COLD_TRIAL
#include "MaliDisplayColdAml.h"
#define MALI_OWNER_AML   mMt6789MaliDisplayColdAml
#define MALI_OWNER_NAME  L"MTKMCLD"
#else
#include "MaliDisplayOwnerAml.h"
#define MALI_OWNER_AML   mMt6789MaliDisplayOwnerAml
#define MALI_OWNER_NAME  L"MTKMOWN"
#endif
#endif

typedef enum {
  GpuSsdtUnknown,
  GpuSsdtBaseline,
  GpuSsdtDisplay,
  GpuSsdtDisplayIrq,
#ifdef MT6789_MALI_FHCTL_PROBE
  GpuSsdtDisplayFhctl,
#endif
#ifdef MT6789_M4U_OWNER_ACPI
  GpuSsdtDisplayOwner,
#endif
} GPU_SSDT_IMAGE;

STATIC EFI_GUID  mPlatformDiagGuid = MT6789_PLATFORM_TABLES_GUID;

#define MM0_GATE_STATUS       0x14000100U
#define MM0_VIDEO_CLOCKS      (BIT1 | BIT2 | BIT19)
#define OVL0_IRQ_STATUS       0x14005008U
#define DSI0_IRQ_ENABLE       0x14013008U
#define OVL0_ROI_SIZE         0x14005020U
#define DSI0_IRQ_STATUS       0x1401300CU
#define DSI0_MODE_CONTROL     0x14013014U
#define DSI0_VACTIVE          0x1401302CU
#define DSI_VIDEO_MODE_BITS   0x00130003U
#define DSI_FRAME_DONE        BIT4
#define DSI_VIDEO_FAULTS      (BIT12 | BIT14)
#define FRAME_SAMPLE_COUNT    6
#define FRAME_SAMPLE_LIMIT_NS 250000000ULL
#define FRAME_POLL_LIMIT      5000U

#ifdef MT6789_M4U_BANK_PROBE
/* Addresses from the MT6789 vendor DTB. Bit definitions from the MT6789
   scpsys, MMSYS clock and SMI drivers. */
#define SPM_POWER_STATUS      0x1000616CU
#define SPM_POWER_STATUS_2ND  0x10006170U
#define SPM_DISP_ON           BIT21
#define SPM_OTHER_MM_ON       (BIT13 | BIT15 | BIT16 | BIT18 | BIT23 | BIT24 | BIT25)
#define MM0_LARB_CLOCKS       (BIT1 | BIT11 | BIT17 | BIT22 | BIT24)
#define MDP0_CONFIG_BASE      0x1F000000U
#define MDP0_GATE_STATUS      (MDP0_CONFIG_BASE + 0x100U)
#define MDP0_LARB_CLOCKS      (BIT6 | BIT7)
#define M4U_PT_BASE           0x14016000U
#define M4U_INVALIDATE        0x14016020U
#define M4U_PT_ADDRESS_MASK   0xFFFFFF80U
#define LARB_MMU_PORT_BASE    0x380U
#define LARB_MMU_ENABLE       BIT0

typedef struct {
  UINTN    Base;
  UINTN    PortCount;
} MTK_DISPLAY_LARB;

STATIC CONST MTK_DISPLAY_LARB  mDisplayLarbs[] = {
  { 0x14003000U, 4 },
  { 0x14004000U, 5 },
  { 0x1F002000U, 5 }
};
#endif

#ifdef MT6789_M4U_BANK_MAP
#define EL2                         8U
#define PAR_TRANSLATION_FAULT_MIN   4U
#define PAR_TRANSLATION_FAULT_MAX   7U
#define PAR_ADDRESS_MASK            0x000FFFFFFFFFF000ULL

typedef enum {
  MdpPageUnavailable,
  MdpPageUnmapped,
  MdpPageReady
} MTK_MDP_PAGE_STATE;
#endif

STATIC CONST MTK_BOOT_INFO *
GetVideoBootInfo (
  VOID
  )
{
  CONST VOID           *Hob;
  CONST MTK_BOOT_INFO  *Boot;

  Hob = GetFirstGuidHob (&gMt6789BootInfoHobGuid);
  if ((Hob == NULL) || (GET_GUID_HOB_DATA_SIZE (Hob) != sizeof (*Boot))) {
    return NULL;
  }

  Boot = GET_GUID_HOB_DATA (Hob);
  if ((Boot->Magic != MTK_BOOT_INFO_MAGIC) || (Boot->Version != MTK_BOOT_INFO_VERSION) ||
      (Boot->Size != sizeof (*Boot)) || (Boot->DisplayReady == 0) ||
      (Boot->Width != 1200) || (Boot->Height != 1920))
  {
    return NULL;
  }

  return Boot;
}

STATIC BOOLEAN
DisplayIrqHandoffReady (
  VOID
  )
{
  return (GetVideoBootInfo () != NULL) &&
         ((MmioRead32 (MM0_GATE_STATUS) & MM0_VIDEO_CLOCKS) == 0) &&
         (MmioRead32 (DSI0_IRQ_ENABLE) == 0);
}

#ifdef MT6789_M4U_BANK_PROBE
STATIC BOOLEAN
MmioPageCovered (
  IN CONST EFI_GCD_MEMORY_SPACE_DESCRIPTOR  *Map,
  IN EFI_PHYSICAL_ADDRESS                   Address
  )
{
  return (Map->BaseAddress <= Address) && (Map->Length >= EFI_PAGE_SIZE) &&
         (Address - Map->BaseAddress <= Map->Length - EFI_PAGE_SIZE);
}

STATIC BOOLEAN
MdpRegistersMapped (
  VOID
  )
{
  CONST EFI_PHYSICAL_ADDRESS         Pages[] = { MDP0_CONFIG_BASE, mDisplayLarbs[2].Base };
  EFI_DXE_SERVICES                   *Dxe;
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR    Map;

  if (EFI_ERROR (EfiGetSystemConfigurationTable (&gEfiDxeServicesTableGuid, (VOID **)&Dxe)) ||
      (Dxe == NULL) || (Dxe->GetMemorySpaceDescriptor == NULL))
  {
    return FALSE;
  }

  for (UINTN Index = 0; Index < ARRAY_SIZE (Pages); ++Index) {
    if (EFI_ERROR (Dxe->GetMemorySpaceDescriptor (Pages[Index], &Map)) ||
        (Map.GcdMemoryType != EfiGcdMemoryTypeMemoryMappedIo) ||
        ((Map.Attributes & EFI_MEMORY_UC) == 0) || !MmioPageCovered (&Map, Pages[Index]))
    {
      return FALSE;
    }
  }

  return TRUE;
}

#ifdef MT6789_M4U_BANK_MAP
STATIC UINT64
ReadEl2Translation (
  IN EFI_PHYSICAL_ADDRESS  Address
  )
{
  EFI_TPL  OldTpl;
  UINT64   Saved;
  UINT64   Result;

  OldTpl = gBS->RaiseTPL (TPL_HIGH_LEVEL);
  __asm__ volatile (
    "mrs %0, par_el1\n"
    "at s1e2r, %2\n"
    "isb\n"
    "mrs %1, par_el1\n"
    "msr par_el1, %0\n"
    "isb\n"
    : "=&r" (Saved), "=&r" (Result) : "r" (Address) : "memory"
    );
  gBS->RestoreTPL (OldTpl);
  return Result;
}

STATIC BOOLEAN
IsEl2TranslationFault (
  IN UINT64  Par
  )
{
  UINT64  Fault;

  Fault = (Par >> 1) & 0x3FU;
  return ((Par & BIT0) != 0) && (Fault >= PAR_TRANSLATION_FAULT_MIN) &&
         (Fault <= PAR_TRANSLATION_FAULT_MAX);
}

STATIC MTK_MDP_PAGE_STATE
GetMmioPageState (
  IN CONST EFI_DXE_SERVICES  *Dxe,
  IN EFI_PHYSICAL_ADDRESS    Address
  )
{
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR  Map;
  UINT64                           Par;

  if (EFI_ERROR (Dxe->GetMemorySpaceDescriptor (Address, &Map)) || !MmioPageCovered (&Map, Address)) {
    return MdpPageUnavailable;
  }

  Par = ReadEl2Translation (Address);
  if ((Map.GcdMemoryType == EfiGcdMemoryTypeMemoryMappedIo) &&
      ((Map.Attributes & EFI_CACHE_ATTRIBUTE_MASK) == EFI_MEMORY_UC) &&
      ((Par & BIT0) == 0) && ((Par & PAR_ADDRESS_MASK) == Address) && ((Par >> 56) == 0))
  {
    return MdpPageReady;
  }

  if ((Map.GcdMemoryType == EfiGcdMemoryTypeNonExistent) &&
      (Map.ImageHandle == NULL) && (Map.DeviceHandle == NULL) && IsEl2TranslationFault (Par))
  {
    return MdpPageUnmapped;
  }

  return MdpPageUnavailable;
}

STATIC EFI_STATUS
MapMmioForBootSession (
  IN CONST EFI_PHYSICAL_ADDRESS  *Pages,
  IN UINTN                       PageCount
  )
{
  MTK_MDP_PAGE_STATE          State[2];
  EFI_DXE_SERVICES            *Dxe;
  UINT64                      CurrentEl;
  UINT64                      Control;
  EFI_STATUS                  Status;
  EFI_STATUS                  Cleanup;

  if ((PageCount == 0) || (PageCount > ARRAY_SIZE (State)) || (GetVideoBootInfo () == NULL)) {
    return EFI_UNSUPPORTED;
  }

  __asm__ volatile ("mrs %0, CurrentEL" : "=r" (CurrentEl));
  if (CurrentEl != EL2) {
    return EFI_UNSUPPORTED;
  }

  __asm__ volatile ("mrs %0, sctlr_el2" : "=r" (Control));
  if ((Control & BIT0) == 0) {
    return EFI_UNSUPPORTED;
  }

  Status = EfiGetSystemConfigurationTable (&gEfiDxeServicesTableGuid, (VOID **)&Dxe);
  if (EFI_ERROR (Status) || (Dxe == NULL) || (Dxe->Hdr.Signature != DXE_SERVICES_SIGNATURE) ||
      (Dxe->GetMemorySpaceDescriptor == NULL) || (Dxe->AddMemorySpace == NULL) ||
      (Dxe->SetMemorySpaceAttributes == NULL) || (Dxe->RemoveMemorySpace == NULL))
  {
    return EFI_NOT_READY;
  }

  for (UINTN Index = 0; Index < PageCount; ++Index) {
    State[Index] = GetMmioPageState (Dxe, Pages[Index]);
    if (State[Index] == MdpPageUnavailable) {
      Print (L"MTK_M4U_MDP_MAP_CONFLICT %Lx\r\n", Pages[Index]);
      return EFI_ACCESS_DENIED;
    }
  }

  for (UINTN Index = 0; Index < PageCount; ++Index) {
    if (State[Index] == MdpPageReady) {
      continue;
    }

    Status = Dxe->AddMemorySpace (EfiGcdMemoryTypeMemoryMappedIo, Pages[Index], EFI_PAGE_SIZE, EFI_MEMORY_UC);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = Dxe->SetMemorySpaceAttributes (Pages[Index], EFI_PAGE_SIZE, EFI_MEMORY_UC);
    if (EFI_ERROR (Status) || (GetMmioPageState (Dxe, Pages[Index]) != MdpPageReady)) {
      if (IsEl2TranslationFault (ReadEl2Translation (Pages[Index]))) {
        Cleanup = Dxe->RemoveMemorySpace (Pages[Index], EFI_PAGE_SIZE);
        Print (L"MTK_M4U_MDP_MAP_CLEANUP %Lx %r\r\n", Pages[Index], Cleanup);
      }

      return EFI_ERROR (Status) ? Status : EFI_DEVICE_ERROR;
    }
  }

  /* Keep the GCD descriptors for the duration of the live CPU mappings. */
  return EFI_SUCCESS;
}

#ifdef MT6789_GCE_PREFLIGHT
/* The stock DTB assigns CLIENT_CFG0 to GCE thread 0. The MT6789 clock
   controller exposes both GCE gate bits in INFRA AO status register 0. */
#define INFRA_AO_BASE          0x10001000U
#define INFRA_AO_GATE_STATUS  (INFRA_AO_BASE + 0x90U)
#define INFRA_GCE_CLOCKS      (BIT8 | BIT27)
#define GCE_BASE               0x10228000U
#define GCE_CFG0_THREAD       (GCE_BASE + 0x100U)

STATIC EFI_STATUS
ProbeDisplayGce (
  VOID
  )
{
  CONST EFI_PHYSICAL_ADDRESS  Pages[] = { INFRA_AO_BASE, GCE_BASE };
  EFI_STATUS                  Status;
  UINT32                      Gates;
  UINT32                      Reset;
  UINT32                      Enable;
  UINT32                      Suspend;
  UINT32                      Irq;
  UINT32                      IrqEnable;
  UINT32                      FinalGates;

  Status = MapMmioForBootSession (Pages, ARRAY_SIZE (Pages));
  if (EFI_ERROR (Status)) {
    return Status;
  }

  Gates = MmioRead32 (INFRA_AO_GATE_STATUS);
  Print (L"MTK_GCE_CLOCKS infra0=%08x mask=%08x\r\n", Gates, INFRA_GCE_CLOCKS);
  if ((Gates & INFRA_GCE_CLOCKS) != 0) {
    return EFI_NOT_READY;
  }

  Reset      = MmioRead32 (GCE_CFG0_THREAD + 0x00U);
  Enable     = MmioRead32 (GCE_CFG0_THREAD + 0x04U);
  Suspend    = MmioRead32 (GCE_CFG0_THREAD + 0x08U);
  Irq        = MmioRead32 (GCE_CFG0_THREAD + 0x10U);
  IrqEnable  = MmioRead32 (GCE_CFG0_THREAD + 0x14U);
  FinalGates = MmioRead32 (INFRA_AO_GATE_STATUS);
  Print (L"MTK_GCE_CFG0 reset=%08x enable=%08x suspend=%08x irq=%08x irq_en=%08x infra0_final=%08x\r\n",
    Reset, Enable, Suspend, Irq, IrqEnable, FinalGates);
  if (((FinalGates & INFRA_GCE_CLOCKS) != 0) || (Irq == MAX_UINT32)) {
    return EFI_DEVICE_ERROR;
  }

  return (Reset == 0) && (Enable == 0) && (Suspend == 0) && (IrqEnable == 0) &&
         ((Irq & 0x13U) == 0) ? EFI_SUCCESS : EFI_NOT_READY;
}
#endif
#endif

STATIC BOOLEAN
ReadLarbRequesters (
  IN UINTN  Index
  )
{
  CONST MTK_DISPLAY_LARB  *Larb;
  UINT32                  StatusBefore;
  UINT32                  StatusAfter;
  UINT32                  Control;
  UINT32                  Translated;

  Larb         = &mDisplayLarbs[Index];
  StatusBefore = MmioRead32 (Larb->Base);
  Translated   = 0;
  for (UINTN Port = 0; Port < Larb->PortCount; ++Port) {
    Control = MmioRead32 (Larb->Base + LARB_MMU_PORT_BASE + Port * sizeof (UINT32));
    Print (L"MTK_M4U_PORT larb=%u port=%u control=%08x\r\n", Index, Port, Control);
    if (Control == MAX_UINT32) {
      return FALSE;
    }

    if ((Control & LARB_MMU_ENABLE) != 0) {
      Translated |= (UINT32)(1U << Port);
    }
  }

  StatusAfter = MmioRead32 (Larb->Base);
  Print (L"MTK_M4U_LARB larb=%u busy_before=%08x busy_after=%08x translated=%08x\r\n",
         Index, StatusBefore, StatusAfter, Translated);
  /* The original OVL0 is allowed to fetch directly until the takeover drains
     it. LARB1 and LARB2 have no active display ownership in this candidate. */
  return (Translated == 0) && (StatusBefore != MAX_UINT32) && (StatusAfter != MAX_UINT32) &&
         ((Index == 0) || ((StatusBefore | StatusAfter) == 0));
}

STATIC EFI_STATUS
ProbeM4uBankRequesters (
  VOID
  )
{
  UINT32   Power;
  UINT32   Power2;
  UINT32   MmGates;
  UINT32   MdpGates;
  UINT32   Root;
  UINT32   Invalidate;
  UINT32   OtherPowered;
  BOOLEAN  Larb0;
  BOOLEAN  Larb1;
  BOOLEAN  Larb2;

  if (GetVideoBootInfo () == NULL) {
    return EFI_UNSUPPORTED;
  }

  Power        = MmioRead32 (SPM_POWER_STATUS);
  Power2       = MmioRead32 (SPM_POWER_STATUS_2ND);
  OtherPowered = (Power | Power2) & SPM_OTHER_MM_ON;
  Print (L"MTK_M4U_POWER status=%08x status2=%08x sibling=%08x\r\n", Power, Power2, OtherPowered);
  if ((Power == MAX_UINT32) || (Power2 == MAX_UINT32) || ((Power & Power2 & SPM_DISP_ON) == 0)) {
    return EFI_NOT_READY;
  }

  MmGates  = MmioRead32 (MM0_GATE_STATUS);
  MdpGates = MAX_UINT32;
  if (MdpRegistersMapped ()) {
    MdpGates = MmioRead32 (MDP0_GATE_STATUS);
  } else {
    Print (L"MTK_M4U_MDP_MMIO_UNMAPPED\r\n");
  }

  Print (L"MTK_M4U_CLOCKS mm0=%08x mdp0=%08x\r\n", MmGates, MdpGates);
  if ((MmGates & MM0_LARB_CLOCKS) != 0) {
    return EFI_NOT_READY;
  }

  Root       = MmioRead32 (M4U_PT_BASE);
  Invalidate = MmioRead32 (M4U_INVALIDATE);
  Print (L"MTK_M4U_BANK root=%08x invalidate=%08x\r\n", Root, Invalidate);
  Larb0 = ReadLarbRequesters (0);
  Larb1 = ReadLarbRequesters (1);
  Larb2 = FALSE;
  if ((MdpGates & MDP0_LARB_CLOCKS) == 0) {
    Larb2 = ReadLarbRequesters (2);
  }

  Power  = MmioRead32 (SPM_POWER_STATUS);
  Power2 = MmioRead32 (SPM_POWER_STATUS_2ND);
  Print (L"MTK_M4U_POWER_FINAL status=%08x status2=%08x\r\n", Power, Power2);
  if (!Larb0 || !Larb1 || !Larb2 || (OtherPowered != 0) ||
      ((Power & (SPM_DISP_ON | SPM_OTHER_MM_ON)) != SPM_DISP_ON) ||
      ((Power2 & (SPM_DISP_ON | SPM_OTHER_MM_ON)) != SPM_DISP_ON) ||
      ((MmioRead32 (MM0_GATE_STATUS) & MM0_LARB_CLOCKS) != 0) ||
      ((MmioRead32 (MDP0_GATE_STATUS) & MDP0_LARB_CLOCKS) != 0) ||
      (Root != MmioRead32 (M4U_PT_BASE)) || ((Root & M4U_PT_ADDRESS_MASK) != 0) ||
      ((Invalidate & 3U) != 0) || ((MmioRead32 (M4U_INVALIDATE) & 3U) != 0))
  {
    return EFI_NOT_READY;
  }

  /* An ownership lease must account for later requester or power changes. */
  return EFI_SUCCESS;
}
#endif

#ifndef MT6789_MALI_PERSISTENT_DXE
STATIC EFI_STATUS
ProbeDsiFrames (
  VOID
  )
{
  CONST MTK_BOOT_INFO  *Boot;
  UINT32               Mode;
  UINT32               Enable;
  UINT32               State;
  UINTN                Count;
  UINTN                Poll;
  UINT64               Start;
  UINT64               End;
  UINT64               Now;
  UINT64               Samples[FRAME_SAMPLE_COUNT];
  EFI_STATUS           Status;

  Boot = GetVideoBootInfo ();
  if (Boot == NULL) {
    return EFI_UNSUPPORTED;
  }

  if ((MmioRead32 (MM0_GATE_STATUS) & MM0_VIDEO_CLOCKS) != 0) {
    return EFI_NOT_READY;
  }

  Mode   = MmioRead32 (DSI0_MODE_CONTROL) & DSI_VIDEO_MODE_BITS;
  Enable = MmioRead32 (DSI0_IRQ_ENABLE);
  State  = MmioRead32 (DSI0_IRQ_STATUS);
  Print (L"MTK_DSI_FRAME_STATE mode=%x enable=%x status=%x ovl_status=%x\r\n",
         Mode, Enable, State, MmioRead32 (OVL0_IRQ_STATUS));
  if (((Mode & 3U) == 0) || ((Mode & ~3U) != 0) || ((State & DSI_VIDEO_FAULTS) != 0) ||
      (MmioRead32 (DSI0_VACTIVE) != Boot->Height) ||
      ((MmioRead32 (OVL0_ROI_SIZE) & 0x0fff0fffU) != ((Boot->Height << 16) | Boot->Width)))
  {
    return EFI_NOT_READY;
  }

  if ((Enable == MAX_UINT32) || ((Enable & DSI_FRAME_DONE) != 0)) {
    Print (L"MTK_DSI_FRAME_IRQ_NOT_AVAILABLE_FOR_POLLING\r\n");
    return EFI_ACCESS_DENIED;
  }

  if ((GetPerformanceCounterProperties (&Start, &End) == 0) || (End <= Start)) {
    return EFI_UNSUPPORTED;
  }

  /* The frame interrupt is masked. Clear the sticky bit and count only
     reassertions. The mode, interrupt enables and scanout stay live. */
  MmioWrite32 (DSI0_IRQ_STATUS, (UINT32)~DSI_FRAME_DONE);
  if ((MmioRead32 (DSI0_IRQ_STATUS) & DSI_FRAME_DONE) != 0) {
    return EFI_DEVICE_ERROR;
  }

  Count = 0;
  Start = GetPerformanceCounter ();
  for (Poll = 0; Poll < FRAME_POLL_LIMIT; ++Poll) {
    if ((MmioRead32 (MM0_GATE_STATUS) & MM0_VIDEO_CLOCKS) != 0) {
      return EFI_NOT_READY;
    }

    State = MmioRead32 (DSI0_IRQ_STATUS);
    if ((State & DSI_VIDEO_FAULTS) != 0) {
      return EFI_DEVICE_ERROR;
    }

    Now = GetPerformanceCounter ();
    if ((Now < Start) || (GetTimeInNanoSecond (Now - Start) >= FRAME_SAMPLE_LIMIT_NS)) {
      break;
    }

    if ((State & DSI_FRAME_DONE) != 0) {
      if ((MmioRead32 (DSI0_IRQ_ENABLE) & DSI_FRAME_DONE) != 0) {
        return EFI_ACCESS_DENIED;
      }

      MmioWrite32 (DSI0_IRQ_STATUS, (UINT32)~DSI_FRAME_DONE);
      if ((MmioRead32 (DSI0_IRQ_STATUS) & DSI_FRAME_DONE) != 0) {
        return EFI_DEVICE_ERROR;
      }

      Samples[Count++] = Now;
      if (Count == FRAME_SAMPLE_COUNT) {
        break;
      }
    }

    Status = gBS->Stall (50);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  Print (L"MTK_DSI_FRAME_COUNT %u\r\n", Count);
  for (UINTN Index = 1; Index < Count; ++Index) {
    Print (L"MTK_DSI_FRAME_INTERVAL_NS %Lu\r\n", GetTimeInNanoSecond (Samples[Index] - Samples[Index - 1]));
  }

  return (Count == FRAME_SAMPLE_COUNT) ? EFI_SUCCESS : EFI_TIMEOUT;
}

#ifdef MT6789_M4U_OWNER_ACPI
/* MT6789 DTB bases and the vendor mtk_dsi.c, mtk_disp_rdma.c and
   clk-mt6789-mmsys.c register definitions. Keep the raw counters until
   their phase and meaning in video mode are verified on the panel. */
#define DSI0_VSA               0x14013020U
#define DSI0_VBP               0x14013024U
#define DSI0_VFP               0x14013028U
#define DSI0_VIDEO_STATE       0x14013164U
#define DSI0_CMD_LINE_COUNTER  0x1401316CU
#define RDMA0_BASE             0x14007000U
#define RDMA0_GLOBAL_CONTROL   (RDMA0_BASE + 0x010U)
#define RDMA0_OUT_LINE         (RDMA0_BASE + 0x12CU)
#define MM0_RDMA0_GATE         BIT3
#define RASTER_SAMPLES         192U
#define RASTER_STEP_US         250U

typedef struct {
  UINT64  Counter;
  UINT32  VideoState;
  UINT32  CmdLine;
  UINT32  RdmaLine;
} MTK_RASTER_SAMPLE;

STATIC EFI_STATUS
ProbeDsiRaster (
  VOID
  )
{
  CONST MTK_BOOT_INFO              *Boot;
  EFI_DXE_SERVICES                 *Dxe;
  EFI_GCD_MEMORY_SPACE_DESCRIPTOR  Map;
  MTK_RASTER_SAMPLE                Samples[RASTER_SAMPLES];
  EFI_STATUS                       Status;
  UINT32                           Mode;
  UINT32                           RdmaControl;
  BOOLEAN                          ReadRdma;

  Boot = GetVideoBootInfo ();
  if (Boot == NULL || (MmioRead32 (MM0_GATE_STATUS) & MM0_VIDEO_CLOCKS) != 0) {
    return EFI_NOT_READY;
  }

  Mode = MmioRead32 (DSI0_MODE_CONTROL) & DSI_VIDEO_MODE_BITS;
  if (((Mode & 3U) == 0) || ((Mode & ~3U) != 0) ||
      (MmioRead32 (DSI0_VACTIVE) != Boot->Height) ||
      ((MmioRead32 (DSI0_IRQ_STATUS) & DSI_VIDEO_FAULTS) != 0))
  {
    return EFI_NOT_READY;
  }

  ReadRdma = !EFI_ERROR (EfiGetSystemConfigurationTable (&gEfiDxeServicesTableGuid, (VOID **)&Dxe)) &&
             (Dxe != NULL) && (Dxe->GetMemorySpaceDescriptor != NULL) &&
             !EFI_ERROR (Dxe->GetMemorySpaceDescriptor (RDMA0_BASE, &Map)) &&
             (Map.GcdMemoryType == EfiGcdMemoryTypeMemoryMappedIo) &&
             ((Map.Attributes & EFI_CACHE_ATTRIBUTE_MASK) == EFI_MEMORY_UC) &&
             MmioPageCovered (&Map, RDMA0_BASE) &&
             ((MmioRead32 (MM0_GATE_STATUS) & MM0_RDMA0_GATE) == 0);
  RdmaControl = ReadRdma ? MmioRead32 (RDMA0_GLOBAL_CONTROL) : MAX_UINT32;
  ReadRdma = ReadRdma && (RdmaControl != MAX_UINT32) && ((RdmaControl & BIT0) != 0);
  Print (L"MTK_RASTER_MODE mode=%x active=%u vsa=%u vbp=%u vfp=%u rdma=%u rdma_ctl=%08x\r\n",
         Mode, Boot->Height, MmioRead32 (DSI0_VSA), MmioRead32 (DSI0_VBP),
         MmioRead32 (DSI0_VFP), ReadRdma, RdmaControl);

  for (UINTN Index = 0; Index < ARRAY_SIZE (Samples); ++Index) {
    CONST UINT32 Gates = MmioRead32 (MM0_GATE_STATUS);
    if (((Gates & MM0_VIDEO_CLOCKS) != 0) || (ReadRdma && ((Gates & MM0_RDMA0_GATE) != 0)) ||
        ((MmioRead32 (DSI0_MODE_CONTROL) & DSI_VIDEO_MODE_BITS) != Mode) ||
        ((MmioRead32 (DSI0_IRQ_STATUS) & DSI_VIDEO_FAULTS) != 0))
    {
      return EFI_DEVICE_ERROR;
    }

    Samples[Index].Counter    = GetPerformanceCounter ();
    Samples[Index].VideoState = MmioRead32 (DSI0_VIDEO_STATE);
    Samples[Index].CmdLine    = MmioRead32 (DSI0_CMD_LINE_COUNTER);
    Samples[Index].RdmaLine   = ReadRdma ? MmioRead32 (RDMA0_OUT_LINE) : MAX_UINT32;
    if ((Samples[Index].VideoState == MAX_UINT32) || (Samples[Index].CmdLine == MAX_UINT32) ||
        (ReadRdma && (Samples[Index].RdmaLine == MAX_UINT32)))
    {
      return EFI_DEVICE_ERROR;
    }

    Status = gBS->Stall (RASTER_STEP_US);
    if (EFI_ERROR (Status)) {
      return Status;
    }
  }

  for (UINTN Index = 0; Index < ARRAY_SIZE (Samples); ++Index) {
    if (Samples[Index].Counter < Samples[0].Counter) {
      return EFI_DEVICE_ERROR;
    }

    Print (L"MTK_RASTER %03u %Lu %08x %08x %08x\r\n", Index,
           GetTimeInNanoSecond (Samples[Index].Counter - Samples[0].Counter),
           Samples[Index].VideoState, Samples[Index].CmdLine, Samples[Index].RdmaLine);
  }

  Print (L"MTK_RASTER_COMPLETE %u\r\n", ARRAY_SIZE (Samples));
  return EFI_SUCCESS;
}
#endif

#endif

STATIC CONST CHAR16 *
ImageName (
  IN GPU_SSDT_IMAGE  Image
  )
{
#ifdef MT6789_MALI_FHCTL_PROBE
  if (Image == GpuSsdtDisplayFhctl) {
    return MALI_FHCTL_NAME;
  }
#endif
#ifdef MT6789_M4U_OWNER_ACPI
  if (Image == GpuSsdtDisplayOwner) {
    return MALI_OWNER_NAME;
  }
#endif
  if (Image == GpuSsdtDisplayIrq) {
    return L"MTKMIRQ";
  }

  return (Image == GpuSsdtDisplay) ? L"MTKMDISP" : L"MTKMALI";
}

STATIC EFI_STATUS
InstallGpuSsdt (
  IN  EFI_ACPI_TABLE_PROTOCOL  *Acpi,
  IN  GPU_SSDT_IMAGE           Image,
  OUT UINTN                    *Key
  )
{
  if (Image == GpuSsdtBaseline) {
    return Acpi->InstallAcpiTable (Acpi, (VOID *)mMtkMaliGpuAml, sizeof (mMtkMaliGpuAml), Key);
  }

  if (Image == GpuSsdtDisplay) {
    return Acpi->InstallAcpiTable (Acpi, (VOID *)mMt6789MaliDisplayAml, sizeof (mMt6789MaliDisplayAml), Key);
  }

#ifdef MT6789_MALI_FHCTL_PROBE
  if (Image == GpuSsdtDisplayFhctl) {
    return Acpi->InstallAcpiTable (Acpi, (VOID *)mMt6789MaliDisplayFhctlAml, sizeof (mMt6789MaliDisplayFhctlAml), Key);
  }
#endif
#ifdef MT6789_M4U_OWNER_ACPI
  if (Image == GpuSsdtDisplayOwner) {
    return Acpi->InstallAcpiTable (Acpi, (VOID *)MALI_OWNER_AML, sizeof (MALI_OWNER_AML), Key);
  }
#endif
  if (Image == GpuSsdtDisplayIrq) {
    return Acpi->InstallAcpiTable (Acpi, (VOID *)mMt6789MaliDisplayIrqAml, sizeof (mMt6789MaliDisplayIrqAml), Key);
  }

  return EFI_INVALID_PARAMETER;
}

STATIC BOOLEAN
HasGpuHid (
  IN CONST EFI_ACPI_SDT_HEADER  *Table
  )
{
  STATIC CONST UINT8  GpuHid[] = { 0x0D, 'S', 'A', 'N', 'I', '0', '0', '0', '4', 0 };
  STATIC CONST UINT8  ColdHid[] = { 0x0D, 'S', 'A', 'N', 'I', '0', '0', '6', '2', 0 };
  CONST UINT8         *Bytes;
  UINTN               Offset;

  Bytes = (CONST UINT8 *)Table;
  for (Offset = sizeof (*Table); Offset + sizeof (GpuHid) <= Table->Length; ++Offset) {
    if ((Bytes[Offset] == GpuHid[0]) &&
        ((CompareMem (Bytes + Offset, GpuHid, sizeof (GpuHid)) == 0) ||
         (CompareMem (Bytes + Offset, ColdHid, sizeof (ColdHid)) == 0)))
    {
      return TRUE;
    }
  }

  return FALSE;
}

#ifdef MT6789_MALI_FHCTL_POSTDIV
STATIC BOOLEAN
HasSplitAudioPllResources (EFI_ACPI_SDT_PROTOCOL *Sdt)
{
  CONST CHAR8 AudioId[] = "MTKAUD0 ";
  BOOLEAN Found = FALSE;
  for (UINTN Index = 0; Index < 512; ++Index) {
    EFI_ACPI_SDT_HEADER *Table;
    EFI_ACPI_TABLE_VERSION Version;
    UINTN Key;
    EFI_STATUS Status = Sdt->GetAcpiTable (Index, &Table, &Version, &Key);
    if (Status == EFI_NOT_FOUND) {
      return Found;
    }
    if (EFI_ERROR (Status) || Table == NULL) {
      return FALSE;
    }
    if (Table->Signature == SIGNATURE_32 ('S', 'S', 'D', 'T') &&
        CompareMem (Table->OemTableId, AudioId, sizeof (Table->OemTableId)) == 0) {
      if (Found || Table->Length != sizeof (mMt6789SplitAudioAml) ||
          CompareMem (Table, mMt6789SplitAudioAml, sizeof (mMt6789SplitAudioAml)) != 0) {
        return FALSE;
      }
      Found = TRUE;
    }
  }
  return FALSE;
}
#endif

STATIC EFI_STATUS
FindGpuSsdt (
  IN  EFI_ACPI_SDT_PROTOCOL  *Sdt,
  OUT GPU_SSDT_IMAGE         *Image,
  OUT UINTN                  *Key
  )
{
  EFI_ACPI_SDT_HEADER     *Table;
  EFI_ACPI_TABLE_VERSION  Version;
  EFI_STATUS              Status;
  GPU_SSDT_IMAGE          Match;
  UINTN                   Index;
  UINTN                   TableKey;

  *Image = GpuSsdtUnknown;
  *Key   = 0;
  for (Index = 0; Index < 512; ++Index) {
    Status = Sdt->GetAcpiTable (Index, &Table, &Version, &TableKey);
    if (Status == EFI_NOT_FOUND) {
      return (*Image != GpuSsdtUnknown) ? EFI_SUCCESS : EFI_NOT_FOUND;
    }

    if (EFI_ERROR (Status) || (Table == NULL)) {
      return EFI_COMPROMISED_DATA;
    }

    if ((Table->Signature != SIGNATURE_32 ('S', 'S', 'D', 'T')) &&
        (Table->Signature != SIGNATURE_32 ('D', 'S', 'D', 'T')))
    {
      continue;
    }

    if ((Table->Length < sizeof (*Table)) || (Table->Length > SIZE_16MB)) {
      return EFI_COMPROMISED_DATA;
    }

    Match = GpuSsdtUnknown;
    if ((Table->Length == sizeof (mMtkMaliGpuAml)) &&
        (CompareMem (Table, mMtkMaliGpuAml, sizeof (mMtkMaliGpuAml)) == 0))
    {
      Match = GpuSsdtBaseline;
    } else if ((Table->Length == sizeof (mMt6789MaliDisplayAml)) &&
               (CompareMem (Table, mMt6789MaliDisplayAml, sizeof (mMt6789MaliDisplayAml)) == 0))
    {
      Match = GpuSsdtDisplay;
    } else if ((Table->Length == sizeof (mMt6789MaliDisplayIrqAml)) &&
               (CompareMem (Table, mMt6789MaliDisplayIrqAml, sizeof (mMt6789MaliDisplayIrqAml)) == 0))
    {
      Match = GpuSsdtDisplayIrq;
#ifdef MT6789_MALI_FHCTL_PROBE
    } else if ((Table->Length == sizeof (mMt6789MaliDisplayFhctlAml)) &&
               (CompareMem (Table, mMt6789MaliDisplayFhctlAml, sizeof (mMt6789MaliDisplayFhctlAml)) == 0))
    {
      Match = GpuSsdtDisplayFhctl;
#endif
#ifdef MT6789_M4U_OWNER_ACPI
    } else if ((Table->Length == sizeof (MALI_OWNER_AML)) &&
               (CompareMem (Table, MALI_OWNER_AML, sizeof (MALI_OWNER_AML)) == 0))
    {
      Match = GpuSsdtDisplayOwner;
#endif
    } else if (HasGpuHid (Table)) {
      Print (L"MTK_DISPLAY_ACPI_UNEXPECTED_GPU_TABLE key=%u length=%u\r\n", TableKey, Table->Length);
      return EFI_COMPROMISED_DATA;
    }

    if (Match != GpuSsdtUnknown) {
      if (*Image != GpuSsdtUnknown) {
        Print (L"MTK_DISPLAY_ACPI_DUPLICATE_GPU_TABLE keys=%u,%u\r\n", *Key, TableKey);
        return EFI_COMPROMISED_DATA;
      }

      *Image = Match;
      *Key   = TableKey;
    }
  }

  return EFI_COMPROMISED_DATA;
}

STATIC EFI_STATUS
SwitchGpuSsdt (
  IN EFI_ACPI_SDT_PROTOCOL    *Sdt,
  IN EFI_ACPI_TABLE_PROTOCOL  *Acpi,
  IN GPU_SSDT_IMAGE           Original,
  IN UINTN                    OriginalKey,
  IN GPU_SSDT_IMAGE           Target
  )
{
  EFI_STATUS            Failure;
  EFI_STATUS            Status;
  GPU_SSDT_IMAGE        Current;
  UINTN                 Key;
  UINTN                 NewKey;

  NewKey  = 0;
  Failure = Acpi->UninstallAcpiTable (Acpi, OriginalKey);
  if (!EFI_ERROR (Failure)) {
    Failure = InstallGpuSsdt (Acpi, Target, &NewKey);
  }

  Status = FindGpuSsdt (Sdt, &Current, &Key);
  if (EFI_ERROR (Failure) || EFI_ERROR (Status) || (Current != Target) || (Key != NewKey)) {
    Print (
      L"MTK_DISPLAY_ACPI_SWITCH_ERROR %s -> %s status=%r lookup=%r expected-key=%u found-key=%u\r\n",
      ImageName (Original),
      ImageName (Target),
      Failure,
      Status,
      NewKey,
      Key
      );
  }
  if (!EFI_ERROR (Status) && (Current == Target) && (Key == NewKey)) {
    if (!EFI_ERROR (Failure)) {
      return EFI_SUCCESS;
    }

    /* A publication error can leave the new entry in the protocol's list. */
    Failure = EFI_DEVICE_ERROR;
    Status  = Acpi->UninstallAcpiTable (Acpi, Key);
    if (!EFI_ERROR (Status)) {
      Status = FindGpuSsdt (Sdt, &Current, &Key);
    }
  }

  if (!EFI_ERROR (Status) && (Current == Original)) {
    Print (L"MTK_DISPLAY_ACPI_PRIOR_ACTIVE %s\r\n", ImageName (Original));
    return EFI_ERROR (Failure) ? Failure : EFI_DEVICE_ERROR;
  }

  if (Status == EFI_NOT_FOUND) {
    Status = InstallGpuSsdt (Acpi, Original, &NewKey);
    if (!EFI_ERROR (Status)) {
      Status = FindGpuSsdt (Sdt, &Current, &Key);
      if (!EFI_ERROR (Status) && (Current == Original) && (Key == NewKey)) {
        Print (L"MTK_DISPLAY_ACPI_RESTORED %s\r\n", ImageName (Original));
        return EFI_ERROR (Failure) ? Failure : EFI_DEVICE_ERROR;
      }
    }
  }

  Print (L"MTK_DISPLAY_ACPI_RESTORE_FAILED. Restart before booting an OS.\r\n");
  return EFI_ABORTED;
}

STATIC BOOLEAN
PlatformVerified (
  VOID
  )
{
  MT6789_PLATFORM_TABLES_DIAG *Diag;
  EFI_STATUS                   Status;

  Status = EfiGetSystemConfigurationTable (&mPlatformDiagGuid, (VOID **)&Diag);
  return !EFI_ERROR (Status) && (Diag != NULL) && (Diag->Version == 1) &&
         (Diag->Size == sizeof (*Diag)) && !EFI_ERROR (Diag->Contract) &&
         !EFI_ERROR (Diag->Acpi) && (Diag->AcpiCount == 4);
}

#ifdef MT6789_MALI_PERSISTENT_DXE
STATIC VOID EFIAPI
PublishGpuAtReadyToBoot (
  IN EFI_EVENT  Event,
  IN VOID       *Context
  )
{
  EFI_STATUS                Status;
  EFI_ACPI_TABLE_PROTOCOL  *Acpi;
  EFI_ACPI_SDT_PROTOCOL    *Sdt;
  GPU_SSDT_IMAGE            Current;
  UINTN                     Key;

  (VOID)Context;
  gBS->CloseEvent (Event);
  Status = EFI_UNSUPPORTED;
  if (!PlatformVerified ()) {
    goto Done;
  }

  Status = gBS->LocateProtocol (&gEfiAcpiSdtProtocolGuid, NULL, (VOID **)&Sdt);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  Status = FindGpuSsdt (Sdt, &Current, &Key);
  if (EFI_ERROR (Status)) {
    goto Done;
  }

  // A Shell override can install its own GPU table before the OS handoff.
  if (Current != GpuSsdtBaseline) {
    Status = EFI_ALREADY_STARTED;
    goto Done;
  }

  Status = EFI_NOT_READY;
  if (!DisplayIrqHandoffReady ()) {
    goto Done;
  }

  Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
  if (!EFI_ERROR (Status)) {
    Status = SwitchGpuSsdt (Sdt, Acpi, Current, Key, GpuSsdtDisplayOwner);
  }

Done:
  DEBUG ((DEBUG_INFO, "MT6789 permanent Mali SSDT: %r\n", Status));
}

EFI_STATUS EFIAPI
MaliDisplayAcpiDxeEntry (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_EVENT Event;

  (VOID)ImageHandle;
  (VOID)SystemTable;
  return EfiCreateEventReadyToBootEx (TPL_CALLBACK, PublishGpuAtReadyToBoot, NULL, &Event);
}
#else
EFI_STATUS
EFIAPI
UefiMain (
  IN EFI_HANDLE        ImageHandle,
  IN EFI_SYSTEM_TABLE  *SystemTable
  )
{
  EFI_SHELL_PARAMETERS_PROTOCOL   *Args;
  EFI_ACPI_SDT_PROTOCOL            *Sdt;
  EFI_ACPI_TABLE_PROTOCOL          *Acpi;
  GPU_SSDT_IMAGE                   Current;
  GPU_SSDT_IMAGE                   Target;
  EFI_STATUS                      Status;
  UINTN                           Key;
  BOOLEAN                         SampleFrames;
#ifdef MT6789_M4U_BANK_PROBE
  BOOLEAN                         SampleBank;
#endif
#ifdef MT6789_M4U_BANK_MAP
  BOOLEAN                         MapMdp;
#endif

  (VOID)SystemTable;
  Status = gBS->HandleProtocol (ImageHandle, &gEfiShellParametersProtocolGuid, (VOID **)&Args);
  if (EFI_ERROR (Status) || (Args == NULL) || (Args->Argc != 2)) {
#ifdef MT6789_MALI_FHCTL_PROBE
    Print (L"Usage: DISPACPI.EFI status|on|irq|owner|" MALI_FHCTL_COMMAND L"|off|frame|raster|bank|bank-map\r\n");
#elif defined (MT6789_GCE_PREFLIGHT)
    Print (L"Usage: DISPACPI.EFI status|on|irq|owner|off|frame|raster|bank|bank-map|gce\r\n");
#elif defined (MT6789_M4U_OWNER_ACPI)
    Print (L"Usage: DISPACPI.EFI status|on|irq|owner|off|frame|raster|bank|bank-map\r\n");
#elif defined (MT6789_M4U_BANK_MAP)
    Print (L"Usage: DISPACPI.EFI status|on|irq|off|frame|bank|bank-map\r\n");
#elif defined (MT6789_M4U_BANK_PROBE)
    Print (L"Usage: DISPACPI.EFI status|on|irq|off|frame|bank\r\n");
#else
    Print (L"Usage: DISPACPI.EFI status|on|irq|off|frame\r\n");
#endif
    return EFI_INVALID_PARAMETER;
  }

#ifdef MT6789_M4U_OWNER_ACPI
  if (StrCmp (Args->Argv[1], L"raster") == 0) {
    return ProbeDsiRaster ();
  }
#endif

  SampleFrames = (StrCmp (Args->Argv[1], L"frame") == 0);
#ifdef MT6789_M4U_BANK_PROBE
  SampleBank = (StrCmp (Args->Argv[1], L"bank") == 0);
#ifdef MT6789_M4U_BANK_MAP
  MapMdp     = (StrCmp (Args->Argv[1], L"bank-map") == 0);
  SampleBank = SampleBank || MapMdp;
#endif
  if (SampleBank) {
    Target = GpuSsdtUnknown;
  } else
#endif
#ifdef MT6789_GCE_PREFLIGHT
  if (StrCmp (Args->Argv[1], L"gce") == 0) {
    Target = GpuSsdtUnknown;
  } else
#endif
  if (SampleFrames || (StrCmp (Args->Argv[1], L"status") == 0)) {
    Target = GpuSsdtUnknown;
  } else if (StrCmp (Args->Argv[1], L"on") == 0) {
    Target = GpuSsdtDisplay;
  } else if (StrCmp (Args->Argv[1], L"irq") == 0) {
    Target = GpuSsdtDisplayIrq;
#ifdef MT6789_MALI_FHCTL_PROBE
  } else if (StrCmp (Args->Argv[1], MALI_FHCTL_COMMAND) == 0) {
    Target = GpuSsdtDisplayFhctl;
#endif
#ifdef MT6789_M4U_OWNER_ACPI
  } else if (StrCmp (Args->Argv[1], L"owner") == 0) {
    Target = GpuSsdtDisplayOwner;
#endif
  } else if (StrCmp (Args->Argv[1], L"off") == 0) {
    Target = GpuSsdtBaseline;
  } else {
    return EFI_INVALID_PARAMETER;
  }

  if (!PlatformVerified ()) {
    Print (L"MTK_DISPLAY_ACPI_PLATFORM_UNVERIFIED\r\n");
    return EFI_UNSUPPORTED;
  }

  Status = gBS->LocateProtocol (&gEfiAcpiSdtProtocolGuid, NULL, (VOID **)&Sdt);
  if (EFI_ERROR (Status)) {
    return Status;
  }

#ifdef MT6789_MALI_FHCTL_POSTDIV
  if (Target == GpuSsdtDisplayFhctl && !HasSplitAudioPllResources (Sdt)) {
    Print (L"MTK_DISPLAY_POSTDIV_REQUIRES_SPLIT_AUDIO\r\n");
    return EFI_NOT_READY;
  }
#endif

  Status = FindGpuSsdt (Sdt, &Current, &Key);
  if (EFI_ERROR (Status)) {
    Print (L"MTK_DISPLAY_ACPI_GPU_TABLE_UNVERIFIED %r\r\n", Status);
    return Status;
  }

#ifdef MT6789_GCE_PREFLIGHT
  if (StrCmp (Args->Argv[1], L"gce") == 0) {
    Status = ProbeDisplayGce ();
    Print (L"MTK_GCE_CFG0_RESULT %r\r\n", Status);
    return Status;
  }
#endif

#ifdef MT6789_M4U_BANK_PROBE
  if (SampleBank) {
#ifdef MT6789_M4U_BANK_MAP
    if (MapMdp) {
      CONST EFI_PHYSICAL_ADDRESS  Pages[] = { MDP0_CONFIG_BASE, mDisplayLarbs[2].Base };
      Status = MapMmioForBootSession (Pages, ARRAY_SIZE (Pages));
      Print (L"MTK_M4U_MDP_MAP_RESULT %r\r\n", Status);
      if (EFI_ERROR (Status)) {
        return Status;
      }
    }
#endif
    Status = ProbeM4uBankRequesters ();
    Print (L"MTK_M4U_REQUESTER_RESULT %r\r\n", Status);
    return Status;
  }
#endif

  if (SampleFrames) {
    Status = ProbeDsiFrames ();
    Print (L"MTK_DSI_FRAME_RESULT %r\r\n", Status);
    return Status;
  }

  if ((Target != GpuSsdtUnknown) && (Target != Current)) {
    if (((Target == GpuSsdtDisplayIrq)
#ifdef MT6789_MALI_FHCTL_PROBE
         || (Target == GpuSsdtDisplayFhctl)
#endif
#ifdef MT6789_M4U_OWNER_ACPI
         || (Target == GpuSsdtDisplayOwner)
#endif
         ) && !DisplayIrqHandoffReady ())
    {
      Print (L"MTK_DISPLAY_IRQ_REQUIRES_MASKED_DSI\r\n");
      return EFI_NOT_READY;
    }

    Status = gBS->LocateProtocol (&gEfiAcpiTableProtocolGuid, NULL, (VOID **)&Acpi);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Status = SwitchGpuSsdt (Sdt, Acpi, Current, Key, Target);
    if (EFI_ERROR (Status)) {
      return Status;
    }

    Current = Target;
  }

  Print (L"MTK_DISPLAY_ACPI_ACTIVE %s\r\n", ImageName (Current));
  return EFI_SUCCESS;
}
#endif
