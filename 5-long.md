# Lenovo TB-X505X Home Server — Project Status

**Last updated:** 2026-12-31 (IST)  
**Repository:** [Shritiz/tab-project-](https://github.com/Shritiz/tab-project-)  
**Current phase:** Stock firmware acquisition, verification and recovery preparation  
**Next phase:** Back up device-specific partitions and establish a tested recovery path.

This document consolidates the project decisions, recorded device diagnostics, firmware research and work completed so far. It is a cumulative record; keep the original command logs (`1.md`, `2.md`, `3.md`, `4.md` and `info.md`) as supporting evidence.

> Status convention: **Confirmed** means an output or file was supplied; **Reported** means the operator confirmed completion but the complete output was not supplied for this report; **Pending** means further evidence or testing is needed. This document contains no device serial number, IMEI, credentials or private partition dumps.

## 1. Project objective

Repurpose an old Lenovo educational tablet as an inexpensive, low-resource, always-on home server while retaining the option to use its integrated screen as a dashboard or terminal.

### Required services

| Service | Purpose |
|---|---|
| Pi-hole | Network-wide DNS ad and tracker blocking |
| Syncthing | Automatic synchronization of important files, including the encrypted KeePassXC KDBX database |
| ntfy | Personal notification server for applications and scripts |
| Lightweight dashboard | Service status, system metrics and local controls |
| SSH / terminal | Remote administration and local maintenance |

The server is intended for a home LAN, not direct public Internet exposure. Store sensitive files encrypted, keep independent backups and avoid relying on a single experimental DNS server for the whole household until uptime and recovery have been verified.

Security cameras, a private Git server and heavy network-wide security monitoring are outside the current scope.

## 2. Hardware and software baseline

### Device identification

| Property | Value | Evidence |
|---|---|---|
| Manufacturer | Lenovo | Device properties |
| Model | Lenovo TB-X505X | ADB |
| Device codename | TB-X505X | ADB |
| SoC | Qualcomm Snapdragon 429 (SDM429) | /proc/cpuinfo |
| Android board platform | msm8937 | getprop |
| CPU | 4 Cortex-A53 cores (AArch64) | CPU part 0xd03, four processors |
| Supported ABIs | arm64-v8a, armeabi-v7a, armeabi | getprop |
| RAM | 2 GB nominal | Device specification |
| Linux-reported MemTotal | 1,908,760 kB (~1.82 GiB) | /proc/meminfo |
| MemAvailable at measurement | 890,268 kB (~869 MiB) | /proc/meminfo |
| Internal storage | 16 GB (operator-reported; exact sector count pending) | Device information |
| Expansion | microSD; 100+ GB planned | Hardware plan |
| Display | 1280 × 800 | Device specification |
| Cameras | Front 2 MP, rear 5 MP | Device specification |
| USB | Micro-USB | Hardware identification |
| Dock | Two external charging contacts | Physical observation |
| Battery | Poor health / unreliable runtime reported | Operator report |
| Host system | Dell Latitude 5300, Linux Mint | Operator environment |

A microSD card increases storage capacity, not physical RAM. Swap or zram may help with memory pressure if appropriately configured, but neither makes the tablet equivalent to a higher-RAM device. Avoid sustained microSD swap writes on a low-end card.

### Installed Android firmware

| Field | Recorded value |
|---|---|
| Android release | 10 |
| Build display ID | TB-X505X_S001149_221018_ROW |
| Incremental build | X505X_S001149_221018_ROW |
| Build fingerprint | Lenovo/TB-X505X/TB-X505X:10/QKQ1.191224.003/X505X_S001149_221018_ROW:user/release-keys |
| Kernel | 4.9.205-perf+ |
| Kernel build | #1 SMP PREEMPT Tue Oct 18 17:52:58 CST 2022 |
| Kernel architecture | aarch64 |
| VNDK | 29 |
| Project Treble | Enabled (recorded property output: true) |
| A/B slot layout | Appears to be non-A/B; individual boot, recovery, system and vendor partitions; confirm slot properties explicitly |

The ARM64 userspace and kernel are confirmed. The old Android kernel remains an important consideration if the tablet is used as a long-running server.

## 3. Research and operating system strategy

The preferred result is a minimal native Linux system. The practical fallback is Android/LineageOS with a lightweight Linux userspace.

| Option | Advantages | Risks / limitations | Status |
|---|---|---|---|
| Native Debian minimal | Familiar Debian ecosystem, server packages, low overhead | Requires device-specific boot integration, kernel, device tree and hardware support; not established on this tablet | Research only |
| Native Alpine-based Linux | Lightweight userspace, modern Linux potential, existing community device port | Testing-stage support, particularly battery/charging, display and USB OTG limitations | Preferred native Linux investigation |
| LineageOS + Debian/Alpine chroot | Retains Android hardware integration and permits Linux services with root | Shares Android kernel, background process and SELinux constraints; model-specific ROM compatibility | Fallback |
| Existing stock Android + lean Linux userspace | Least OS replacement work; retains known Android drivers | Old kernel, need background-service management and likely root for full chroot/DNS server functionality | Conservative fallback |

LineageOS is itself an Android-based operating system, not a separate layer requiring stock Android to run. A Linux chroot uses the host kernel rather than booting a second kernel. A PRoot environment has additional limitations compared with a real rooted chroot.

### Alpine / postmarketOS (Nura) findings

An existing community port was researched for the exact model: **Lenovo Tab M10 HD (lenovo-tbx505x / TB-X505X)**, based on the shared Qualcomm MSM89x7 mainline port.

The device wiki was inspected in an earlier research session. At that time it reported mainline kernel 7.1.3-1, testing category, no prebuilt device images, and the following hardware status:

- Working: flashing support, USB networking (gadget), internal storage, SD card, Wi-Fi, Bluetooth, touchscreen, accelerometer, Hall-effect sensor and haptics.
- Partial: display (simple framebuffer; brightness control not functional).
- Broken: battery (the exact implications for charging versus reporting are not established), USB OTG, 3D acceleration, audio, cameras, GPS, voice calls, SMS and mobile data.
- Untested: full-disk encryption.

These are community-reported results, not tests on this physical tablet. Generic MSM89x7 support does not override the exact model's known limitations. In particular, do not assume that USB networking is the same as USB host/OTG and do not assume that the reported battery issue is merely cosmetic.

The native boot path involves the existing MSM89x7 port, lk2nd and a model-appropriate DTBO shim. Exact boot/install steps, compatible image versions and the recovery method must be selected and reviewed before any flashing. No native Linux image has been installed.

Relevant sources:

- [Exact TB-X505X device wiki](https://wiki.nura.eco/wiki/Lenovo_Tab_M10_HD_(lenovo-tbx505x))
- [Qualcomm MSM89x7 shared port](https://wiki.nura.eco/wiki/Qualcomm_MSM89x7_(qcom-msm89x7))
- [Device package](https://gitlab.nura.eco/nura/pmaports/-/tree/main/device/testing/device-qcom-msm89x7)
- [Shared MSM89x7 kernel package](https://gitlab.nura.eco/nura/pmaports/-/tree/main/device/testing/linux-postmarketos-qcom-msm89x7)
- [lk2nd initial support pull request](https://github.com/msm8916-mainline/lk2nd/pull/541)
- [DTBO shim releases](https://github.com/barni2000/dtbo-lk2nd/releases/)
- [Nura project](https://nura.eco/) and [rebrand announcement](https://nura.eco/blog/2026/09/27/nura-rename/)
- [Alpine Linux](https://alpinelinux.org/about/)
- [Pi-hole requirements](https://docs.pi-hole.net/main/prerequisites/)
- [Alpine package search](https://pkgs.alpinelinux.org/packages) (ntfy and Syncthing availability was found during research; verify the target release and architecture before installation)

### Android fallback research

- [TrebleDroid community device reports](https://github-wiki-see.page/m/TrebleDroid/treble_experimentations/wiki/Lenovo-Tab-M10-HD) — reports of LineageOS GSIs, not a guarantee that every ROM is suitable.
- [Trixie.apk](https://github.com/DesktopECHO/trixie.apk) — candidate Debian server environment for rooted Android.
- [TWRP for Lenovo Tab M10 HD TB-X505X](https://twrp.me/lenovo/lenovo_X505X.html) — device-specific recovery candidate; not installed or tested in this project.

The choice between native Linux and Android is still conditional on reliable charging, networking, recovery and hardware support. No final production OS has been selected or installed.

## 4. Docking and hardware concept

The tablet has two external metal contacts previously identified as a charging connector for a Lenovo dock. The working concept is to 3D-print a stand with spring-loaded contacts, rear-routed charging cable, ventilation and access to the Micro-USB port.

- Treat these as power contacts, not configurable GPIO. Their exact pin polarity and electrical characteristics have not been measured.
- A related HA-200 dock label was found specifying 12 V input to the dock and 5 V / 1.5 A output to the tablet. This is not proof of the exact tablet's pinout; never apply the dock's 12 V supply directly to the contacts.
- Determine whether the tablet distinguishes dock charging from USB charging using Android battery/charger properties or kernel power-supply interfaces. This is unverified.
- Hall-effect dock detection or a separate Wi-Fi/Bluetooth controller are alternatives if charging-source detection is unavailable.
- Plan a docked dashboard and undocked terminal without stopping the background server services.
- Concurrent charging and USB host/OTG operation remains unverified, especially on the native Linux port.

References: [Lenovo Tab M10 PSREF](https://psref.lenovo.com/syspool/Sys/PDF/Lenovo_Tablets/Tab_M10/Tab_M10_Spec.html), [HA-200 regulatory label](https://fccid.io/m/7875e4123063436eba3f7a8c95d7f8b302b192f22f9f3d83916ed09c4616eb34.pdf).

The tablet previously had a broken charging port and power buttons and poor battery health. The latest repair/condition report is not recorded here. Confirm safe charging, battery condition and reliable power before prolonged operation or flashing. Do not use an unreliable battery as a UPS.

## 5. Work completed — bootloader and diagnostic collection

### Step 1 — Install ADB and Fastboot

Commands used on the Linux Mint host:

```bash
sudo apt update
sudo apt install adb fastboot
adb version
fastboot --version
adb devices
```

USB debugging was enabled and the tablet was detected. An initial unauthorized ADB state was observed and resolved during setup.

### Step 2 — Unlock the bootloader

Recorded procedure (historical, do not repeat on an already unlocked device):

```bash
adb reboot bootloader
fastboot devices
fastboot oem unlock-go
```

The unlock command initiated a factory reset; the tablet returned to the Android setup screen. USB debugging needed to be enabled again. The operator subsequently confirmed that the bootloader was unlocked.

Verification command, for use only when already in Fastboot mode:

```bash
fastboot getvar unlocked
```

**Status:** Unlocked by operator confirmation; exact final Fastboot verification output was not included in the supplied logs. Bootloader unlock does not itself provide Android root access.

### Step 3 — Collect baseline diagnostics

The following read-only ADB commands were used to collect device properties and inspect the partition layout:

```bash
adb shell getprop ro.product.model
adb shell getprop ro.product.device
adb shell getprop ro.board.platform
adb shell getprop ro.product.cpu.abilist
adb shell cat /proc/cpuinfo
adb shell uname -a
adb shell cat /proc/meminfo | head -n 5
adb shell getprop ro.build.fingerprint
adb shell getprop ro.build.display.id
adb shell getprop ro.build.version.incremental
adb shell getprop ro.build.version.release
adb shell ls -l /dev/block/bootdevice/by-name
adb shell getprop ro.build.ab_update
adb shell getprop ro.treble.enabled
adb shell getprop ro.boot.slot_suffix
adb shell getprop ro.vndk.version
```

The recorded outputs are in `info.md` and `3.md`. This confirmed the model, ARM64 architecture, stock build and 58-partition eMMC layout.

### Partition map

All partition device names below refer to the recorded stock eMMC device, `/dev/block/mmcblk0`. The index is the suffix after `p` (e.g. partition 28 is `/dev/block/mmcblk0p28`). This is a map of names, **not** a validated set of image sizes, sector offsets or instructions to flash.

| Index | Name | Index | Name |
|---:|---|---:|---|
| 1 | modem | 30 | devinfo |
| 2 | fsc | 31 | system |
| 3 | ssd | 32 | vendor |
| 4 | sbl1 | 33 | cache |
| 5 | sbl1bak | 34 | persist |
| 6 | rpm | 35 | misc |
| 7 | rpmbak | 36 | keystore |
| 8 | tz | 37 | config |
| 9 | tzbak | 38 | oem |
| 10 | devcfg | 39 | limits |
| 11 | devcfgbak | 40 | mota |
| 12 | dsp | 41 | dip |
| 13 | dspbak | 42 | mdtp |
| 14 | modemst1 | 43 | mdtpbak |
| 15 | modemst2 | 44 | syscfg |
| 16 | mlsp | 45 | mcfg |
| 17 | DDR | 46 | cmnlib |
| 18 | fsg | 47 | cmnlibbak |
| 19 | oemowninfo | 48 | cmnlib64 |
| 20 | sec | 49 | cmnlib64bak |
| 21 | splash | 50 | keymaster |
| 22 | aboot | 51 | keymasterbak |
| 23 | abootbak | 52 | apdp |
| 24 | dtbo | 53 | msadp |
| 25 | dtbobak | 54 | dpo |
| 26 | vbmeta | 55 | logdump |
| 27 | vbmetabak | 56 | lenovocust |
| 28 | boot | 57 | lenovoraw |
| 29 | recovery | 58 | userdata |

Original modem, calibration, persist and other device-specific data must be preserved separately. Never publish them; do not blindly restore any partition from a third-party dump or another physical unit.

## 6. Work completed — obtaining stock firmware

### Step 4 — Prepare directory structure

The project folder is on the Linux Mint host, in `~/Desktop/technologya/tab server`.

Local layout (the raw ZIP and extracted archive are deliberately kept outside Git tracking):

```text
tab server/
├── .gitignore
├── 1.md
├── 2.md
├── 3.md
├── 4.md
├── info.md
├── PROJECT_STATUS.md
├── backups/
│   └── partitions/
├── firmware/
│   ├── custom/
│   └── stock/
│       ├── SHA256SUMS.txt
│       └── RomFiles/
│           ├── [up_addROM.com]_TB-X505X_USR_S001149_2210181725_Q00015_ROW.zip
│           └── TB-X505X_USR_S001149_2210181725_Q00015_ROW/
│               ├── image/
│               ├── MD5.txt
│               ├── QFIL.exe
│               ├── Rescue.cmd
│               └── other bundled utilities
└── tools/
```

The ZIP and extracted folder were successfully moved into `firmware/stock/RomFiles/`. The following ignore rules are recommended/expected (the current .gitignore contents and tracked status should be checked locally):

```gitignore
/firmware/stock/RomFiles/
/firmware/custom/
/backups/partitions/
```

Keep `firmware/stock/SHA256SUMS.txt`, source links and documentation tracked. Large archives and private backups are not backed up by GitHub; keep a second secure copy elsewhere.

Check ignore and tracking status:

```bash
git status --ignored
git ls-files firmware/stock/RomFiles backups/partitions
```

The second command should return nothing for those directories if no firmware or dump is already tracked. If previously committed, ignoring the folders alone will not remove them from Git history.

### Official firmware source attempt

Lenovo distributes its recovery firmware through Software Fix (formerly Rescue and Smart Assistant). It officially runs on Windows 10/11 and has a separate firmware download and restoration stage. The tool/official system was reported to show a critical error, so the project used a third-party archive instead.

Official sources:

- [Lenovo Software Fix download](https://support.lenovo.com/in/en/downloads/ds101291/)
- [Lenovo Software Fix usage guide](https://support.lenovo.com/in/en/solutions/ht102605-how-to-use-rescue-and-smart-assistant-lenovo-moto-smart-assistant-smart-device-with-android-system)

If the official service becomes available, use its download-only stage to obtain a trusted package and compare the relevant stock image hashes. Typical Windows download location: `C:\ProgramData\RSA\Download\RomFiles` (confirm in the application).

### Actual downloaded archive

| Field | Value |
|---|---|
| Filename | [up_addROM.com]_TB-X505X_USR_S001149_2210181725_Q00015_ROW.zip |
| Intended model | TB-X505X |
| Build | S001149 |
| Build date indicated by name | 2022-10-18 |
| Region | ROW (Rest of World) |
| Listed download size | Approximately 2.25 GB |
| Source | Third-party Google Drive mirror linked from vnROM |
| Download/extraction | Completed |
| Authenticity | Not verified against a Lenovo-published checksum or official package |

Sources:

- [Actual Google Drive archive](https://drive.google.com/file/d/1-K2bc4T1uFBvmCVgivxEVk13HZad60TY/view)
- [vnROM firmware listing](https://vnrom.net/2024/01/firmware-rom-stock-cho-lenovo-tab-m10-tbx505x-tb505l/)
- [FirmwareFile listing](https://firmwarefile.com/lenovo-tab-m10-tb-x505x/)
- [HalabTech firmware listing](https://support.halabtech.com/index.php?a=downloads&b=folder&id=69461)

The package appears to be a full restoration bundle with stock Android images and Windows Qualcomm flashing tools, rather than an incremental OTA. No bundled executables or scripts were run.

## 7. Work completed — stock firmware validation

### Step 5 — Check metadata and image contents

The following command was run from the extracted `image/` directory:

```bash
grep -E 'ro.build.fingerprint|ro.build.display.id|ro.product.model|ro.product.device|ro.build.version.release|ro.build.version.incremental' build.prop
```

Actual output:

```text
ro.build.display.id=TB-X505X_S001149_221018_ROW
ro.build.version.incremental=X505X_S001149_221018_ROW
ro.build.version.release=10
ro.product.model=Lenovo TB-X505X
ro.product.device=TB-X505X
```

| Check | Result |
|---|---|
| Model and codename | Confirmed match |
| Android version | Confirmed match |
| Display build ID and incremental version | Confirmed match |
| Region suffix ROW | Confirmed match |
| Full firmware fingerprint | Not extracted from the downloaded package; property absent from the supplied output |
| Exact 16 GB GPT compatibility | Pending |
| Manufacturer authenticity | Pending |

The expected fingerprint is reference text, not a shell command. Running it as a command produced a harmless “No such file or directory” shell error.

### Key image files found

Sizes are as reported by `ls -lh` (rounded); Android sparse images may expand when flashed.

| File | Reported size | Role |
|---|---:|---|
| boot.img | 64M | Android boot image |
| recovery.img | 64M | Stock recovery |
| recovery-two-step.img | 64M | Alternate/staged recovery image |
| system.img | 3.9G | Android operating system |
| vendor.img | 479M | Vendor components, HALs and libraries |
| dtbo.img | 8.0M | Device tree overlays |
| vbmeta.img | 8.0K | Verified Boot metadata |
| persist.img | 32M | Persist template/image; not a substitute for original unit's data |
| lenovocust.img | 200M | Lenovo customization |
| lenovoraw.img | 16M | Lenovo-specific image |
| mdtp.img | 17M | Device protection-related image |
| misc.img | 1.0M | Misc partition |
| cache.img | 121K | Cache image |
| userdata.img | 565K | Userdata initialization image |
| oemowninfo.img | 1.0M | OEM information image |
| mlsp.img | 14 bytes | Very small file; format and intended usage need checking |
| fs_image.tar.gz.mbn.img | 17K | Firmware data image; exact purpose not assessed |
| splash.img | 191K | Splash image |
| splash_lgu.img | 330K | Alternate splash |
| splash_p407.img | 311K | Alternate splash |
| splash_ui2.img | 193K | Alternate splash |

Additional important files found:

- `gpt_main0.bin`, `gpt_backup0.bin` — partition table candidates; must compare against the device.
- `prog_emmc_firehose_8937_ddr.mbn` — apparent Qualcomm Firehose programmer; presence does not prove the device will accept it.
- `emmc_appsboot.mbn`, `sbl1.mbn`, `rpm.mbn`, `tz.mbn`, `devcfg.mbn`, `cmnlib_30.mbn`, `cmnlib64_30.mbn`, `km4.mbn` — low-level boot / platform firmware components.
- `NON-HLOS.bin`, `adspso.bin`, `cppf.mbn`, `dp_AP_signed.mbn`, `dp_MSA_signed.mbn` — additional platform firmware components.
- `contents.x`, `partition.x`, `rawprogram_upgrade.x`, `patch0.x` — possible proprietary package/flashing metadata.
- `MD5.txt` and `image/CheckSum.ini` — bundled checksum metadata candidates; not yet compared against a trusted reference.
- `QFIL.exe`, `QSaharaServer.exe`, `fh_loader.exe`, `fastboot.exe`, `adb.exe`, `Rescue.cmd`, `Flash1.cmd`, QPST libraries and miscellaneous DLL/HEX files — bundled Windows utilities; not executed.

### Binary metadata limitation

Reading `build_fingerprint.t` and `android-info.t` with `cat` produced unreadable binary characters. The observed file inspection was:

```text
$ file rawprogram_upgrade.x patch0.x
rawprogram_upgrade.x: data
patch0.x:             data
```

This indicates the files are not identified as plain XML/text by `file`. They might be encoded, encrypted or proprietary; the format was not established. Do not simply rename them to XML or assume a normal QFIL/EDL tool can parse them.

### Step 6 — Record checksum and check archive integrity

The SHA-256 manifest was created and its contents were supplied:

```text
34b93632b40735ebedf7e9b978e0f48809caeb292b3a042e8870ecef2b3f6bfc  RomFiles/[up_addROM.com]_TB-X505X_USR_S001149_2210181725_Q00015_ROW.zip
```

This is a local reference checksum, not a Lenovo-authenticated hash.

Commands used or requested, starting from `firmware/stock/`:

```bash
sha256sum RomFiles/*.zip > SHA256SUMS.txt
sha256sum -c SHA256SUMS.txt
unzip -t RomFiles/*.zip
```

Requested additional format checks from the extracted `image/` directory:

```bash
file boot.img recovery.img system.img vendor.img dtbo.img vbmeta.img
file gpt_main0.bin gpt_backup0.bin
```

The operator reported completion of the remaining archive checks. The raw `file` and final ZIP integrity-test output were not supplied for this report; record those outputs in the repository if available. This does not establish that each image is valid for the exact device or that a restore has been tested.

## 8. Recovery readiness and next actions

**We have not yet established a verified, end-to-end emergency recovery method.** The archive is available and the build metadata matches, but no full restore, native Linux flash, custom recovery flash or device-specific backup is recorded as completed.

### Recovery routes to investigate

| Route | Current assessment |
|---|---|
| Fastboot restoration | Promising for selected image partitions while a functioning unlocked bootloader remains accessible; exact commands and image formats not verified |
| Stock recovery | Stock image available; current entry and restore capabilities need verification |
| Device-specific TWRP | A candidate exists for TB-X505X; verify compatible build and temporary boot support before considering any write |
| Qualcomm EDL / Firehose | Programmer candidate and low-level firmware present; actual acceptance, authentication requirements, readable flashing descriptors and safe restore sequence remain unknown |
| Official Software Fix | Preferred supported route if the service becomes available; preserve downloaded official package if possible |

### Next milestone — preserve the physical tablet

1. Confirm power buttons, charging port and battery condition are reliable enough for recovery work.
2. Verify current bootloader status and Android root/recovery access.
3. Collect exact internal eMMC capacity and actual partition byte sizes / start-sector layout using read-only diagnostics. Compare against the supplied GPT and all candidate images; do not assume compatibility with the operator-reported 16 GB variant.
4. Establish a read-only backup method for the original unit. Prioritize device-specific calibration, persist, radio/NV data and boot/recovery/bootloader-related data. Consider a full eMMC backup if practical. Do not overwrite the stock device to obtain a backup without first assessing the risks of the method.
5. Store backups locally with per-file hashes, recorded sizes and a private offline copy. Never commit raw dumps to a public Git repository.
6. Determine whether Fastboot or an official/verified EDL restoration route is available. A programmer file alone does not prove EDL recovery is possible.
7. Confirm recovery readiness before testing the existing Nura/Alpine port. Prefer a non-destructive temporary boot if the documented device workflow actually supports it.
8. Only after reliable boot, charging, networking and storage have been demonstrated: deploy Pi-hole, ntfy, Syncthing and the dashboard, then test reboot recovery, thermal behavior and unattended uptime.

Do not flash the supplied GPT, bootloader, modem, persist, userdata or any other image at this stage. Flashing a wrong partition table, a mismatched bootloader, or firmware during a power interruption could make recovery substantially harder.

## 9. Progress checklist

- [x] Define intended home-server services and remove unnecessary workloads.
- [x] Identify tablet model, SoC, ARM64 architecture and installed Android build.
- [x] Research native Debian, Alpine/Nura and Android-based fallback.
- [x] Research the two-pin dock concept and its uncertainties.
- [x] Install and use ADB/Fastboot.
- [x] Unlock the bootloader (operator confirmed).
- [x] Capture baseline and partition-name map.
- [x] Create firmware and backup directories.
- [x] Obtain and extract candidate stock firmware.
- [x] Match candidate stock firmware build metadata to installed Android.
- [x] Move raw firmware into its intended Git-ignored directory.
- [x] Generate and record the archive SHA-256 checksum.
- [x] Complete remaining archive checks (operator reported; preserve raw outputs).
- [ ] Verify .gitignore and confirm binaries/dumps are not tracked.
- [ ] Independently authenticate firmware against trusted official source if available.
- [ ] Verify exact eMMC capacity, partition sizes and GPT compatibility.
- [ ] Verify root or another safe read-only backup mechanism.
- [ ] Back up and independently verify original device-specific partitions.
- [ ] Establish emergency recovery pathway and verify prerequisites.
- [ ] Decide between native Alpine/Nura, Debian and Android fallback using actual recovery and hardware test results.
- [ ] Test native Linux boot without compromising the recovery plan.
- [ ] Deploy server services and dashboard.
- [ ] Test safe 24/7 operation and build dock.

## 10. Notes for the repository

This report is a snapshot as of 2026-12-31, not a live monitoring service. The original repository was accessible publicly on its `main` branch and the earlier logs `1.md`, `2.md`, `3.md` and `info.md` were inspected. Subsequent updates and `4.md` were described by the operator rather than re-read for this revision. Remove or redact unique device identifiers from public logs and history where practical. Keep firmware provenance, checksum manifests and non-sensitive diagnostics in Git; keep private partition data and large binaries offline.

**Current conclusion:** A matching stock recovery package has been acquired and documented. It is a useful recovery resource, but should not yet be regarded as a verified factory restore solution. The next priority is to preserve the original physical device before changing the operating system.
