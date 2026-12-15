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

### 2026-12-14 — Stage 1: Live Memory Map & Qualcomm MSM SDHCI eMMC Bring-Up (Verified on Device)
- Parsed LK's live FDT at `0x83400000` (`linux,initrd-start=0x83600000`, `/memory` = `0x80000000..0x100000000` = 2 GiB).
- Confirmed **`0xa0000000..0x100000000` (1.5 GiB)** is completely clean, contiguous, unreserved DRAM above all firmware/modem/splash/ramoops reservations.
- Diagnosed Qualcomm MSM SDHCI (`0x07824900` HC / `0x07824000` MCI core / `0x01842000` GCC SDCC1): LK leaves `CORE_HC_MODE=0` and `CORE_PWRCTL_STATUS=0x2` pending, stalling commands until `CORE_SW_RST` + `HC_MODE_EN|FF_CLK_SW_RST_DIS` + `PWRCTL` ack (`CORE_PWRCTL_CLEAR`/`CORE_PWRCTL_CTL`) is performed.
- Implemented full cold-init SDHCI PIO sequence (`XO 400 kHz -> CMD0 -> CMD1 -> CMD2 -> CMD3 -> CMD7 -> 19.2 MHz`), read LBA 1 (`EFI PART`), and verified GPT partition table including `userdata` (`first=0xaa0000`, `secs=0x12b9fdf`, 9.36 GiB).

### 2026-12-14 — Stage 2 & 3: XNU Kernel Port & iOS 16.7.16 Root Build (In Progress on CI)
- Created `teemofoxters/ios-pine` based on `ios-a5xelte` (`0001..0117`) with `pine` SDM439 adaptations:
  - Virtual timer PPI fixed to **INTID 20** (PPI 4, per `stock0.dts`, instead of Exynos INTID 27).
  - `pexpert/arm/pe_serial.c`: added 24bpp RGB888 framebuffer console + live `ramoops` (`0x9ff00000`) serial mirroring.
  - `bsd/dev/a5xelte_emmc.c`: replaced Exynos DW-MMC with verified Qualcomm MSM SDHCI read/write eMMC driver (8-bit 19.2 MHz, GPT `userdata` → `/dev/emmcroot0`) + `ramoops` logger.
  - `iokit/Kernel/arm/SweetFramebuffer.cpp`: `720×1440` RGB888 at `0x90000000` with 32bpp BGRA → 24bpp BGR888 blit.
- Built `pine-shim` XNU loader (`xnu_shim.c` + `pack_lz4.py` raw LZ4 decompressor to fit ~20 MiB XNU inside LK's 20 MiB initrd window) and `mkadt_pine.py`.
- Triggered parallel `macos-15-intel` CI builds for `kernel.development.a5xelte` (`teemofoxters/ios-pine`) and private 8 GiB HFSX iOS 16.7.16 root volume (`teemofoxters/ios-pine-root`).

### 2026-12-14 — Stage 4: XNU Boots to `IOFindBSDRoot` on Redmi 7A (Verified on Device)
- Fixed 4 KiB bootstrap L2 1 GiB alignment (`DRAM_BASE=0xc0000000`, `DRAM_SIZE=0x3e000000` = 992 MiB) and non-zero `arm-io` `ranges` base (`0x01000000`, GIC offset `0x0a000000` → `0x0b000000`).
- Verified live XNU console output on Redmi 7A screen: MMU, `libpthread`, `SWEET PRNG`, `vnguard`, `SweetPlatformExpert`, `SweetCPU` (`MPIDR=0x100`), GICv2, 19.2 MHz timer INTID 20, Skywalk, `ifnet_attach` kernel thread scheduling, and `bsd_autoconf` all succeeded and reached `IOFindBSDRoot`.
- Diagnosed `EIO (5)` in `a5xelte_emmc.c` as the untested `CMD6` 8-bit bus-width switch; reverted to our Stage-1c-verified 1-bit 19.2 MHz SDHCI mode and pushed the complete kernel (`MPIDR 0x100` + `720×1440` RGB888 `AppleCLCD` + 24bpp/`ramoops` `pe_serial` + 1-bit SDHCI eMMC) to CI (`4932409...`).
- Built and SHA-256-verified 9400 MiB HFSX iOS 16.7.16 root sparse image (`iosroot/root.simg`, 8.5 GiB).

### 2026-12-14 — Stage 5: `AppleCLCD` Registered, SDHCI eMMC Mounts iOS 16.7.16 HFSX Root & Reads `/sbin/launchd`!
- Flashed 9.4 GiB `iosroot/root.simg` to `userdata` (18/18 sparse chunks OK).
- Verified `AppleCLCD 720×1440 stride 2160 at 0x90000000`, `IOCoreSurfaceRoot`, `AppleKeyStore`, `IOWatchdog`, and `SweetCPU` (`1/1 CPUs initialized, SGI1 verified`, `MPIDR 0x100`).
- Fixed `CMD7` R1b timeout (`0x71b` → `0x71a`): XNU cleanly mounted `/dev/emmcroot0` (`userdata`, HFSX `IOSROOT`) and began executing `/sbin/launchd`!
- Symbolicated null-pointer abort in `_accelerate_entitlement_queries` (`pc=0xfffffff0077f91e0`, `far=0x1a0`, null `amfi` pointer without AMFI kext); patched `_accelerate_entitlement_queries` to return `0` and rebuilt `pine-xnu-recovery.img`.
- Next boot passed `_accelerate_entitlement_queries` and hit `_IOTaskHasEntitlement` (`pc=0xfffffff007a0f1a8`, `far=0x1b0`, also null `amfi` pointer). Root cause: `bsd/kern/sweet_amfi.c` and `sweet_amfi_policy_register()` in `bsd_init.c` were guarded by `ARM64_BOARD_CONFIG_SWEET` only (missing `|| ARM64_BOARD_CONFIG_A5XELTE`), and `bsd/kern/kern_mib.c:521` returned hardcoded `iPad8,6` instead of `iPhone10,3`.
- Added `0118-pine-amfi-bridge.patch` (from `ios-a5xelte`'s `0201-herolte-amfi-bridge.patch`), `0119-pine-iphone-identity.patch`, and the `CMD7` R1 (`0x1a`) source fix; building on CI (`4935333...`).

### 2026-12-14 — Stage 6: First Real iOS 16.7.16 Userspace Execution (`/usr/lib/dyld` + `/sbin/launchd`, PID 1)!
- Verified `SWEET AMFI: built-in interface registered (XML entitlements)` and full HFSX root mount on `userdata` (`/dev/emmcroot0`).
- Apple's `/usr/lib/dyld` executed in ARM64 userspace for PID 1 (`/sbin/launchd`) and printed `Library not loaded: /usr/lib/libSystem.B.dylib (no such file, no dyld cache)` because the 4 KiB kernel rejected the 16 KiB (`pageSize == 14`) CodeDirectory of `dyld_shared_cache_arm64`.
- Added `0120-pine-4k-unsigned-dyld-cache.patch` (from `ios-a5xelte`'s `0202-herolte-4k-unsigned-dyld-cache.patch`) to accept `pageSize == 14` on 4 KiB pages; building on fast `macos-15` runner (`49366606976`, ~19 min).

### 2026-12-14 — Stage 7: iOS 16.7.16 Boots Through `launchd` → `Early boot complete` → `exec SpringBoard`! (Verified on Device)
- Built `kernel.development.a5xelte` on `macos-15` (`49366696783`, 19m55s, zero LSE atomics) and flashed to `boot` & `recovery`.
- Verified live on Xiaomi Redmi 7A (`pine`, SDM439):
  - `libignition` opened `/System/Library/Caches/com.apple.dyld` and mapped `dyld_shared_cache_arm64` on 4 KiB pages.
  - `com.apple.xpc.launchd` (`Darwin Bootstrapper Version 7.0.0`) completed `fsck`, `mount`, `tzinit`, `finish-restore`, `prng_seedctl`, `launchd_cache_loader`, and printed `Early boot complete. Continuing system boot.`
  - `exec SpringBoard` launched on the Redmi 7A!
  - **Apple logo rendered on screen** via `AppleCLCD` (`720×1440` RGB888, 32bpp BGRA → 24bpp BGR888 blit) with `SpringBoard`, `lsd`, `iconservicesagent`, `fseventsd`, and `watchdogd` actively running and communicating with `AppleKeyStore`.
  - **iOS 16.7.16 Lock Screen reached and rendered natively on the Xiaomi Redmi 7A!** (Clock `4:47`, `Wednesday, December 31`, home indicator bar, and status bar visible on screen; noted RGB channel order swap and `rdar:45025538` non-iPhone resolution bar for next polish pass.)

### 2026-12-15 — Stage 8: Display Scaling & Color Fix, 4-Core SMP, FocalTech Touch & Hardware Buttons
- Added three new kernel patches to `teemofoxters/ios-pine` (commit `001729e`, built cleanly on `macos-15` in ~10 min, run `49482758028`):
  - **`0121-pine-display-colors-and-scaling.patch`:** Presents iPhone X `1125×2436` virtual display scaled to `720×1440` RGB888 panel (eliminating the `rdar:45025538` non-iPhone-resolution bar), supports both 10-bit `w30r` and 8-bit `BGRA` surfaces, and adds `pinefb_rgb=0..5` boot-arg for live channel-order tuning.
  - **`0122-pine-4core-smp.patch`:** Enables 4-core Cluster 1 SMP (`MPIDR 0x100..0x103`, `cpus=4`) via PSCI `CPU_ON` + GICv2 per-CPU banked SGI unmasking and `ITARGETSR0` IPI targeting.
  - **`0123-pine-touch-and-keys.patch`:** Adds FocalTech (`0x38`) multitouch driver over Qualcomm BLSP1 QUP3 I2C (`0x078b7000`, QUP v2 2-byte FIFO packing, GPIO 10/11 SDA/SCL, GPIO 64 reset, GPIO 65 IRQ) and hardware button polling (PM8953 PON `0x0810` Power/VolDown via SPMI Arbiter v2 + TLMM GPIO 91 VolUp), routed into `SweetHID`.
- Switched default CI runner in `.github/workflows/xnu.yml` from `macos-15-intel` to `macos-15`.
- Flashed `pine-xnu-recovery.img` with `cpus=4 pinefb_rgb=0` and verified 4-core SMP + new drivers boot cleanly past kernel init (`bsd_autoconf`).
