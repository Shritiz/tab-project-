// SPDX-License-Identifier: GPL-2.0-only

#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/device.h>
#include <linux/of.h>
#include <linux/spmi.h>
#include <linux/regmap.h>
#include <linux/power_supply.h>
#include <linux/math64.h>
#include <linux/err.h>
#include <linux/workqueue.h>
#include <linux/jiffies.h>
#include <linux/compiler.h>
#include <linux/platform_device.h>
#include <linux/iio/consumer.h>
#include <linux/slab.h>
#include <linux/timekeeping.h>
#include <linux/mutex.h>
#include "safety_policy.h"
#include "battery_profile.h"

#define ICL_STATUS_REG 0x1107
#define ICL_CONFIG_REG 0x1370
#define APSD_STATUS_REG 0x1307
#define APSD_RESULT_REG 0x1308
#define AICL_STATUS_REG 0x110a
#define FCC_CONFIG_REG 0x1061
#define FV_CONFIG_REG 0x1070

#define FULL_UAMS ((s64)TABSERVER_DESIGN_UAH * 3600000)
#define SEED_SAMPLES 7

#define PMIC_PATH "/soc@0/spmi@200f000/pmic@2"

#define CHG_STATUS1  0x1006
#define CHG_STATUS2  0x1007
#define POWER_PATH   0x110b
#define QG_VOLTAGE   0x48c0
#define QG_CURRENT   0x48c2

/* SMB5 reference register map; exact PMI632 behavior is not certified. */
#define BAT_TEMP_STATUS_REG 0x100d
#define BATIF_RT_REG        0x1210
#define CHG_MODE_STATUS_REG 0x100b
#define CHARGER_CFG2_REG    0x1051
#define JEITA_ENABLE_REG    0x1090
#define JEITA_HOT_COMP_REG  0x1092
#define JEITA_COLD_COMP_REG 0x1093
#define JEITA_SOFT_HOT_REG  0x1094
#define JEITA_SOFT_COLD_REG 0x1096
#define JEITA_HARD_HOT_REG  0x1098
#define JEITA_HARD_COLD_REG 0x109a
#include "protection.h"
#define SAFETY_TIMER_REG    0x10a2

#include "telemetry.h"
struct ts_safety_snapshot {
    struct ts_input input;
    unsigned long long id;
    int status, charge, charger_ok;
    struct ts_policy_input in;
    s64 sampled_ms;
    unsigned int flags;
    bool sampled;
    int therm_mv, batt_id_uv, charger_mc;
    int charger_mode, charger_cfg2, chg_status1, power_path;
    int hot_comp, cold_comp, timer_raw, wd_cfg, wd_timeout;
};

struct tabserver_power {
    struct spmi_device *pmic;
    struct iio_channel *therm;
    struct iio_channel *usb_v;
    struct iio_channel *usb_i;
    struct iio_channel *battery_v;
    struct iio_channel *charger_temp;
    struct iio_channel *battery_id;

    struct mutex safety_lock;
    struct ts_safety_snapshot safety;
    struct power_supply *battery;
    struct power_supply *usb;
    struct delayed_work notify_work;
    bool stopping;
    bool last_temp_valid;
    int last_online;
    int last_status;
    int last_temp;
    int seed[SEED_SAMPLES];
    int seed_count;
    int seed_status;
    int est_soc_cp;
    int est_charge_uah;
    int previous_ua;
    s64 previous_ms;
    s64 charge_uams;
};

static int read16(struct regmap *map, unsigned int addr, u16 *raw)
{
    u8 data[2];
    int ret;

    ret = regmap_bulk_read(map, addr, data, sizeof(data));

    if (!ret)
        *raw = ((u16)data[1] << 8) | data[0];

    return ret;
}

static int get_online(struct regmap *map, int *online)
{
    unsigned int path;
    int ret;

    ret = regmap_read(map, POWER_PATH, &path);

    if (!ret)
        *online = ((path & 0x11) == 0x11);

    return ret;
}


/* ATL stock NTC nominal model: 10k at 25 C, beta 3435 K,
 * 100k pull-up to 1.875 V. The IIO channel reports integer mV.
 * This remains an estimate, not a calibrated pack temperature.
 */
static const int ntc_uv[] = {
    1336635, 1210627, 1078661, 946313, 818796, 700232, 593301, 499254,
    418172, 349328, 291525, 243369, 203451, 170455, 143209, 120706,
    102097, 86678, 73868, 63195, 54273, 46790, 40492, 35171,
    30661, 26823, 23547, 20740, 18326
};

static int thermistor_estimate(int mv, int *temp)
{
    int uv, i;

    if (mv <= 0 || mv >= 1875)
        return -ENODATA;

    uv = mv * 1000;
    if (uv > ntc_uv[0] + 500 ||
        uv < ntc_uv[ARRAY_SIZE(ntc_uv) - 1] - 500)
        return -ENODATA;

    uv = clamp(uv, ntc_uv[ARRAY_SIZE(ntc_uv) - 1], ntc_uv[0]);
    for (i = 0; i < ARRAY_SIZE(ntc_uv) - 1; i++) {
        if (uv >= ntc_uv[i + 1]) {
            *temp = -400 + i * 50 +
                DIV_ROUND_CLOSEST((ntc_uv[i] - uv) * 50,
                                  ntc_uv[i] - ntc_uv[i + 1]);
            return 0;
        }
    }
    return -ENODATA;
}


static int adc_read(struct iio_channel *channel, int *value)
{
    int ret = iio_read_channel_processed(channel, value);

    return ret < 0 ? ret : 0;
}


static int snapshot_copy(struct tabserver_power *op, struct ts_safety_snapshot *x)
{
    s64 age;

    mutex_lock(&op->safety_lock);
    *x = op->safety;
    mutex_unlock(&op->safety_lock);
    age = ktime_to_ms(ktime_get_boottime()) - x->sampled_ms;
    return x->sampled && age >= 0 && age <= TS_STALE_MS;
}

static int source_type(const struct ts_input *p)
{
    if (p->end_online != 1 || p->apsd < 0 || !(p->apsd & 1) || p->result < 0)
        return POWER_SUPPLY_USB_TYPE_UNKNOWN;
    switch (p->result & 127) {
    case 1: return POWER_SUPPLY_USB_TYPE_SDP;
    case 4: return POWER_SUPPLY_USB_TYPE_CDP;
    case 8: return POWER_SUPPLY_USB_TYPE_DCP;
    default: return POWER_SUPPLY_USB_TYPE_UNKNOWN;
    }
}

static int get_property(struct power_supply *psy, enum power_supply_property prop,
                        union power_supply_propval *val)
{
    struct tabserver_power *op = power_supply_get_drvdata(psy);
    struct ts_safety_snapshot x;
    struct ts_input *p = &x.input;
    bool usb = psy->desc->type == POWER_SUPPLY_TYPE_USB;
    int v;

    if (prop == POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN) {
        val->intval = TABSERVER_DESIGN_UAH;
        return 0;
    }
    if (!snapshot_copy(op, &x)) return -ENODATA;
    switch (prop) {
    case POWER_SUPPLY_PROP_ONLINE: v = x.in.online; break;
    case POWER_SUPPLY_PROP_STATUS: v = x.status; break;
    case POWER_SUPPLY_PROP_USB_TYPE: v = source_type(p); break;
    case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT: v = p->settled; break;
    case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT: v = ts_limit(x.in.fcc_raw); break;
    case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
        if (x.in.fv_raw < 0 || x.in.fv_raw > 120) return -ENODATA;
        v = 3600000 + 10000*x.in.fv_raw;
        break;
    case POWER_SUPPLY_PROP_TEMP:
        if (!x.in.temp_ok) return -ENODATA;
        val->intval = x.in.temp_dc;
        return 0;
    case POWER_SUPPLY_PROP_CURRENT_NOW:
    case POWER_SUPPLY_PROP_VOLTAGE_NOW:
    case POWER_SUPPLY_PROP_POWER_NOW:
        if (!(usb ? p->usb_ok : p->battery_ok)) return -ENODATA;
        if (prop == POWER_SUPPLY_PROP_CURRENT_NOW)
            val->intval = usb ? p->ua : x.in.current_ua;
        else if (prop == POWER_SUPPLY_PROP_VOLTAGE_NOW)
            val->intval = usb ? p->uv : x.in.qg_uv;
        else
            val->intval = usb ? p->usb_uw : p->battery_uw;
        return 0;
    default: return -EINVAL;
    }
    if (v < 0) return -ENODATA;
    val->intval = v;
    return 0;
}

static int profile_voltage(bool second, int row, int temp)
{
    const int *temps = second ? v2_temps : v1_temps;
    int n = second ? ARRAY_SIZE(v2_temps) : ARRAY_SIZE(v1_temps);
    int i, a, b;

    if (temp < temps[0] || temp > temps[n - 1])
        return -ENODATA;

    for (i = 0; i < n - 1; i++) {
        if (temp > temps[i + 1])
            continue;

        a = second ? v2_uv[row][i] : v1_uv[row][i];
        b = second ? v2_uv[row][i + 1] : v1_uv[row][i + 1];

        return a + DIV_ROUND_CLOSEST(
            (b - a) * (temp - temps[i]),
            temps[i + 1] - temps[i]);
    }

    return -ENODATA;
}

static int profile_soc(bool second, int uv, int temp)
{
    int i, hi, lo;

    for (i = 0; i < ARRAY_SIZE(soc_rows) - 1; i++) {
        hi = profile_voltage(second, i, temp);
        lo = profile_voltage(second, i + 1, temp);

        if (hi < 0 || lo < 0)
            return -ENODATA;

        if (hi > lo && uv <= hi && uv >= lo)
            return soc_rows[i] - DIV_ROUND_CLOSEST(
                (hi - uv) * (soc_rows[i] - soc_rows[i + 1]),
                hi - lo);
    }

    return -ENODATA;
}

static void invalidate_estimate(struct tabserver_power *op)
{
    op->seed_count = 0;
    op->previous_ms = 0;

    WRITE_ONCE(op->est_soc_cp, -1);
    WRITE_ONCE(op->est_charge_uah, -1);
}

static void update_soc(struct tabserver_power *op, struct ts_safety_snapshot *snap)
{
    union power_supply_propval v, c, t, st;
    int independent, corrected, a, b, i, j, x;
    s64 now, dt;

    if (!snap->input.battery_ok || !snap->in.temp_ok ||
        !snap->in.adc_ok || snap->status < 0 || snap->input.duration > 250)
        goto invalid;
    v.intval = snap->in.qg_uv;
    c.intval = snap->in.current_ua;
    t.intval = snap->in.temp_dc;
    st.intval = snap->status;
    independent = snap->in.adc_uv;

    if (abs(c.intval) > 6000000 ||
        abs(v.intval - independent) > 150000 ||
        independent < 2500000 || independent > 4600000)
        goto invalid;

    now = ktime_to_ms(ktime_get_boottime());

    if (op->previous_ms && now - op->previous_ms > 9000)
        goto invalid;

    if (op->seed_count < SEED_SAMPLES) {
        if (st.intval != POWER_SUPPLY_STATUS_CHARGING &&
            st.intval != POWER_SUPPLY_STATUS_DISCHARGING)
            goto invalid;

        if (op->seed_status != st.intval) {
            op->seed_count = 0;
            op->seed_status = st.intval;
        }

        corrected = v.intval - div_s64(
            (s64)c.intval * TABSERVER_EFFECTIVE_MOHM, 1000);

        a = profile_soc(false, corrected, t.intval);
        b = profile_soc(true, corrected, t.intval);

        if (a < 0 || b < 0)
            goto invalid;

        op->seed[op->seed_count++] = (a + b) / 2;
        op->previous_ms = now;
        op->previous_ua = c.intval;

        if (op->seed_count < SEED_SAMPLES)
            return;

        for (i = 1; i < SEED_SAMPLES; i++) {
            x = op->seed[i];
            j = i;

            while (j > 0 && op->seed[j - 1] > x) {
                op->seed[j] = op->seed[j - 1];
                j--;
            }

            op->seed[j] = x;
        }

        op->charge_uams = div_s64(
            FULL_UAMS * op->seed[SEED_SAMPLES / 2], 10000);

    } else {
        dt = now - op->previous_ms;

        if (dt <= 0 || dt > 9000)
            goto invalid;

        op->charge_uams += div_s64(
            (s64)(op->previous_ua + c.intval) * dt, 2);

        op->charge_uams = clamp_t(s64, op->charge_uams, 0, FULL_UAMS);
        op->previous_ms = now;
        op->previous_ua = c.intval;
    }

    WRITE_ONCE(op->est_soc_cp,
        (int)div64_s64(op->charge_uams * 10000, FULL_UAMS));

    WRITE_ONCE(op->est_charge_uah,
        (int)div_s64(op->charge_uams, 3600000));

    return;

invalid:
    invalidate_estimate(op);
}

/* Reads only. Caller holds the PMIC device lock. */
static int safety_reg(struct regmap *map, unsigned int addr)
{
    unsigned int val;

    if (!map || regmap_read(map, addr, &val) || val > 255)
        return -1;
    return val;
}

static int safety_word_be(struct regmap *map, unsigned int addr)
{
    int hi = safety_reg(map, addr);
    int lo = safety_reg(map, addr + 1);

    if (hi < 0 || lo < 0)
        return -1;
    return (hi << 8) | lo;
}

static void collect_safety(struct tabserver_power *op)
{
    struct ts_safety_snapshot x = {};
    struct ts_policy_input *in = &x.in;
    struct ts_input *p = &x.input;
    int sense;
    u16 raw;
    struct regmap *map;
    bool charger_temp_ok;

    x.sampled = true;
    x.sampled_ms = ktime_to_ms(ktime_get_boottime());
    x.therm_mv = -1;
    x.batt_id_uv = -1;
    x.charger_mc = -1;

    p->start_online = -1;
    device_lock(&op->pmic->dev);
    map = op->pmic->dev.driver ? dev_get_regmap(&op->pmic->dev, NULL) : NULL;
    if (map) get_online(map, &p->start_online);
    device_unlock(&op->pmic->dev);
    p->uv = p->ua = -1;
    if (!adc_read(op->usb_v, &p->uv) && p->uv >= 0 && p->uv <= 20000000) {
        if (p->start_online == 0)
            p->ua = 0;
        else if (p->start_online == 1 && !adc_read(op->usb_i, &sense) &&
                 sense >= 0 && sense <= 1200000)
            p->ua = DIV_ROUND_CLOSEST(sense * 5, 2);
    } else {
        p->uv = -1;
    }
    in->qg_uv = -1;
    device_lock(&op->pmic->dev);
    map = op->pmic->dev.driver ? dev_get_regmap(&op->pmic->dev, NULL) : NULL;
    if (map && !read16(map, QG_VOLTAGE, &raw)) {
        in->qg_uv = div_u64((u64)raw * 194637, 1000);
        in->v_ok = in->qg_uv >= 2500000 && in->qg_uv <= 4600000;
    }
    if (map && !read16(map, QG_CURRENT, &raw) && raw != 0x8000) {
        in->current_ua = -(int)div_s64((s64)(s16)raw * 152588, 1000);
        in->current_ok = 1;
    }
    device_unlock(&op->pmic->dev);
    p->battery_ok = in->v_ok && in->current_ok;
    if (p->battery_ok) p->battery_uw = ts_power(in->qg_uv, in->current_ua);
    in->adc_ok = !adc_read(op->battery_v, &in->adc_uv);
    if (!in->adc_ok)
        in->adc_uv = -1;
    if (!adc_read(op->therm, &x.therm_mv))
        in->temp_ok = !thermistor_estimate(x.therm_mv, &in->temp_dc);
    else
        x.therm_mv = -1;
    charger_temp_ok = !adc_read(op->charger_temp, &x.charger_mc);
    if (!charger_temp_ok)
        x.charger_mc = -1;

    in->profile = TS_PROFILE_UNAVAILABLE;
    if (op->battery_id) {
        if (adc_read(op->battery_id, &x.batt_id_uv)) {
            x.batt_id_uv = -1;
            in->profile = TS_PROFILE_ERROR;
        } else {
            in->profile = ts_identify_battery(x.batt_id_uv);
        }
    }



    /* V4.2 SOC and temperature model is ATL only. Do not publish
     * a valid SOC when an available battery ID disagrees. */
    if (in->profile != TS_PROFILE_ATL &&
        in->profile != TS_PROFILE_UNAVAILABLE) {
        in->temp_ok = 0;
        invalidate_estimate(op);
    }


    device_lock(&op->pmic->dev);
    map = op->pmic->dev.driver ?
          dev_get_regmap(&op->pmic->dev, NULL) : NULL;
    in->status2 = safety_reg(map, CHG_STATUS2);
    in->temp_status = safety_reg(map, BAT_TEMP_STATUS_REG);
    in->batif = safety_reg(map, BATIF_RT_REG);
    in->fcc_raw = safety_reg(map, FCC_CONFIG_REG);
    in->fv_raw = safety_reg(map, FV_CONFIG_REG);
    in->jeita_raw = safety_reg(map, JEITA_ENABLE_REG);
    in->soft_hot = safety_word_be(map, JEITA_SOFT_HOT_REG);
    in->soft_cold = safety_word_be(map, JEITA_SOFT_COLD_REG);
    in->hard_hot = safety_word_be(map, JEITA_HARD_HOT_REG);
    in->hard_cold = safety_word_be(map, JEITA_HARD_COLD_REG);
    x.charger_mode = safety_reg(map, CHG_MODE_STATUS_REG);
    x.charger_cfg2 = safety_reg(map, CHARGER_CFG2_REG);
    x.hot_comp = safety_reg(map, JEITA_HOT_COMP_REG);
    x.cold_comp = safety_reg(map, JEITA_COLD_COMP_REG);
    /* SMB5 reference MISC_BASE + 0x51 and +0x53. No watchdog servicing. */
    x.wd_cfg = safety_reg(map, 0x1651);
    x.wd_timeout = safety_reg(map, 0x1653);
    x.timer_raw = safety_reg(map, SAFETY_TIMER_REG);
    x.chg_status1 = safety_reg(map, CHG_STATUS1);
    p->programmed = ts_limit(safety_reg(map, ICL_CONFIG_REG));
    p->settled = ts_limit(safety_reg(map, ICL_STATUS_REG));
    p->apsd = safety_reg(map, APSD_STATUS_REG);
    p->result = safety_reg(map, APSD_RESULT_REG);
    p->aicl = safety_reg(map, AICL_STATUS_REG);
    x.power_path = safety_reg(map, POWER_PATH);
    device_unlock(&op->pmic->dev);

    in->online = x.power_path < 0 ? -1 :
                 ((x.power_path & 0x11) == 0x11);
    in->reads_ok = in->status2 >= 0 && in->temp_status >= 0 &&
        in->batif >= 0 && in->fcc_raw >= 0 && in->fv_raw >= 0 &&
        in->jeita_raw >= 0 && in->soft_hot >= 0 && in->soft_cold >= 0 &&
        in->hard_hot >= 0 && in->hard_cold >= 0 && x.charger_mode >= 0 &&
        x.charger_cfg2 >= 0 && x.hot_comp >= 0 && x.cold_comp >= 0 &&
        x.timer_raw >= 0 && x.chg_status1 >= 0 && x.power_path >= 0 &&
        charger_temp_ok && x.charger_mc >= -40000 && x.charger_mc <= 150000;
    p->end_online = in->online;
    p->duration = ktime_to_ms(ktime_get_boottime()) - x.sampled_ms;
    p->usb_ok = p->ua >= 0 && p->uv >= 0 &&
        (p->start_online == 0 || p->uv > 0);
    if (p->usb_ok) p->usb_uw = ts_power(p->uv,p->ua);
    x.status = -1;
    if (in->online == 0) x.status = POWER_SUPPLY_STATUS_DISCHARGING;
    else if (in->online == 1 && in->status2 >= 0 && x.chg_status1 >= 0)
        x.status = !(in->status2 & BIT(1)) && (x.chg_status1 & 7) >= 1 &&
            (x.chg_status1 & 7) <= 4 ? POWER_SUPPLY_STATUS_CHARGING :
            POWER_SUPPLY_STATUS_NOT_CHARGING;
    update_soc(op, &x);
    in->soc_cp = READ_ONCE(op->est_soc_cp);
    x.charge = READ_ONCE(op->est_charge_uah);
    x.charger_ok = charger_temp_ok && x.charger_mc >= -40000 && x.charger_mc <= 150000;
    x.flags = ts_policy_flags(in);

    mutex_lock(&op->safety_lock);
    x.id = op->safety.id + 1;
    ts_review(p, &op->safety.input);
    if (p->start_online != p->end_online) p->usb_ok = 0;
    op->safety = x;
    mutex_unlock(&op->safety_lock);
}

static void notify_poll(struct work_struct *work)
{
    struct tabserver_power *op =
        container_of(to_delayed_work(work),
                     struct tabserver_power, notify_work);

    union power_supply_propval val;
    bool changed = false;
    bool valid;

    collect_safety(op);
    if (!get_property(op->usb, POWER_SUPPLY_PROP_ONLINE, &val)) {
        if (val.intval != op->last_online) {
            op->last_online = val.intval;
            power_supply_changed(op->usb);
            changed = true;
        }
    }

    if (!get_property(op->battery, POWER_SUPPLY_PROP_STATUS, &val)) {
        if (val.intval != op->last_status) {
            op->last_status = val.intval;
            changed = true;
        }
    }

    valid = !get_property(op->battery, POWER_SUPPLY_PROP_TEMP, &val);

    if (valid != op->last_temp_valid ||
        (valid && abs(val.intval - op->last_temp) >= 10)) {
        op->last_temp_valid = valid;
        if (valid)
            op->last_temp = val.intval;
        changed = true;
    }



    if (changed)
        power_supply_changed(op->battery);

    if (!READ_ONCE(op->stopping))
        schedule_delayed_work(&op->notify_work,
                              msecs_to_jiffies(3000));
}

static enum power_supply_property battery_props[] = {
    POWER_SUPPLY_PROP_STATUS,
    POWER_SUPPLY_PROP_VOLTAGE_NOW,
    POWER_SUPPLY_PROP_CURRENT_NOW,
    POWER_SUPPLY_PROP_TEMP,
    POWER_SUPPLY_PROP_POWER_NOW,
    POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN,
    POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT,
    POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE,
};

static enum power_supply_property usb_props[] = {
    POWER_SUPPLY_PROP_ONLINE,
    POWER_SUPPLY_PROP_VOLTAGE_NOW,
    POWER_SUPPLY_PROP_CURRENT_NOW,
    POWER_SUPPLY_PROP_POWER_NOW,
    POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT,
    POWER_SUPPLY_PROP_USB_TYPE,
};

static const struct power_supply_desc battery_desc = {
    .name = "tabserver-battery",
    .type = POWER_SUPPLY_TYPE_BATTERY,
    .no_thermal = true,
    .properties = battery_props,
    .num_properties = ARRAY_SIZE(battery_props),
    .get_property = get_property,
};

static const struct power_supply_desc usb_desc = {
    .name = "tabserver-usb",
    .type = POWER_SUPPLY_TYPE_USB,
    .usb_types = BIT(POWER_SUPPLY_USB_TYPE_UNKNOWN) |
                 BIT(POWER_SUPPLY_USB_TYPE_SDP) |
                 BIT(POWER_SUPPLY_USB_TYPE_CDP) |
                 BIT(POWER_SUPPLY_USB_TYPE_DCP),
    .properties = usb_props,
    .num_properties = ARRAY_SIZE(usb_props),
    .get_property = get_property,
};


static int tabserver_power_probe(struct platform_device *pdev)
{
    struct device *dev = &pdev->dev;
    struct tabserver_power *op;
    struct device_node *np;
    struct power_supply_config cfg = {};
    struct regmap *map;
    int ret;

    op = devm_kzalloc(dev, sizeof(*op), GFP_KERNEL);
    if (!op)
        return -ENOMEM;

    mutex_init(&op->safety_lock);
    op->last_online = -1;
    op->last_status = -1;
    op->seed_status = -1;
    invalidate_estimate(op);

    op->therm = devm_iio_channel_get(dev, "bat_therm");
    if (IS_ERR(op->therm))
        return dev_err_probe(dev, PTR_ERR(op->therm),
                             "Battery thermistor unavailable\n");


    op->usb_v = devm_iio_channel_get(dev, "usb_voltage");
    if (IS_ERR(op->usb_v))
        return dev_err_probe(dev, PTR_ERR(op->usb_v),
                             "usb_voltage unavailable\n");

    op->usb_i = devm_iio_channel_get(dev, "usb_current");
    if (IS_ERR(op->usb_i))
        return dev_err_probe(dev, PTR_ERR(op->usb_i),
                             "usb_current unavailable\n");

    op->battery_v = devm_iio_channel_get(dev, "battery_voltage");
    if (IS_ERR(op->battery_v))
        return dev_err_probe(dev, PTR_ERR(op->battery_v),
                             "battery_voltage unavailable\n");

    op->charger_temp = devm_iio_channel_get(dev, "charger_temp");
    if (IS_ERR(op->charger_temp))
        return dev_err_probe(dev, PTR_ERR(op->charger_temp),
                             "charger_temp unavailable\n");

    /* Optional: current V4.2 DT has no battery_id consumer channel.
     * Never fail an otherwise working probe merely because it is absent. */
    if (dev->of_node &&
        of_property_match_string(dev->of_node, "io-channel-names",
                                 "battery_id") >= 0) {
        op->battery_id = devm_iio_channel_get(dev, "battery_id");
        if (IS_ERR(op->battery_id))
            return dev_err_probe(dev, PTR_ERR(op->battery_id),
                                 "Declared battery_id unavailable\n");
    }

    np = of_find_node_by_path(PMIC_PATH);
    if (!np)
        return -ENODEV;

    if (!of_device_is_compatible(np, "qcom,pmi632")) {
        of_node_put(np);
        return -ENODEV;
    }

    op->pmic = spmi_find_device_by_of_node(np);
    of_node_put(np);

    if (!op->pmic)
        return -EPROBE_DEFER;

    device_lock(&op->pmic->dev);
    map = op->pmic->dev.driver ?
          dev_get_regmap(&op->pmic->dev, NULL) : NULL;
    device_unlock(&op->pmic->dev);

    if (!map) {
        ret = -EPROBE_DEFER;
        goto release_pmic;
    }

    collect_safety(op);
    cfg.drv_data = op;

    op->battery = power_supply_register(dev, &battery_desc, &cfg);
    if (IS_ERR(op->battery)) {
        ret = PTR_ERR(op->battery);
        goto release_pmic;
    }

    op->usb = power_supply_register(dev, &usb_desc, &cfg);
    if (IS_ERR(op->usb)) {
        ret = PTR_ERR(op->usb);
        power_supply_unregister(op->battery);
        goto release_pmic;
    }

    platform_set_drvdata(pdev, op);

    INIT_DELAYED_WORK(&op->notify_work, notify_poll);
    schedule_delayed_work(&op->notify_work,
                          msecs_to_jiffies(3000));

    dev_info(dev, "V4.4-pre6 experimental read-only shadow safety monitoring\n");
    return 0;

release_pmic:
    put_device(&op->pmic->dev);
    return ret;
}

static void tabserver_power_remove(struct platform_device *pdev)
{
    struct tabserver_power *op = platform_get_drvdata(pdev);

    WRITE_ONCE(op->stopping, true);
    cancel_delayed_work_sync(&op->notify_work);

    power_supply_unregister(op->usb);
    power_supply_unregister(op->battery);
    put_device(&op->pmic->dev);
}



static ssize_t diagnostics_show(struct device *dev,
                                struct device_attribute *attr,
                                char *buf)
{
    struct tabserver_power *op = dev_get_drvdata(dev);
    struct ts_safety_snapshot x;
    if (!snapshot_copy(op, &x)) return -ENODATA;

    return sysfs_emit(buf,
        "snapshot_id=%llu\nsoc_estimate_centipercent=%d\n"
        "charge_estimate_uah=%d\n"
        "battery_adc_uv=%d\n"
        "charger_temp_mC=%d\n"
        "input_current_programmed_ua=%d\n"
        "input_current_settled_ua=%d\n"
        "apsd_status_raw=%d\n"
        "apsd_result_raw=%d\n"
        "aicl_status_raw=%d\n",
        x.id, x.in.soc_cp, x.charge, x.in.adc_uv, x.charger_mc,
        x.input.programmed, x.input.settled, x.input.apsd,
        x.input.result, x.input.aicl);
}

static const char *ts_profile_name(enum ts_profile p)
{
    switch (p) {
    case TS_PROFILE_ATL: return "atl_nominal_id_match";
    case TS_PROFILE_LWN: return "lwn_nominal_id_match_unsupported_model";
    case TS_PROFILE_UNKNOWN: return "unmatched_id";
    case TS_PROFILE_ERROR: return "id_read_or_range_error";
    default: return "atl_profile_assumed_no_id_channel";
    }
}

static ssize_t safety_show(struct device *dev,
                           struct device_attribute *attr, char *buf)
{
    struct tabserver_power *op = dev_get_drvdata(dev);
    struct ts_safety_snapshot x;
    struct ts_policy_input *in = &x.in;
    s64 age;
    unsigned int alerts;
    static const char * const review[] = {
        "snapshot_unavailable", "watchdog_read_failed",
        "watchdog_on_plugin_bit_clear", "watchdog_bark_irq_bit_clear",
        "watchdog_bite_charge_disable_bit_clear", "timer_code_unknown",
        "timer_differs_from_reference_768_min"
    };
    unsigned int f;
    int n = 0, i;
    const char *decision;
    static const struct {
        unsigned int bit;
        const char *name;
    } reasons[] = {
        {TS_F_READ_ERROR, "read_error"},
        {TS_F_VOLTAGE_RANGE, "battery_voltage_outside_screening_bounds"},
        {TS_F_VOLTAGE_DIFF, "battery_voltage_sources_disagree"},
        {TS_F_CURRENT_RANGE, "battery_current_implausible"},
        {TS_F_TEMP_RANGE, "estimated_temperature_outside_screening_bounds"},
        {TS_F_HW_BAT_OV, "reference_battery_overvoltage"},
        {TS_F_HW_HARD_TEMP, "reference_hard_temperature_status"},
        {TS_F_HW_AFP_TEMP, "reference_afp_temperature_status"},
        {TS_F_HW_VPH_OV, "reference_vph_overvoltage"},
        {TS_F_HW_BUCK_OC, "reference_buck_overcurrent"},
        {TS_F_HW_TERMINAL, "reference_battery_terminal_missing"},
        {TS_F_HW_THERM_ID, "reference_battery_thermistor_or_id_missing"},
        {TS_F_HW_BAT_LOW, "reference_battery_low"},
        {TS_F_PROFILE, "battery_id_unmatched_or_model_unsupported"},
        {TS_F_STALE, "snapshot_missing_or_stale"},
        {TS_F_CONFIG_RANGE, "charger_setting_above_project_ceiling"},
        {TS_W_HW_SOFT_TEMP, "reference_soft_temperature_status"},
        {TS_W_HW_TEMP_SIGNAL, "reference_battery_temperature_signal"},
        {TS_W_SOC_HIGH, "estimated_soc_at_or_above_85_percent"},
        {TS_W_SOC_UNAVAILABLE, "soc_estimate_unavailable"},
        {TS_W_PROFILE_ASSUMED, "battery_profile_assumed"},
        {TS_W_JEITA_COMP, "reference_jeita_compensation_bits_incomplete"},
        {TS_W_NEGATIVE_NET, "input_online_but_battery_discharging"},
        {TS_W_JEITA_MISMATCH, "jeita_threshold_codes_differ_from_stock_atl"},
    };

    mutex_lock(&op->safety_lock);
    x = op->safety;
    mutex_unlock(&op->safety_lock);
    age = ktime_to_ms(ktime_get_boottime()) - x.sampled_ms;
    n += sysfs_emit_at(buf, n, "snapshot_id=%llu\n", x.id);
    f = x.flags;
    if (!x.sampled || age < 0 || age > TS_STALE_MS)
        f |= TS_F_STALE;
    if (f & TS_INHIBIT_MASK)
        decision = "would_request_inhibit";
    else if (in->profile != TS_PROFILE_ATL)
        decision = "unavailable_profile_unconfirmed";
    else
        decision = "no_inhibit_reason_detected";

    n += sysfs_emit_at(buf, n,
        "mode=shadow_read_only\ncharging_control_available=0\n"
        "hardware_validation=unverified\n"
        "shadow_decision=%s\nflags=0x%08x\n"
        "sample_present=%d\nsample_age_ms=%lld\n"
        "sample_reads_ok=%d\nsample_fresh=%d\n",
        decision, f, x.sampled, (long long)(x.sampled ? age : -1),
        x.sampled && in->reads_ok && in->v_ok && in->adc_ok &&
            in->current_ok && in->temp_ok,
        !(f & TS_F_STALE));
    alerts = ts_probe_alerts(!(f & TS_F_STALE), x.wd_cfg,
                             x.wd_timeout, x.timer_raw);
    n += sysfs_emit_at(buf, n,
        "protection_review=%s\nconfig_alerts=0x%02x\n"
        "fast_charge_timer_active=unknown\n"
        "independent_cutoff=unverified\n",
        ts_screen(f, alerts), alerts);
    for (i = 0; i < ARRAY_SIZE(review); i++)
        if (alerts & (1U << i))
            n += sysfs_emit_at(buf, n, "review_reason=%s\n", review[i]);
    if (x.sampled) {
        n += sysfs_emit_at(buf, n,
            "battery_profile=%s\nbattery_id_uv=%d\n"
            "temperature_model=nominal_ATL_10k_beta3435_unvalidated\n"
            "thermistor_mv=%d\nbattery_temp_dc=%d\n"
            "battery_temp_valid=%d\ncharger_temp_mC=%d\n"
            "qg_voltage_uv=%d\nadc_voltage_uv=%d\n"
            "qg_current_ua=%d\nqg_current_valid=%d\n"
            "soc_estimate_centipercent=%d\ninput_online=%d\n"
            "chg_status1_raw=%d\nchg_status2_raw=%d\n"
            "power_path_raw=%d\nbattery_temp_status_raw=%d\nbatif_rt_raw=%d\n"
            "charger_mode_raw=%d\ncharger_cfg2_raw=%d\n"
            "fcc_config_raw=%d\nfv_config_raw=%d\njeita_enable_raw=%d\n"
            "jeita_hot_comp_raw=%d\njeita_cold_comp_raw=%d\n"
            "jeita_soft_hot_raw=%d\njeita_soft_cold_raw=%d\n"
            "jeita_hard_hot_raw=%d\njeita_hard_cold_raw=%d\n"
            "fast_charge_timer_raw=%d\n",
            ts_profile_name(in->profile), x.batt_id_uv, x.therm_mv,
            in->temp_ok ? in->temp_dc : 0, in->temp_ok, x.charger_mc,
            in->qg_uv, in->adc_uv, in->current_ua, in->current_ok,
            in->soc_cp, in->online, x.chg_status1, in->status2,
            x.power_path, in->temp_status, in->batif,
            x.charger_mode, x.charger_cfg2, in->fcc_raw, in->fv_raw,
            in->jeita_raw, x.hot_comp, x.cold_comp,
            in->soft_hot, in->soft_cold, in->hard_hot, in->hard_cold,
            x.timer_raw);
        n += sysfs_emit_at(buf, n,
            "charger_phase=%s\nbattery_flow=%s\n"
            "fast_charge_timer_config_minutes=%d\n"
            "wd_cfg_raw=%d\nwd_timeout_raw=%d\n"
            "wd_reads_ok=%d\nwd_on_plugin_bit=%d\n"
            "wd_bark_irq_bit=%d\nwd_bite_disable_charge_bit=%d\n"
            "wd_running=unknown\nwd_cutoff=unverified\n",
            ts_charge_phase((f & TS_F_STALE) ? -1 : x.chg_status1),
            ts_flow(!(f & TS_F_STALE) && in->current_ok, in->current_ua),
            ts_timer_minutes(x.timer_raw), x.wd_cfg, x.wd_timeout,
            x.wd_cfg >= 0 && x.wd_timeout >= 0,
            ts_cfg_bit(x.wd_cfg, 1), ts_cfg_bit(x.wd_cfg, 6),
            ts_cfg_bit(x.wd_timeout, 7));
    }
    for (i = 0; i < ARRAY_SIZE(reasons); i++)
        if (f & reasons[i].bit)
            n += sysfs_emit_at(buf, n, "reason=%s\n", reasons[i].name);
    return n;
}

static ssize_t telemetry_show(struct device *dev, struct device_attribute *attr,
                              char *buf)
{
    struct tabserver_power *op = dev_get_drvdata(dev);
    struct ts_safety_snapshot x;
    struct ts_input *p = &x.input;
    int fresh = snapshot_copy(op, &x);
    s64 age = ktime_to_ms(ktime_get_boottime()) - x.sampled_ms;
    int ok = fresh && p->valid && !p->transition && !p->mismatch;
    int n;

    n = sysfs_emit(buf,
        "snapshot_version=1\nsnapshot_id=%llu\nsnapshot_timestamp_ms=%lld\n"
        "snapshot_duration_ms=%d\nsnapshot_age_ms=%lld\nsample_fresh=%d\n"
        "measurement_quality=%s\npower_balance_valid=%d\n"
        "usb_online=%d\nusb_start_online=%d\nusb_valid=%d\nbattery_valid=%d\n"
        "battery_temp_valid=%d\ncharger_temp_valid=%d\n"
        "input_current_programmed_ua=%d\ninput_current_settled_ua=%d\n"
        "apsd_status_raw=%d\napsd_result_raw=%d\naicl_status_raw=%d\n"
        "soft_ilimit_bit=%d\naicl_done_bit=%d\n"
        "input_transition_detected=%d\nnegative_balance=%d\n"
        "transitions=%u\nconnects=%u\ndisconnects=%u\ninvalid_cycles=%u\n"
        "online_min_uv=%d\nonline_max_uv=%d\nsoc_estimate_centipercent=%d\n"
        "policy_flags_raw=0x%08x\ncharging_control_available=0\nhardware_validation=unverified\n",
        x.id, (long long)x.sampled_ms, p->duration, (long long)age, fresh,
        ts_quality(p, fresh), ok, p->end_online, p->start_online,
        p->usb_ok, p->battery_ok, x.in.temp_ok, x.charger_ok,
        p->programmed, p->settled, p->apsd, p->result, p->aicl,
        ts_cfg_bit(p->aicl, 6), ts_cfg_bit(p->aicl, 0),
        p->transition, p->mismatch, p->transitions, p->connects,
        p->disconnects, p->gaps, p->low_uv, p->high_uv, x.in.soc_cp, x.flags);
    if (p->usb_ok)
        n += sysfs_emit_at(buf, n, "usb_voltage_uv=%d\nusb_current_ua=%d\nusb_power_uw=%d\n",
                           p->uv, p->ua, p->usb_uw);
    if (p->battery_ok)
        n += sysfs_emit_at(buf, n, "battery_voltage_uv=%d\nbattery_current_ua=%d\nbattery_power_uw=%d\n",
                           x.in.qg_uv, x.in.current_ua, p->battery_uw);
    if (x.in.temp_ok)
        n += sysfs_emit_at(buf, n, "battery_temp_dc=%d\n", x.in.temp_dc);
    if (x.charger_ok)
        n += sysfs_emit_at(buf, n, "charger_temp_mc=%d\n", x.charger_mc);
    if (ok)
        n += sysfs_emit_at(buf, n, "system_and_losses_uw=%d\n", p->residual);
    return n;
}
static DEVICE_ATTR_RO(telemetry);

static DEVICE_ATTR_RO(safety);
static DEVICE_ATTR_RO(diagnostics);

static struct attribute *tabserver_power_attrs[] = {
    &dev_attr_diagnostics.attr,
    &dev_attr_safety.attr,
    &dev_attr_telemetry.attr,
    NULL,
};

ATTRIBUTE_GROUPS(tabserver_power);

static const struct of_device_id tabserver_power_match[] = {
    { .compatible = "lenovo,tbx505x-tabserver-power" },
    { }
};

MODULE_DEVICE_TABLE(of, tabserver_power_match);

static struct platform_driver tabserver_power_driver = {
    .probe = tabserver_power_probe,
    .remove = tabserver_power_remove,
    .driver = {
        .name = "tabserver-power",
        .dev_groups = tabserver_power_groups,
        .of_match_table = tabserver_power_match,
    },
};

module_platform_driver(tabserver_power_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Tabserver Project");
MODULE_DESCRIPTION("Lenovo TB-X505X read-only battery telemetry and shadow safety diagnostics");
MODULE_VERSION("4.4-pre6");
