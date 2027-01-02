# Tabserver Power 4.3 — experimental shadow safety
**2027-01-01 • Lenovo TB-X505X • kernel 7.1.3-msm89x7-tabpower**

## What this is

A separate test revision based on the supplied V4.2 source. This is not
a production release and not an operational battery protection system.
It never changes charge current, float voltage, USB input limit, JEITA,
charger-enable state or any other PMIC charger configuration. It adds
a read-only, periodically refreshed safety report. It does not turn charging
off, shut the tablet down, send alerts on its own, or guarantee hardware safety.
Keep the original V4.2 module and SD boot configuration. Supervise charging;
do not leave this experimental setup charging unattended. Do not intentionally
heat, cool, overcharge, short, or discharge the battery to test the flags.
Stop using a battery showing swelling, excessive heat, leakage or abnormal odor.

## Contents

- tabserver_power.c: revised V4.3 driver, with existing battery/USB telemetry and
  SOC estimator retained.
- battery_profile.h: unchanged ATL stock data from V4.2.
- safety_policy.h: pure, separately testable flag classifier.
- Makefile: unchanged external-module Kbuild entry.
- tests/policy_test.c: 48 standalone synthetic policy/ID checks.

V4.3 works with the currently deployed five-channel V4.2 device tree.
The optional sixth ADC consumer named battery_id is supported, but absent
on that device tree. No DTB, kernel, bootloader, initramfs, SD partition,
eMMC or system service changes are needed for the initial module test.

## New read-only interface

    cat /sys/bus/platform/devices/tabserver-power/safety

The existing battery, USB and diagnostics sysfs interfaces remain available.
Safety samples poll on the existing approximately three-second delayed work.
The report is a cached, mutex-protected software snapshot; separate hardware
measurements in one poll are not simultaneous. It may miss brief events.
A snapshot older than nine seconds (including across suspend) is stale.
There is no event latching or persistent fault history yet.

The report contains raw charger status, battery thermal status, BATIF status,
JEITA compensation and threshold codes, charger current/voltage configuration,
timer configuration, battery gauge and ADC voltage, current, estimated pack
temperature, charger temperature, estimated SOC, input status, and ID state.
Unavailable raw registers use -1. For invalid current or temperature,
the numeric field uses 0 with a corresponding valid=0 flag. Do not interpret
that placeholder as a real reading. Negative charger temperature can be
legitimate; see sample_reads_ok. Raw fields are decimal.
Only the flag mask is printed in hex.

- mode=shadow_read_only
- charging_control_available=0
- hardware_validation=unverified
- shadow_decision=would_request_inhibit: one or more screening conditions or
  missing/stale data; this is a hypothetical request only.
- shadow_decision=unavailable_profile_unconfirmed: no inhibit reason detected
  in this sample, but identification is not available through the current DT.
- shadow_decision=no_inhibit_reason_detected: matched nominal ATL ID and no
  inhibit-class flags; does not mean safe to charge or that hardware works.
- sample_present=0: first sample has not been obtained yet.
- sample_reads_ok and sample_fresh describe availability, not calibration.

Each asserted bit also has a reason= line. Consumers must accept multiple
reason= lines instead of retaining only the last one.

| Bit | Mask | Classification |
|---:|---:|---|
| 0 | 0x000001 | read error |
| 1 | 0x000002 | battery voltage outside screening range |
| 2 | 0x000004 | voltage sources differ by more than 150 mV |
| 3 | 0x000008 | implausible gauge current |
| 4 | 0x000010 | estimated temperature at/beyond screening limit |
| 5 | 0x000020 | reference battery OV status |
| 6 | 0x000040 | reference hard temperature status |
| 7 | 0x000080 | reference AFP temperature status |
| 8 | 0x000100 | reference VPH OV |
| 9 | 0x000200 | reference buck OC |
| 10 | 0x000400 | reference battery terminal missing |
| 11 | 0x000800 | reference thermistor or ID missing |
| 12 | 0x001000 | reference battery low |
| 13 | 0x002000 | unsupported/unmatched/invalid pack ID |
| 14 | 0x004000 | missing/stale snapshot |
| 15 | 0x008000 | programmed charge settings above observed project ceiling |
| 16 | 0x010000 | reference soft temperature status |
| 17 | 0x020000 | reference battery temperature signal |
| 18 | 0x040000 | estimated SOC at or above 85% (advisory only) |
| 19 | 0x080000 | SOC unavailable |
| 20 | 0x100000 | ATL profile assumed, ID channel absent |
| 21 | 0x200000 | reference compensation bits incomplete |
| 22 | 0x400000 | input online but net current leaves battery |
| 23 | 0x800000 | JEITA threshold codes differ from stock ATL |

Bits 0–15 request the hypothetical inhibit; bits 16–23 are notices.
All of these are advisory in the running V4.3 module.

Screening bounds: 0–40 °C (boundary conservatively flagged), 2.5–4.35 V,
150 mV gauge/ADC difference, +/- 6 A implausibility bound inherited from
V4.2, FCC raw <=20 and FV raw <=75 (observed V4.2 1 A and 4.35 V).
These are software screening choices, not validated product operating
limits or recommendations for charging. The SOC high notice is intentionally
not an electrical safety cutoff. Actual battery capacity and SOC accuracy
are unknown.

## Thermal model / profile identification

Stock ATL NTC is nominally 10 kΩ at 25 °C with beta 3435 K. The nominal
100 kΩ pull-up and 1.875 V reference are used to calculate a 5 °C-step
lookup table in microvolts. Input still has only millivolt resolution.
The beta model is not a measured calibration and is not a replacement
for the factory/QG thermal algorithm or independent safety protection.

Prior BAT_ID reading ~673572 µV implies ~56 kΩ with that nominal divider;
consistent with the stock ATL identifier (56 kΩ +/-15%). LWN is 21 kΩ
+/-15%. Physical pack authenticity/condition is unverified. Existing DT
lacks the consumer channel, so do not confuse historical inference with
live ID verification. Unsupported or unreadable live ID invalidates SOC
and temperature reporting rather than pretending to have a correct model.

For a later separate DT test, append
  <&pmi632_adc ADC5_BAT_ID_100K_PU>
to the existing io-channels list under tabserver-power and append
  "battery_id"
to io-channel-names in the same position. Rebuild/deploy the DTB by the
known SD test procedure; keep the working DTB and rollback archive.
Do not change the currently working device tree during the initial test.

## Hardware diagnosis

The pre1 dump reports JEITA enable code 31 and a fast-charge timer code 3,
but these do not establish that the hard protection or timer is effective.
Reference SMB5 data decodes timer code 3 as 1536 minutes (25 h 36 min);
activation, conditions and exact PMI632 revision behavior are unverified.
Existing threshold bytes differ from the stock ATL DT settings; the
comparison is an investigation clue only. Do not write the stock codes
back or infer the actual thermal trip temperatures solely from this dump.
Some raw status bits are realtime signals, not history or proof of a fault.
The code deliberately does not read or clear interrupt latch registers.

## Verification and deployment

Host-only tests (no physical device use):

    cd v43-dev
    cc -std=c11 -Wall -Wextra -Werror -O2 tests/policy_test.c -o /tmp/tabserver-policy-test
    /tmp/tabserver-policy-test

The above 48 tests passed in the authoring environment. The actual ARM64
kernel module has NOT been compiled or loaded in that environment; you
must use your existing matching kernel build and test on the tablet.
No hardware fault has been induced. Raw decode, thermistor calibration,
polling behavior, and rollback must be reviewed on the target.

On the laptop, extract this archive in ~/.local/src/tabserver-power,
using a fresh v43-dev directory. The following assumes the existing
pmbootstrap native bind mount at /mnt/tabserver-power is active:

    pmbootstrap chroot --user -- sh -c '
    set -eu
    export PATH="/usr/lib/llvm23/bin:$PATH"
    src=/mnt/tabserver-power/linux-7.1.3-r1
    build="$HOME/tabserver-kbuild"
    mod="$HOME/tabserver-power-v4.3"
    test -f "$src/Makefile"
    test -f "$build/Module.symvers"
    mkdir -p "$mod"
    cp /mnt/tabserver-power/v43-dev/tabserver_power.c \
       /mnt/tabserver-power/v43-dev/battery_profile.h \
       /mnt/tabserver-power/v43-dev/safety_policy.h \
       /mnt/tabserver-power/v43-dev/Makefile "$mod/"
    make -C "$src" O="$build" M="$mod" ARCH=arm64 LLVM=1 \
        LOCALVERSION=-tabpower KBUILD_BUILD_VERSION=2-postmarketOS \
        CONFIG_DEBUG_INFO_BTF_MODULES= modules
    ls -lh "$mod/tabserver_power.ko"
    llvm-readelf -p .modinfo "$mod/tabserver_power.ko"
    '

Check version 4.3 and matching vermagic before transferring. Keep the
original module under its existing filename. On target do not unload or
replace the current driver until you have checked the build, checksum,
module identity and available rollback. No auto-loading is configured.
If the bind mount is absent, restore the verified laptop source bind
mount as previously done before retrying. If the build fails, stop and
inspect the log rather than patching around an unknown failure.

## References and limitations
- Qualcomm SMB5 reference register definitions (Android kernel source):
  https://android.googlesource.com/kernel/msm/+/4d487902957504a254a33c3d1ccf7302ed71597f/drivers/power/supply/qcom/smb5-reg.h
- US Fire Administration general lithium-ion battery fire safety:
  https://www.usfa.fema.gov/prevention/home-fires/prevent-fires/batteries/
- Local evidence: uploaded V4.2 source, supplied stock DT excerpts and
  4.3-pre1 device diagnostics, January 1, 2027.

The actual next safety milestones are corroborating the exact PMI632
register semantics, proving sensor calibration and identifying protection
behavior independently, then designing a single-owner, constrained
charge-control interface with failure recovery and supervised verification.
Do not deploy a 24/7 charger policy on this foundation alone.
