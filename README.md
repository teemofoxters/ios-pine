# iOS 16 Port Log — Xiaomi Redmi 7A (`pine`, SDM439)

## Device & Hardware Summary

- **Device:** Xiaomi Redmi 7A (`pine`, `PINE QRD`)
- **SoC:** Qualcomm Snapdragon 439 (`SDM439` / `MSM8937` interposer)
- **CPU:** 8× ARM Cortex-A53 r0p4 (`MIDR_EL1=0x410fd034`), ARMv8.0-A + AES/SHA1/SHA2/CRC32 (`ID_AA64ISAR0_EL1=0x11120`)
  - Boot CPU MPIDR: `0x100` (Cluster 1: `0x100..0x103`, Cluster 0: `0x000..0x003`)
  - Page granules (`ID_AA64MMFR0_EL1=0x1122`): **4 KiB and 64 KiB only** (no 16 KiB granule → requires 4 KiB XNU kernel)
  - Architecture: ARMv8.0 (no LSE, no PAN; Cortex-A53 erratum 858921 requires trapping `CNTVCT`)
- **RAM:** 2 GiB (`0x80000000..0x100000000`, ~1.86 GiB usable)
- **Interrupt Controller:** Qualcomm QGIC2 (GICv2) at `GICD=0x0b000000`, `GICC=0x0b002000` (`GICD_TYPER=0x4ea`: 8 CPUs, 352 IRQs)
- **Timer:** ARMv8 Generic Timer at `19.2 MHz` (`0x124f800`)
- **Firmware / PSCI:** PSCI v1.0 (`0x10000`), SMC conduit, enters kernel at **EL1** (`CurrentEL=0x4`)
- **Storage:** eMMC via Qualcomm MSM SDHCI (`7824900.sdhci`, HC regs `0x07824900`, core regs `0x07824000`, SDHCI v3.0, clock left active by LK)
- **Display:** `720×1440` video-mode DSI panel (`ili9881c_hdplus_video_c3e`), LK continuous splash framebuffer at `0x90000000` (RGB888, 3 bytes/pixel)
- **Touchscreen:** FocalTech (`focaltech@38`) on `i2c-msm-v2` (`0x078b7000`)
- **Persistent Log:** Linux `ramoops` console buffer at `0x9ff00000` (512 KiB, no ECC, `sig=0x43474244`), readable from unprivileged Android `adb shell cat /sys/fs/pstore/console-ramoops-0`
- **Bootloader:** Xiaomi LK (`aboot`), unlocked (`Device unlocked: true`, `Device critical unlocked: true`), Android boot image v1 (`page=2048`, `base=0x80000000`, `Image.gz` + appended DTBs). `fastboot boot` returns `remote: 'unknown reason'`; flashing `recovery` + `adb reboot recovery` boots custom images cleanly while keeping Android on `boot` untouched.

## Base Selection

Evaluated `ios-sweet` (Snapdragon 732G, 16K, GICv3, UFS), `ios-topaz` (Snapdragon 685, 4K, GICv3, UFS), `ios-sailfish` (Snapdragon 821, 16K, 2 GB RAM), and `ios-a5xelte` (Exynos 7580: **8× Cortex-A53, 4K pages, ARMv8.0, GICv2, eMMC**).

Selected **`ios-a5xelte`** (`herolte` branch, patches `0001..0118` targeting `MACHINE_CONFIG=A5XELTE`) as our primary base because it already solves every ARMv8.0 / Cortex-A53 / 4K-page / GICv2 / HFS-root problem on identical `ID_AA64MMFR0_EL1=0x1122` silicon.

## Milestones

### 2026-12-14 — Stage 0: Bare-Metal Execution, Framebuffer & Persistent Logging (Verified on Device)
- Extracted stock `/e/OS` (`e-4.5.1-a16-20261118715836-community-Mi439`) `boot.img`, `dtbo.img`, `vbmeta.img`, `recovery.img` via HTTP range requests.
- Built `pine-shim` (`clang --target=aarch64-none-elf` + `ld.lld`, zero `ABS64` relocations), packed as Android boot image v1 (`Image.gz` + stock appended DTBs).
- Flashed to `recovery` and booted via `adb reboot recovery`.
- Verified bare-metal execution at `0x80080000` (EL1), live writes to `0x90000000` framebuffer (`0x3013bfdb` → `0xff0000ff`), and full register dump recovered via `/sys/fs/pstore/console-ramoops-0` after PSCI warm reset back into Android.
