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

#define PMIC_PATH "/soc@0/spmi@200f000/pmic@2"

#define CHG_STATUS1  0x1006
#define CHG_STATUS2  0x1007
#define POWER_PATH   0x110b
#define QG_VOLTAGE   0x48c0
#define QG_CURRENT   0x48c2

struct tabserver_power {
    struct spmi_device *pmic;
    struct iio_channel *therm;
    struct power_supply *battery;
    struct power_supply *usb;
    struct delayed_work notify_work;
    bool stopping;
    bool last_temp_valid;
    int last_online;
    int last_status;
    int last_temp;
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

    device_lock(&sdev->dev);

    if (!sdev->dev.driver)
        goto out;

    map = dev_get_regmap(&sdev->dev, NULL);

    if (!map)
        goto out;

    switch (prop) {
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
};

static enum power_supply_property usb_props[] = {
    POWER_SUPPLY_PROP_ONLINE,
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

    op->therm = devm_iio_channel_get(dev, "bat_therm");
    if (IS_ERR(op->therm))
        return dev_err_probe(dev, PTR_ERR(op->therm),
                             "Battery thermistor unavailable\n");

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

    dev_info(dev, "V3 read-only battery and thermistor reporting\n");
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
        .of_match_table = tabserver_power_match,
    },
};

module_platform_driver(tabserver_power_driver);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Tabserver Project");
MODULE_DESCRIPTION("Lenovo TB-X505X read-only battery and temperature reporting");
MODULE_VERSION("3.0");
