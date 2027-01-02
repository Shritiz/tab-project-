# Tabserver 4.4-pre6 | Experimental read-only telemetry
Extract beside v44-pre5 under ~/.local/src/tabserver-power on the laptop.
Run sh v44-pre6/build.sh with the existing project bind mount and prepared
tabserver-kbuild. Runs offline tests then builds only. No transfer, boot changes,
module loading, CPU settings, watchdog servicing or charger configuration writes.

## Measurement contract
Read /sys/bus/platform/devices/tabserver-power/telemetry once per record.
Capture starts at probe and repeats roughly every three seconds. Deduplicate
snapshot_id within one module lifetime. Reset history after reload. Check IDs
when joining diagnostics and safety. Individual sysfs calls and uevent
properties can still cross a publication boundary. Tabbench 0.2 is a legacy
reader and should not count its one-second polls as independent observations.

Times use boot milliseconds. Voltage/current pairs are sequential conversions.
Power is signed microvolts times microamps divided by one million, truncated
toward zero. Positive battery current means charge entering the pack. Offline
USB current is assumed zero. Electrical fields are omitted for invalid pairs.
A stale snapshot may retain historical values. Use the residual only when
power_balance_valid=1. It includes conversion losses. Quality describes the
electrical calculation only, never battery safety. Consult safety separately.
Temperature calibration, pack health and independent cutoff are unverified.
No automatic safety actions. Preserve the V4.3 rollback module.

Review rules: age over 9 s, failed electrical/controller reads, acquisition
over 250 ms, negative residual, USB step over 0.5 W, source/limit changes
or different online readings bracketing acquisition. The timing and step
criteria are experimental filters. Counts and voltage extrema are sampled,
not hardware event logs. Zero minimum means no online minimum yet.
AICL bits 6 and 0 follow the supplied SMB5 reference. Other bits remain raw.
APSD 2 remains Unknown in the existing Linux USB mapping. No rerun timing
inferred. No claim of simultaneous ADC conversion or short-event detection.
