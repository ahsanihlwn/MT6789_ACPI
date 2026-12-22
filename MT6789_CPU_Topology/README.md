# MediaTek MT6789 CPU big.LITTLE Topology & Core ACPI (`Mt6789PlatformTablesDxe`)

Generic UEFI DXE module for the **MediaTek MT6789 (Helio G99 / HG99U)** SoC that validates the silicon FDT (`mediatek,MT6789`) and installs the core ACPI tables along with SMBIOS Type 0/1/4 records.

## Processor Topology & Core SoC Devices

- **CPU Architecture (8-Core big.LITTLE, `PSCI 1.0 SMC`):**
  - **Cluster 0 (LITTLE, `EffClass = 0`):** 6× **ARM Cortex-A55** (`CP00..CP05`, MPIDR `0x000..0x500`, `500–2000 MHz` via `MT6789_CPUFreq` Domain 0 `0x0011BC10`)
  - **Cluster 1 (BIG, `EffClass = 1`):** 2× **ARM Cortex-A76** (`CP06..CP07`, MPIDR `0x600..0x700`, `725–2200 MHz` via `MT6789_CPUFreq` Domain 1 `0x0011BD30`)
- **Interrupt Controller:** `ARM GICv3` Distributor `0x0C000000` (256 KiB) + Redistributor `0x0C040000` (2 MiB)
- **Architectural Timer (`GTDT`):** `13 MHz`, PPI IRQs `13 / 14 / 11 / 10`
- **Base GPU (`MaliGpu.asl`):** `ARM Mali-G57 MC2` (`0x13000000`, 16 KiB, SPI `428..432`, `ACPI\SANI0004`, optional via `-DMTK_ENABLE_MALI_ACPI`)
- **SMBIOS Type 4:** `"MediaTek(TM) HG99U @ 2.20GHz"`, 8 cores, `MaxSpeed = CurrentSpeed = 2200 MHz`

## ACPI Table Inventory (`OEM ID = "EDK2  "`, `OEM Table ID = "MT6789  "`)

- `CoreTables.h`: `DSDT` (`CP00..CP07` `ACPI0007`), `FACP` (`FADT`), `APIC` (baseline `MADT`), `GTDT`
- `CpuTopologyTables.h` (enabled with `-DMTK_ENABLE_CPU_TOPOLOGY`):
  - `mEfficiencyMadt` (`APIC`): GICC Efficiency Class (`0` = Cortex-A55, `1` = Cortex-A76)
  - `mProcessorTopology` (`PPTT`): package hierarchy + 2 clusters (`6× A55` & `2× A76`)
- `MaliGpuAml.h`: SSDT `GPU0` (`OEM ID = "MTK   "`, `OEM Table ID = "MTKMALI "`)

All embedded byte-array headers in `PlatformTablesDxe/` use `OEM Table ID = "MT6789  "` / `"MTKMALI "` with verified ACPI checksums (`sum(bytes) % 256 == 0`).
