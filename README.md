# ios-pine — Native iOS 16 Port for Xiaomi Redmi 7A (`pine`, SDM439)

Native Apple XNU (4 KiB page, ARMv8.0 Cortex-A53) port booting **iOS 16.7.16** (`iPhone10,3` userland) on the **Xiaomi Redmi 7A** (`pine`, Qualcomm Snapdragon 439 / SDM439).

Based on [hackiosx.dev](https://hackiosx.dev/), [dipa-studio/ios-sweet](https://github.com/dipa-studio/ios-sweet), `ios-a5xelte` (4 KiB Cortex-A53 / GICv2 base), and `ios-sailfish` (Qualcomm QUP v2 I2C / SPMI v2 reference).

> **Note:** This public repository contains **only open-source kernel patches, the bare-metal boot shim, and tooling**. No Apple IPSWs, root filesystem images, or proprietary device trees (`d22ap.adt`) are included.

---

## Current Status

- **Boots natively to the iOS 16.7.16 Lock Screen** (`launchd` → `dyld_shared_cache` on 4 KiB pages → `SpringBoard` → Apple logo → Lock Screen).
- **Hardware & Kernel Support (`xnu/patches/0001..0123`):**
  - **CPU:** ARMv8.0 Cortex-A53 (4 KiB pages, zero ARMv8.1 LSE atomics, `ID_AA64MMFR0_EL1=0x1122`), 4-core Cluster 1 SMP (`MPIDR 0x100..0x103`, `cpus=4`) via PSCI v1.0 + GICv2 (`0122`).
  - **Interrupts & Timer:** Qualcomm QGIC2 (`GICD=0x0b000000`, `GICC=0x0b002000`), 19.2 MHz ARM Generic Timer virtual PPI **INTID 20**.
  - **Storage:** Qualcomm MSM SDHCI eMMC (`0x07824900` / `0x07824000`, GCC `0x01842000`) mounting GPT `userdata` (`/dev/emmcroot0`, HFSX `IOSROOT`).
  - **Display:** `AppleCLCD` over LK continuous splash framebuffer at `0x90000000` (`720×1440` RGB888, stride `2160`), with iPhone X `1125×2436` → `720×1440` scaling, 10-bit `w30r` / 8-bit `BGRA` unpack, and `pinefb_rgb=0..5` channel-order boot-arg (`0121`).
  - **Input:** FocalTech (`0x38`) multitouch on BLSP1 QUP3 (`0x078b7000`, GPIO 10/11 SDA/SCL, GPIO 64 reset, GPIO 65 IRQ) + PM8953 PON Power/VolDown (SPMI Arbiter v2) & TLMM GPIO 91 VolUp routed into `SweetHID` (`0123`).
  - **Security / Identity:** Built-in `SWEET AMFI` (XML entitlements, `0118`), `SWEET Sandbox`, `AppleKeyStore`, `iPhone10,3` identity (`0119`), and 4 KiB unsigned `dyld_shared_cache` support (`0120`).
  - **Diagnostics:** Live 24bpp framebuffer console + Linux `ramoops` (`0x9ff00000`) serial mirroring readable from Android `/sys/fs/pstore/console-ramoops-0`.

See [docs/PORT_LOG.md](docs/PORT_LOG.md) for the complete bring-up log and silicon notes.

---

## Hardware Summary (`pine`)

| Component | Specification |
| --- | --- |
| SoC | Qualcomm Snapdragon 439 (`SDM439` / `MSM8937`) |
| CPU | 8× Cortex-A53 r0p4 (ARMv8.0+crypto, 4K/64K granules only, boot `MPIDR=0x100`) |
| RAM | 2 GiB (`0x80000000..0x100000000`); XNU uses `0xc0000000..0xfe000000` (992 MiB) |
| GIC / Timer | GICv2 (`0x0b000000` / `0x0b002000`), 19.2 MHz timer, virtual PPI = INTID 20 |
| Display | `720×1440` DSI (`ili9881c_hdplus_video_c3e`), RGB888 framebuffer at `0x90000000` |
| Storage | eMMC via Qualcomm MSM SDHCI (`0x07824900`); `userdata` (~9.36 GiB) |
| Touch | FocalTech (`0x38`) on BLSP1 QUP3 (`0x078b7000`) |
| Buttons | Power & VolDown: PM8953 PON (`0x0810` via SPMI v2); VolUp: TLMM GPIO 91 |

---

## How to Build & Flash

### 1. Build XNU (`kernel.development.a5xelte`)
Trigger the GitHub Actions workflow `.github/workflows/xnu.yml` (defaults to `macos-15`, ~10–19 min):

```bash
gh workflow run xnu.yml -f machine_config=A5XELTE -f runner=macos-15
```

Download the `xnu-kernel-macos-15` artifact to obtain `kernel.development.a5xelte`.

### 2. Build the iOS 16.7.16 HFSX Root Volume
Use the private companion repository (`ios-pine-root`) to build the 9400 MiB partition-less HFSX root image from the `iPhone10,3` `16.7.16` IPSW and extract `d22ap.adt` (place `d22ap.adt` at `research/ipsw-x/d22ap.adt`, which is gitignored).

Convert the raw HFSX image to an Android sparse image and flash it to `userdata`:

```bash
python3 pine-shim/raw2simg.py ios-root.hfs root.simg
fastboot flash userdata root.simg
```

### 3. Pack & Flash `pine-xnu-recovery.img`
Requirements on macOS: Homebrew `llvm` (`clang`, `ld.lld`, `llvm-objcopy`), `python3`, `lz4`, and stock Redmi 7A appended DTBs (`appended0.dtb`, `appended1.dtb` extracted from stock `boot.img`).

```bash
./pine-shim/build_xnu.sh /path/to/kernel.development.a5xelte \
  "debug=0xc serial=3 cpus=4 keepsyms=1 -enable_kprintf_spam -noprogress rd=emmcroot0 emmcroot=userdata emmcwrite=1 rootrw=1 unentitled_ios_sim_launch=1 ignition_level=1 wdt_test=no_user_checkin launchd_unsecure_cache=1 wdt=-1 a5fb_noconsole=1 cs_enforcement_disable=1 pinefb_rgb=0"
```

Because Xiaomi Redmi 7A's LK rejects `fastboot boot`, flash `boot` and `recovery` directly:

```bash
fastboot flash boot pine-shim/out/pine-xnu-recovery.img
fastboot flash recovery pine-shim/out/pine-xnu-recovery.img
fastboot reboot
```

### Useful Boot-Args
- `cpus=4` / `cpus=1` — switch between 4-core Cluster 1 SMP and single-core boot without rebuilding.
- `pinefb_rgb=0..5` — select RGB byte permutation (`0=BGR`, `1=RGB`, `2=GRB`, `3=GBR`, `4=RBG`, `5=BRG`) without rebuilding.
- `sweettouch=0` / `sweetkeys=0` — disable touch or hardware button polling if needed.
- `a5fb_noconsole=1` — mute kernel framebuffer console once `AppleCLCD` takes over.
