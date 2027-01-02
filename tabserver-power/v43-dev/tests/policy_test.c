/* SPDX-License-Identifier: GPL-2.0-only */
#include <assert.h>
#include <stdio.h>
#include "../safety_policy.h"

static struct ts_policy_input baseline(void)
{
    return (struct ts_policy_input) {
        .reads_ok = 1, .v_ok = 1, .current_ok = 1, .adc_ok = 1,
        .temp_ok = 1, .qg_uv = 3942567, .adc_uv = 3930000,
        .current_ua = 124816, .temp_dc = 212,
        .status2 = 8, .temp_status = 0, .batif = 0,
        .fcc_raw = 20, .fv_raw = 75, .jeita_raw = 31,
        .soft_hot = 0x0fb3, .soft_cold = 0x257d,
        .hard_hot = 0x0d93, .hard_cold = 0x3733,
        .soc_cp = 5351, .online = 1, .profile = TS_PROFILE_ATL,
    };
}

#define CASE(field, value, expected) do {     \
    struct ts_policy_input s = baseline();   \
    s.field = (value);                        \
    assert(ts_policy_flags(&s) == (expected));\
    count++;                                  \
} while (0)

int main(void)
{
    int count = 0;
    struct ts_policy_input s = baseline();
    assert(ts_policy_flags(&s) == 0);
    count++;

    CASE(reads_ok, 0, TS_F_READ_ERROR);
    CASE(v_ok, 0, TS_F_READ_ERROR);
    CASE(adc_ok, 0, TS_F_READ_ERROR);
    CASE(current_ok, 0, TS_F_READ_ERROR);
    CASE(temp_ok, 0, TS_F_READ_ERROR);
    CASE(qg_uv, 2499999, TS_F_VOLTAGE_RANGE);
    CASE(qg_uv, 4350001, TS_F_VOLTAGE_RANGE | TS_F_VOLTAGE_DIFF);
    CASE(adc_uv, 3792566, TS_F_VOLTAGE_DIFF);
    CASE(current_ua, 6000001, TS_F_CURRENT_RANGE);
    CASE(current_ua, -6000001, TS_F_CURRENT_RANGE | TS_W_NEGATIVE_NET);
    CASE(temp_dc, 0, TS_F_TEMP_RANGE);
    CASE(temp_dc, 1, 0);
    CASE(temp_dc, 399, 0);
    CASE(temp_dc, 400, TS_F_TEMP_RANGE);
    CASE(status2, 2, TS_F_HW_BAT_OV);
    CASE(status2, -1, TS_F_READ_ERROR);
    CASE(temp_status, 0x30, TS_W_HW_SOFT_TEMP);
    CASE(temp_status, 0x0c, TS_F_HW_HARD_TEMP);
    CASE(temp_status, 0x03, TS_F_HW_AFP_TEMP);
    CASE(temp_status, -1, TS_F_READ_ERROR);
    CASE(batif, 0x80, TS_F_HW_VPH_OV);
    CASE(batif, 0x40, TS_F_HW_BUCK_OC);
    CASE(batif, 0x20, TS_F_HW_TERMINAL);
    CASE(batif, 0x10, TS_F_HW_THERM_ID);
    CASE(batif, 0x08, TS_F_HW_BAT_LOW);
    CASE(batif, 0x04, TS_F_HW_BAT_OV);
    CASE(batif, 0x02, 0); /* conversion complete, not a fault */
    CASE(batif, 0x01, TS_W_HW_TEMP_SIGNAL);
    CASE(batif, -1, TS_F_READ_ERROR);
    CASE(fcc_raw, 21, TS_F_CONFIG_RANGE);
    CASE(fv_raw, 76, TS_F_CONFIG_RANGE);
    CASE(jeita_raw, 0x0e, TS_W_JEITA_COMP);
    CASE(soc_cp, 8499, 0);
    CASE(soc_cp, 8500, TS_W_SOC_HIGH);
    CASE(soc_cp, -1, TS_W_SOC_UNAVAILABLE);
    CASE(profile, TS_PROFILE_UNAVAILABLE, TS_W_PROFILE_ASSUMED);
    CASE(profile, TS_PROFILE_UNKNOWN, TS_F_PROFILE);
    CASE(profile, TS_PROFILE_LWN, TS_F_PROFILE);
    CASE(profile, TS_PROFILE_ERROR, TS_F_PROFILE);
    CASE(current_ua, -34637, TS_W_NEGATIVE_NET);
    CASE(soft_hot, 0x1bff, TS_W_JEITA_MISMATCH);
    s.soft_hot = 0x1bff; s.soft_cold = 0x44c7;
    s.hard_hot = 0x15aa; s.hard_cold = 0x4aff;
    s.profile = TS_PROFILE_UNAVAILABLE;
    assert(ts_policy_flags(&s) == (TS_W_JEITA_MISMATCH | TS_W_PROFILE_ASSUMED));
    count++;
    assert(ts_identify_battery(673572) == TS_PROFILE_ATL); count++;
    assert(ts_identify_battery(325413) == TS_PROFILE_LWN); count++;
    assert(ts_identify_battery(0) == TS_PROFILE_ERROR); count++;
    assert(ts_identify_battery(1875000) == TS_PROFILE_ERROR); count++;
    assert(ts_identify_battery(1000000) == TS_PROFILE_UNKNOWN); count++;
    printf("%d policy and identification checks passed.\n", count);
    return 0;
}
