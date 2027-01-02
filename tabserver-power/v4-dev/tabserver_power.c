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

struct tabserver_power {
    struct spmi_device *pmic;
    struct iio_channel *therm;
    struct iio_channel *usb_v;
    struct iio_channel *usb_i;
    struct iio_channel *battery_v;
    struct iio_channel *charger_temp;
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

static int get_status(struct regmap *map, int *status)
{
    unsigned int state, error;
    int online, ret;

    ret = get_online(map, &online);
    if (ret)
        return ret;

    if (!online) {
        *status = POWER_SUPPLY_STATUS_DISCHARGING;
        return 0;
    }

    ret = regmap_read(map, CHG_STATUS1, &state);
    if (ret)
        return ret;

    ret = regmap_read(map, CHG_STATUS2, &error);
    if (ret)
        return ret;

    if (error & BIT(1)) {
        *status = POWER_SUPPLY_STATUS_NOT_CHARGING;
        return 0;
    }

    switch (state & 0x07) {
    case 1:
    case 2:
    case 3:
    case 4:
        *status = POWER_SUPPLY_STATUS_CHARGING;
        break;
    default:
        *status = POWER_SUPPLY_STATUS_NOT_CHARGING;
        break;
    }

    return 0;
}


/* Estimated thermistor calibration: -40 to 100 C. */
static const int ntc_mv[] = {
    1337, 1211, 1079, 946, 819, 700, 593, 499, 418, 349, 292, 243, 203, 170, 143, 121, 102, 87, 74, 63, 54, 47, 40, 35, 31, 27, 24, 21, 18
};

static int get_temperature(struct tabserver_power *op,
                           int *temp)
{
    int mv, ret, i;

    ret = iio_read_channel_processed(op->therm, &mv);
    if (ret < 0)
        return ret;

    if (mv > ntc_mv[0] ||
        mv < ntc_mv[ARRAY_SIZE(ntc_mv) - 1])
        return -ENODATA;

    for (i = 0; i < ARRAY_SIZE(ntc_mv) - 1; i++) {
        if (mv >= ntc_mv[i + 1]) {
            *temp = -400 + i * 50 +
                DIV_ROUND_CLOSEST(
                    (ntc_mv[i] - mv) * 50,
                    ntc_mv[i] - ntc_mv[i + 1]);
            return 0;
        }
    }

    return -ENODATA;
}


static int get_usb_type(struct regmap *map, int *type)
{
    unsigned int stat, result;
    int ret;

    *type = POWER_SUPPLY_USB_TYPE_UNKNOWN;

    ret = regmap_read(map, APSD_STATUS_REG, &stat);
    if (ret)
        return ret;

    if (!(stat & BIT(0)))
        return 0;

    ret = regmap_read(map, APSD_RESULT_REG, &result);
    if (ret)
        return ret;

    switch (result & 0x7f) {
    case BIT(0):
        *type = POWER_SUPPLY_USB_TYPE_SDP;
        break;
    case BIT(2):
        *type = POWER_SUPPLY_USB_TYPE_CDP;
        break;
    case BIT(3):
        *type = POWER_SUPPLY_USB_TYPE_DCP;
        break;
    default:
        break;
    }

    return 0;
}

static int scaled_reg(struct regmap *map, unsigned int addr,
                      unsigned int max, int step, int offset,
                      int *value)
{
    unsigned int raw;
    int ret = regmap_read(map, addr, &raw);

    if (ret)
        return ret;

    if (raw > max)
        return -ENODATA;

    *value = offset + raw * step;
    return 0;
}

static int adc_read(struct iio_channel *channel, int *value)
{
    int ret = iio_read_channel_processed(channel, value);

    return ret < 0 ? ret : 0;
}

static int get_property(struct power_supply *psy,
                        enum power_supply_property prop,
                        union power_supply_propval *val)
{
    struct tabserver_power *op = power_supply_get_drvdata(psy);
    struct spmi_device *sdev = op->pmic;
    struct regmap *map;
    u16 raw;
    int ret = -ENODEV;

    if (prop == POWER_SUPPLY_PROP_TEMP)
        return get_temperature(op, &val->intval);

    if (prop == POWER_SUPPLY_PROP_CHARGE_FULL_DESIGN) {
        val->intval = TABSERVER_DESIGN_UAH;
        return 0;
    }

    if (prop == POWER_SUPPLY_PROP_POWER_NOW) {
        union power_supply_propval v, c;

        ret = get_property(psy, POWER_SUPPLY_PROP_VOLTAGE_NOW, &v);
        if (ret)
            return ret;

        ret = get_property(psy, POWER_SUPPLY_PROP_CURRENT_NOW, &c);
        if (ret)
            return ret;

        val->intval = div_s64((s64)v.intval * c.intval, 1000000);
        return 0;
    }

    if (psy->desc->type == POWER_SUPPLY_TYPE_USB) {
        if (prop == POWER_SUPPLY_PROP_VOLTAGE_NOW)
            return adc_read(op->usb_v, &val->intval);

        if (prop == POWER_SUPPLY_PROP_CURRENT_NOW) {
            union power_supply_propval online;

            ret = get_property(psy, POWER_SUPPLY_PROP_ONLINE, &online);
            if (ret)
                return ret;

            if (!online.intval) {
                val->intval = 0;
                return 0;
            }

            ret = adc_read(op->usb_i, &val->intval);
            if (ret)
                return ret;

            if (val->intval < 0 || val->intval > 1200000)
                return -ENODATA;

            val->intval = DIV_ROUND_CLOSEST(val->intval * 5, 2);
            return 0;
        }
    }

    device_lock(&sdev->dev);

    if (!sdev->dev.driver)
        goto out;

    map = dev_get_regmap(&sdev->dev, NULL);

    if (!map)
        goto out;

    switch (prop) {
    case POWER_SUPPLY_PROP_USB_TYPE:
        ret = get_online(map, &val->intval);
        if (!ret && val->intval)
            ret = get_usb_type(map, &val->intval);
        else if (!ret)
            val->intval = POWER_SUPPLY_USB_TYPE_UNKNOWN;
        break;

    case POWER_SUPPLY_PROP_INPUT_CURRENT_LIMIT:
        ret = scaled_reg(map, ICL_STATUS_REG, 60, 50000, 0,
                         &val->intval);
        break;

    case POWER_SUPPLY_PROP_CONSTANT_CHARGE_CURRENT:
        ret = scaled_reg(map, FCC_CONFIG_REG, 60, 50000, 0,
                         &val->intval);
        break;

    case POWER_SUPPLY_PROP_CONSTANT_CHARGE_VOLTAGE:
        ret = scaled_reg(map, FV_CONFIG_REG, 120, 10000, 3600000,
                         &val->intval);
        break;

    case POWER_SUPPLY_PROP_STATUS:
        ret = get_status(map, &val->intval);
        break;

    case POWER_SUPPLY_PROP_ONLINE:
        ret = get_online(map, &val->intval);
        break;

    case POWER_SUPPLY_PROP_VOLTAGE_NOW:
        ret = read16(map, QG_VOLTAGE, &raw);
        if (!ret) {
            val->intval = div_u64((u64)raw * 194637, 1000);

            if (val->intval < 2500000 ||
                val->intval > 4600000)
                ret = -ENODATA;
        }
        break;

    case POWER_SUPPLY_PROP_CURRENT_NOW:
        ret = read16(map, QG_CURRENT, &raw);
        if (!ret) {
            if (raw == 0x8000)
                ret = -ENODATA;
            else
                val->intval =
                    -(int)div_s64((s64)(s16)raw * 152588, 1000);
        }
        break;

    default:
        ret = -EINVAL;
        break;
    }

out:
    device_unlock(&sdev->dev);
    return ret;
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

static void update_soc(struct tabserver_power *op)
{
    union power_supply_propval v, c, t, st;
    int independent, corrected, a, b, i, j, x;
    s64 now, dt;

    if (get_property(op->battery, POWER_SUPPLY_PROP_VOLTAGE_NOW, &v) ||
        get_property(op->battery, POWER_SUPPLY_PROP_CURRENT_NOW, &c) ||
        get_temperature(op, &t.intval) ||
        get_property(op->battery, POWER_SUPPLY_PROP_STATUS, &st) ||
        adc_read(op->battery_v, &independent))
        goto invalid;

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

static void notify_poll(struct work_struct *work)
{
    struct tabserver_power *op =
        container_of(to_delayed_work(work),
                     struct tabserver_power, notify_work);

    union power_supply_propval val;
    bool changed = false;
    bool valid;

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

    valid = !get_temperature(op, &val.intval);

    if (valid != op->last_temp_valid ||
        (valid && abs(val.intval - op->last_temp) >= 10)) {
        op->last_temp_valid = valid;
        if (valid)
            op->last_temp = val.intval;
        changed = true;
    }

    update_soc(op);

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

    dev_info(dev, "V4.2 experimental read-only power monitoring\n");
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


static int diagnostic_reg(struct tabserver_power *op, unsigned int addr)
{
    struct regmap *map;
    unsigned int value;
    int ret = -ENODEV;

    device_lock(&op->pmic->dev);

    map = op->pmic->dev.driver ?
          dev_get_regmap(&op->pmic->dev, NULL) : NULL;

    if (map)
        ret = regmap_read(map, addr, &value);

    device_unlock(&op->pmic->dev);

    return ret ? -1 : (int)value;
}

static ssize_t diagnostics_show(struct device *dev,
                                struct device_attribute *attr,
                                char *buf)
{
    struct tabserver_power *op = dev_get_drvdata(dev);
    int adc_uv = -1, chg_mc = -1;
    int config, settled;

    if (adc_read(op->battery_v, &adc_uv))
        adc_uv = -1;

    if (adc_read(op->charger_temp, &chg_mc))
        chg_mc = -1;

    config = diagnostic_reg(op, ICL_CONFIG_REG);
    settled = diagnostic_reg(op, ICL_STATUS_REG);

    return sysfs_emit(buf,
        "soc_estimate_centipercent=%d\n"
        "charge_estimate_uah=%d\n"
        "battery_adc_uv=%d\n"
        "charger_temp_mC=%d\n"
        "input_current_programmed_ua=%d\n"
        "input_current_settled_ua=%d\n"
        "apsd_status_raw=%d\n"
        "apsd_result_raw=%d\n"
        "aicl_status_raw=%d\n",
        READ_ONCE(op->est_soc_cp),
        READ_ONCE(op->est_charge_uah),
        adc_uv,
        chg_mc,
        config >= 0 && config <= 60 ? config * 50000 : -1,
        settled >= 0 && settled <= 60 ? settled * 50000 : -1,
        diagnostic_reg(op, APSD_STATUS_REG),
        diagnostic_reg(op, APSD_RESULT_REG),
        diagnostic_reg(op, AICL_STATUS_REG));
}

static DEVICE_ATTR_RO(diagnostics);

static struct attribute *tabserver_power_attrs[] = {
    &dev_attr_diagnostics.attr,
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
MODULE_DESCRIPTION("Lenovo TB-X505X read-only battery and temperature reporting");
MODULE_VERSION("4.2");
