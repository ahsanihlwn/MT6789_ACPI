# MT6789_ACPI — Common MediaTek MT6789 ARM64 ACPI Source Code

Common **ARM64 ACPI (ASL / EDK II DXE)** source definitions for the **MediaTek MT6789 (Helio G99 / HG99U)** SoC, maintained as part of the **SAN UEFI I** (**SAN UEFI**, Generation **I** — by **RennsProject**) ecosystem for running **Windows 11 ARM64** and **Linux ARM64** on MediaTek devices.

> **Hardware Validation & Portability Notice**
> These common MT6789 ACPI tables and UEFI DXE table installers have been **tested on MediaTek MT6789 ARM64 reference hardware** running Windows 11 ARM64. Because board designs vary across manufacturers (GPIO assignments, regulator/PMIC rails, panel/backlight bindings, camera sensors, audio codecs, and memory-map reservations), **minor board-specific adjustments may be required** when porting to other MediaTek MT6789 devices. Always cross-check MMIO ranges, IRQs, and board checks against your target device's stock Device Tree Blob (DTB).

---

## Repository Scope

This repository contains **pure source code only** (`.asl`, `.c`, `.h`, `.inf`, and documentation) for shared **MediaTek MT6789 SoC** silicon blocks:

- **No compiled binaries** (`.aml`, `.efi`, `.bin`, `.sys`) are distributed here.
- **No board-specific peripheral controllers** (such as device-specific touchscreens, external charger ICs, battery fuel gauges, or board-specific audio codecs) are bundled here — those belong in your individual `SAN_UEFI` Device Tree.

---

## Included MT6789 ACPI Modules

| Module Directory | Subsystem | ACPI Device / `_HID` | Included Sources |
|---|---|---|---|
| `Mt6789Pkg/` | Self-contained EDK II package declaration (`Mt6789Pkg.dec`), shared headers (`BootInfo.h`, `PlatformTablesDiag.h`, `BootloaderConfig.h`, `Sha256.h`, `MtkFtpmSmcAbi.h`), and helper libraries (`BootloaderConfig`, `Sha256`, `ConnSysCore`, `SanINvram`) | *(EDK II Package)* | `Mt6789Pkg.dec`, `Include/`, `Library/` |
| `MT6789_CPU_Topology/` | Core ACPI (`DSDT`, `FADT`, `MADT`, `GTDT`, `PPTT`) + big.LITTLE (`6× Cortex-A55` + `2× Cortex-A76`) & base Mali GPU table | `ACPI0007` (`CP00`–`CP07`), `SANI0004` (`GPU0`) | `DSDT.asl`, `PlatformTablesDxe/` (`.c`, `.h`, `.inf`, `MaliGpu.asl`) |
| `MT6789_CPUFreq/` | MediaTek MT6789 CPU frequency domains (LITTLE & BIG clusters) | `SANI000D` (`CPUP`) | `CpuFreq.asl` |
| `ARM_Mali-G57_MC2/` | ARM Mali-G57 MC2 GPU & display/MMIO resource variants | `SANI0004` / `SANI0062` (`GPU0`) | `MaliGpuDisplay.asl`, `MaliDisplayAcpiDxe/` |
| `MT6789_LVTS_Thermal/` | MT6789 LVTS GPU thermal sensor | `SANI0063` (`GTH0`) | `GpuThermalSensor.asl` |
| `MT6789_UFSHCI_Storage/` | MediaTek UFSHCI storage controller | `MTKU0001` (`UFS0`) | `MtkUfshci.asl`, `UfsAcpi/` |
| `MT6789_MUSB20_Host/` | MediaTek MUSB 2.0 Host/OTG controller | `SANI000A` (`USB0`) | `UsbHost.asl`, `UsbHostAcpiDxe/` |
| `MT6789_DISP_PWM_Buttons/` | Display PWM backlight & hardware power/button control | `SANI000B` (`DPW0`) | `DisplayPower.asl`, `DisplayPowerAcpiDxe/` |
| `MT6631_WiFi/` | MediaTek ConnSys Wi-Fi (`MT6631` / `soc2_2`) | `SANI0007` (`WIF0`) | `ConnSysWifi.asl`, `ConnSysWifiDxe/` |
| `MT6631_Bluetooth/` | MediaTek ConnSys Bluetooth (`MT6631` / `soc2_2`) | `SANI0006` (`WCN0`) | `ConnSysBt.asl`, `ConnSysBtDxe/` |
| `MT6789_Gen97_Modem/` | MediaTek Gen97 cellular modem (`CCIF` / `DPMAIF` / `MD`) | `SANI0009` (`MDM0`) | `Modem.asl`, `ModemAcpiDxe/` |
| `MT6789_ISP6s_CamSys/` | MediaTek ISP6s Camera Subsystem (`CamSys`) | `SANI000E` (`CAM0`) | `CamSys.asl`, `CamSysAcpiDxe/` |
| `MT6789_Vcodec/` | MediaTek Hardware Video Codec (`VDEC` + `VENC`) | `SANI0010` (`VCD0`) | `Vcodec.asl`, `VcodecAcpiDxe/` |
| `MT6789_JpgEnc/` | Hardware JPEG encoder block | `SANI000F` (`JPG0`) | `JpgEnc.asl` |
| `MT6789_TrustKernel_fTPM/` | ARM64 S-EL1 firmware TPM 2.0 interface | `MSFT0101` (`TPM0`) | `Ftpm.asl`, `FtpmAcpiDxe/` |

---

## Core SoC Hardware Contract (MT6789)

| Parameter | Value |
|---|---|
| **SoC** | MediaTek Helio G99 (`MT6789` / `HG99U`) |
| **Architecture** | `AARCH64` (`ARMv8-A`, `PSCI 1.0 SMC`) |
| **CPU Topology** | 8 cores (`Cluster 0`: `6× Cortex-A55`, `Cluster 1`: `2× Cortex-A76`) |
| **Interrupt Controller** | ARM GICv3 — Distributor `0x0C000000`, Redistributor `0x0C040000` |
| **Architectural Timer (`GTDT`)** | `13 MHz` (PPIs `13 / 14 / 11 / 10`) |
| **Watchdog (`TOPRGU`)** | `0x10007000` |
| **UART0** | `0x11002000` |
| **Display OVL** | `OVL0`: `0x14005000`, `OVL0_2L`: `0x14006000` |

---

## Compiling ASL Tables

Install ACPICA (`iasl`) on Linux / WSL2:

```bash
sudo apt install acpica-tools
```

Compile any standalone `.asl` file into an ACPI Machine Language (`.aml`) binary:

```bash
iasl -tc -p out/MtkUfshci MT6789_UFSHCI_Storage/MtkUfshci.asl
```

To verify a compiled `.aml` table by disassembling it back to ASL:

```bash
iasl -d out/MtkUfshci.aml
```

For EDK II DXE installers (`*AcpiDxe/` and `PlatformTablesDxe/`), reference the corresponding `.inf` file from your `SAN_UEFI` platform `.dsc` / `.fdf` (or `device/<vendor>/<codename>/efi_modules.sancfg`) and ensure the board-check routines match your target board's FDT / memory-map contract.

---

## Adapting for Another MT6789 Board

Before deploying these tables on a non-reference MT6789 phone or tablet:

1. **Verify FDT & Memory Map:** Check `BoardContract.c` and `*BoardCheck.c` guards to make sure they accept your device's FDT compatible string and physical RAM layout.
2. **Audit Disjoint MMIO Ranges:** Ensure no board-specific SSDTs (such as PMIC/battery/charger or touchscreen I2C/SPI controllers) overlap with MMIO ranges declared in these SoC tables.
3. **Check Optional Subsystems:** Only enable SSDTs for subsystems that exist and are powered on your board (for example, omit `MT6789_Gen97_Modem` on Wi-Fi-only tablets, or adjust `MT6789_DISP_PWM_Buttons` GPIO/PWM indices for your panel).
4. **Match Your OS Drivers:** ACPI declares hardware resources and `_HID`s; you still need matching ARM64 OS drivers (Windows KMDF/WDM or Linux kernel drivers) for each declared device.

---

## Documentation & Related Links

- **SAN UEFI Utility (Porting & Install Guide):** [https://ahsanihlwn.github.io/SAN_UEFI_Utility/](https://ahsanihlwn.github.io/SAN_UEFI_Utility/)
- **Officially Supported SoCs — MediaTek MT6789:** [https://ahsanihlwn.github.io/SAN_UEFI_Utility/08-supported-socs/mt6789.html](https://ahsanihlwn.github.io/SAN_UEFI_Utility/08-supported-socs/mt6789.html)

---

## License & Credits

Licensed under the **BSD-2-Clause-Patent** license (matching TianoCore EDK II). See [LICENSE](LICENSE) for details.

- **Upstream Foundation:** Built for **SAN UEFI I**, whose MediaTek ARM64 EDK II silicon foundation originated from **[linux-mediatek/edk2-mtk](https://github.com/linux-mediatek/edk2-mtk)** and **[TianoCore EDK II](https://github.com/tianocore/edk2)**.
