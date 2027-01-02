// SPDX-License-Identifier: GPL-2.0-only
#ifndef TS_PROTECTION_H
#define TS_PROTECTION_H
#include "monitor.h"
#include "safety_policy.h"

/* Describes cached configuration only. No positive safety verdict. */
static inline unsigned int ts_probe_alerts(int fresh, int cfg, int timeout, int timer)
{
    unsigned int alerts = 0;
    if (!fresh) return 1U;
    if (cfg < 0 || cfg > 255 || timeout < 0 || timeout > 255)
        alerts |= 2U;
    else {
        if (!(cfg & 2)) alerts |= 4U;
        if (!(cfg & 64)) alerts |= 8U;
        if (!(timeout & 128)) alerts |= 16U;
    }
    if (ts_timer_minutes(timer) < 0) alerts |= 32U;
    else if (timer != 2) alerts |= 64U;
    return alerts;
}
static inline const char *ts_screen(unsigned int flags, unsigned int alerts)
{
    if (flags & TS_INHIBIT_MASK) return "shadow_inhibit";
    if (alerts & (1U | 2U | 32U)) return "incomplete";
    if (flags || alerts) return "review_required";
    return "hardware_unverified";
}
#endif
