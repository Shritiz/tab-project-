// SPDX-License-Identifier: GPL-2.0-only
#ifndef TS_MONITOR_H
#define TS_MONITOR_H
static inline int ts_cfg_bit(int raw, int bit)
{
    return raw < 0 || raw > 255 ? -1 : (raw >> bit) & 1;
}
static inline int ts_timer_minutes(int raw)
{
    return raw >= 0 && raw <= 3 ? 192 << raw : -1;
}
static inline const char *ts_flow(int valid, int ua)
{
    if (!valid) return "unknown";
    return ua < 0 ? "discharging" : ua > 0 ? "charging" : "zero";
}
static inline const char *ts_charge_phase(int raw)
{
    static const char *const phases[] = {
        "inhibited", "trickle", "precharge", "full_on",
        "taper", "terminated", "paused", "disabled"
    };
    return raw < 0 || raw > 255 ? "unknown" : phases[raw & 7];
}
#endif
