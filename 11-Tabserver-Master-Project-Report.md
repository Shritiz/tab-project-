# TABSERVER — Master Engineering Report & Roadmap
**Checkpoint:** 1 January 2027, after V4.3 battery identification verification  
**Device:** Lenovo Tab M10 HD TB-X505X • **Project:** Tabserver  
**Status:** Development paused; experimental kernel and read-only battery safety monitor demonstrated.

This is the living consolidated project record, superseding the earlier checkpoint for current status while retaining its historical context. It is based on the supplied terminal logs, physical test reports and the earlier engineering report, not on a new examination of the tablet. Planned features are not represented as implemented. No additional device changes were made to prepare this report.

---

## 1. Executive summary

Tabserver is an effort to turn an old Android tablet into a useful, low-power, locally administered Linux server. The target is not merely a tablet that runs Linux: it is a sustainable appliance providing useful household network services, local file synchronization, notifications, an interactive dashboard, battery-aware operation and reliable recovery.

The project has established native Linux on the device; preserved a separately bootable known-good internal kernel; developed a microSD-based experimental kernel and device-tree workflow; obtained working SSH over Wi-Fi and USB; verified Wi-Fi DHCP reservation; created a working touchscreen graphical foundation; and built a custom read-only battery/charger telemetry driver through version 4.3.

The current work is battery safety, not DNS or the dashboard. Power telemetry and a shadow safety decision engine work. Active control of charging and independent protection verification do not. The project is therefore not yet qualified for unattended permanent charging, even though several current measurements look normal.

The most important discovery is that this is now a viable engineering platform, with a recoverable boot path and genuine hardware feedback, but not a finished server. The remaining work should proceed in reversible stages and preserve remote administration and recovery independently of optional services.

### Status at a glance

| Workstream | Status | Evidence / next boundary |
|---|---|---|
| Hardware repair | Completed as reported | Charging jack replaced; battery untouched. Pack condition not independently established. |
| Bootloader and recovery groundwork | Established, partial recovery | Unlocked bootloader; backups and stock firmware; TWRP currently unreliable. |
| Native Linux base | Working | Nura / postmarketOS-derived Alpine, systemd, SSH. |
| Experimental SD boot | Working | Custom kernel, versioned DTBs; internal root filesystem shared. |
| Battery telemetry | Working experimentally | V4.3 voltage, current, temperatures, charge estimate and diagnostics. |
| Battery identification | Nominal match | ATL profile selected by ID; not physical or calibration certification. |
| Charging protection | In progress, shadow only | No actuator; hardware validation unverified. |
| Stable LAN identity | Verified reconnect | Router reservation and pinned Wi-Fi MAC. |
| USB SSH recovery | Demonstrated | Independent direct management path when USB and OS work. |
| Graphical foundation | Demonstrated | Weston desktop, touch and window movement; manual service control. |
| Native graphics/backlight | Not implemented | Simple framebuffer only; display, DSI and GPU nodes disabled. |
| Storage expansion | Prepared only | SD data partition exists; no application data service yet. |
| Pi-hole / DNS resilience | Deferred | No production DNS change. |
| File sync / notifications / dashboard | Planned | No deployed production application. |
| Power-loss and unattended reliability | Not qualified | Requires safe power control and recovery testing. |

## 2. Device, host and original goals

The target device is the Lenovo TB-X505X (Tab M10 HD), Qualcomm Snapdragon 429 / SDM429 family, using the msm89x7 kernel family. It is an AArch64 platform with four Cortex-A53 CPU cores, marketed 2 GB RAM (1933 MiB observed by Linux), 16 GB eMMC (14.7 GiB observed), 800 × 1280 portrait display and an existing nominal 4850 mAh battery profile. The current removable card is marketed as 32 GB (29.3 GiB observed); a larger card is a future storage decision. The build host is the Dell Latitude 5300 running Linux Mint 22.3. The project workspace on the laptop is ~/.local/src/tabserver-power. The broader repository is https://github.com/Shritiz/tab-project- ; current repository contents and sync state have not been reverified here.

The original Android version was Android 10, build X505X_S001149_221018_ROW, kernel 4.9.205-perf+. The repair technician replaced the charging jack, not the battery. This excludes a reported battery replacement as an explanation for its identity but does not prove original battery capacity, internal resistance or safety.

Initial service goals: Pi-hole-style local DNS filtering, personal file synchronization (optionally including encrypted KeePass database backups), personal notification service such as ntfy, local/remote dashboard, administrative SSH, and safe long-duration battery operation. Cameras, private Git hosting and heavyweight network security surveillance were deliberately not core requirements. Optional hardware features should justify their cost and risks.

## 3. Project operating rules agreed so far

1. Establish stable foundations before integrating services; connect them when their individual behavior is understood.
2. Battery safety takes priority over DNS, dashboard polish and adding services. No experimental charging code may be treated as an established protection system.
3. Group multiple related changes in development subversions (4.1, 4.2, 4.3, etc.) before a larger validated release; do not create a major version for every single feature.
4. Prefer existing Linux subsystems and mature software rather than inventing an entire GUI or networking stack.
5. Preserve rollback. The experimental kernel and DTBs belong on the SD boot partition; do not unnecessarily overwrite the known-good internal boot files.
6. Keep Wi-Fi, USB SSH, local console and boot recovery independently available where practical. DNS must not become a dependency for tablet administration.
7. Keep terminal commands clearly separated by host. Place privilege prompts at the beginning of a separately pasteable administrative command, not halfway through a pasted diagnostic sequence. Make guard failures explicit rather than silent.
8. Use checksums, versioned files, clear unit names, source control and test logs. Do not promote a successful compile, a raw register value or one clean sample to a verified hardware capability.
9. Maintain a distinction between hardware observations, estimates, configured values, assumptions, and actual independently validated behavior.
10. Avoid permanently enabling experimental services at boot before deliberate failure and recovery testing.

## 4. Historical timeline: Android to native Linux

### 4.1 Preparation and recovery
The original Android build and hardware properties were collected, the bootloader was unlocked, ADB and fastboot were exercised, and a matching stock firmware package was retained. The bootloader identifies the board generically as QC_Reference_Phone; this does not override the verified Lenovo model.

TWRP 3.7.1_12-0-X505X was verified against the available signature material and previously booted; read-only recovery mode was chosen. Later recovery entry became unreliable, despite the bootloader remaining reachable. The successful earlier backup was selective: 54 of 58 partitions, approximately 932 MiB, plus GPT/MBR information. Large system/vendor/cache/userdata partitions were not included in this selective dump. Stock partition geometry was not assumed identical to the live eMMC layout. A stock firmware package, partition images and GPT records are useful, but together they are not a tested full-device restore.

### 4.2 Linux installation
The project used pmbootstrap and the postmarketOS Qualcomm msm89x7 target with an Alpine-based Nura systemd console environment. The initial build took roughly 33 minutes according to the earlier record. The LK2nd secondary bootloader and device-specific DTBO were used with the existing Android boot chain. There were USB/bootloader hangs and an initially uncertain installation path; Linux was eventually verified booting, although the exact intervening image-write command is not present in the supplied record.

Native userland works over SSH, with NetworkManager, systemd, WLAN, firmware loading, swap and a local login console. The stock internal Linux kernel is 7.1.3-msm89x7. The custom experimental kernel is 7.1.3-msm89x7-tabpower.

### 4.3 Internal storage and actual boot arrangement

| Component | Location / role |
|---|---|
| Android-era internal eMMC | /dev/mmcblk0, 14.7 GiB, 58 partitions observed |
| Linux container | /dev/mmcblk0p58, approximately 7.5 GiB; backing device for loop0 |
| Internal Linux boot | /dev/loop0p1, approximately 487 MiB partition, mounted at /boot |
| Shared Linux root | /dev/loop0p2, approximately 7.1 GiB partition, mounted at / |
| Retained firmware partitions | mmcblk0p1, p12, p32, p34 mounted by firmware loader |
| Removable boot partition | /dev/mmcblk1p1 on tablet, TABPOWER_BOOT, ext2, 512 MiB |
| Removable data partition | /dev/mmcblk1p2, TABDATA, ext4, approximately 28.8 GiB |

The SD card on the laptop was /dev/mmcblk0, but on the tablet it is normally /dev/mmcblk1; device names alone are not a safe identity check.

**Important correction:** the SD card is not a full clone of Nura. LK2nd loads the experimental kernel, initramfs and DTB from SD, while the boot and root filesystem UUIDs supplied on the kernel command line still refer to the internal Linux installation. Changes to packages or root files can therefore affect the shared installation. Removing the SD after a controlled shutdown can fall back to the known-good internal boot path previously demonstrated; it is not a rollback of the entire root filesystem.

Internal boot UUID: eb195686-d08f-4978-81b9-7b5b6f8abe61  
Internal root UUID: 4814b55c-848e-492c-bb6f-1643f7496c95  
SD boot UUID: 058c0419-bf8a-4969-ab43-437da0cf3eda  
SD data UUID: c857acaf-096d-4c9f-bfbf-a033020c6bf1

Known-good boot archive exists on the laptop under rollback/tabserver-boot-known-good.tar.gz. Its integrity and the presence of kernel, initramfs, DTB and extlinux configuration were checked. A full root/data backup and restoration drill remain necessary.

### 4.4 Why SD boot was created
TWRP could not reliably be entered on demand. A temporary fastboot boot of TWRP sent the image but disconnected with a status-read failure; normal Linux was later accessible via SSH. Kexec is not available in the current kernel configuration. An initramfs debug shell was reached and continuing boot initially appeared stuck. Those events demonstrated the need for a safe, removable experimentation mechanism.

The SD was reformatted only after the user confirmed its previous files had been backed up. A known-good baseline SD boot test was performed, followed by the custom kernel and distinct boot markers tabserver.sd_test=1 and tabserver.kernel_test=tabpower. Matching modules were installed in /lib/modules/7.1.3-msm89x7-tabpower and depmod completed.

An initramfs generation attempt using -no-bootdeploy returned success but left the target directory empty. A private mount namespace then temporarily substituted kernel release metadata, protected /boot read-only and intercepted boot-deploy to capture the generated initramfs. The original boot files' checksums and kernel metadata were unchanged after that operation. The generated Zstandard initramfs was independently transferred and inspected for the experimental kernel's module paths.

## 5. Hardware subsystems: discoveries and limits

| Subsystem | What was actually observed | Remaining work |
|---|---|---|
| CPU/memory | Stable Linux userspace; 1933 MiB total RAM, approximately 2.8 GiB zram swap. | CPU topology/cpuidle warnings review; sustained workloads later. |
| Wi-Fi | Qualcomm WCNSS/wcn36xx; WLAN association and repeated SSH. | Reconnect after longer outages, alternate networks, service supervision. |
| USB | USB management IP 172.16.42.1; SSH works when USB gadget is available. | Document laptop-side setup and test recovery across additional reboots. |
| Bluetooth | BlueZ controller recognized and powered; BLE scan discovered an Atomberg device. | Pairing, profiles and application use not demonstrated; not a core dependency. |
| Display | Simple DRM framebuffer, card0, fb0, 800 × 1280 connected. | Native display/brightness/power management not validated. |
| Touch | Goodix input detected; actual terminal interaction and drag tested in Weston. | Rotation, calibration/gestures and resume behavior. |
| Keys/hall/vibration/LED | Input devices enumerated; earlier vibration and LED interface tests; accelerometer buffered readings observed. | Only implement purposeful applications; not all events or colors validated. |
| Audio/camera/video | No usable audio card/camera path demonstrated; Venus probe failed. | Optional; do not block server release. |
| Modem/dock/OTG/GPS | Not established as functional. | Investigate only if justified; do not assume dock supports charging or always-on power. |

Persistent failed systemd services in sampled boots: qbootctl.service and rmtfs.service. Kernel logs also contained CPU4/PSCI, remoteproc mailbox, Goodix regulator, qcom-venus reserved-memory, WCNSS, BPF restriction, and NetworkManager initrd-generator issues. Some messages were followed by functional subsystems (e.g. sensor fallback, WLAN), so warnings must be assessed individually. The repeated console login text was not shown to be a crash loop: getty@tty1 had NRestarts=0. Do not mask failures merely to obtain a clean status screen.

## 6. Battery driver evolution

The main development project is a local out-of-tree Linux kernel module named tabserver_power, with platform matching lenovo,tbx505x-tabserver-power. The module reports Linux power_supply interfaces and diagnostics from the Qualcomm PMIC/QG and IIO channels; it has been manually loaded for experiments. Kernel taint due to an unsigned/out-of-tree module is expected in these tests, not proof of a fault or an assurance of safety.

| Version | Technical milestone | Result |
|---|---|---|
| Early/V1 | Read-only QG voltage/current and USB observations. | Established live telemetry path; no charge control. |
| V2.0 | Battery/USB power supplies, status and periodic monitoring. | Working voltage, signed current and online state; external module build and load verified. |
| V3.0 | Device-tree consumer for battery thermistor using the existing IIO ADC; nominal conversion to temperature. | Battery temp about 20.9–21.1°C in initial tests; no independent calibration. |
| V4 prototype | ATL stock temperature-dependent voltage/SOC tables extracted (56 rows; 5/6 temperature columns). | Raw voltage-only SOC estimate proved unusable during current changes. |
| V4 development | Effective IR correction and coulomb-style current integration prototype. | Reduced abrupt SOC swings; initial SOC, capacity and long-term drift remain uncertainties. |
| V4.2 | Combined sensor channels, USB voltage/current/power, battery power, charger settings, APSD/AICL and SOC diagnostics. | Stable short charge/discharge estimate; input current readings and power balance visible. |
| V4.3-pre1 | Temporary separate read-only safety register probe (22 additional register reads). | Snapshot captured; source mount problem corrected; no active writes. |
| V4.3 | Shadow safety evaluation and reasons; checks for stale/failed reads, profile identity, temperature, voltage and policy conditions. | Compiled, booted and loaded; no actuator. Correctly withheld normal decision when battery ID channel absent. |
| V4.3 DT revision | Patch 05 added battery_id IIO consumer; versioned DTB deployment. | Live ID channel verified after reboot; ATL nominal match and shadow decision available. |

### 6.1 Why raw battery percentage failed
The short test at 15:22–15:23 showed charging terminal voltage roughly 3.87 V, with current around +0.11–0.13 A. Removing external power caused voltage to fall to approximately 3.67–3.69 V and current to reach roughly -0.41 A. A simple voltage lookup incorrectly moved SOC from around 51% to 5–12% within seconds; returning the charger made it recover. That is not a real change of tens of percent of capacity.

A fitted effective resistance of 0.3784 ohm from this small experiment was used for load correction. Corrected instantaneous estimates varied much less, except transient outliers, and integration of measured signed current gave 43.669% initially and 43.650% at the end, with net charge about -0.949 mAh. This demonstrates short-term numerical stability, not a measured physical battery resistance or remaining capacity. The fitted coefficient, age, temperature dependence, full capacity and initial estimator calibration all remain uncertain.

A later V4.2 plug/unplug test held estimate around 45.00% to 44.97–44.99% while voltage fell from about 3.88 V to 3.69 V and current changed from positive to strongly negative. That is the expected qualitative behavior. It still does not establish absolute accuracy, persistence across reboot or low-battery cutoff reliability. After module reloads/reboots the estimator can reseed; do not interpret the difference from 56.27% to 53.52% as measured capacity lost.

### 6.2 Stock battery profiles
The extracted original device tree contains two 4850 mAh profiles: ATL with 56 kOhm nominal ID and beta 3435; LWN/Sunwoda with 21 kOhm ID and beta 3380. Both specify 10 kOhm thermistor and stock charger profile values. The stock configuration includes software JEITA, step charging, hardware die temperature mitigation, a 4.4 V maximum profile setting, a 2 A maximum fast-charge/current input setting, thermal mitigation levels and recharge parameters. These are **historical device-tree values, not instructions to program the live charger**. The exact runtime hardware interpretation and safe operating envelope still need authoritative confirmation.

The battery-ID reading around 673.8 mV is consistent with the ATL nominal ID model under its assumed reference/pull-up conditions. V4.3 now labels it atl_nominal_id_match. Physical pack inspection, connector condition, actual resistance and calibrated temperature are not established. The repair only replaced the charging jack; that is not equivalent to battery certification.

## 7. Current V4.3 checkpoint (latest reported after reboot)

| Field | Last reported result | Meaning |
|---|---|---|
| Kernel | 7.1.3-msm89x7-tabpower | Experimental SD boot verified. |
| Driver | 4.3 | Manually loaded. |
| IIO channels | bat_therm, usb_voltage, usb_current, battery_voltage, charger_temp, battery_id | Six consumers present in live DT. |
| Mode | shadow_read_only | Reads and evaluates; does not enforce policy. |
| charging_control_available | 0 | No verified charging actuator. |
| hardware_validation | unverified | Actual hardware protections not qualified. |
| shadow_decision | no_inhibit_reason_detected | No modeled blocking condition detected in that sample; NOT a safety certificate. |
| Flags | 0x00c00000 | Two warning reasons remained. |
| Read validity/freshness | 1 / 1, sample age 1285 ms | Last sampled telemetry healthy; no lifetime guarantee. |
| Battery profile | atl_nominal_id_match | Nominal model match. |
| Battery ID | 673832 µV | Measured IIO reading. |
| Battery thermistor | 200 mV; model temperature 20.5°C | Nominal model unvalidated. |
| Charger temperature | 23.878°C | Separate sensor, not battery or connector temperature. |
| Battery gauge voltage | 3.872692 V | Raw-derived QG telemetry. |
| ADC battery voltage | 3.871323 V | Separate reading; difference ≈ 1.369 mV, readings not guaranteed simultaneous. |
| Signed battery current | -27.008 mA | Negative under current sign convention: net battery discharge. |
| Estimated SOC | 53.52% | Model estimate, not true measured capacity. |
| USB online | 1 | Input detected, not necessarily adequate to charge battery. |

Two reasons remain: input_online_but_battery_discharging and jeita_threshold_codes_differ_from_stock_atl.

A previous observation had 4.706 V USB input and 350 mA settled input, while battery current was -98.6 mA despite hardware status Charging. The USB delivered about 1.65 W and the battery supplied about 0.38 W on those readings. This indicates the tablet can consume more than the available input under some conditions. It does not by itself identify the cause: charger, repaired connector, cable, host USB limits, APSD/AICL, voltage sag, workload or driver interpretation may contribute. A separate earlier sample showed USB delivering 2.31 W and battery absorbing about 0.43 W. The status string and direction of net energy flow must be represented separately.

### 7.1 Register evidence and uncertainty

| Readout | Live raw value | Interpretation limits |
|---|---|---|
| CHG_STATUS1 / CHG_STATUS2 | 0x03 / 0x08 | Observed hardware state; full decoding requires matched source. |
| Power path | 0x95 | Raw state. |
| Battery temperature status / BATIF realtime | 0x00 / 0x00 | No indicated bit in this sample; not proof thermal cutoff works. |
| Charger mode / CFG2 | 0x99 / 0x2c | Raw configuration. |
| FCC config | 0x14 | Current model interprets 1 A setting; not achieved current or validated safe maximum. |
| FV config | 0x4b | Current model interprets 4.35 V setting; not independently validated. |
| JEITA enable | 0x1f | Bits present; exact behavior not yet verified. |
| Hot/cold compensation | 0x0a / 0x0a | Raw codes. |
| Fast-charge timer | 0x03 | Raw code; activation/timeout response not verified. |

Live JEITA threshold words differ from stock ATL profile words: soft hot 0x1bff vs 0x0fb3, soft cold 0x44c7 vs 0x257d, hard hot 0x15aa vs 0x0d93, hard cold 0x4aff vs 0x3733. These are not directly comparable temperatures until source, encoding, hardware revision and context are validated. The observed discrepancy could reflect different initialization or threshold programming; root cause and safety implications are unknown. Do not overwrite these codes on the basis of similarity to another Qualcomm part.

### 7.2 The most recent charger-driver discovery
Only tabserver-battery and tabserver-usb were registered under /sys/class/power_supply. A filtered platform-device listing showed only tabserver-power. The internal /boot/config lists built-in SMB1360, Qualcomm SMBCHG and SMB2 support and modular SMB347; this is not definitive evidence of the experimental kernel's exact compiled configuration, because /boot is the shared internal filesystem. The SMB file-server configuration is unrelated.

Local source files include qcom_smbb.c, qcom-smbchg.c/.h, qcom_smbx.c, qcom_battmgr.c, smb1360.c, smb1360-dump.c and smb347-charger.c. Literal PMI632 references in that search were only found in USB Type-C driver code. qcom_smbx.c contains a charging-enable command definition and an initialization entry. None of these discoveries alone establish a PMI632-compatible charger control driver, nor whether another component owns the hardware or how failure behavior is handled. A built-in driver need not appear in lsmod.

**Next engineering gate:** examine the exact local sources, DT matching, PMIC revision, regmap ownership and original vendor driver behavior. Decide whether a supported existing driver can be adapted safely, or a new minimal implementation is necessary. Do not create competing writers to the same charger registers. Until authoritative compatibility and protections are established, keep all project code read-only. The new diagnostic phase has not programmed any charger register.

## 8. Charging safety requirements — the immediate priority

The battery, PMIC, charging cable, jack, connector, board and physical environment are all part of the safety problem. A software monitor is only one layer. An independent hardware protection mechanism must not be bypassed, and a userspace daemon cannot protect a device that has crashed or lost power. No indefinite unattended charging or deliberate physical fault provocation is justified by the current tests. If the device or battery shows swelling, unusual heat, odor, leakage, smoke or damage, discontinue use and have it professionally assessed. Use suitable undamaged charging equipment; do not attempt physical battery modification.

The target power subsystem should eventually provide:
- Verified pack identity and temperature sensing with realistic validity/failure states.
- Verified hardware protection and ownership of the charger, including independent overtemperature, voltage/current and termination mechanisms; unknown behavior must be treated as unknown.
- Distinct concepts of input online, hardware charging state, signed battery current, net energy flow, input limit, charge target, battery health and actual control availability.
- Configurable longevity policy (the earlier 85% concept is a proposed operating preference, not a physical safety limit); hysteresis and no rapid oscillation.
- An explicitly validated and narrowly scoped control interface, only after matching hardware documentation and establishing safe default and failure states. Never expose raw PMIC writes to the dashboard.
- Prevention of conflicting charger owners, stale data decisions, unsafe restart defaults, and false assurances from unavailable sensors.
- Persistent and calibrated SOC/charge estimation, with confidence, sample age and sensible fallback behavior.
- Alerts and orderly shutdown behavior when individually validated and needed; graceful shutdown is not a substitute for battery hardware protection.
- Unit tests and mocked sensor/control failures before any physical-path tests; independent instrumentation and qualified bench validation rather than overheating, overcharging, shorting or deep-discharging the real battery.

Safety policy tests and compilation alone cannot establish hardware safety. The safest near-term output is trustworthy telemetry, clear warnings, and a documented decision boundary that prevents activation of unverified control. For practical consumer lithium-ion battery precautions, see https://www.usfa.fema.gov/prevention/home-fires/prevent-fires/batteries/.


## 9. Networking and administration foundation

The Jio router is the LAN gateway 192.168.29.1. The tablet's Wi-Fi connection profile Ramesh 5.0g has an explicitly pinned cloned MAC FA:67:05:EC:89:E5. A router-side LAN IPv4 reserved-IP entry named tabserver maps that MAC to 192.168.29.85. A mistaken visit to the DHCP vendor-class configuration was corrected: the reserved-IP page, not the vendor-class page, was the correct tool.

The reservation was tested by connecting to the tablet through USB SSH at 172.16.42.1, deactivating and reactivating WLAN, and verifying the same Wi-Fi MAC and IP. Reconnecting from the laptop using 192.168.29.85 worked. This is DHCP reservation, not a hard-coded static IP on the device; it is a sound starting point for one router configuration. Separate service ports belong to each service; an IP reservation does not reserve an Ethernet port or require WAN forwarding.

| Management path | Status | Scope |
|---|---|---|
| SSH over WLAN (192.168.29.85) | Verified | Requires working tablet, WLAN, LAN and IP reservation. |
| SSH over USB (172.16.42.1) | Verified | Direct link; can work when Wi-Fi is down. |
| Local console tty1 | Exists | Graphics tests leave it intact; local authenticated usability still needs documentation. |
| Fastboot | Previously verified using sudo on laptop | Recovery access when bootloader available; not Linux management. |
| Known-good internal kernel | Booted previously | Removable test SD provides a separate boot choice; root filesystem is shared. |

No public exposure is required for the household services. SSH authentication hardening, offline documented recovery, firewall inventory, limiting application listeners to appropriate interfaces, and independent alerting will be future tasks. Fixed addressing must be documented separately from local name resolution. No router-wide DNS change or production Pi-hole installation has been completed.

A fallback DNS resolver must be designed carefully. Giving clients an unfiltered secondary resolver may also bypass filtering during normal use; resolver behavior varies. A second independent filtering resolver, a documented router/client bypass or emergency recovery path, and verification of actual behavior are preferable to assuming automatic primary/secondary order. The tablet's own name resolution must not depend entirely on its own DNS process.

## 10. Graphical foundation

Initially the physical screen displayed a repeated login prompt. Inspection found a working simple-framebuffer driver, card0-Unknown-1 connected at 800 × 1280, /dev/fb0, and Goodix touchscreen. There was no registered backlight interface or demonstrated render node. The installed msm.ko.zst module did not mean the native display was available: live DT showed the Qualcomm MDSS display-subsystem, both DSI controller nodes and Adreno 505 GPU disabled. Enabling everything indiscriminately could break the existing display and is not part of the current plan.

The project chose an established Wayland compositor instead of inventing a desktop. Weston 16.0.0 was installed as a removable APK virtual package group (.tabserver-guitest), with DRM backend, desktop shell, clients and terminal. The trial used the existing simple DRM device with Pixman software rendering, allowing the graphics foundation to work without native GPU acceleration.

### 10.1 Verified test results
- PAM configuration and pam_systemd were present; systemd-logind registered seat0 and a local Wayland session.
- A 90-second transient systemd-run test on tty7 successfully showed the Weston desktop (background, date/time top bar, terminal launcher). The user opened terminals and dragged windows with touch.
- The predetermined timeout stopped the test and returned to tty1. The journal's timeout result was expected for this test; no spontaneous crash was demonstrated.
- Two static systemd units were created: tabserver-gui.service and tabserver-gui-vt.service. The second manages tty7, checks tty1 is active and tty7 isn't occupied, and restores tty1 on stop.
- Service start, stop and restart were demonstrated; Weston, keyboard, shell and terminal processes appeared. GUI process termination and return to tty1 were verified.
- A drop-in 10-runtime.conf removed the 10-minute runtime limit by setting RuntimeMaxSec=infinity. Restart remains no, and units are static/manual; no boot enablement was demonstrated. After the latest battery-related reboot, the runtime GUI state has not been checked.

### 10.2 Resource observations
Headless baseline around 120 MiB used and estimated 1602 MiB available; GUI snapshots around 183–196 MiB used; swap remained unused. The PSS of three Weston processes was 14,856 + 5,933 + 7,864 KiB = 28,653 KiB (approximately 28 MiB proportional memory). These are point measurements from different moments, not a controlled before-and-after benchmark. System service counters understated total Weston-associated memory in the logind session, so total-system and per-process measurements are better evidence.

### 10.3 Remaining GUI work
The compositor is the foundation, not the final dashboard. Future work: reliable on-demand kiosk session, screen rotation, touch/keyboard behavior, safe display blanking and wake, backlight control only if properly supported, optional native DSI/GPU path after careful board-specific investigation, and a lightweight application. Evaluate native toolkit vs local browser kiosk based on measured CPU/RAM, startup time and display capability. Do not switch to a heavy full desktop without a measured reason. Maintain the ability to use tty1 and SSH without GUI. Connecting the dashboard to power/network/storage services is intentionally deferred until those data interfaces stabilize.

## 11. Proposed whole-system architecture

    Hardware
      Lenovo board / PMIC / battery / SD / WLAN / display / input
                         |
    Linux foundation
      LK2nd -> kernel + DTB + initramfs -> internal root
      systemd / NetworkManager / firmware / IIO / DRM / input
                         |
    Hardware abstraction
      battery telemetry + validated single-owner charge control (future)
      stable storage mounts / network status / system metrics
                         |
    Independent core services
      safety monitor & policy       SSH + USB rescue
      logging / health              supervised storage + backups
                         |
    Service layer
      DNS filtering | file synchronization | personal notifications
                         |
    Local management API and event model
      authenticated, versioned, read-only by default
                         |
    Presentation
      touchscreen Weston dashboard + trusted-LAN remote dashboard

Cross-cutting foundations: version control, test artifacts, configuration, resource budgets, security, recovery and documentation. Failure of the GUI, dashboard, API, DNS or notification service must not take down battery hardware protections or administrative access. A single trusted component controls charging once validated, and even then the application layer may not directly manipulate raw registers. Service failures should degrade the relevant capability, not silently disable the whole appliance.

The architecture is a planning proposal. No management API, event bus, application dashboard, charger actuator, sync daemon or notification production service has yet been demonstrated by these logs.

## 12. Complete roadmap — ordered by dependencies, not calendar dates

The user asked to maintain a development series rather than release each tiny change. These future version labels are proposed, can be rearranged and do not imply exact dates. "Complete" means a verified milestone, not merely code compiled. Battery safety remains first; unrelated service development is paused for now.

### Track A — Boot, recovery and reproducibility
**A0 — Established:** native Linux, separately booted SD kernel, protected internal boot, module build workflow, versioned DTBs and known-good archived /boot.

**A1 — Harden the development environment:** document exact kernel source provenance/patch sequence, build config, toolchain and module ABI; preserve a manifest of kernel/initramfs/DTBs/modules. Record source-bind mount prerequisite and restore it safely after pmbootstrap shutdown. Verify config from the experimental build itself. Move toward reproducible packaging, not manual ad hoc persistent kernel metadata edits.

**A2 — Restore assurance:** complete a root filesystem and configuration/data backup plan off-tablet, preserve selective original partition records and exact stock images, provide SD recovery instructions, verify restore in a low-risk environment. Resolve TWRP/recovery only as necessary and without unnecessary bootloader writes. Ensure rollback is independently possible if Wi-Fi or root mount fails.

**A3 — Stable boot:** establish reliable boot profiles and device-tree selection; test safe SD absent/present boot, package upgrade effects and version mismatches. Do not auto-deploy experimental kernel to the internal boot path until reviewed.

### Track B — Power and safety (current blocking priority)
**B0 — Completed experimental telemetry (V1–V4.3):** battery and USB reporting, temperature, estimated SOC, profile identification, shadow evaluator and warning reasons. No actuator.

**B1 — V4.3 completion / V4.4 preparation:**
- Resolve raw hardware register interpretation, supported PMIC revision and charger driver ownership.
- Compare original firmware source/profile with exact local source and validate telemetry calibration against independent reference evidence.
- Investigate online-but-discharging under normal compatible equipment and workloads; separate configured from settled and actual currents.
- Determine which protection layers persist across boot, driver absence, crash and shutdown. Record limits of evidence in a safety case.
- Correct semantic confusion between hardware charging status and net battery current. Validate battery profile selection and temperature validity.
- Use synthetic/mocked fault cases to check stale data, missing ID, threshold flags, sensor failures, weird values and callback timing.
- Do not program charging controls before this gate passes.

**B2 — V4.4 (conditional control candidate):** choose a supported single-owner charger path, design least-privilege bounded and reviewed control interface, explicit state/readback/error handling, conservative failure behavior and rollback. If no trustworthy hardware mechanism can be verified, keep this release read-only and seek expert documentation/bench help. Actual actuator tests require qualified validation rather than direct experimentation with battery safety limits.

**B3 — V4.5 (policy and health):** after B2 qualification, longevity policy, state hysteresis, thermal and fault reporting, input adequacy, valid/uncertain SOC, independent termination and hardware protection evidence, and health data that distinguishes nominal capacity from measured capacity. Verify under normal operating loads; do not deliberately trigger unsafe physical conditions.

**B4 — V4.6 (persistence and failure behavior):** robust estimator state across reboot with plausibility checks, log and event persistence, module/service startup and removal, simulated loss of telemetry, explicit unsupported states, reviewed normal shutdown behavior and independent hardware safeguards. A persistent auto-load path must be deliberately qualified before enabling.

**B5 — V4.7 (optional power improvements):** investigate USB charging negotiation, suitable stable supply and dock/pogo support if the actual hardware and source permit. Do not chase higher current as a goal in itself. This phase is not required if an adequate safe supply is already established.

**B6 — V5.0 power release:** only after calibration, independent hardware protection validation, reviewed control/failure semantics, successful normal-load testing, documented recovery and deployment packaging. Any unsupported protection must be explicitly disclosed; the system may instead ship a monitoring-only power component but must not be described as actively protected by our driver. The V5.0 power milestone is not the complete Tabserver appliance release.

### Track C — Connectivity, rescue and security
**C0 — Established:** LAN reservation, pinned MAC, WLAN reconnect, USB SSH.
**C1 — Next after safety gate or isolated read-only planning:** SSH authentication/recovery documentation, trusted interfaces, no WAN exposure, local console, network outage and reconnect tests, management by numeric IP without DNS. Review IPv6 and DHCP behavior without disrupting existing connectivity.
**C2 — Reliable startup:** define service dependencies, bounded retries/backoff and failure logs; verify direct SSH and baseline management across network and service failures.
**C3 — Internet/router outages:** management remains possible via local link when supported; DNS bypass tested without depending on the tablet. Device-wide loss of power cannot be solved by software on that device. Automatic restart after dead battery/power restoration is hardware-dependent and remains unverified. Consider independent fallback or power equipment only after safety review.

### Track D — Storage and backup
**D0 — Prepared:** 28.8 GiB TABDATA partition; shared internal root.
**D1 — Storage layout:** select larger card only when capacity/quality/endurance needs are known; identify by UUID; establish safe mount, permissions, free-space checks and handling of missing media. Never permit services to fill root silently when data disk is absent.
**D2 — Data integrity:** separate application state, media, logs and backups; constrain journal/log growth; use export and restore tests, off-device copies, and appropriate encrypted backups.
**D3 — Upgrade/restore:** document migration of SD boot and data partitions to new media. Optional encryption decisions must preserve recovery and boot requirements. No claim that removable media alone is a backup.

### Track E — GUI and dashboard
**E0 — Established:** Weston+Pixman display/touch, independent tty7 and manually managed services.
**E1 — Display engineering:** reliable blank/wake, screen orientation/touch, compositor recovery, resource measurements; native display/panel/backlight/GPU investigation optional and dependent on matching hardware support.
**E2 — Application framework:** choose a lightweight standard toolkit or kiosk browser; define component and data interfaces before visual integration. No custom compositor necessary.
**E3 — Dashboard MVP:** battery current, voltage, temperature, estimated SOC with confidence, power warnings and control capability status; network IP/reachability, uptime, service state, storage usage and notifications. Render missing data clearly rather than zeros. Treat a moving estimate as an estimate, not a safe charge indication.
**E4 — Safe management UI:** authenticated trusted-LAN interface where needed, approved service actions with permissions/confirmation, never raw hardware writes; adapt portrait layout and screen-off mode.
**E5 — Integration:** start only the needed GUI processes, use a dashboard independent of DNS availability, test crash and manual exit back to console.

### Track F — DNS filtering (deferred by user)
**F0 — Plan:** choose Pi-hole or a suitably supported alternative after checking compatibility with the actual AArch64 Alpine/Nura environment and resource budget. Do not assume support merely from package availability.
**F1 — Isolated pilot:** deploy only for selected client(s), preserve existing router DNS, establish upstream resolution, avoid query loops and address DNS/service dependencies.
**F2 — Resilience:** test process failure, tablet unreachable, WLAN outage, upstream failure, router reboot, IPv4/IPv6 behavior and direct administration. A secondary resolver must have understood filtering/bypass semantics. Use an independent fallback or second filter if reliability requirements justify it.
**F3 — Production LAN adoption:** only after pilot tests and rollback worked; document immediate manual router/client reversal; collect bounded logs and keep private browsing data local. Verify filtering and DNS latency. No WAN port exposure.

### Track G — File synchronization and optional data sharing
**G0 — Plan:** choose supported lightweight tool (Syncthing is the current candidate), define directories and expected clients, access permissions and data retention.
**G1 — Pilot:** test sync using expendable files, reconnect, partial transfers, conflicts, deleted files, full/unmounted storage and local access.
**G2 — Backup semantics:** sync is not backup. Keep independent versioned and off-device copies. For KeePass, preserve encryption and handle version/conflict recovery; do not synchronize unencrypted secrets or keys through unaudited paths.
**G3 — Production:** deploy on validated TABDATA setup, constrain concurrency and storage consumption, supervise service and expose non-sensitive health metrics.

### Track H — Notifications, telemetry and management API
**H0 — Plan:** stable data contract with units, timestamps, source quality, warning reasons and unknown states. Separate status/security/diagnostic details.
**H1 — Local health service:** collect bounded telemetry and service states; avoid unnecessary polling, persist appropriate events and rate-limit duplicate notifications; don't turn dashboard into a dependency of monitoring.
**H2 — Notifications:** evaluate ntfy or a supported lightweight equivalent for disk/network/power/service warnings. Authenticated access, no sensitive raw data leakage, independent receiving channel if tablet is offline.
**H3 — API:** authenticated read-only snapshots first; selectively approved actions later. No unverified safety control, broad root command interface or register access. Monitor liveness and stale state.
**H4 — Integrate:** connect local panel, trusted-LAN management and notifications to the same versioned status contract. Ensure the core safety layers do not depend on the application API.

### Track I — Appliance reliability and release
**I0 — Bench and documentation:** define acceptable resource budget, temperature/power behavior and workload based on real observations; review failed system services and optional subsystems.
**I1 — Functional integration:** combine only independently passing services, verify startup ordering, service failure isolation, storage absence and DNS bypass, SSH availability and GUI fallback. Limit parallel workloads for 2 GB class hardware.
**I2 — Recovery and security:** test restore of service state and configuration, update rollbacks, loss of network, safe normal shutdown and supported power restoration. Independent watcher/alerting is preferable to assuming a crashed tablet can notify users or repair itself.
**I3 — Reliability qualification:** only after the power safety gate, conduct supervised normal-operation stability and resource tests, then any extended operation appropriate for the verified hardware and charging arrangement. No prescribed physical abuse tests.
**I4 — Release:** tagged source and reproducible artifacts; inventory of completed and unsupported features; hardening, limits, recovery and user operating guide; final service integration. Treat future maintenance, update scheduling and backup restore drills as ongoing work.

## 13. Acceptance gates and dependency order

| Gate | Pass condition | Current result |
|---|---|---|
| G1 Recoverable development | Boot experiments reversible; usable management path | SD/internal boot and SSH demonstrated; full root restore outstanding. |
| G2 Read-only power monitoring | Fresh, invalid/stale handling, profile channel, short plug/unplug | Demonstrated V4.3; calibration and real fault coverage incomplete. |
| G3 Verified charging safety | Documented compatible hardware protections, single control ownership, independently verified protective behavior | Not passed. Immediate blocking gate. |
| G4 Network rescue | Fixed LAN identity, direct USB rescue, documented no-DNS bypass | Reservation and USB proven; broader outage drill outstanding. |
| G5 GUI base | Visible GUI, touch, stop/restart, console recovery | Demonstrated; nonessential service remains manual. |
| G6 Data foundation | Valid mount, backup/restore and missing-storage behavior | Not yet passed. |
| G7 Individual services | DNS pilot, file sync, notifications and local API each tested and recoverable | Not started in production. |
| G8 Integration | All selected services work with isolated failure modes | Future. |
| G9 Deployment | Safety and reliability qualified for intended operating mode, documentation and rollback available | Future. |

Recommended order: finish read-only power evidence and safety gate -> robust storage and administration foundations -> individual service pilots -> common telemetry/API -> dashboard integration -> resilience testing and release. GUI foundation work was brought forward because it was reversible and useful; larger GUI development is deliberately deferred. DNS is explicitly postponed.

## 14. Mistakes, failures and lessons

| Event | Why it matters / corrective lesson |
|---|---|
| Recovery boot attempts and debug shell | A theoretically available recovery tool is not a proven rescue path. SD boot solved the immediate problem without requiring TWRP. |
| kexec unavailable | Cannot plan a hot kernel transition based on userspace package availability; kernel support must exist. |
| Assumed initramfs destination output | mkinitfs -no-bootdeploy completed with no captured files. Intercepted deploy in a private mount namespace; checked original boot artifacts. |
| SD not detected initially | A filesystem UUID cannot be mounted until underlying block device exists. Card insertion eventually appeared as mmcblk1. |
| SD treated as a full OS copy | Only boot payload is isolated; root is shared. Backups and root package changes require separate care. |
| Commands sent to wrong machine | IIO diagnostics accidentally run on laptop, prompts/output pasted into tablet shell, and module replacement block accidentally run on laptop. Kernel guard prevented the latter from reaching unload/load if the host kernel did not match. |
| sudo prompts inside pasted blocks | Password prompt absorbed following text, causing authentication failure and shell syntax errors. Put one privilege prompt at start of a separate block; don't include shell prompts or log text. |
| Lost pmbootstrap bind mount | Kernel source existed on laptop but not in chroot. Restored verified source bind mount and compiled successfully. |
| Wrong router menu | Vendor class configuration is different from a reserved IP. Correct router entry later tested. |
| Assumed raw voltage equals percentage | Abrupt incorrect SOC swings; replaced with estimated IR-corrected voltage and integration, still requiring calibration. |
| Battery profile assumed before channel wired | V4.3 correctly produced unavailable_profile_unconfirmed. Added patch 05 then verified live battery_id channel after reboot. |
| Expected output pasted as assignment | Local shell assignments were not telemetry evidence. Only actual post-boot safety file accepted. |
| V4.3 DT deployment guard silently aborted | Script expected /tabpower-dtbs but current extlinux used /tabpower-v42-dtbs. Inspected SD read-only, staged separate v43 directory with trace, backed up config, verified checksums. |
| Status Charging with negative battery current | State string and net battery current differ. Must represent both and investigate energy balance, not infer effective charge. |
| Interpreting register presence as protection | Configuration values and recognizable symbols do not prove protective response; validate exact driver/revision and physical behavior independently. |
| Assuming display required new driver immediately | Existing simple framebuffer and touch worked with Weston; native MDSS/DSI/GPU disabled but not required for first GUI. |
| Treating expected Weston timeout as failure | RuntimeMaxSec intentionally ended trial; correct console restoration verified. |
| Tiny systemd memory counters | GUI process memory can belong to logind session context; PSS and total system measurements are better for resource planning. |
| Package and reboot side effects | Kernel metadata and /boot belong to shared root system; test packages and triggers may affect internal boot. Record changes. |

Further lessons: unsigned module taint is expected for these builds but must be recorded; a successful compile is not a hardware test; registered interfaces are not sufficient proof of correct semantics; numerical SOC stability is not absolute battery accuracy; short-term low temperature is not proof of future safe operation.

## 15. Important artifacts and rollback record

Laptop work directory: ~/.local/src/tabserver-power. Kernel tree: linux-7.1.3-r1. Native chroot source mapping: /mnt/tabserver-power. Native build directory: /home/pmos/tabserver-kbuild. Battery V4 source directory: v4-dev. V4.3 source directory: v43-dev, from tabserver-v4.3-source.zip. The V4.3 archive includes driver source, battery_profile.h, safety_policy.h, Makefile, README and policy test source. Synthetic host policy tests were previously reported passing (48 cases); actual hardware safety remained unverified.

DT patches observed:
- 03-tabserver-power-consumer.patch: create thermistor consumer node.
- 04-tabserver-power-adc.patch: expand battery and USB ADC channel mappings.
- 05-tabserver-power-battery-id.patch: add battery_id channel.

SD extlinux points to /vmlinuz-7.1.3-msm89x7-tabpower, /initramfs-7.1.3-msm89x7-tabpower and /tabpower-v43-dtbs. Previous /tabpower-v42-dtbs, /tabpower-v3-dtbs, /tabpower-dtbs and internal-known-good baseline files are retained. The SD boot configuration is named extlinux/extlinux.conf, with extlinux.conf.before-v43 preserved as the pre-deployment rollback. Old and new DTBs separately verified after deployment.

Selected SHA-256 evidence copied from logs (these identify artifacts, not guarantees that all current files are unchanged):

| Artifact | SHA-256 |
|---|---|
| tabserver-boot-known-good.tar.gz | c1487009813deebe2fba76cf14e5e40fabc2ef95addbdb79a7e0b9ea97889ec7 |
| tabpower-stage.tar.gz | a6a81c6f9ab9ff0c3e705b35dc78f6adb4af9b299528205c091283eb9a68086d |
| experimental initramfs | fbfb43b362c0a8e15b00048e63f2e54491be78965a605e67208545484918259a |
| V2 module | 1677ebd70de0d695fd82458a34b254adab531ad20f29866308b3a39e4f405dc3 |
| V3 module | f88555832220fa1fac87fb4554043ca6f98a4fde9a5d746cbc0938167fec1d73 |
| V3 DTB | 9c352a5506b79986167922bd879a5be7c491edaf21cee8c311cc767ab8c1dc40 |
| V4.2 SD DTB | d7fcc8fd3af915ee4338f2821dd634f6f5bb9fe286b4ca2f0a176b94320a1f64 |
| V4.3-pre1 diagnostic module | c66a7ed9bffdb3bcbcb3b2faa842f184b352010888fbcc1c58542a4ba61b1a07 |
| V4.3 DTB | c45b2f8fcb97f97b900e73b8924de612409eb3d7a693a18fc0fa3878a5cae0f5 |

V4.3 built module size 347.3 KiB, source version B3F55A94837BFE402638709; vermagic 7.1.3-msm89x7-tabpower SMP preempt mod_unload aarch64. Its actual deployed full SHA-256 was not included in the latest visible logs, so it is not reconstructed here. The module is loaded manually and no auto-load or charge-enforcement service is established.

## 16. Engineering backlog by priority

**P0 — Current:** hardware charger ownership/compatibility, review stock JEITA mismatch, pack/temperature calibration, read-only safety policy tests, verify hardware protection boundaries, investigate inadequate USB input, preserve rollback.

**P1 — Foundation after safety:** durable root backup, reproducible package/build workflow, update guards, direct USB/LAN/local console recovery, SSH hardening and reliable storage mounting. Establish valid telemetry schema and logging budget.

**P2 — Core services:** independent DNS pilot & fallback, file synchronization, notifications and data model/API. Keep service failure isolation and resource measurements.

**P3 — Integration:** dashboard/Kiosk UI, remote administration, optional backlight/display improvements, status indicators, combined startup/shutdown and service interactions.

**P4 — Release and maintenance:** safe intended operating profile, independent recovery, supervised reliability qualification, versioned release, backup restore drills, security updates and incident runbook.

**Optional / not blocking:** Bluetooth features, LED/vibration feedback, battery health model improvements, dock support, native GPU acceleration, camera/audio only if needed. Avoid adding features simply because sensors exist.

## 17. Pause and resume record

At the final reported checkpoint, the experimental SD kernel and V4.3 DTB are active, the module is manually loaded, and both custom power supplies exist. The ATL nominal profile selection works. Latest safety output reports no inhibit reason detected in shadow mode, but two warnings persist and actual hardware validation is unverified. The precise latest GUI runtime state, battery condition, module persistence, and device health after this transcript are not known; no live checks were performed for this report.

The next session should begin with a read-only baseline snapshot and review of exact Qualcomm charging sources, not with an automatic patch or PMIC write. Confirm running kernel, DTB consumer names, driver version, fresh diagnostics, recovery availability and current module ownership. Review the safety case and choose explicitly whether an existing driver path is suitable. DNS, dashboard integration and additional services remain paused by agreement.

This checkpoint is suitable for a development pause. It does not certify the device for unattended charging or operation. No physical testing, kernel modifications or remote actions are recommended as part of this pause itself.

## 18. Evidence and scope notes

Primary evidence: the earlier 10-Tabserver-Engineering-Report.md, user's terminal transcripts from 1 January 2027, direct user descriptions of repaired charging jack and working touchscreen, router configuration screens, stock DT extraction, and experimental source/build outputs. Local hardware/source evidence takes precedence over generic assumptions. External references used for background include the original vendor Linux sources for Qualcomm battery/QG/JEITA concepts, Linux power_supply/IIO conventions and USFA lithium-ion consumer precautions. The exact vendor kernel revision and proprietary hardware documentation still require matching to this device; generic references are not sufficient for charge-control design.

The report deliberately avoids a fabricated percentage of project completion, a calendar release date, an unsupported claim that the OS was cloned, or a statement that V4.3 actively prevents overcharging. The future version names and architecture are proposals for the next planning discussion. The previous report remains historical; this report incorporates the GUI foundation, network reservation, later charger diagnostics, V4.3 and the battery-ID DTB checkpoint.

**End of master report — development paused.**
