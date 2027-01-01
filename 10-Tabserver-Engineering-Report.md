# 10 — Tabserver: Native Linux Bring-up, Power Driver Development, Recovery and Infrastructure

**Project:** Lenovo TB-X505X home server (Tabserver)  
**Report date:** 1 January 2027 (IST)  
**Coverage:** 30 December 2026 – 1 January 2027; cumulative overview, with detailed coverage of work after the previous report, `9.md`  
**Repository:** [Shritiz/tab-project-](https://github.com/Shritiz/tab-project-)  
**Host:** Dell Latitude 5300, Linux Mint 22.3  
**Checkpoint:** V4.2 experimental power-monitoring driver validated; experimental kernel boots from microSD using the internal root filesystem; permanent LAN identity and USB rescue connectivity verified; native graphics investigation paused before installing any GUI.  
**Document purpose:** Engineering handover, development history, fault register, and resume plan. Not a reinstall script or a declaration of production readiness.

> **Evidence convention.** **Confirmed** means the observed command output, artifact inspection, runtime test or photograph supports the claim. **Reported** means a result was stated by the operator or in an earlier project record, without all underlying evidence in the material available here. **Estimated** marks derived telemetry or provisional models. **Pending** means not implemented, not tested, or not sufficiently verified. Chronological gaps are explicitly identified rather than reconstructed from assumptions. Sensitive serial numbers, full MAC addresses, Wi-Fi names, credentials, private keys and filesystem UUIDs are omitted from this repository-friendly report. The actual local configuration must retain its correct values.

## Executive summary

The project has progressed from an old, repaired Android tablet to a functioning native Linux home-server development platform. Nura (the Alpine-based distribution formerly known as postmarketOS) boots on the Lenovo TB-X505X on the shared Qualcomm MSM89x7 platform. SSH works over Wi-Fi and USB gadget networking. The original Android partition layout remains present; the Linux installation occupies the former userdata partition as a nested disk image. A separate microSD boot path now allows testing a modified Linux kernel and device tree without replacing the known-good internal boot files.

The largest engineering effort was power management. The initial system lacked Linux battery and charger power-supply devices. We identified the PMI632 PMIC, obtained the matching source/configuration/toolchain, compiled an ARM64 kernel and proved that external modules could load. A read-only diagnostic module verified charger state, cable detection, approximate battery voltage against independent ADC observations, and the expected current direction during charging/discharging. Absolute battery current was not independently calibrated. A custom power-supply driver then exposed standard Linux attributes, emitted state-change notifications, added thermistor reporting, and eventually incorporated USB telemetry, charge-configuration diagnostics and a provisional state-of-charge (SOC) estimator using the original Android battery curves and current integration.

The V4.2 unplug/replug test is the strongest recent battery result: raw voltage dropped by about 0.19 V under load, but estimated SOC remained near 45%, changing by only a few hundredths of a percentage point. This is a major improvement over the raw voltage-only estimate, which jumped by tens of percentage points. The estimator's absolute accuracy, battery aging model and persistence across reboots are still unvalidated. All custom charger access remains **read-only**. No charging limit, fast-charge negotiation or custom battery protection policy has been enabled.

Hardware exploration confirmed physical vibration, live three-axis acceleration, Bluetooth LE discovery, Wi-Fi, USB gadget SSH, microSD and basic display output; the notification LED control interface was also exercised. Audio, camera capture and native graphics acceleration are not yet operational or exposed. For graphics, the final display investigation identified a key limitation: Linux currently binds SimpleDRM to the bootloader framebuffer; the native Qualcomm display subsystem, both DSI controllers and Adreno GPU are disabled in the running device tree. The MSM DRM driver exists as a module, but is not in use. Weston and several other graphical packages are available, but none has been installed for testing.

The network foundation is now more reliable: the router has a DHCP reservation for `192.168.29.85`, NetworkManager explicitly preserves the same Wi-Fi MAC, and a Wi-Fi disconnect/reconnect was performed while logged in independently over USB at `172.16.42.1`. The same reserved address returned and Wi-Fi SSH succeeded. We deliberately stopped before DNS, GUI or further driver changes.

### Status at a glance

| Subsystem | State | Evidence / limitation |
|---|---|---|
| Device-specific recovery material | Confirmed | 54 selected partitions and both GPT records verified; **not** a complete disk image |
| Native Nura Linux | Confirmed | Running kernel, actual filesystems and SSH demonstrated |
| Internal known-good kernel | Confirmed | `7.1.3-msm89x7`; booted successfully after recovery attempts |
| Experimental kernel | Confirmed | `7.1.3-msm89x7-tabpower`; selected by microSD |
| Root filesystem | Confirmed | Internal physical userdata, `mmcblk0p58` -> loop partitions |
| Custom power monitoring V4.2 | Confirmed, experimental | Tested manually; module not loaded after latest reboot |
| Battery percentage | Estimated | Stable under short load transitions; not calibrated to true remaining capacity |
| Active charging control | Pending | No custom charger register writes |
| Battery temperature | Estimated | Thermistor channel works; conversion/profile requires calibration |
| Permanent Wi-Fi IPv4 | Confirmed | Router reservation and reconnection tested |
| Emergency USB SSH | Confirmed | Maintained while Wi-Fi was deliberately down |
| Display / touchscreen | Partial | Bootloader framebuffer at 800 × 1280; touch detected |
| Native GPU, DSI, brightness | Pending | Disabled native DT nodes; no backlight interface |
| GUI / server dashboard | Pending | Package discovery only |
| Pi-hole, sync, notifications | Pending | Services remain architectural goals |
| Unattended continuous operation | Pending | No validated long-duration, thermal, power-failure or recovery qualification |

## Contents

1. [Goals and design baseline](#1-goals-and-design-baseline)
2. [Historical recovery preparation and installation](#2-historical-recovery-preparation-and-installation)
3. [Storage and boot architecture](#3-storage-and-boot-architecture)
4. [First battery diagnosis](#4-first-battery-diagnosis)
5. [Kernel development environment and build troubleshooting](#5-kernel-development-environment-and-build-troubleshooting)
6. [PMI632 discovery and read-only probe](#6-pmi632-discovery-and-read-only-probe)
7. [Power driver V1 and V2](#7-power-driver-v1-and-v2)
8. [Thermistor and experimental kernel](#8-thermistor-and-experimental-kernel)
9. [Recovery and microSD boot strategy](#9-recovery-and-microsd-boot-strategy)
10. [Power driver V3](#10-power-driver-v3)
11. [V4 estimation research, combined driver and validation](#11-v4-estimation-research-combined-driver-and-validation)
12. [USB charging limitations and proposed protection](#12-usb-charging-limitations-and-proposed-protection)
13. [Other hardware tests and system warnings](#13-other-hardware-tests-and-system-warnings)
14. [Permanent network infrastructure](#14-permanent-network-infrastructure)
15. [Display and graphical environment investigation](#15-display-and-graphical-environment-investigation)
16. [Project architecture and development regulations](#16-project-architecture-and-development-regulations)
17. [Mistakes and lessons learned](#17-mistakes-and-lessons-learned)
18. [Artifacts and traceability](#18-artifacts-and-traceability)
19. [Resume plan and acceptance criteria](#19-resume-plan-and-acceptance-criteria)
20. [References and evidence scope](#20-references-and-evidence-scope)

---

## 1. Goals and design baseline

### 1.1 Why this project exists

Repurpose a Lenovo Android tablet into a small, economical home server using its integrated battery, display and networking. The intended appliance must run independently of a personal computer. It should provide a local dashboard when the screen is useful, but function headlessly when the GUI is off or fails.

| Desired service | Role | Requirement |
|---|---|---|
| Pi-hole | Local DNS filtering | Test on individual clients before affecting the whole household |
| Syncthing | Synchronization of important files, including encrypted KDBX files | Encryption and independent backups remain necessary; synchronization is not a backup |
| ntfy | Local notification server | Authenticate and limit access; usable for system alerts |
| Tabserver dashboard | Power, health, storage, network, service status and authorized controls | Works locally without internet and ideally without external DNS |
| SSH | Administration and emergency access | Independent of GUI and DNS |
| Charging policy | Battery-health and runtime protection | Must use verified measurements and validated hardware controls |
| Status LED / vibration | Optional indicators | Nonessential; must never be relied on as the only warning |

Cameras, private Git hosting and heavy network-wide monitoring were not part of the initial server scope. Testing a peripheral to learn whether it works does not commit us to deploying a service that uses it.

### 1.2 Device and host baseline

| Item | Recorded value |
|---|---|
| Model | Lenovo Tab M10 HD, TB-X505X (lenovo-tbx505x) |
| SoC | Qualcomm Snapdragon 429 / SDM429, shared msm89x7 platform |
| CPU/architecture | Four Cortex-A53 cores; AArch64 userspace and kernel |
| Nominal RAM | 2 GB; latest Linux `free -m` reports 1,933 MiB total |
| Internal eMMC | 16 GB marketed; measured user area 15,758,000,128 bytes (~14.676 GiB) |
| External microSD | 32 GB marketed; ~29.3 GiB detected |
| Display | 800 × 1280 in native portrait scanout |
| Cameras | 2 MP front, 5 MP rear (specification; capture untested) |
| USB | Micro-USB; gadget networking demonstrated; host/OTG not tested successfully |
| Dock contacts | Two external contacts investigated conceptually; electrical behavior unverified |
| Original Android | 10, build `TB-X505X_S001149_221018_ROW`, kernel `4.9.205-perf+` |
| Current OS | Nura / Alpine, console UI, systemd, rolling edge configuration |
| Laptop | Dell Latitude 5300, Linux Mint 22.3; i5-8365U and 8 GB RAM (recorded host baseline) |

The operator reported previous poor battery condition and a broken charging connection/buttons; repair was completed sufficiently for the tablet to remain on after USB disconnection. That is not a battery health certification. For eventual unattended service we still need physical battery-condition review, verified charge/thermal behavior, and a safe recovery procedure.

### 1.3 OS selection

Native Debian minimal was originally attractive, but a compatible boot chain and device-tree/kernel support would still have to be assembled. A rooted Android or LineageOS Linux chroot was considered a fallback; it would retain an Android kernel. The existing exact-model testing-stage Nura port was a better starting point for native Linux, so the project chose that port rather than building an unrelated kernel from scratch.

The base image uses systemd rather than switching to OpenRC, because the selected console package defaulted to systemd. This preserves the distribution's tested configuration. The initial UI was deliberately console-only: the visible login prompt is therefore expected in principle, even though repeated prompt printing deserves separate investigation.

## 2. Historical recovery preparation and installation

This section summarizes the earlier `PROJECT_STATUS.md`, `8.md` and `9.md` records. Those reports contain the detailed original procedures.

### 2.1 Android, bootloader and stock firmware

- ADB and Fastboot were installed on Linux Mint. USB debugging was authorized, and Android identification was captured.
- The stock bootloader was unlocked; stock Fastboot reported `unlocked: yes`, `secure: yes` and generic product `QC_Reference_Phone`. The generic name is not the tablet's model.
- The matching Lenovo Android firmware archive was obtained and checked against its recorded SHA-256; stock boot, recovery, DTBO, vendor/system and GPT materials were examined. The source was a firmware mirror, not an independently authenticated official download.
- TWRP `twrp-3.7.1_12-0-X505X.img` was downloaded and its OpenPGP signature checked against the obtained TWRP signing key. Its size was 36,861,952 bytes.
- Recovery entry was initially inconsistent: ordinary reboot could return to Android; ADB was at times missing. A successful TWRP session with root ADB was ultimately recorded. The recovery UI's **Keep Read Only** option was used, but the earlier mount inspection showed that this does not make all partitions or all filesystems read-only.
- A model-specific recovery-reboot helper was inspected. The backup was taken after the TWRP and misc/reboot-helper activity, so it is not a pristine factory image.

### 2.2 Physical storage backup

TWRP allowed inspection of the eMMC's 58 GPT partitions. A full disk copy was intentionally avoided: it would be about 14.7 GiB and include large filesystems that were not needed for the selective backup. Instead, the `backup_partitions.sh` workflow copied 54 selected partitions, checked each image hash against the tablet, read primary and backup GPT records, checked consistency and validated GPT CRCs and live partition geometry.

| Recovery item | Result |
|---|---|
| Selected partition count | 54 of 58 |
| Excluded | system, vendor, cache, userdata |
| Selected partition payload | 977,568,768 bytes (~932.28 MiB) |
| GPT material | Protective MBR, both headers and partition tables |
| Local directory | `backups/partitions/post-twrp-20261231-220953/` |
| Secondary offline copy | Recommended and procedure supplied; full verification of the secondary copy not available |
| Full eMMC image | Not created |
| Full factory restore | Not tested |

The earlier comparison identified mismatches between the stock firmware's GPT template and the live device, including userdata geometry and the alternate GPT pointer. The physical tablet's verified GPT records are authoritative; the stock GPT files must not be flashed indiscriminately. The selective backup and matching stock archive complement one another but do not constitute a proven full restore.

### 2.3 Nura image and bootloader installation

The host installed pmbootstrap from the Nura source repository; the earlier recorded version was 3.13.1, with pmaports on the main/edge branch. Configuration selected:

- Device package `qcom-msm89x7`, architecture AArch64; exact Lenovo DTB available.
- Console UI, systemd, wpa_supplicant, default PipeWire provider, developer USB networking.
- Hostname `tabserver`, normal user `tappu`, SSH public-key provisioning, IST timezone.
- A 512 MB boot allocation for the generated nested image; no full-disk encryption.
- No extra server applications yet.

The base image was built in approximately 32 minutes 50 seconds during the evening of 31 December. The generated raw image was about 1333 MB at creation, not the full capacity of the final installed filesystem. It contained an ext2 boot filesystem and ext4 root filesystem in a nested partition table. Exported artifacts included the image, lk2nd, kernel, initramfs and DTBs; export symlinks were not themselves independent backup copies.

The exact Lenovo DTBO shim (190 bytes) was SHA-256 checked against the release metadata. The local lk2nd image (327,696 bytes) was also hashed. Stock Fastboot checks established sufficient boot and DTBO capacity. The shim was flashed to DTBO, and lk2nd to the Android boot partition. These were intentional physical writes. The primary Qualcomm/Lenovo bootloader was not replaced.

lk2nd displayed the correct Lenovo model, ARM64 availability and panel ID `qcom,mdss_dsi_boe_icnl9706_800p_video`. The original report ended after successful lk2nd startup but failed USB enumeration: host logs showed descriptor read errors -110 (timeout) and -71 (protocol error), and Fastboot waited indefinitely. Its menu also froze; a forced restart restored interaction. Stock Fastboot access was the alternative path.

### 2.4 Transition to native Linux: evidence boundary

The supplied historical report ends before the installation image was written to the tablet's internal userdata. The current logs independently prove the later outcome: Nura boots, its internal root filesystem runs from a nested loop device backed by `/dev/mmcblk0p58`, and SSH works. The precise intervening image-transfer command and rootfs expansion command are not present in the available later transcript; this report does not invent them.

The confirmed endpoint is sufficient to establish a successful native Linux installation. The original build/bootloader report and raw logs should remain the authoritative evidence for commands that physically wrote Android partitions. No instructions to repeat these writes are given here.

---

## 3. Storage and boot architecture

### 3.1 Internal eMMC is still in use

The tablet has a 14.7 GiB physical eMMC (`mmcblk0`) with the original large Android-origin partition scheme. Linux currently uses the physical former userdata partition as a container.

```text
Lenovo primary bootloader
  -> lk2nd + model-specific DTBO
       -> selected boot filesystem (internal known-good or microSD test)
       -> Linux kernel + matching DTB + initramfs
       -> internal mmcblk0p58 (former Android userdata, ~7.5 GiB)
            -> loop0p1 : /boot  (original ext2 filesystem)
            -> loop0p2 : /      (ext4 root filesystem)
```

The `losetup` output explicitly reported `/dev/loop0 ... (/dev/mmcblk0p58)`. The nested partition 1 starts at sector 2048 and has 997,376 sectors (487 MiB). The filesystem's usable capacity is smaller than its partition capacity.

The latest `lsblk` confirms the continued presence of Android-origin firmware partitions: 4 GiB system (p31), 1.5 GiB vendor (p32), modem (p1), DSP (p12), persist (p34), and other boot/calibration/recovery partitions. Vendor, modem, DSP and persist were mounted by the firmware loader in observed runs. These partitions are **not simply disposable remnants**; Linux still consumes firmware from some of them. The presence of partitions does not mean a bootable stock Android installation remains. Do not reclaim or repartition them casually.

### 3.2 Current storage snapshot

| Resource | Capacity | Used | Available | Observation |
|---|---:|---:|---:|---|
| Internal root filesystem `/` | 6.8 GiB | 780.0 MiB | 5.7 GiB | 12% used at latest boot |
| Internal boot filesystem `/boot` | 454.2 MiB | 83.3 MiB | 346.6 MiB | 19% used |
| Internal userdata container | ~7.5 GiB | — | — | Holds both loop filesystems |
| Physical eMMC | ~14.7 GiB | — | — | Multiple retained partitions |
| SD boot partition | 512 MiB | — | — | ext2, label `TABPOWER_BOOT` |
| SD data partition | ~28.8 GiB | — | — | ext4, label `TABDATA`; not mounted at checkpoint |

Figures are those printed by Linux utilities, with rounding and filesystem-reserved space. The external SD does not increase RAM or the internal root filesystem's size. It can host application data later while keeping essential configuration and SSH on eMMC.

### 3.3 Laptop storage and cleanup

Before the kernel effort, the laptop was at approximately 181 GiB used / 42 GiB available out of 235 GiB. Diagnostic cleanup investigated npm's npx cache and residual Flatpak data. `npm cache npx rm` without a key refused wholesale removal unless forced. Mocktail was no longer installed, yet its residual data occupied ~5.3 GiB. Modrinth had substantial data including 26 GiB profiles, 5.3 GiB store and 3.8 GiB metadata. These measurements are historical; deleting profiles could destroy game saves. No claim is made that these directories were safely deleted.

The kernel build directory later grew from 207.4 MiB of prepared output to 2.0 GiB after the first successful `vmlinux` build. The staged experimental release was just 27.0 MiB (kernel + DTB + installed compressed modules, excluding captured initramfs); host available space at that point was 37.6 GiB. No final laptop disk usage after later work was captured. Keep the build directory and all rollback files until the workflow is reproducible; never use broad cache deletion as a substitute for selective cleanup.

---

## 4. First battery diagnosis

### 4.1 Problem definition

The native port initially provided no standard `/sys/class/power_supply/` battery/USB entries. That did **not** imply that charging was physically impossible. The tablet retained power after disconnection and independent Qualcomm ADC measurements showed changing battery voltage, USB input conditions and temperatures. We separated three questions:

1. Does hardware physically charge and discharge the battery?
2. Can Linux read reliable voltage, current, status, temperature and estimated SOC?
3. Can Linux safely control charge limits and protect an old cell?

Only the first two have made substantial progress. The third remains a separate, unimplemented safety-critical development track.

### 4.2 Initial accessible ADC measurements

The PMI632 ADC appeared at `/sys/bus/iio/devices/iio:device0`. Initial readings at 11:35 IST:

| Measurement | Observed / derived |
|---|---:|
| Battery sense voltage | 3.7497 V |
| USB input voltage | 4.9879 V |
| Estimated USB input current | 250.3 mA |
| Estimated USB input power | 1.248 W |
| Charger temperature | 23.07 °C |
| PMIC die temperature | 26.23 °C |

The USB current channel is named `in_voltage_usb_in_i_uv_input`. It was interpreted using a provisional conversion of raw value divided by 400 to produce mA. This was a working model, not an external meter calibration. USB power is calculated from estimated USB current times USB voltage; it does not equal battery charging power.

The `bat_id` channel was readable (later ~674,000 in its reported units). Even though the ABI exposes it under an `in_temp_...` name, it is a battery-identification signal, not a battery temperature. Treating charger/die temperatures or battery ID as actual cell temperature would have been incorrect.

### 4.3 Kernel access and target identification

| Check | Confirmed result |
|---|---|
| Modules disabled? | `/proc/sys/kernel/modules_disabled = 0` |
| Lockdown | none selected |
| Signature enforcement parameter | `N` |
| Running BTF | `/sys/kernel/btf/vmlinux`, ~4.5 MiB |
| SPMI device | `/sys/bus/spmi/devices/0-02` |
| Driver | `pmic-spmi` |
| Compatible | `qcom,pmi632`, `qcom,spmi-pmic` |
| Device-tree path used by diagnostic probe | `/soc@0/spmi@200f000/pmic@2` |

This established a possible module-based path to the PMIC's existing regmap interface. It did not authorize writes to its registers. We chose to use exported Linux kernel APIs with reference ownership and locking, rather than raw access to physical addresses or bypassing the bound driver.

## 5. Kernel development environment and build troubleshooting

### 5.1 Reproducible build environment

Source was prepared at the laptop's private working path `~/.local/src/tabserver-power/linux-7.1.3-r1`, made available inside the pmbootstrap native chroot at `/mnt/tabserver-power/linux-7.1.3-r1`. The build output is separate, `/home/pmos/tabserver-kbuild`.

The running device kernel configuration, BTF and System.map were copied to the laptop for inspection. Their hashes were recorded (manifest in §18). The configuration indicated Alpine clang 23.1.3, localversion `-msm89x7`, CFI enabled, no LTO, DWARF5 and BTF, and Zstandard module compression. Host `ld.lld` was missing initially; rather than depend on an arbitrary Linux Mint toolchain, we installed the relevant Alpine LLVM 23 toolchain in the native chroot (clang 23.1.8 observed). This matches the major compiler family but is not an assertion of byte-identical reproduction.

Build dependencies included build-base, clang23, lld23, llvm23, bison, flex, elfutils-dev, openssl-dev, Linux headers, pahole, perl, Python, zstd, bc, findutils; later the separate OpenSSL CLI was installed.

Typical historical build invocation (context only; not to be blindly rerun):

```sh
# Within the native chroot as pmos, after source/config preparation:
export PATH="/usr/lib/llvm23/bin:$PATH"
src=/mnt/tabserver-power/linux-7.1.3-r1
build="$HOME/tabserver-kbuild"
make -j3 -C "$src" O="$build" ARCH=arm64 LLVM=1 \
    KBUILD_BUILD_VERSION=2-postmarketOS vmlinux
```

Three jobs were used to constrain RAM and CPU pressure, rather than blindly defaulting to the host's eight logical processors. `modules_prepare` generated headers but not the complete exported symbol metadata. A full kernel link was required for the desired symbol verification.

### 5.2 Failed initial builds and diagnosis

The first `vmlinux` command launched at 11:18:47 and failed at 11:24:18 with exit code 2. The log only showed the failed wrapper; pmbootstrap had passed compiler output to stdout. The build directory remained 207.4 MiB and lacked vmlinux, vmlinux.o, vmlinux.symvers and Module.symvers. A completed-looking process was not a completed build.

Attempting `pmbootstrap chroot --output STDOUT` failed because that literal was rejected by the installed argument parser despite help displaying the enum label. Instead the build was rerun with a transcript captured by `tee` inside the chroot and with shell pipefail enabled.

The actual compilation error was then visible:

```text
GENKEY certs/signing_key.pem
/bin/sh: line 0: openssl: not found
... certs/Makefile ... Error 127
```

The development headers did not provide the OpenSSL executable. Installing `openssl` in the native chroot resolved this blocker (OpenSSL 3.5.10 confirmed). The build resumed incrementally, reaching its final linker and BTF stages.

Two `-Wmissing-prototypes` warnings for `qcom_pmic_sec_write` and `qcom_pmic_sec_masked_write` appeared. These were warnings, not the cause of failure, and were not changed merely to suppress them. The successful kernel build finished at 12:29:42 IST. Its final output included linking vmlinux.o, MODPOST, kallsyms, BTF, System.map and OBJCOPY.

### 5.3 Successful artifacts and required symbols

| Artifact | Recorded size / status |
|---|---|
| vmlinux | 249.4 MiB |
| vmlinux.o | 458.0 MiB |
| vmlinux.symvers | 642.9 KiB |
| Module.symvers | Not initially present |
| Entire build directory | 2.0 GiB |
| Laptop free space after build | 39.7 GiB |

`vmlinux.symvers` contained these GPL-exported symbols, all recorded with zero symbol CRC in that output: `dev_get_regmap`, `regmap_read`, `regmap_bulk_read`, `spmi_find_device_by_of_node`. The local build copied that verified built-in table to `Module.symvers` for the limited external module experiment. This covered the required built-in exports; it is not a general substitute for a full, matching symbol table for arbitrary module dependencies.

External module compilation used the same source/build, `ARCH=arm64 LLVM=1`, and disabled module BTF generation for the test modules. No module was force-loaded with a mismatching version string.

### 5.4 Minimal module compatibility test

`tabserver_test.ko` (135.4 KiB) compiled at 12:31:54. ELF inspection confirmed AArch64, 64-bit, relocatable; module vermagic was:

```text
7.1.3-msm89x7 SMP preempt mod_unload aarch64
```

Copied module integrity was verified by SHA-256. The tablet's `uname -r` matched. `insmod` succeeded and `lsmod` listed the module; dmesg recorded its init message. It was then unloaded.

Kernel messages reported an out-of-tree module and missing/untrusted signature taint. This was expected given the experimental unsigned module and observed non-enforcing policy; it is not evidence of a crash, but it is a security and support limitation. Successful loading establishes that this particular module is runtime-compatible, not that all possible modules or build artifacts are interchangeable.

### 5.5 Transfer/access interruption during the test

The original Wi-Fi SCP to `192.168.29.85:22` failed with “No route to host”. The laptop neighbor table showed that address in FAILED state. This was **not** evidence that SSH's port had changed. Nmap was absent and was installed on the laptop (26.3 MB additional usage); a LAN port-22 scan did not locate an open endpoint at that moment. USB gadget networking subsequently appeared with laptop `172.16.42.2/24` and tablet `172.16.42.1`; SSH over USB worked. Tablet uptime showed a recent reboot and later Wi-Fi returned at the original address.

The laptop USB inventory sometimes used the generic identifier reported as Nexus 4 (fastboot), even while Linux USB networking was functional. The actual transport and successful SSH/Fastboot response determine the device mode; a USB product label alone is not sufficient.

---

## 6. PMI632 discovery and read-only probe

### 6.1 Register map reference

A local reference driver, `olive-power.c`, described Redmi 8 (olive) SMB5/QGauge reporting, with related register definitions derived from the same-generation Qualcomm charger/gauge work. It was a valuable hypothesis, not a device-specific driver we could simply install. Its 5,000 mAh, 4.4 V profile was not adopted for this Lenovo battery.

The stock Lenovo DTB later independently confirmed the Android QGauge block at 0x4800, SMB/charger-related peripherals, and actual battery profiles. The PMIC model is shared; scale factors and status interpretations still need independent validation.

| Register | Address | Used for |
|---|---:|---|
| Charger status 1 | 0x1006 | Charging-state field |
| Charger status 2 | 0x1007 | Status/fault bits (only limited masks interpreted) |
| Power path | 0x110b | USB selected and valid-input bits |
| APSD status | 0x1307 | Charger detection state |
| APSD result | 0x1308 | Charger type result |
| QGauge last voltage | 0x48c0 | 16-bit voltage sample |
| QGauge last current | 0x48c2 | 16-bit signed current sample |
| ICL status | 0x1107 | Settled input current |
| ICL config | 0x1370 | Programmed input current (V4.2 interpretation) |
| AICL status | 0x110a | Raw current-limit state |
| FCC config | 0x1061 | Configured fast-charge current |
| FV config | 0x1070 | Configured float voltage |

This table describes reads used in the experimental reporting code. It is **not** a table of safe writable controls.

### 6.2 Implementation and safety boundary

`tabserver_power_probe` was an external, one-shot GPL module. It:

1. Found the exact PMIC node and checked its `qcom,pmi632` compatibility.
2. Looked up the existing SPMI device, taking a device reference.
3. Locked the parent device, verified a bound driver, obtained its regmap.
4. Used `regmap_read` and `regmap_bulk_read` only.
5. Decoded little-endian 16-bit gauge samples, logging raw and estimated values.
6. Dropped the lock and reference, with unload supported.

The voltage conversion used approximately 194.637 µV/count; the two's-complement current conversion used 152.588 µA/count with sign inverted to report charging positive. Value 0x8000 was considered unavailable for current. These scales were inherited from the reference and are provisionally corroborated by observed behavior, not fully calibrated on this battery.

The probe compiled at 12:40:21 and was 260.4 KiB; hash and vermagic were checked before copying. Initial runtime output:

| Observation | Value |
|---|---:|
| Charger status 1 | 0x03 |
| Charger status 2 | 0x08 |
| Power path | 0x95 |
| APSD status/result | 0x11 / 0x01 |
| QGauge voltage | 3.917069 V |
| Independent IIO voltage | 3.918813 V |
| Difference | ~1.74 mV (sequential measurements) |
| QGauge current | +92.926 mA |

A three-sample unplugged test saw `POWER_PATH=0x02`, APSD zero, status 1 = 0x47, gauge voltage 3.659–3.664 V, independent ADC 3.641–3.651 V and signed battery current -413.5 to -493.3 mA. The positive/negative current direction and cable state changed as expected. A larger QGauge/ADC difference while unplugged can reflect load, sampling timing and sensor offset; no exact calibration error was inferred.

The operator had unintentionally left the charger disconnected after replacing laptop USB with wall power. Reconnecting gave `POWER_PATH=0x95`, status 1=0x03, APSD result 0x02 and +87.585 mA gauge current. A repeated `insmod` while the module was already loaded returned File exists; unloading before reinserting resolved it. The probe was not a continuously running monitor.

## 7. Power driver V1 and V2

### 7.1 V1 — First standard Linux power-supply interface

The next module translated the probe into live sysfs interfaces using the Linux power_supply subsystem, while retaining the PMI632 reference and read-only regmap behavior.

```text
/sys/class/power_supply/tabserver-battery/
  status
  voltage_now     (µV)
  current_now     (µA, positive into battery)

/sys/class/power_supply/tabserver-usb/
  online          (0/1)
```

The USB state considered the selected path and valid-input flags. Charger status codes 1–4 were interpreted as charging when USB was online; without USB, the status was discharging. Ambiguous/other states were not claimed as full charge. Out-of-range gauge voltage and unavailable current returned no data.

A first attempt to execute pmbootstrap while SSH'd into the tablet failed with `-ash: pmbootstrap: not found`. The build belongs on the laptop in its native chroot, not on the tablet. Repeating in the correct terminal compiled V1 (276.8 KiB) at 12:50:38.

Runtime test:

| 12:51 IST | Value |
|---|---:|
| Status | Charging |
| Battery voltage | 3.918237 V |
| Battery current | +124.969 mA |
| USB online | 1 |

A continuous two-second log confirmed charger transitions:

- Before disconnection: ~3.91 V, +53 to +136 mA, Charging.
- Unplugged: ~3.70–3.73 V, -400 to -415 mA, Discharging, online=0.
- Reconnected: voltage recovered to ~3.91 V, current became positive and online=1.

This was actual net gauge current, not just power present at the port. The voltage step when unplugging established a key SOC limitation: cell terminal voltage varies substantially with applied load.

### 7.2 V2 — State-change events

V2 (282.6 KiB, compiled 12:57:54) added a delayed worker polling every three seconds and calling `power_supply_changed()` when battery status or USB online changed. The exit path sets a stopping flag and cancels the delayed work synchronously before unregistering supplies. V2 replaced V1 by unload/reload and the module version read back as 2.0.

`udevadm monitor --kernel --property --subsystem-match=power_supply` confirmed state-change uevents when the charger was removed and reconnected. The first disconnect notification still showed a positive current sample even while status was Discharging; upon reconnect, a transient Not charging and zero current preceded Charging. These prove asynchronous transition timing and the need for debouncing/coherent samples; they do not invalidate the final state detection.

V2 provided the foundation for event-driven services and a future GUI. It did not add battery percentage, actual full-charge detection, temperature or charge control.


---

## 8. Thermistor and experimental kernel

### 8.1 Original Android evidence

The original stock Android boot image's embedded device trees were extracted and decompiled (host `device-tree-compiler` installed). The Lenovo-specific source examined in `stock-dtb/boot.img-000.dts` describes:

- Battery thermistor ADC channels 0x4a (100 kΩ pull-up), 0x2a (30 kΩ), and 0x6a (400 kΩ).
- The thermistor channel's ratiometric calibration and scale-function metadata.
- Charger battery-interface block 0x1200, USB block 0x1300 and QGauge at 0x4800.
- QGauge SDAM at 0xb100 and battery profiles for ATL and LWN 4850 mAh packs.
- Original QGauge interrupt names including battery missing, voltage low/empty, FIFO and good OCV.

The original DT references profiles named `ATL_4850mAH_FG_averaged_MasterSlave_Jan3th2019` and `LWN_Sunwoda_4850mAH_FG_averaged_MasterSlave_Jan3th2019`. Both are legitimate candidates for this model. The physical installed battery's vendor/profile has not yet been conclusively determined from its ID, and the age of the cell may reduce usable capacity.

The running mainline PMI632 ADC had battery ID but no battery thermistor channel enabled; binding constants existed for BAT_THERM but the ADC driver's supported table had no corresponding entries.

### 8.2 Reviewed patches

Two candidate patches were downloaded to `patches/`, hashed and checked with `git apply --check` before application:

| Patch | Scope | Outcome |
|---|---|---|
| 01-battery-thermal-adc.patch | qcom-spmi-adc5, qcom-vadc-common and shared header | Added 30k/100k/400k thermistor voltage channels |
| 02-pmi632-battery-thermistor.patch | qcom/pmi632.dtsi | Enabled channel@4a, ratiometric, 200 µs settle, 1:1 prescaling |

Both checks returned compatible, and the source grep showed the new `ADC5_CHAN_VOLT(... SCALE_HW_CALIB_THERM_VOLT)` entries and `bat_therm` channel. The new ADC voltage is a thermistor-divider output; it is not directly degrees Celsius.

An incremental build of `vmlinux` and the exact Lenovo DTB completed at 13:11:16 in 44.12 seconds; vmlinux remained 249.4 MiB and DTB was 50.9 KiB.

### 8.3 Distinct experimental kernel release

To avoid mixing module ABIs and overwriting the known-good kernel, the new release was assigned `LOCALVERSION=-tabpower`, giving `7.1.3-msm89x7-tabpower`. The staging plan built Image.gz, all configured modules, and the exact Lenovo DTB; installed modules into a separate staging tree with stripping, and preserved both kernel releases.

A wrapper containing a shell function called `kmake` initially invoked `time kmake ...` in the Alpine chroot. Its external time command could not execute the shell function; status 127 was followed by the wrapper's segmentation-fault/139 failure. This was a command-wrapper failure, not proof that the kernel source or tablet was crashing. The corrected invocation completed. The prolonged build included many lines marked `[M]` (module compilation) and later INSTALL, STRIP, SIGN and ZSTD operations. These are normal module build/install phases, not errors.

The complete staged artifacts appeared at 13:47:37:

| Staged item | Size |
|---|---:|
| vmlinuz-7.1.3-msm89x7-tabpower (Image.gz) | 10.1 MiB |
| sdm429-lenovo-tbx505x-7.1.3-msm89x7-tabpower.dtb | 50.9 KiB |
| All staged artifacts and modules | 27.0 MiB |
| Installed matching module tree on tablet | 17.8 MiB |
| Existing original module tree | 17.8 MiB |

The `tabpower-stage.tar.gz` transfer hash was checked on the tablet. The custom modules were recompiled for the new release; the old-release V2 binary was not reused by forcing vermagic.

## 9. Recovery and microSD boot strategy

This was the most consequential infrastructure breakthrough after basic Linux boot. Our preferred test path is now **SD-based experimental boot with internal known-good fallback**, not repeated flashing.

### 9.1 Preserve a boot rollback archive

Before attempting deployment, a tar.gz archive of the complete current internal `/boot` (excluding lost+found) was created on the tablet, copied to the laptop and integrity-checked with `gzip -t`. Both sides produced the same SHA-256. The archive was ~44 MiB because the existing boot directory included many DTBs. It contains:

- Original `vmlinuz`, `initramfs` and System.map/config.
- Exact Lenovo DTB plus shared DTB inventory.
- `extlinux/extlinux.conf`.
- Existing lk2nd and other kernel boot files.

Laptop path: `~/.local/src/tabserver-power/rollback/tabserver-boot-known-good.tar.gz`.

The archive is a verified boot-file backup, not a filesystem snapshot, partition image, complete root backup or guarantee of full device recovery. The original kernel's release metadata at `/usr/share/kernel/postmarketos-qcom-msm89x7/kernel.release` remained `7.1.3-msm89x7`.

### 9.2 Matching initramfs without replacing the original

The new module tree was extracted into its own release directory under `/lib/modules/7.1.3-msm89x7-tabpower` and indexed with depmod. The existing directory remained intact. A private mount namespace was used to temporarily bind the alternate kernel.release file over the package metadata and to mount internal `/boot` read-only.

First attempt: `mkinitfs -no-bootdeploy -d ...` generated an initramfs internally but left the requested output directory empty. The tool's workflow removed its temporary result; success did not imply a retained artifact.

Second attempt: intercept the `boot-deploy` invocation **only in the private mount namespace** with a small capture script. Rather than perform boot deployment, it parsed the input-path arguments and copied the generated initramfs into the staging directory. No production boot files were replaced. The command finished at 14:00:27, producing a 14.7 MiB Zstandard-compressed initramfs.

The original `/boot/vmlinuz`, `/boot/initramfs` and `/boot/extlinux/extlinux.conf` SHA-256 verification all returned OK, and the original release metadata was unchanged. The copied initramfs hash matched on laptop and tablet. `lsinitramfs` on the laptop verified the new release's module directory, including MSM DRM and its dependencies. Its presence proves build availability, not a bound DRM device.

### 9.3 Unsuccessful transient boot/recovery alternatives

A later temporary test entered the postmarketOS initramfs debug shell rather than normal userspace. The screen explicitly showed kernel `7.1.3-msm89x7` (without tabpower), generic device id and the debug-shell instructions. Consequently it did not establish that the desired experimental kernel had loaded. Entering `pmos_continue_boot` appeared to stall; neither USB nor Wi-Fi SSH answered during the failure. The system did boot its original kernel again. The precise cause of the initramfs stall is not established.

TWRP recovery could not then be entered reliably using the button method. Stock Fastboot was visible using sudo (ordinary fastboot lacked access at one point), and the bootloader remained unlocked. The earlier verified TWRP image was located on the laptop. A non-flashing `fastboot boot` transferred the image but failed during Booting with “Status read failed (No such device)”; no TWRP success was observed. USB disconnection by itself does not prove whether the transient image executed.

Another fallback, kexec, was investigated. The original kernel configuration explicitly had CONFIG_KEXEC, CONFIG_KEXEC_FILE and CONFIG_KEXEC_HANDOVER disabled. kexec tooling was not installed; installing that alone would not enable unsupported kernel functionality. This option was abandoned for the current kernel rather than trying to force it.

### 9.4 Prepare the operator-approved 32 GB microSD

The operator reported the card's earlier contents were backed up and already formatted. On the **laptop**, it was identified as `/dev/mmcblk0`, verified as SD by sysfs, and repartitioned with an MBR into:

| Partition | Size | Filesystem | Label |
|---|---:|---|---|
| 1 | 512 MiB | ext2 | TABPOWER_BOOT |
| 2 | ~28.8 GiB | ext4 | TABDATA |

This intentionally erased/reformatted the card, not the eMMC. The exact same name `mmcblk0` refers to internal eMMC on the tablet, highlighting the danger of moving disk commands between machines.

The tablet initially did not see the card: mounting by UUID failed because that block device did not exist. A later kernel log (at ~255 seconds since boot) confirmed a 29.3 GiB ASTC card at mmc1, `mmcblk1: p1 p2`. The new boot partition then became accessible. A read-only mount with a UUID-to-`mmcblk1p1` check was used before inspecting its `extlinux.conf`.

The SD was first used to establish a distinct boot marker, `tabserver.sd_test=1`, while the old kernel still ran. The later selected test entry loaded the suffixed kernel and the matching DTB/initramfs and passed both `tabserver.sd_test=1` and `tabserver.kernel_test=tabpower`. The initial `uname -r` success on the new release is definitive.

### 9.5 Booting from SD is not a complete SD OS installation

The SD contains separate original-compatible and experimental boot artifacts, with test versions of the device tree kept in separate directories. Its config passes the original internal boot/root UUIDs. In the latest test the running Linux kernel is `7.1.3-msm89x7-tabpower`, but `/` and `/boot` are still mounted from the internal `loop0p2` and `loop0p1`. The card is **not** an independent full copy or clone of the operating system. The device tree and kernel can be updated on the SD; installed userspace packages and module trees are shared on internal storage.

This distinction affects rollback:
- A bad SD kernel or DTB can be bypassed by powering off and booting without the experimental card, using the known-good internal boot files already verified.
- A bad userspace package, shared root corruption or overwritten internal boot file will **not** automatically be undone by removing the SD.
- An external backup of critical root configuration/data and a tested rescue route are still required.
- Never replace the existing internal metadata just to make the experimental name global.

The successful experimental boot was repeated, and a later normal shutdown/restart again returned the suffixed kernel. That is useful validation of the boot path; it is not a long-duration boot reliability qualification.

## 10. Power driver V3

### 10.1 Validate thermistor channel on the real device

With the experimental kernel active, IIO enumeration showed the newly added `in_voltage_bat_therm_label:bat_therm` and corresponding processed input. The first stable readings were 197–198, interpreted according to the patched thermistor-voltage scale as mV. Charger temperature was 24.186 °C and die temperature 27.433 °C at one matching observation. All three represent different sensors/locations.

The working V2 was first rebuilt with vermagic `7.1.3-msm89x7-tabpower`, transferred and manually loaded. It continued reporting voltage/current/USB without obvious regression. The new thermistor channel existed independently.

### 10.2 DT consumer and V3 integration

Patch `03-tabserver-power-consumer.patch` added a board-specific platform node to `sdm429-lenovo-tbx505x.dts` and included the IIO ADC constants:

```dts
tabserver-power {
    compatible = "lenovo,tbx505x-tabserver-power";
    io-channels = <&pmi632_adc ADC5_BAT_THERM_100K_PU>;
    io-channel-names = "bat_therm";
};
```

This avoids hardcoding an IIO device index in the actual driver. V3 was converted to a platform driver bound by the compatible string, obtained the thermistor channel through the IIO consumer interface, applied an interpolated lookup table, and published `POWER_SUPPLY_TEMP` (tenths of a degree Celsius). The generated lookup table values (mV, descending) were:

```text
1337, 1211, 1079, 946, 819, 700, 593, 499, 418, 349,
292, 243, 203, 170, 143, 121, 102, 87, 74, 63,
54, 47, 40, 35, 31, 27, 24, 21, 18
```

This is the provisional conversion table actually generated; the exact temperature-axis mapping/calibration should be reviewed in source before changing it. A plausible ambient reading alone is not validation across the full temperature range.

V3 compiled at 15:07:53 (292.0 KiB). Both new DTB and module checksums matched after transfer. The microSD was updated to the new DTB and rebooted; the live `/proc/device-tree/tabserver-power` node exposed the compatible and channel properties, proving that the intended DT was loaded. V3 loaded, reported version 3.0, and dmesg logged the new driver initialization.

The initial V3 uevent included Charging, voltage 3.866269 V, current +113.220 mA and TEMP=209 (20.9 °C). A 92-second continuous run observed roughly 3.855–3.873 V, +55.5 to +127.6 mA, estimated temperature 20.9–21.1 °C and battery power +0.215 to +0.494 W. This supports repeatable thermal reporting at ambient conditions; it does not qualify thermal protection.

---

## 11. V4 estimation research, combined driver and validation

### 11.1 Original battery profiles rather than generic assumptions

The stock Android DT yielded ATL battery profile V1 and V2 curves. Each had 56 SOC rows, with V1 providing 5 temperature columns (0, 10, 25, 40, 50 °C; 280 entries) and V2 providing 6 (-10, 0, 10, 25, 40, 50 °C; 336 entries). We generated `v4-dev/battery_profile.h` with the original curve data and an assumed design capacity 4,850,000 µAh.

Representative 25 °C values:

| SOC | Stock V1 OCV | Stock V2 OCV |
|---:|---:|---:|
| 100% | 4.3818 V | 4.3780 V |
| 90% | 4.2674 V | 4.2521 V |
| 80% | 4.1515 V | 4.1381 V |
| 70% | 4.0470 V | 4.0349 V |
| 60% | 3.9614 V | 3.9450 V |
| 50% | 3.8670 V | 3.8523 V |
| 40% | 3.8279 V | 3.8072 V |
| 30% | 3.8032 V | 3.7754 V |
| 20% | 3.7701 V | 3.7404 V |
| 10% | 3.7072 V | 3.6880 V |
| 0% | 3.0000 V | 3.0182 V |

OCV means open-circuit voltage, not a commanded charging voltage. These are profile data, **not recommended voltage limits, cutoff targets or instructions to discharge a battery to these endpoints**. We must not intentionally deep-discharge the cell to validate the table. The charger register's observed float configuration is separate from the SOC table.

### 11.2 Failed raw voltage-only estimator

Host prototype `v4-prototype.py` sampled the running V3 driver over SSH and used voltage-derived SOC. The 60-second test saved `v4-telemetry-20270101-152229.csv` (30 samples). While charging, derived SOC was about 46.5–51.9%. Unplugging the charger dropped battery terminal voltage into the 3.665–3.694 V range and produced estimates as low as 5.5%. Reconnecting brought the estimate back near 50% within seconds.

A real 4850 mAh battery cannot lose and regain that fraction of its capacity in a few seconds at the recorded currents. This was a model failure caused by terminal-voltage/load dependence, not actual instantaneous loss of charge.

### 11.3 First-order load correction and integration

Offline `v4-analysis.py` estimated effective resistance from the voltage/current transition, 0.3784 Ω. With current positive into the battery:

```text
Estimated open-circuit voltage ~= V_terminal - I_battery * R_effective
```

When charging is positive, correction subtracts the estimated rise; when discharging is negative, it adds the estimated sag. The correction narrowed most estimated samples to roughly 38–48%; a reconnection transient still produced 29% at one point. The effective resistance lumps together dynamic behavior and measurement timing. It is **not** a calibrated electrochemical impedance or a reliable standalone battery-health metric.

A second host prototype `v4-coulomb.py` combined an initial corrected estimate (median of startup observations) with numerical charge integration:

```text
Change in charge (mAh) = integral of signed current (mA) over time (hours)
SOC (%) = 100 * estimated remaining charge / assumed full capacity
```

The offline demonstration initialized at 43.669%; it ended at 43.650% with net integrated charge approximately -0.949 mAh. This was consistent with the small amount of charge expected to move during the brief experiment.

This algorithm trades instantaneous voltage sensitivity for slower error accumulation. Its absolute estimate may drift due to current offset, invalid samples, sleep/gaps, aged capacity and initial OCV uncertainty. Thus stable-looking telemetry is not proof of true SOC.

### 11.4 Versioning policy change

The operator requested that we stop releasing a new major version for every small feature. V4 became a combined development cycle with iterative 4.x builds, tests and a later consolidated release. V4.1 refers to the SOC proof-of-concept activity, not a separately demonstrated deployed production driver. V4.2 is the combined module that actually compiled, loaded and passed the initial regression test.

### 11.5 V4.2 combined implementation

Patch `04-tabserver-power-adc.patch` extended the DT consumer with five named IIO channels: `bat_therm`, `usb_voltage`, `usb_current`, `battery_voltage`, and `charger_temp`. The original V3 code was copied as `v4-dev/tabserver_power_v3_base.c`. A controlled scripted edit produced `v4-dev/tabserver_power.c` with `battery_profile.h`, timekeeping, charge-estimation logic and expanded charger diagnostics. The board DTB and module both built successfully at 15:36:37. The V4.2 module was 320.5 KiB, version 4.2, correct suffixed vermagic.

After its DTB was placed on the SD and booted, the live channel-name property returned all five names. Loading the module exposed:

| Battery sysfs property | Recorded V4.2 snapshot |
|---|---:|
| Status | Charging |
| Voltage now | 3,882,618 µV = 3.882618 V |
| Current now | +111,389 µA = +111.389 mA |
| Power now | 432,480 µW = 0.432480 W |
| Charge full design | 4,850,000 µAh (4850 mAh design, not measured health) |
| Constant charge current | 1,000,000 µA configured |
| Constant charge voltage | 4,350,000 µV configured |
| Temp | 215 = estimated 21.5 °C |

| USB sysfs property | Recorded V4.2 snapshot |
|---|---:|
| Online | 1 |
| Voltage now | 4.618336 V |
| Current now | Estimated 500.378 mA |
| Power now | Estimated 2.309932 W |
| Input current limit | 500,000 µA |
| USB type | SDP (selected among reported types) |

Custom read-only diagnostics are located at:

```text
/sys/bus/platform/devices/tabserver-power/diagnostics
```

Attributes include `soc_estimate_centipercent`, `charge_estimate_uah`, independent battery ADC (µV), charger temperature (m°C), programmed/settled USB input-current limit (µA), raw APSD status/result and raw AICL status. Initially SOC/charge were -1 (not initialized); after accumulating samples they became approximately 4491 centipercent (44.91%) and 2,178,373 µAh. Both programmed and settled input current were 500,000 µA. Raw APSD status 17, result 1 and AICL status 65 were recorded. A precise interpretation of every AICL/status bit is not established.

The SOC estimate was intentionally kept in experimental diagnostics, rather than exposing a verified standard `capacity` that a desktop component or system power policy might consume prematurely.

### 11.6 Latest V4.2 validation: unplug/replug

At ~15:44:54 to 15:45:52, V4.2 passed a 20-sample three-second cable transition test. Selected real samples:

| Time IST | Status | V | Signed mA | Estimated SOC |
|---|---|---:|---:|---:|
| 15:45:00 | Charging | 3.8838 | +132.1 | 45.00% |
| 15:45:06 | Charging | 3.8750 | +61.3 | 45.01% |
| 15:45:09 | Discharging | 3.7030 | -410.2 | 45.01% |
| 15:45:18 | Discharging | 3.6864 | -482.0 | 44.98% |
| 15:45:21 | Discharging | 3.6878 | -411.7 | 44.98% |
| 15:45:24 | Charging | 3.8727 | +113.2 | 44.97% |
| 15:45:36 | Charging | 3.8799 | +129.7 | 44.98% |
| 15:45:52 | Charging | 3.8811 | +129.1 | 44.99% |

Voltage sagged by ~0.19 V, current reversed, and the integrated estimate remained stable within 0.04 percentage point at the recorded precision. Compare that to the raw voltage-only prototype's approximately 5.5–51.9% swing.

**Interpretation:** this is a pass for short-term estimator continuity and direction of charge, not a pass for absolute accuracy, full/empty synchronization, temperature extremes, or remaining-runtime prediction. A long-duration log and calibrated current/capacity reference are required.

### 11.7 Reboot limitation

The module was manually loaded, not installed into an automatic module/service policy. After the subsequent shutdown/restart and at the latest network/graphics checkpoint, `lsmod | grep tabserver_power` gave no output and `/sys/class/power_supply/` was empty. The underlying IIO ADC remained available (battery sense voltage 3,875,019 µV). Thus the previous 45% value is a historical estimate, **not the current live battery percentage**. The V4.2 artifacts and DTB remain available for future testing; the module should be deliberately loaded and observed again rather than assumed active.


## 12. USB charging limitations and proposed protection

### 12.1 What the slow charge actually means

The tablet's previous wall/laptop tests showed input power and battery power are different measurements. V4.2 gave an example of 4.618 V at estimated 500.378 mA entering the device (2.31 W), with 3.883 V at +111.389 mA entering the battery (0.43 W). The difference (~1.88 W in this snapshot) includes the running system, conversion losses and non-simultaneous measurement/scale error. It is not an accurate independent measurement of the SoC power consumption.

At an off-charger sample, -410 mA around 3.7 V corresponds to roughly 1.5 W drawn from the battery. This is why using only the USB voltage or plotting raw battery terminal voltage is insufficient to determine whether the battery gains charge. In the charging snapshot, signed net battery current was positive, but the rate was very small relative to a nominal 4850 mAh pack.

The charger-limit registers reported 500 mA programmed and settled input limit, 1 A configured charge current and 4.35 V configured float voltage. These are decoded observations of hardware configuration, **not setpoints that our driver programmed or values verified safe for this cell**. The current reaching the cell was far lower than the configured fast-charge limit.

SDP charger detection and the 500 mA limit are consistent with a basic USB-source classification. Wall-charger or cable behavior, USB data-line/charger detection, automatic input-current limitation, bootloader charge configuration, possible absent software negotiation and voltage drop are all plausible contributors. It is not established whether a different charger or hardware enablement would increase current safely. We did not have a calibrated external inline power meter, and source type was not recorded consistently for every measurement. Do not conclude that a negotiation bug is the sole cause.

### 12.2 User-requested charging health policy

The requested future policy includes stopping or reducing charging near a configurable SOC (for instance 85%), warning at configured ranges, protecting battery health, and making the dashboard/LED reflect status. We agreed these belong on the roadmap, not in the present read-only driver.

Acceptance gates prior to any active charging-control implementation:

- Establish trustworthy cell identification, thermistor reading and current calibration, and review authoritative hardware/stock charger behavior.
- Identify supported, documented control interfaces and constraints; do not infer safe charging writes from a register address alone.
- Preserve hardware protection and any existing autonomous charger mechanisms. Verify their behavior rather than assuming the bootloader/PMIC handles every safety scenario.
- Treat missing, stale, inconsistent or out-of-range telemetry as a fault. Never issue an unvalidated charge-increasing command on uncertainty.
- Use a tested control path independent of the GUI and management backend. Define hysteresis, authorization, conservative fallback and recovery on daemon crash.
- Validate source/cable changes and relevant failure modes under supervised conditions, with actual behavior measured.
- Before treating the old battery as a UPS or leaving the appliance unattended, establish suitability and physical condition through appropriate inspection and tests; do not rely solely on this experimental software.

The current module contains no new PMIC charger-register writes, has no charge-limit control, and offers no guaranteed custom thermal protection.

### 12.3 LED indication

A separate experiment inspected `/sys/class/leds/rgb:status`; the test required `multi_index` to be exactly red green. A script temporarily selected the none trigger and varied red/green intensities at a fixed overall brightness, going red → yellow → green → yellow → red for three cycles. It saved the old brightness, trigger and intensities and attempted to restore them on exit. The command completed without error in the transcript; the final visual color fidelity was not quantified.

This is a two-channel LED, despite the `rgb` class name; a true blue component is not established. A future SOC indicator could map a trustworthy percentage across red/yellow/green, using discrete warning states if preferred. The LED is optional and must not imply accurate charge level while SOC is unavailable. The feature is not permanently deployed.

## 13. Other hardware tests and system warnings

### 13.1 Hardware inventory and specific evidence

| Component | Runtime result | Interpretation |
|---|---|---|
| Basic display | Console/debug shell renders | Bootloader framebuffer sufficient for basic graphics, not accelerated display |
| Touchscreen | Goodix 9111, event4 observed | Kernel initialized input device; touch input was detected; GUI touch integration untested |
| Power / volume keys | PM8941 pwrkey/resin and gpio-keys inputs | Linux input nodes present; exact mappings/long-press policy untested |
| Hall sensor | gpio-hall-sensor switch, event2 | Detected; magnet/dock transition not explicitly tested |
| Vibrator | pm8xxx_vib_ffmemless, event5 | Physical vibration confirmed by operator |
| Accelerometer | qcom-smgr-accel, IIO device2 | Live changing X/Y/Z data captured during rotation |
| Bluetooth | hci0, Qualcomm controller | Powered and LE device discovery demonstrated |
| WLAN | wcn36xx, 5 GHz association | Operational and reconnection tested |
| USB gadget | usb0, 172.16.42.1 | Emergency SSH verified independent of Wi-Fi |
| SD card | mmc1, 29.3 GiB SDHC | Detected and experimental boot successful |
| Audio | Only /dev/snd/timer, no cards/PCM | No usable ALSA card currently; no audio playback or mic test succeeded |
| Cameras | No /dev/video* or /dev/media* | No usable capture device currently |
| Video codec | qcom-venus probe failed | Missing reserved-memory/firmware path; not proof of camera failure's sole cause |
| Native GPU | No render node, native DT disabled | No native GPU acceleration currently exposed |
| Dock | Contacts physically known | Power-source discrimination, pinout and docking mode unverified |
| Modem / GPS / OTG | Not established | Out of current essential scope |

### 13.2 Vibration

Installed a removable APK virtual package `.tabserver-hwtest` with linuxconsoletools. It downloaded ~1127 KiB, adding ~3354 KiB footprint, including SDL compatibility. The package trigger rebuilt the normal internal initramfs and copied the distribution's DTBs/extlinux configuration to `/boot`. This illustrates why installing packages during an experimental kernel session can modify internal boot artifacts, even when the package is unrelated to booting.

`fftest /dev/input/event5` successfully opened the detected vibrator. Periodic sinusoidal, strong rumble and weak rumble were accepted; constant force, spring and damper uploads returned Invalid argument. Choosing nonexistent effects returned No such effect. The operator confirmed that the tablet physically vibrated. This is correct behavior for a simple haptic motor, not a force-feedback joystick. Future haptic tests must resolve the event device by name rather than hardcode event5.

### 13.3 Accelerometer

An initial script attempted `in_accel_x_raw`, etc.; it printed timestamps but no values. The driver uses an IIO **buffered** interface, not those direct raw sysfs attributes. The actual device exposes scan elements for x/y/z and timestamp, sampling frequency 200 and scale 0.000015258. Each axis scan type was little-endian signed 32-bit (`le:s32/32>>0`).

A corrected buffered read enabled the relevant channels, decoded the byte stream and multiplied by scale. Rotating the tablet yielded changing axis values, for example approximately y=8.026, z=-3.915 in an early sample, z=-12.821 under motion, and x=7.997 in another orientation. This is a functional movement/orientation test; calibration, mount matrix and precise physical accuracy were not validated. Avoid leaving high-rate sensor buffers running unnecessarily on a low-power server.

### 13.4 Bluetooth

Installed `.tabserver-bttest` with BlueZ 5.88-r0 and its systemd/NetworkManager integration (~3372 KiB added). The Bluetooth service warned that unit files had changed; daemon-reload then start resolved that. `systemctl is-active bluetooth` returned active; `bluetoothctl show` showed Powered=yes, central/peripheral roles and one controller. The first 15-second scan returned no devices and a subsequent scan-off failed (the timed discovery may already have stopped). A later 30-second scan discovered a nearby Atomberg BLE device. This proves radio discovery, not pairing, audio, file transfer or stability under heavy Wi-Fi use.

### 13.5 Console prompt and failed services

The local screen repeatedly printed `tabserver login`. During package/service reloads it also showed systemd messages about an unsupported BPF filesystem restriction and NetworkManager's initrd generator. We inspected the actual service: `getty@tty1.service` was active/running, NRestarts=0, ExecMainStatus=0, and its journal contained only the boot-time start. Thus repeated prompts were **not proven to be getty restarting**. A terminal/input/console redraw interaction remains possible; GUI installation will not automatically prove it resolved.

Two persistent failed services appeared both before and after later tests:

| Service | Recorded reason | Future action |
|---|---|---|
| qbootctl.service | No slots found, is this an A/B device? | Consistent with apparent non-A/B layout; confirm before changing unit policy |
| rmtfs.service | Failed to get rprocfd, repeated restarts, start-limit-hit | Investigate remoteproc/modem dependencies; do not delete modem firmware or blindly mask |

Other warnings were observed: CPU4 failed to boot (-22) on the shared platform, PSCI cpuidle initialization failure, missing mailbox properties, Goodix dummy AVDD28 regulator, Venus missing reserved memory/firmware, missing model-specific sensor registry firmware followed by successful fallback, Q6 handover duplicate, no detected QRTR modem, Avahi NSS warning, and systemd BPF filesystem LSM restriction unsupported. The NetworkManager generator exited 1 at boot/reload; dbus-broker denied a ReloadConfig request in one log. A journal rotation failure followed a time jump. These require triage; they are not automatically fatal and the live Wi-Fi/USB, sensors and SSH tests still passed. The 4-core Snapdragon model means the CPU4 warning should not be interpreted as loss of a fifth advertised core.

No service was disabled merely to make the failure list empty. Missing media/remoteproc/functionality should remain tracked until known to be irrelevant or fixed.

---

## 14. Permanent network infrastructure

### 14.1 Why establish this before more drivers

The earlier Wi-Fi loss interrupted file transfer; future DNS and dashboards depend on reaching a stable address. The project therefore paused V4.3 and established a permanent local identity with a physically separate rescue path.

| Item | Current confirmed setting |
|---|---|
| Hostname | tabserver |
| LAN IPv4 | 192.168.29.85/24 |
| Router, default gateway and DHCP authority | 192.168.29.1 |
| Wi-Fi device | wlan0, managed by NetworkManager |
| Wi-Fi MAC | Existing MAC explicitly configured in its saved home profile and matched router reservation (full value omitted) |
| Tablet USB gadget | usb0, 172.16.42.1/16, unmanaged by NetworkManager |
| Observed laptop USB peer | 172.16.42.2/24 |
| SSH | TCP port 22; demonstrated over both routes |
| Optional local DNS hostname | tabserver.local, not validated |
| Future dashboard | Port 8080 proposed, not running |
| Future DNS filter | TCP/UDP 53, not running |

An initially empty `802-11-wireless.cloned-mac-address` setting did not explicitly pin a profile MAC. The already observed home-network MAC was chosen (rather than changing to another address) and saved in that specific connection profile. This is not a global change to MAC randomization.

The operator first opened the router's DHCP Vendor Class configuration, which manages class-specific lease ranges rather than device reservations. We closed it without saving and used Jio's LAN IPv4 Reserved IPs page. The screenshot confirmed an entry for tabserver, 192.168.29.85 and the matching MAC. No router DNS, global DHCP authority, firewall or WAN port-forwarding setting was changed.

### 14.2 Isolation and reconnection test

1. Opened a second laptop SSH session directly to tablet USB IP 172.16.42.1.
2. Confirmed the persistent Wi-Fi MAC configuration.
3. Deactivated the active Wi-Fi connection from the USB session, then reactivated it.
4. Verified WLAN returned to UP at 192.168.29.85/24, with the same MAC and DHCP default route via 192.168.29.1.
5. Closed the USB session and successfully logged in via the reserved Wi-Fi IP at port 22.

This proves reconnection and the independent rescue session during WLAN failure. A longer-term test across lease expiry, router reboot/replacement and multiple tablet power cycles is still desirable. IPv6 was previously assigned; stable IPv6 identity and IPv6 DNS advertisement/handling remain unconfigured.

### 14.3 DNS failover design — planned only

Keep router DHCP authoritative initially. Test a DNS service on one client before advertising it to the whole household. The tablet should have an upstream resolver path that does not depend on its own failed DNS process or create a tablet→router→tablet forwarding loop. Administration must work by numeric IP even if name resolution fails.

| Failure | Proposed response |
|---|---|
| DNS service process exits | systemd restart policy with limits |
| Process alive but queries fail | Independent DNS health test and alert |
| Router points at failed tablet DNS | Manually revert verified router DNS configuration; document client recovery |
| Wi-Fi inaccessible | USB SSH; already validated |
| Whole tablet off | Router-independent fallback or a second DNS server on another device |
| Filtering consistency vs availability | Decide explicit policy; public secondary DNS may be used even while Pi-hole works |

A second public resolver advertised alongside Pi-hole is not guaranteed to be strictly failover-only; clients may bypass filtering. True automatic filtered redundancy generally needs another independently available filtering resolver or verified router failover capability. No DNS changes were made, and neither Pi-hole nor a fallback service is deployed. Router support must be verified before any global change.

## 15. Display and graphical environment investigation

### 15.1 Current runtime measurements

The system was rebooted and the experimental kernel confirmed active. At the final checkpoint there is no GUI compositor or desktop installed. Memory was measured at 1,933 MiB total, 120 MiB used, 1,688 MiB free, 1,602 MiB available (Linux memory accounting categories), with 2,899 MiB swap and no swap use. This is a measured idle baseline, not the expected total once a browser, DNS and sync are running.

| Runtime inspection | Result |
|---|---|
| /dev/fb0 | Present, root:video |
| /dev/dri/ | card0 only; no renderD* node observed |
| /proc/fb | 0 simpledrmdrmfb |
| card0 connector | card0-Unknown-1, connected, 800x1280 |
| card0 device driver | /sys/bus/platform/drivers/simple-framebuffer |
| /sys/class/backlight | No readable brightness entries found |
| dmesg | simpledrm initialized at ~0.70s; fb0 established ~0.75s |
| Touch | Goodix input driver initialized |
| Native MSM DRM module | Installed, not in the loaded-module list |
| Logind | seat0 exists; session listing not successfully collected |
| User groups | wheel, netdev, plugdev, own group; no video group listed |

SimpleDRM exposes the framebuffer configured by firmware/bootloader. Linux can draw pixels on it, but that does not supply native Qualcomm DSI modesetting, panel power/brightness management or Adreno acceleration. The observed 800x1280 is portrait orientation, consistent with previous physical observations.

### 15.2 New final evidence: native display DT disabled

The final command output is the most useful graphics finding. The native MSM DRM module exists at:

```text
/lib/modules/7.1.3-msm89x7-tabpower/kernel/drivers/gpu/drm/msm/msm.ko.zst
```

`modinfo` identifies it as an in-tree GPL MSM DRM driver, dependent on `drm_exec`, `drm_gpuvm`, `gpu-sched`, `mdt_loader`, `ubwc_config`, and `drm_display_helper`. The existence of module aliases for Qualcomm Adreno/MDP does not prove any of the device's hardware is initialized.

| Live DT node under /soc@0 | Compatible | Status |
|---|---|---|
| display-subsystem@1a00000 | qcom,mdss | **disabled** |
| .../dsi@1a94000 | qcom,mdss-dsi-ctrl | **disabled** |
| .../dsi@1a96000 | qcom,mdss-dsi-ctrl | **disabled** |
| .../display-controller@1a01000 | qcom,msm8937-mdp5; qcom,mdp5 | No explicit status (child of disabled parent) |
| gpu@1c00000 | qcom,adreno-505.0; qcom,adreno | **disabled** |
| /thermal-zones/gpu-thermal | — | No explicit status |

This establishes a disabled native device-tree path, not merely a missing kernel module. A child with no status property under a disabled parent is not proof of an operating display engine. No board-specific panel/backlight node was found by the current targeted name search; that search is not exhaustive. The panel identity previously reported by lk2nd gives a research starting point. Do not simply flip every status to okay or load the module expecting an automatic native display; clocks, regulators, interconnects, PHYs, panel timings/commands, firmware and board connections need model-specific verification.

A typo (`ginctl list-sessions`) resulted in command not found, so the logind session result is missing. The correct `loginctl list-seats` did show seat0. Membership in the video group should not be changed blindly; a properly configured logind seat can grant DRM/input access to an authorized active session. That behavior is still to be tested here.

### 15.3 GUI package availability

No cage, weston, sway, Xorg, Xwayland, startxfce4, firefox or chromium executable was present. Package catalog checks showed:

| Package / option | Available version or observation |
|---|---|
| weston | 16.0.0-r1 |
| weston-backend-drm | 16.0.0-r1 |
| weston-shell-desktop, weston-shell-kiosk | 16.0.0-r1 |
| weston-clients, weston-terminal | 16.0.0-r1 |
| postmarketos-ui-weston | 7-r1 |
| cage | 0.3.1-r0 |
| xfce4 | 4.20-r0 |
| mesa | 26.3.3-r1 already installed |
| xorg-server | 26.1.0-r0 and Nura systemd repository build |

Catalog availability is not an installation, dependency-size estimate, successful compositor startup or confirmation of GPU support. We stopped here, before package installation or native graphics activation.

### 15.4 Revised GUI strategy

A full GNOME/KDE desktop is unnecessary for the server's central goal. XFCE/LXQt could be considered if a general desktop is wanted. A kiosk compositor plus a local dashboard is the more focused architecture.

- **First experiment:** Weston DRM backend with Pixman CPU/software renderer, as an isolated, manually startable test against SimpleDRM. Verify compatible display output, input sessions, orientation, touch, memory and CPU. The compositor may still fail because of SimpleDRM capabilities or seat setup; success is not assumed.
- **Fallback:** Investigate another supported lightweight stack, or keep only the console and remote web dashboard if the local display is too expensive to run.
- **Longer term:** Study the exact panel DT, Qualcomm DSI/GPU dependencies and known upstream board work. Test each native driver change with a separate microSD DTB and known-good rollback, never at the cost of SSH availability.
- **Final appliance UI:** Start a local kiosk application against a shared backend. The loopback dashboard should work without external DNS, and remote UI should be authenticated. The screen must blank without putting the entire server to sleep. Kernel backlight/DPMS, touch-to-wake and orientation controls are not yet established.

The important design principle is to develop our own **dashboard**, not an entire windowing system. A browser-based view is a candidate, not a commitment to a heavy browser; resource use must be benchmarked. A native GTK application is another candidate if a browser cannot fit the resource budget.

---

## 16. Project architecture and development regulations

### 16.1 Headless-first appliance

```text
 Local display / kiosk     Remote laptop and phone
         |                         |
         +------ management API ---+
                    |
       telemetry / configuration / authorized actions
                    |
   +----------------+----------------+----------------+
   |                |                |                |
 power manager   network/service   storage/health   optional LED
 read-only now    supervision       logging         indication
   |                |                |                |
   +--------- Nura Linux / systemd / kernel ----------+
                    |
           hardware and existing drivers

 Independent access paths: LAN numeric IP, USB SSH, local console
 Known-good internal boot   |   separate experimental SD boot
```

This is a proposed architecture, not installed services. Existing Linux components should perform the functions they already support (NetworkManager, systemd, kernel power_supply/IIO, logind). The custom backend should provide coherent telemetry, explicit units, validity and timestamps, then narrowly scoped actions. Do not make the API a remote root shell.

### 16.2 Data and control contracts

| Layer | Responsibility | Must not depend on |
|---|---|---|
| Kernel / driver | Accurate low-level readouts, validated hardware controls | Dashboard / browser |
| Power policy (future) | Safety state, configured charge limits, fault handling | GUI or DNS |
| Service monitoring | Independent process/functional health checks, alert state | Remote browser |
| Local API | Expose read-only status by default; authenticate control actions | WAN connectivity |
| Dashboard | Presentation and authorized requested actions | Direct privileged register access |
| Storage/logging | Bounded telemetry retention, reliable writes, backups | GUI uptime |
| Emergency management | USB SSH, numeric-IP SSH, console, boot fallback | Custom API and Pi-hole |

A practical telemetry contract should carry explicit SI units and whether a field is raw, decoded, calibrated, estimated or missing. Treat SOC=-1 as unavailable, not zero. Represent stale samples explicitly and debounce transitions. Keep the historic SOC state separate from an estimated full-capacity model; do not fabricate an exact charge level or runtime.

Critical network and service settings should remain on internal storage; expandable data/log retention can use TABDATA after mounting and permissions/storage-failure behavior are defined. Prefer a bounded log schema over indefinite writes to either eMMC or microSD.

### 16.3 Engineering regulations agreed or proposed for adoption

1. **Recoverability first.** Make small, reversible changes. Know exact target device/path before any write, especially physical storage. Keep validated rollback artifacts.
2. **Read before writing.** Inspect the source, stock device tree, live bindings and actual state. No undocumented PMIC writes, force-load, bootloader relock or arbitrary partition erasures.
3. **Evidence-driven reporting.** A process completion message is not proof of a build, file, loaded DT or functioning peripheral. Inspect artifacts and verify outcomes on the target.
4. **No circular dependencies.** DNS failure must not block SSH; GUI failure must not disable charge safety; logging failure should not stop essential recovery.
5. **Isolate experimental variants.** Match kernel, DTB, initramfs and module release. New versions must not replace known-good internal files by accident.
6. **No sensor-based policy on unvalidated data.** Keep read-only telemetry distinct from control, expose validity, calibrate and review safety limits before enabling policy.
7. **Reuse existing software first.** Maintain device-specific code only where needed. Prefer known compositor/service tools over new display stacks, init systems or DNS servers.
8. **Batch developmental releases.** Use 4.x iterations for feature groups and regressions, then consolidate a stable release only after testing. Future major names remain proposals.
9. **Resource discipline.** Measure actual RAM, CPU, power, storage and boot time. Benchmark package footprint and log retention before installing large stacks.
10. **Network security.** LAN-only by default; key-based SSH after validation, independent emergency access, least privileges, authenticated dashboard, no unsolicited WAN port forwarding.
11. **Backup policy.** Selective partition and boot backups are not root/user-data backups; maintain independent copies and test restores. Do not publicly commit device-private binaries or credentials.
12. **Operator workflow.** Label laptop vs tablet vs pmbootstrap chroot commands; split sudo commands into their own blocks or authenticate separately, never interleave password prompts with pasted loops/heredocs. Avoid unreviewed pasted prompts/output.
13. **Stop at checkpoints.** When a requested investigation is paused, do not implement additional changes. Record precisely what is known, unknown and installed.

Proposed service names such as tabserver-power, tabserver-api, tabserver-dashboard, tabserver-monitor, tabserver-led and tabserver-recovery are logical boundaries only. Use distribution tools where sufficient rather than creating redundant daemons. Only the custom kernel module named tabserver_power has been built/tested; the rest are not deployed.

## 17. Mistakes and lessons learned

This register records both command mistakes and mistaken hypotheses. It distinguishes actual failures from benign warnings.

| Incident | Cause / evidence | Resolution or lesson |
|---|---|---|
| npm npx cache removal refused | Entire-cache deletion requires force | Inspect cache keys and preserve needed data; no unverified deletion |
| Mocktail removed but 5.3 GiB persisted | App data remained | Uninstall is not a guarantee that private data was removed |
| lk2nd USB / frozen menu | Descriptor read timeout/protocol errors, menu unresponsive | Recovered by restart; precise cause unresolved; avoid repeated blind flashing |
| Stock GPT template differs | Actual device geometry compared against package | Use verified live layout; don't flash a mismatched template |
| First kernel build appeared done | Missing products, wrapper exit 2 | Inspect artifacts and preserve compiler stdout |
| Invalid `--output STDOUT` | Installed CLI rejected literal | Capture build output inside chroot using tee and pipefail |
| OpenSSL missing | Headers installed, executable absent | Install/check CLI separately; successful retry |
| Qualcomm missing prototype warnings | Compiler warnings in source, no fatal error | Do not modify functioning code just to silence unrelated warnings |
| Module.symvers absent after vmlinux | Only built-in symvers generated | Use verified built-in symbols for limited test; establish full metadata when needed |
| Wi-Fi SCP no route | FAILED neighbor entry, no response; recent reboot | USB gadget rescue; fixed stable network identity later |
| pmbootstrap on tablet | Wrong terminal/environment | Compile on laptop in native chroot |
| Probe `insmod` File exists | Already loaded | Unload before reinsert; inspect lsmod |
| `time kmake` failed / wrapper segfault | External time could not invoke a shell function | Correct wrapper, use direct make invocation; distinguish host wrapper failure |
| `[M]` / many module lines mistaken for trouble | Normal build/install work | Verify final exit status/artifacts |
| Package install generated initramfs | Distribution triggers | Beware changes to shared internal /boot; preserve checksums |
| Initramfs with -no-bootdeploy disappeared | Temporary output not retained | Private namespace interception saved it; originals checksum-verified |
| Debug shell boot/continue stalled | Wrong/old kernel displayed; cause not proven | Returned to known-good boot; avoid claiming experiment successful |
| TWRP transient boot failed | USB vanished after transfer | No success proven; stronger SD test path adopted |
| kexec unavailable | Feature disabled in original kernel | Do not install tool expecting missing kernel support to appear |
| SD mount could not look up UUID | Card not yet enumerated | Confirm physical detection, exact UUID and separate laptop/tablet names |
| Raw SOC swings 5–52% | Terminal-voltage load dependence | Corrected OCV seeds + signed-current integration |
| LED only red/green | Actual multi_index has two components | Use available red-yellow-green gradient, not assumed RGB |
| No raw accelerometer samples | Buffered IIO driver | Enable scan elements and read buffer with proper format |
| Invalid force-feedback effects | Motor does not support constant/spring/damper | Test only rumble/periodic accepted effects |
| Bluetooth scan off failure | Discovery state possibly already stopped | Repeat timed discovery; verified one LE device |
| Repeated login assumed restart | getty had zero restarts | Investigate console/tty/input separately |
| Sudo prompts consumed pasted commands | Long block continued through auth prompt; accidental failed attempts | Separate privileged commands, then paste non-root diagnostics |
| DHCP vendor class wrong menu | Addresses classes rather than individual device | Used LAN IPv4 Reserved IPs and verified reconnection |
| GPU assumed missing module | Native module installed, DT nodes disabled | Board-level dependency review needed; not blind activation |
| `ginctl` / pasted prompts | Typos and copied display text | Reissue clean commands; missing logind sessions remain unknown |

Additional shell pitfalls encountered: BusyBox readlink did not accept the two path operands together as used in one check; some copied code incorporated literal prompts or truncated lines; a journal command had a stray leading `o`. These failures concerned invocation, not hardware. Use complete code blocks and explicit terminal labels.

## 18. Artifacts and traceability

The following are observed working paths and hashes. A filename or historical checksum is not a substitute for checking that file still exists and matches today. Build artifacts are private; the report itself excludes credentials and device-specific raw images.

### 18.1 File map

| Path (relative to laptop `~/.local/src/tabserver-power/` unless noted) | Purpose |
|---|---|
| linux-7.1.3-r1/ | Kernel source, now carrying local patches |
| running-kernel.config | Original running configuration copy |
| running-kernel.btf, running-System.map | Original kernel inspection references |
| olive-power.c | Cross-device read-only driver reference; not our actual Lenovo driver |
| stock-dtb/boot.img-000.dts | Decompiled stock DT source examined |
| patches/01-battery-thermal-adc.patch | Thermistor ADC support |
| patches/02-pmi632-battery-thermistor.patch | Enable PMI632 thermistor channel |
| patches/03-tabserver-power-consumer.patch | V3 board IIO consumer |
| patches/04-tabserver-power-adc.patch | V4.2 additional ADC channels |
| v4-prototype.py, v4-analysis.py, v4-coulomb.py | Host-side SOC experiments |
| v4-telemetry-20270101-152229.csv | Raw prototype telemetry |
| v4-dev/battery_profile.h | Generated stock profile lookup data |
| v4-dev/tabserver_power_v3_base.c | V3 source used to derive combined V4.2 |
| v4-dev/tabserver_power.c, Makefile | V4.2 build source |
| rollback/tabserver-boot-known-good.tar.gz | Verified internal boot archive |
| initramfs-tabpower | Captured matched experimental initramfs |
| initramfs-contents.txt | Archive inspection listing |
| tabpower-stage.tar.gz | Experimental stage transferred to tablet |
| tabserver_test.ko; tabserver_power_probe.ko | Test and diagnostic modules |
| tabserver_power*.ko | Distinct experimental versions, on host/target as transferred |
| sdm429-lenovo-tbx505x-v3.dtb | Verified V3 DTB copy |
| Chroot: /home/pmos/tabserver-kbuild/ | Kernel/config/linked output and build logs |
| Chroot: /home/pmos/tabserver-power* | Module source/build directories for each version |
| Chroot: /home/pmos/tabserver-test-stage | Staged release artifacts |
| Tablet: ~/tabpower-test/initrd/initramfs | Captured experimental initramfs |
| Tablet: /lib/modules/7.1.3-msm89x7* | Coexisting original and experimental trees |
| SD boot extlinux config + versioned DTB directories | Experimental boot selection |
| Project repository: 8.md, 9.md, PROJECT_STATUS.md | Earlier operation records |
| Project repository/private backup location: backups/partitions/... | Selective recovery data |

### 18.2 Selected SHA-256 records from supplied output

| Artifact | SHA-256 |
|---|---|
| Stock firmware archive (matching earlier checksum file) | `34b93632b40735ebedf7e9b978e0f48809caeb292b3a042e8870ecef2b3f6bfc` |
| TWRP 3.7.1_12-0 image | `47baeff92ee037e4b6f893248285b807b64c0bb82b3df2c7f8e09b691d0aef50` |
| Lenovo DTBO shim | `a8c77510e05c3e60a89098cf161e15785efd16dd1567c70d161d78ba89ffa981` |
| Original local lk2nd | `e4d1b7831e8948333b23e00283e72dd16def38b13639a37fbded7763555e9b40` |
| running-kernel.config | `1b0eee41ffbf59b12da95e2e692c56f75d1d7ff8e3ecc97df5503f53ee43fd08` |
| running-kernel.btf | `8ebec90af9fcbaa0f7ef98be5362f567f7ae6d341459cd05447c4b257b479d7b` |
| running-System.map | `ab682396452f52e78dec9ba5045fce69af7b861cb73cf022542388f3865512df` |
| tabserver_test.ko | `c4c5cc94b2e30cb59eaccfd727c358c8fd4d7c509b429f64913ec52275a3f291` |
| tabserver_power_probe.ko | `d9971d6617ec4093a9440d45f2cd02aeab82d8bc7d257a8d687035a75a2e1936` |
| V1 tabserver_power.ko | `268e0429584b7aef87fd0575eb566b0d1b356d999c0729c56787473ffd73df0b` |
| V2 tabserver_power_v2.ko | `07b2d1a1bebe13d62b64f87306519de7c0e172080bee2ed63f32be7646802752` |
| 01-battery-thermal-adc.patch | `5750d3f44db1b3d0216ff9e50c786c68a4081ba5d5aa17a5e13753ed4ec6a223` |
| 02-pmi632-battery-thermistor.patch | `e71361efad37e7ba27fc49ce3e7637a2426c9d47b41df9b0d2b22cd1d0ff3491` |
| tabserver-boot-known-good.tar.gz | `c1487009813deebe2fba76cf14e5e40fabc2ef95addbdb79a7e0b9ea97889ec7` |
| tabpower-stage.tar.gz | `a6a81c6f9ab9ff0c3e705b35dc78f6adb4af9b299528205c091283eb9a68086d` |
| initramfs-tabpower | `fbfb43b362c0a8e15b00048e63f2e54491be78965a605e67208545484918259a` |
| V2 rebuilt for tabpower | `1677ebd70de0d695fd82458a34b254adab531ad20f29866308b3a39e4f405dc3` |
| V3 tabserver_power_v3.ko | `f88555832220fa1fac87fb4554043ca6f98a4fde9a5d746cbc0938167fec1d73` |
| V3 sdm429-lenovo-tbx505x-v3.dtb | `9c352a5506b79986167922bd879a5be7c491edaf21cee8c311cc767ab8c1dc40` |

The V4.2 module's vermagic, version and successful runtime load were recorded, but a complete V4.2 transfer checksum and DTB checksum are not present in the supplied transcript. Generate and preserve them later rather than inventing them. The same applies to the two locally generated DT patches. Build logs and artifact hashes should remain traceable to the exact source revision and configuration; the hash list above is a historical manifest, not a newly executed integrity check.

---

## 19. Resume plan and acceptance criteria

### 19.1 Freeze checkpoint — what is true right now

- The device booted successfully after a normal shutdown and is running `7.1.3-msm89x7-tabpower`, with experimental SD boot marker and internal root UUID.
- Reserved Wi-Fi IP and pinned MAC tested; direct USB SSH works.
- `tabserver_power` is not loaded in the latest session, so V4.2 power-supply properties are not currently exposed.
- Native thermistor support remains present in the kernel/DT; the last ADC battery voltage after restart was ~3.875 V. No authoritative live SOC percentage at this checkpoint.
- Internal `/` has ~5.7 GiB available, internal `/boot` ~346.6 MiB available. SD TABDATA is not in service as application storage.
- Basic display driver is SimpleDRM; no backlight interface or render node; the native MDSS/DSI/Adreno device-tree nodes are disabled.
- MSM DRM module packaged; logind seat0 present; Weston and other GUI packages available but not installed.
- qbootctl/rmtfs failures are known baseline issues; other warnings tracked.
- No service deployment, charger policy, GUI setup, native graphics activation or new PMIC control has begun after the latest diagnostics. We are intentionally paused.

### 19.2 Revised roadmap by dependency, not just version number

| Track | Next work | Acceptance gate |
|---|---|---|
| A. Boot/recovery | Preserve current source and SD/internal boot state; confirm checksum manifest; prepare shared-root recovery plan | Verify both boot routes, independent backups and documented recovery limits |
| B. Network base | Validate reservation over reboot/lease renewal; harden SSH/firewall after fallback check | LAN and USB routes independently usable; no DNS dependency |
| C. GUI foundation | First reversible Weston/Pixman experiment; authorized seat/input; then decide on kiosk UI or fallback | Screen renders and touch works; measured RAM/CPU, return to console, SSH remains active |
| D. Native display research | Model panel source, DT dependency graph, backlight, GPU and firmware | Tested one-change-at-a-time SD boot and rollback; no blind node activation |
| E. V4.x power | Resume driver; calibrate/validate model, error states, persistent SOC and sample timestamps; evaluate profile selection | Repeatable samples, current/SOC continuity, sane reboot behavior; no inaccurate standard capacity |
| F. Long-term power | Observe charger negotiation/limits and battery thermal behavior with appropriate references/instruments | Independently verified hardware behavior and validated conservative policy before any write path |
| G. Backend / UI contract | Build read-only API with validity, logging and configuration; independently supervised | GUI/API failure doesn't interrupt base services; authorized operations scope tested |
| H. Storage | Mount TABDATA safely with documented automount/failure handling and backups | SD failure does not lose critical eMMC config or lock out management |
| I. Service deployment | Trial DNS on a single device, then sync and notifications; plan failover | Service-specific restart/health checks, DNS bypass/recovery confirmed before household rollout |
| J. Appliance qualification | Integration, power-loss recovery, watchdog if supported, thermal and resource soak testing | Documented observed uptime and recoverability; conditional decision about unattended use |

The operator asked to build foundational components early and make them interconnected only where needed. Therefore it is not mandatory to finish every battery feature before making a GUI prototype. Conversely, GUI success must not become a reason to implement unsafe charger writes. V4.3 is an explicitly future iteration and its exact feature list will be finalized before coding.

### 19.3 Start-of-session diagnostic checklist (read-only, no sudo)

These commands are safe inspection examples for the next development session. Run in the tablet's SSH shell, not the laptop or build chroot. Nothing should be executed merely because this report exists.

```sh
uname -r
cat /proc/cmdline
uptime
ip -4 -br addr
ip -4 route
nmcli device status
df -h / /boot
lsmod | grep tabserver_power
ls /sys/class/power_supply/
grep -H . /sys/bus/iio/devices/iio:device*/in_voltage_vbat_sns_input 2>/dev/null
ls -l /dev/dri /dev/fb0 2>/dev/null
loginctl list-seats
loginctl list-sessions
systemctl --failed --no-pager
```

Keep direct access notes: LAN `ssh tappu@192.168.29.85`; USB `ssh tappu@172.16.42.1` when the gadget cable and laptop interface are active. IP access does not require the planned DNS service. Before deliberate WLAN disruption, confirm USB SSH independently. For an actual reboot or package install, use a separate command block with authentication, review the expected side effects and maintain original boot checksums.

### 19.4 Outstanding release criteria (not checked off)

- [ ] Preserve V4.2 DTB/module/source/patch hashes and exact test data.
- [ ] Validate physical battery condition, actual pack profile and measurement calibration.
- [ ] Implement persistent valid SOC state with reset/recovery and drift tests; don't assume an old pack retains its design capacity.
- [ ] Verify safe charging behavior, charger/cable limitations and hardware controls; only then design an actively bounded charge policy.
- [ ] Establish independent system safety alerts and behavior with no data or failed processes.
- [ ] Prototype GUI with known-good fallback; resolve graphics/brightness and repeated login output carefully.
- [ ] Confirm reserved IP after further boots; test router DNS-recovery procedure before advertising tablet DNS.
- [ ] Establish trustworthy SSH authentication, firewall and service least privilege; review exposed earlier password and rotate if not already done.
- [ ] Establish SD data mounting, bounded writes, state persistence and independent backup/restore tests.
- [ ] Deploy DNS/file sync/notifications incrementally with tested recovery.
- [ ] Investigate watchdog support and automatic power-on after complete loss of power, if hardware permits. Software cannot restart a fully powered-off device by itself.
- [ ] Complete long-duration battery/temperature/power and server reliability qualification.

No production-ready or fully autonomous appliance claim is warranted yet. The successful work is a native Linux research platform with a substantial, validated read-only telemetry foundation and reversible experimental boot.

## 20. References and evidence scope

### Project records

- `PROJECT_STATUS.md` — original goals, Android diagnostics, firmware verification and early decisions.
- `8.md` — recovery, physical partition map, selective backups and GPT comparison.
- `9.md` — pmbootstrap initialization/build, exact DTBO/lk2nd artifacts, installation preparation and failed lk2nd USB access.
- `backup_partitions.sh` — earlier selective backup workflow.
- Supplied terminal transcripts in this conversation and local pasted-log files, especially the toolchain/configuration, stock DT profile, module packaging and V2 source logs.
- Operator-provided screenshots: initramfs debug shell; repeated console login/systemd warning; router DHCP vendor-class form and successful LAN reservation.
- Latest graphics diagnostics supplied immediately before this report (live native display/GPU DT status, module and package catalogs).

### External technical references already identified during development

- [Nura exact-device wiki](https://wiki.nura.eco/wiki/Lenovo_Tab_M10_HD_(lenovo-tbx505x)) and [shared Qualcomm MSM89x7 port](https://wiki.nura.eco/wiki/Qualcomm_MSM89x7_(qcom-msm89x7)).
- [Nura pmbootstrap documentation](https://docs.nura.eco/pmbootstrap/main/installation.html).
- [lk2nd filesystem boot documentation](https://github.com/msm8916-mainline/lk2nd/blob/main/Documentation/boot.md).
- [Model-specific DTBO shim release](https://github.com/barni2000/dtbo-lk2nd/releases/tag/v2025.12.21).
- [TWRP model reference](https://twrp.me/lenovo/lenovo_X505X.html).
- Local olive-power.c reference identified its source family as [Mi 9T mainline Linux](https://github.com/SheroAbi/mi9t-mainline-linux); its behavior was used as a hypothesis and not a substitute for Lenovo's stock data.
- Thermistor ADC patch: [phone-devel v4 1/5, November 2026 archive](https://lore-kernel.gnuweeb.org/phone-devel/20261117-bat-temp-adc-v4-1-14d5d309ebfa@fairphone.com/raw).
- PMI632 DT patch: [LKML 4/5, November 2026 archive](https://lore-kernel.gnuweeb.org/lkml/20261112170841.2189322-5-val@packett.cool/raw).
- [NetworkManager profile properties](https://www.networkmanager.dev/docs/api/latest/nm-settings-nmcli.html) and [Jio router LAN reservations manual, pages 4–5](https://jep-asset.akamaized.net/enterprisestaticresources/prod/v01/en-pdf/User_Manual_Port_Forwarding.pdf). Only reservation steps were used; port forwarding was not performed.
- [Pi-hole post-installation documentation](https://docs.pi-hole.net/main/post-install/) and [DNS filtering configuration FAQ](https://discourse.pi-hole.net/t/how-do-i-configure-my-devices-to-use-pi-hole-as-their-dns-server/245).
- [Weston running documentation](https://wayland.pages.freedesktop.org/weston/toc/running-weston.html), including its software renderer option; [Cage project](https://github.com/cage-kiosk/cage) as a possible later kiosk choice.
- [Original SimpleDRM patch rationale](https://www.mail-archive.com/dri-devel%40lists.freedesktop.org/msg343318.html).

References are included for provenance and future research, not as proof of live hardware behavior. The report relies primarily on supplied direct observations. Original documents provided earlier historical facts; no direct access to the laptop or tablet was used to rerun measurements during the writing of this report. Some intervening installation and V4.2 artifact records were unavailable, and the report marks those evidence gaps. All listed actions after the freeze point are planned, not performed.

**End-of-record milestone:** Running native Linux on the exact Lenovo tablet; read-only V4.2 power monitoring and provisional SOC regression tested; thermistor support independently integrated; experimental kernel/device-tree boot from microSD with shared internal root; stable Wi-Fi IP and USB recovery verified; final evidence explains missing native graphics. Next development begins with a reviewed graphics/GUI foundation or the agreed V4.x work, not with uncontrolled power or storage modifications.
