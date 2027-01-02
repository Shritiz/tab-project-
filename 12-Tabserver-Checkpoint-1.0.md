# 12 • Tabserver engineering report
**Checkpoint 1.0 · Lenovo Tab M10 HD TB-X505X · 1 January 2027, 22:44 IST**

The tablet now boots a custom Linux kernel, accepts SSH connections, runs a touchscreen desktop on demand and reports battery and USB measurements. V4.3 was restored before shutdown. V4.4-pre6 demonstrated that the driver can identify an inconsistent measurement during charging. **Unattended charging remains unverified.** The driver observes charging and cannot stop it.

## 1. What is working

| Area | Verified result | Remaining limitation |
|---|---|---|
| Recovery | Bootloader unlocked, TWRP tested and selected partitions backed up | A complete recovery drill is outstanding |
| Boot | Nura on the Alpine and postmarketOS base, lk2nd and a separate SD kernel selection | The test boot shares internal filesystems |
| Networking | SSH over Wi-Fi and USB, DHCP reservation configured | LAN DNS changes deferred |
| Display | Weston on DRM with Pixman, 800 × 1280 and Goodix touch | GPU acceleration and brightness control remain open |
| GUI lifecycle | Manual start, restart and stop on tty7 with return to tty1. Three Weston processes used about 28 MiB combined PSS | Full dashboard integration deferred |
| Power | Battery and USB supplies, charger readings, estimated charge and policy diagnostics | Temperature calibration, pack health and independent protection remain open |

Only the charging jack was replaced during the repair. The battery stayed in place. Its design capacity is 4,850 mAh. Actual usable capacity has not been measured.

## 2. Boot and recovery record

The active test kernel was `7.1.3-msm89x7-tabpower`. The SD partition labelled TABPOWER_BOOT supplies the kernel, initramfs and device tree selected by extlinux. The Linux root and mounted /boot were on loop0p2 and loop0p1 respectively. Changes to either can affect the shared installation.

The SD configuration selects `/tabpower-v43-dtbs/sdm429-lenovo-tbx505x.dtb`. The previous directory remains in place and `extlinux/extlinux.conf.before-v43` preserves the previous selection. The new device tree exposed battery_id as the sixth consumer channel. A post-boot check verified it. The module was loaded manually. Check its version after the next boot.

The earlier filesystem warning and qbootctl and rmtfs failures still warrant review. Preserve recovery media and inspect the filesystem offline before repairs.

## 3. Power driver milestones

| Version | Outcome |
|---|---|
| V3 and V4.2 | Added thermistor reporting and current integration. The early voltage-only estimate changed sharply on unplugging. The revised estimate was steadier in a short trial. |
| V4.3 | Added read-only policy checks. Battery ID near 675 mV selected the nominal ATL profile. The 10 kΩ beta 3435 temperature model remains uncalibrated. |
| V4.4-pre4 | Separated charger phase from net battery current and exposed timer and watchdog configuration. |
| V4.4-pre5 | Reproduced the offline review mask 0x5c in five consecutive samples. Three watchdog configuration bits were clear. Timer code 3 maps to 1,536 minutes, compared with the 768-minute reference. Timer activity and cutoff behavior are unknown. |
| V4.4-pre6 | Added timestamped records, snapshot IDs, acquisition duration, transition flags and power-balance checks. All four offline test programs passed. V4.3 was restored after testing. |

The two generic Qualcomm charger drivers were registered without a bound tablet charger device. The separate system watchdog reported inactive. The PMI632 temperature threshold codes differed from the stock ATL profile. A successful read or a policy result of no inhibit reason detected cannot establish that a hardware cutoff will work.

## 4. Measurement results

The first wall outlet delivered a reported 4.403–4.476 V at about 950 mA. The second gave 4.533–4.637 V at about 500 mA. The different loads prevent attribution to the socket, extension cord, cable, repaired jack or adapter. The next tests can use the intended location.

The single-thread Sysbench run reached 941.12 events/s over ten seconds and a peak observed CPU temperature of 33 °C. A near-zero USB reading while the battery still reported charging invalidated the energy comparison. Tabbench 0.2 found three inconsistent rows in 60 passive samples. Neither run supports ranking the profiles by efficiency.

### First pre6 hardware trial

Twenty reads covered 19 distinct snapshots. Seventeen unique records were valid. Every read passed the arithmetic check, which tests a different property from physical consistency.

| Snapshot | Observation | Interpretation |
|---|---|---|
| 17 | USB 5.254 V at 0.648 mA, about 0.0034 W. Battery reported +1.9555 W. | Inconsistent. The same record was read twice, 50 and 3,061 ms after capture. |
| 18 | USB 3.952 W, battery +1.871 W | Transition detected. Residual withheld. |
| 19 | USB 3.951 W, battery +1.875 W | Valid calculation resumed. |

USB remained reported online around the event. AICL status was 32 throughout the 20 reads. The data cannot distinguish a brief electrical event from sensor or sampling effects. Individual conversions remain sequential. The residual includes system consumption and conversion losses.

## 5. Shutdown record

| Item | Last observation |
|---|---|
| Driver and GUI | V4.3 active, GUI inactive |
| CPU | schedutil restored, 960–2,016 MHz, CPUs 0, 5, 6 and 7 online in the earlier inventory |
| Battery | Estimated 69.44%, 4.212 V, +453 mA, estimated 21.3 °C |
| Charger sensor | 25.84 °C |
| Resources | 1,517 MiB available RAM, zero swap used, 5.7 GiB free on root |

The laptop verified the checksum of the approximately 90 MB archive `tabserver-checkpoint-1.0-20270101.tar.gz` and shut down pmbootstrap. The tablet closed SSH after the poweroff request. Physical power-off and USB disconnection were not independently observed. No restore test was recorded.

## 6. Roadmap in priority order

1. **Preserve the baseline.** Verify the imported file inventory, keep a separate backup and rehearse restoration in a disposable directory. Confirm V4.3 and the SD boot selection on the next supervised boot.
2. **Resolve charging safety.** Confirm temperature calibration, threshold encoding, charge termination and independent fault handling against the device-specific implementation. Keep control writes disabled while these remain uncertain.
3. **Resume Tabbench 0.3 when requested.** Read one telemetry record per observation, deduplicate by module lifetime and snapshot ID, and separate transitions from steady measurements. Compare repeated equal-work runs using elapsed time and energy per completed task.
4. **Implement modular power profiles.** Evaluate the 1,305.6 MHz efficiency ceiling under load. Keep normal mode on schedutil. Measure whether performance mode improves response within the existing limits. Adaptive mode should use sustained input, battery and temperature trends, reduce optional load first and restore it gradually. The short idle trial has not established savings.
5. **Integrate services.** Add persistent storage, file sync, notifications and the touchscreen dashboard. Pilot DNS filtering on one client before wider rollout. Test restart, recovery and monitoring before continuous service.

## 7. Provenance

This report uses the recorded shell output, the first pre6 hardware trial, the passive CSV and reports 8–11. The archived software is experimental. The full kernel build environment and device-specific recovery data remain separate dependencies.

| Artifact | SHA-256 from the session |
|---|---|
| V4.3 device tree | `c45b2f8fcb97f97b900e73b8924de612409eb3d7a693a18fc0fa3878a5cae0f5` |
| V4.4-pre6 kernel module | `b779419266693c84f3c3fc9be0e74b542ba9f1b9b957a827a19d12d639467655` |
