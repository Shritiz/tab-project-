// SPDX-License-Identifier: GPL-2.0-only
#ifndef TS_TELEMETRY_H
#define TS_TELEMETRY_H
/* Heuristics for reviewing data only. No control thresholds. */
struct ts_input {
    int uv, ua, usb_uw, battery_uw, residual, usb_ok, battery_ok;
    int programmed, settled, apsd, result, aicl, start_online, end_online;
    int duration, valid, transition, mismatch;
    unsigned int transitions, connects, disconnects, gaps;
    int low_uv, high_uv;
};
static inline int ts_power(int uv, int ua)
{
#ifdef __KERNEL__
    return (int)div_s64((s64)uv * ua, 1000000);
#else
    return (int)((long long)uv * ua / 1000000);
#endif
}
static inline int ts_limit(int code)
{
    return code >= 0 && code <= 60 ? code * 50000 : -1;
}
static inline int ts_step(int a, int b)
{
    return a-b > 500000 || b-a > 500000;
}
static inline void ts_review(struct ts_input *p, const struct ts_input *old)
{
    p->transitions = old->transitions;
    p->connects = old->connects;
    p->disconnects = old->disconnects;
    p->gaps = old->gaps;
    p->low_uv = old->low_uv;
    p->high_uv = old->high_uv;
    p->valid = p->usb_ok && p->battery_ok && p->end_online >= 0 &&
        p->start_online >= 0 && p->duration >= 0 && p->duration <= 250 &&
        p->programmed >= 0 && p->settled >= 0 && p->apsd >= 0 &&
        p->result >= 0 && p->aicl >= 0;
    if (!p->valid) {
        p->gaps++;
        return;
    }
    p->residual = p->usb_uw - p->battery_uw;
    p->mismatch = p->residual < 0;
    p->transition = p->start_online != p->end_online;
    if (old->valid) {
        if (old->end_online != p->end_online) {
            if (p->end_online) p->connects++;
            else p->disconnects++;
            p->transition = 1;
        }
        if (ts_step(p->usb_uw, old->usb_uw) ||
            p->settled != old->settled || p->programmed != old->programmed ||
            p->result != old->result)
            p->transition = 1;
    }
    if (p->transition) p->transitions++;
    if (p->end_online && p->uv > 0) {
        if (!p->low_uv || p->uv < p->low_uv) p->low_uv = p->uv;
        if (p->uv > p->high_uv) p->high_uv = p->uv;
    }
}
static inline const char *ts_quality(const struct ts_input *p, int fresh)
{
    if (!fresh) return "stale";
    if (!p->valid) return "unavailable";
    if (p->mismatch) return "inconsistent";
    if (p->transition) return "transient";
    return "valid";
}
#endif
