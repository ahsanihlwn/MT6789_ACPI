/* SPDX-License-Identifier: BSD-2-Clause-Patent
 * Minimal, guarded ACPI core tables and SMBIOS identity. No MMIO or disk writes.
 * This describes CPU/GIC/timer foundations, not a complete Windows board port.
 */
#include <PiDxe.h>
#include <IndustryStandard/SmBios.h>
#include <Library/BaseLib.h>
#include <Library/BaseMemoryLib.h>
#include <Library/DebugLib.h>
#include <Library/HobLib.h>
#include <Library/MemoryAllocationLib.h>
#include <Library/UefiBootServicesTableLib.h>
#include <Protocol/AcpiTable.h>
#include <Protocol/Smbios.h>
#include "BoardContract.h"
#include "BootInfo.h"
#include "PlatformTablesDiag.h"
#include "CoreTables.h"
#ifdef MTK_ENABLE_MALI_ACPI
#include "MaliGpuAml.h"
#endif
#ifdef MTK_ENABLE_CPU_TOPOLOGY
#include "CpuTopologyTables.h"
#endif

extern EFI_GUID gMt6789BootInfoHobGuid;
STATIC EFI_GUID mDiagGuid=MT6789_PLATFORM_TABLES_GUID;
STATIC MT6789_PLATFORM_TABLES_DIAG mDiag;
STATIC UINTN mAcpiKeys[4];
STATIC EFI_SMBIOS_HANDLE mSmbiosHandles[3];

STATIC EFI_STATUS AddRecord(EFI_SMBIOS_PROTOCOL *Smbios,VOID *Record,UINT8 Type,
  UINT8 Length,CONST CHAR8 **Strings,UINTN Count,EFI_SMBIOS_HANDLE *Handle) {
  UINT8 *Buffer,*Cursor; UINTN I,Size=Length+1;
  EFI_STATUS Status;
  for (I=0; I<Count; ++I) Size+=AsciiStrSize(Strings[I]);
  if (Count==0) ++Size;
  Buffer=AllocateZeroPool(Size);
  if (Buffer==NULL) return EFI_OUT_OF_RESOURCES;
  CopyMem(Buffer,Record,Length);
  ((SMBIOS_STRUCTURE *)Buffer)->Type=Type; ((SMBIOS_STRUCTURE *)Buffer)->Length=Length;
  ((SMBIOS_STRUCTURE *)Buffer)->Handle=SMBIOS_HANDLE_PI_RESERVED;
  Cursor=Buffer+Length;
  for (I=0; I<Count; ++I) { CopyMem(Cursor,Strings[I],AsciiStrSize(Strings[I])); Cursor+=AsciiStrSize(Strings[I]); }
  *Handle=SMBIOS_HANDLE_PI_RESERVED;
  Status=Smbios->Add(Smbios,NULL,Handle,(EFI_SMBIOS_TABLE_HEADER *)Buffer);
  FreePool(Buffer); return Status;
}

STATIC EFI_STATUS InstallSmbios(EFI_SMBIOS_PROTOCOL *Smbios) {
  SMBIOS_TABLE_TYPE0 Bios; SMBIOS_TABLE_TYPE1 System; SMBIOS_TABLE_TYPE4 Cpu;
  EFI_STATUS Status;
  CONST CHAR8 *BiosStrings[]={"EDK II for MediaTek Project","MT6789 ARM64 UEFI","11/02/2026"};
  CONST CHAR8 *SystemStrings[]={"MediaTek","MT6789 ARM64 Platform","Experimental UEFI","MT6789"};
  CONST CHAR8 *CpuStrings[]={"SoC","MediaTek","MediaTek(TM) HG99U @ 2.20GHz"};
  ZeroMem(&Bios,sizeof(Bios)); ZeroMem(&System,sizeof(System)); ZeroMem(&Cpu,sizeof(Cpu));
  Bios.Vendor=1; Bios.BiosVersion=2; Bios.BiosReleaseDate=3;
  Bios.BiosSize=0x6f; // The UEFI FD region is 7 MiB (112 units of 64 KiB).
  Bios.BiosCharacteristics.Unknown=1;
  Bios.BIOSCharacteristicsExtensionBytes[0]=1; // ACPI supported.
  Bios.BIOSCharacteristicsExtensionBytes[1]=8; // UEFI supported.
  Bios.SystemBiosMajorRelease=0; Bios.SystemBiosMinorRelease=28;
  Bios.EmbeddedControllerFirmwareMajorRelease=0xff; Bios.EmbeddedControllerFirmwareMinorRelease=0xff;
  Status=AddRecord(Smbios,&Bios,0,sizeof(Bios),BiosStrings,3,&mSmbiosHandles[mDiag.SmbiosCount]);
  if (EFI_ERROR(Status)) return Status;
  ++mDiag.SmbiosCount;
  System.Manufacturer=1; System.ProductName=2; System.Version=3; System.Family=4;
  System.WakeUpType=SystemWakeupTypeUnknown;
  // Serial/UUID/chip manufacturer/DRAM timings are intentionally unspecified.
  Status=AddRecord(Smbios,&System,1,sizeof(System),SystemStrings,4,&mSmbiosHandles[mDiag.SmbiosCount]);
  if (EFI_ERROR(Status)) return Status;
  ++mDiag.SmbiosCount;
  Cpu.Socket=1; Cpu.ProcessorType=3; Cpu.ProcessorFamily=0xfe;
  Cpu.ProcessorManufacturer=2; Cpu.ProcessorVersion=3;
  CopyMem(&Cpu.ProcessorId,&mDiag.Midr,sizeof(UINT32));
  Cpu.Status=0x41; Cpu.ProcessorUpgrade=2;
  Cpu.MaxSpeed=2200; Cpu.CurrentSpeed=2200;
  Cpu.L1CacheHandle=Cpu.L2CacheHandle=Cpu.L3CacheHandle=0xffff;
  Cpu.CoreCount=Cpu.EnabledCoreCount=Cpu.ThreadCount=8;
  Cpu.CoreCount2=Cpu.EnabledCoreCount2=Cpu.ThreadCount2=8;
  Cpu.ProcessorCharacteristics=BIT2|BIT3; Cpu.ProcessorFamily2=ProcessorFamilyARMv8;
  Status=AddRecord(Smbios,&Cpu,4,OFFSET_OF(SMBIOS_TABLE_TYPE4,ThreadEnabled),CpuStrings,3,&mSmbiosHandles[mDiag.SmbiosCount]);
  if (!EFI_ERROR(Status)) ++mDiag.SmbiosCount;
  return Status;
}

EFI_STATUS EFIAPI PlatformTablesEntry(EFI_HANDLE Image,EFI_SYSTEM_TABLE *Table) {
  EFI_ACPI_TABLE_PROTOCOL *Acpi; EFI_SMBIOS_PROTOCOL *Smbios;
  CONST MTK_BOOT_INFO *Info = NULL; VOID *Hob; UINTN I;
  EFI_STATUS Status;
#ifdef MTK_ENABLE_CPU_TOPOLOGY
  CONST VOID *Tables[]={mDsdt,mFadt,mEfficiencyMadt,mGtdt};
  CONST UINTN Sizes[]={sizeof(mDsdt),sizeof(mFadt),sizeof(mEfficiencyMadt),sizeof(mGtdt)};
  (VOID)sizeof(mMadt);
  (VOID)sizeof(mBaselineMadt);
#else
  CONST VOID *Tables[]={mDsdt,mFadt,mMadt,mGtdt};
  CONST UINTN Sizes[]={sizeof(mDsdt),sizeof(mFadt),sizeof(mMadt),sizeof(mGtdt)};
#endif
  (VOID)Image; (VOID)Table;
  ZeroMem(&mDiag,sizeof(mDiag));mDiag.Version=1;mDiag.Size=sizeof(mDiag);
  mDiag.Contract=mDiag.Acpi=mDiag.Smbios=EFI_NOT_READY;
  __asm__ volatile("mrs %0, mpidr_el1" : "=r"(mDiag.Mpidr));mDiag.Mpidr&=0xff00ffffffULL;
  __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(mDiag.Frequency));
  __asm__ volatile("mrs %0, midr_el1" : "=r"(mDiag.Midr));
  Hob=GetFirstGuidHob(&gMt6789BootInfoHobGuid);
  if (Hob==NULL || GET_GUID_HOB_DATA_SIZE(Hob)!=sizeof(*Info)) Status=EFI_NOT_FOUND;
  else {
    Info=GET_GUID_HOB_DATA(Hob);
    if (Info->Magic!=MTK_BOOT_INFO_MAGIC || Info->Version!=MTK_BOOT_INFO_VERSION || Info->Size!=sizeof(*Info)) Status=EFI_COMPROMISED_DATA;
    else Status=ValidateTableBoard((CONST VOID *)(UINTN)Info->FdtAddress,Info->FdtSize,mDiag.Mpidr,mDiag.Frequency);
  }
  mDiag.Contract=Status;
  if (!EFI_ERROR(Status)) {
    Status=gBS->LocateProtocol(&gEfiAcpiTableProtocolGuid,NULL,(VOID **)&Acpi);
    if (!EFI_ERROR(Status)) {
      for (I=0; I<ARRAY_SIZE(Tables); ++I) {
        Status=Acpi->InstallAcpiTable(Acpi,(VOID *)Tables[I],Sizes[I],&mAcpiKeys[I]);
        if (EFI_ERROR(Status)) break;
        ++mDiag.AcpiCount;
      }
      if (EFI_ERROR(Status)) while (mDiag.AcpiCount) Acpi->UninstallAcpiTable(Acpi,mAcpiKeys[--mDiag.AcpiCount]);
    }
    mDiag.Acpi=Status;
#ifdef MTK_ENABLE_MALI_ACPI
    if (!EFI_ERROR(mDiag.Acpi) && Info != NULL) {
      UINTN GpuKey;
      EFI_STATUS GpuStatus = ValidateMaliGpuFdt((CONST VOID *)(UINTN)Info->FdtAddress);
      if (!EFI_ERROR(GpuStatus))
        GpuStatus = Acpi->InstallAcpiTable(Acpi, (VOID *)mMtkMaliGpuAml,
                                         sizeof(mMtkMaliGpuAml), &GpuKey);
      DEBUG((DEBUG_INFO, "MT6789 Mali SSDT: %r\n", GpuStatus));
    }
#endif
#ifdef MTK_ENABLE_CPU_TOPOLOGY
    if (!EFI_ERROR(mDiag.Acpi)) {
      UINTN PpttKey;
      EFI_STATUS PpttStatus = Acpi->InstallAcpiTable(Acpi, (VOID *)mProcessorTopology,
                                                     sizeof(mProcessorTopology), &PpttKey);
      DEBUG((DEBUG_INFO, "MT6789 PPTT: %r\n", PpttStatus));
    }
#endif
    if (!EFI_ERROR(Status)) {
      Status=gBS->LocateProtocol(&gEfiSmbiosProtocolGuid,NULL,(VOID **)&Smbios);
      if (!EFI_ERROR(Status)) {
        Status=InstallSmbios(Smbios);
        if (EFI_ERROR(Status)) while (mDiag.SmbiosCount) Smbios->Remove(Smbios,mSmbiosHandles[--mDiag.SmbiosCount]);
      }
      mDiag.Smbios=Status;
    }
  }
  DEBUG((DEBUG_INFO,"MT6789 tables: contract %r ACPI %r (%u) SMBIOS %r (%u)\n",mDiag.Contract,mDiag.Acpi,mDiag.AcpiCount,mDiag.Smbios,mDiag.SmbiosCount));
  // Keep failure diagnostics visible; standard protocol installers own table memory.
  return gBS->InstallConfigurationTable(&mDiagGuid,&mDiag);
}
