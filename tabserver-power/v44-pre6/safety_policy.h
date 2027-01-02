/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef TABSERVER_SAFETY_POLICY_H
#define TABSERVER_SAFETY_POLICY_H

/* Shadow policy only. These are project screening bounds, not certified limits. */
#define TS_MIN_TEMP_DC 0
#define TS_MAX_TEMP_DC 400
#define TS_MAX_BAT_UV 4350000
#define TS_MIN_BAT_UV 2500000
#define TS_MAX_DIFF_UV 150000
#define TS_MAX_CURRENT_UA 6000000
#define TS_STALE_MS 9000
#define TS_SOC_NOTICE_CP 8500

#define TS_F_READ_ERROR       (1U << 0)
#define TS_F_VOLTAGE_RANGE    (1U << 1)
#define TS_F_VOLTAGE_DIFF     (1U << 2)
#define TS_F_CURRENT_RANGE    (1U << 3)
#define TS_F_TEMP_RANGE       (1U << 4)
#define TS_F_HW_BAT_OV        (1U << 5)
#define TS_F_HW_HARD_TEMP     (1U << 6)
#define TS_F_HW_AFP_TEMP      (1U << 7)
#define TS_F_HW_VPH_OV        (1U << 8)
#define TS_F_HW_BUCK_OC       (1U << 9)
#define TS_F_HW_TERMINAL      (1U << 10)
#define TS_F_HW_THERM_ID      (1U << 11)
#define TS_F_HW_BAT_LOW       (1U << 12)
#define TS_F_PROFILE          (1U << 13)
#define TS_F_STALE            (1U << 14)
#define TS_F_CONFIG_RANGE     (1U << 15)
#define TS_W_HW_SOFT_TEMP     (1U << 16)
#define TS_W_HW_TEMP_SIGNAL   (1U << 17)
#define TS_W_SOC_HIGH         (1U << 18)
#define TS_W_SOC_UNAVAILABLE  (1U << 19)
#define TS_W_PROFILE_ASSUMED  (1U << 20)
#define TS_W_JEITA_COMP       (1U << 21)
#define TS_W_NEGATIVE_NET     (1U << 22)
#define TS_W_JEITA_MISMATCH   (1U << 23)

#define TS_INHIBIT_MASK 0x0000ffffU

enum ts_profile {
    TS_PROFILE_UNAVAILABLE = 0,
    TS_PROFILE_ATL,
    TS_PROFILE_LWN,
    TS_PROFILE_UNKNOWN,
    TS_PROFILE_ERROR,
};

struct ts_policy_input {
    int reads_ok;
    int v_ok, current_ok, adc_ok, temp_ok;
    int qg_uv, adc_uv, current_ua, temp_dc;
    int status2, temp_status, batif;
    int fcc_raw, fv_raw, jeita_raw;
    int soft_hot, soft_cold, hard_hot, hard_cold;
    int soc_cp, online;
    enum ts_profile profile;
};

/* BAT_ID channel returns uV in this ADC implementation, despite IIO temp label.
 * 100k pull-up, 1.875 V nominal reference, +/-15% stock profile tolerance.
 * Integer voltage windows are calculated from those resistance bounds.
 */
static inline enum ts_profile ts_identify_battery(int uv)
{
    if (uv <= 0 || uv >= 1875000)
        return TS_PROFILE_ERROR;
    if (uv >= 604675 && uv <= 734489)
        return TS_PROFILE_ATL;
    if (uv >= 283994 && uv <= 364730)
        return TS_PROFILE_LWN;
    return TS_PROFILE_UNKNOWN;
}

static inline unsigned int ts_policy_flags(const struct ts_policy_input *s)
{
    unsigned int f = 0;
    int hi, lo;

    if (!s->reads_ok || !s->v_ok || !s->adc_ok ||
        !s->current_ok || !s->temp_ok || s->status2 < 0 ||
        s->temp_status < 0 || s->batif < 0 || s->fcc_raw < 0 ||
        s->fv_raw < 0 || s->jeita_raw < 0 || s->soft_hot < 0 ||
        s->soft_cold < 0 || s->hard_hot < 0 || s->hard_cold < 0)
        f |= TS_F_READ_ERROR;
    if ((s->v_ok && (s->qg_uv < TS_MIN_BAT_UV || s->qg_uv > TS_MAX_BAT_UV)) ||
        (s->adc_ok && (s->adc_uv < TS_MIN_BAT_UV || s->adc_uv > TS_MAX_BAT_UV)))
        f |= TS_F_VOLTAGE_RANGE;
    if (s->v_ok && s->adc_ok && s->qg_uv >= TS_MIN_BAT_UV &&
        s->qg_uv <= 4600000 && s->adc_uv >= TS_MIN_BAT_UV && s->adc_uv <= 4600000) {
        hi = s->qg_uv > s->adc_uv ? s->qg_uv : s->adc_uv;
        lo = s->qg_uv < s->adc_uv ? s->qg_uv : s->adc_uv;
        if (hi - lo > TS_MAX_DIFF_UV)
            f |= TS_F_VOLTAGE_DIFF;
    }
    if (s->current_ok && (s->current_ua < -TS_MAX_CURRENT_UA ||
                          s->current_ua > TS_MAX_CURRENT_UA))
        f |= TS_F_CURRENT_RANGE;
    if (s->temp_ok && (s->temp_dc <= TS_MIN_TEMP_DC ||
                       s->temp_dc >= TS_MAX_TEMP_DC))
        f |= TS_F_TEMP_RANGE;

    /* Negative raw values are read errors, never a set of asserted bits. */
    if (s->status2 >= 0 && (s->status2 & 0x02))
        f |= TS_F_HW_BAT_OV;
    if (s->temp_status >= 0) {
        if (s->temp_status & 0x30) f |= TS_W_HW_SOFT_TEMP;
        if (s->temp_status & 0x0c) f |= TS_F_HW_HARD_TEMP;
        if (s->temp_status & 0x03) f |= TS_F_HW_AFP_TEMP;
    }
    if (s->batif >= 0) {
        if (s->batif & 0x80) f |= TS_F_HW_VPH_OV;
        if (s->batif & 0x40) f |= TS_F_HW_BUCK_OC;
        if (s->batif & 0x20) f |= TS_F_HW_TERMINAL;
        if (s->batif & 0x10) f |= TS_F_HW_THERM_ID;
        if (s->batif & 0x08) f |= TS_F_HW_BAT_LOW;
        if (s->batif & 0x04) f |= TS_F_HW_BAT_OV;
        if (s->batif & 0x01) f |= TS_W_HW_TEMP_SIGNAL;
    }

    /* Existing V4.2 observed 1 A / 4.35 V ceilings, not stock maxima. */
    if (s->fcc_raw > 20 || s->fv_raw > 75)
        f |= TS_F_CONFIG_RANGE;
    if (s->profile == TS_PROFILE_UNAVAILABLE)
        f |= TS_W_PROFILE_ASSUMED;
    else if (s->profile != TS_PROFILE_ATL)
        f |= TS_F_PROFILE;
    if (s->soc_cp < 0 || s->soc_cp > 10000)
        f |= TS_W_SOC_UNAVAILABLE;
    else if (s->soc_cp >= TS_SOC_NOTICE_CP)
        f |= TS_W_SOC_HIGH;
    if (s->jeita_raw >= 0 && (s->jeita_raw & 0x0f) != 0x0f)
        f |= TS_W_JEITA_COMP;

    /* Reference register byte order; stock DT ATL codes are comparisons only. */
    if (s->soft_hot >= 0 && s->soft_cold >= 0 &&
        s->hard_hot >= 0 && s->hard_cold >= 0 &&
        (s->soft_hot != 0x0fb3 || s->soft_cold != 0x257d ||
         s->hard_hot != 0x0d93 || s->hard_cold != 0x3733))
        f |= TS_W_JEITA_MISMATCH;

    if (s->online == 1 && s->current_ok && s->current_ua < 0)
        f |= TS_W_NEGATIVE_NET;
    return f;
}
#endif
