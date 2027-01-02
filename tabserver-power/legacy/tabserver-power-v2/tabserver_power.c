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

#define PMIC_PATH "/soc@0/spmi@200f000/pmic@2"

#define CHG_STATUS1  0x1006
#define CHG_STATUS2  0x1007
#define POWER_PATH   0x110b
#define QG_VOLTAGE   0x48c0
#define QG_CURRENT   0x48c2

static struct spmi_device *pmic;
static struct power_supply *battery;
static struct power_supply *usb;
static struct delayed_work notify_work;
static bool stopping;
static int last_online = -1;
static int last_status = -1;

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

static int get_property(struct power_supply *psy,
                        enum power_supply_property prop,
                        union power_supply_propval *val)
{
    struct spmi_device *sdev = power_supply_get_drvdata(psy);
    struct regmap *map;
    u16 raw;
    int ret = -ENODEV;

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
    union power_supply_propval val;
    bool battery_changed = false;

    if (!get_property(usb, POWER_SUPPLY_PROP_ONLINE, &val)) {
        if (val.intval != last_online) {
            last_online = val.intval;
            power_supply_changed(usb);
            battery_changed = true;
        }
    }

    if (!get_property(battery, POWER_SUPPLY_PROP_STATUS, &val)) {
        if (val.intval != last_status) {
            last_status = val.intval;
            battery_changed = true;
        }
    }

    if (battery_changed)
        power_supply_changed(battery);

    if (!READ_ONCE(stopping))
        schedule_delayed_work(&notify_work,
                              msecs_to_jiffies(3000));
}

static enum power_supply_property battery_props[] = {
    POWER_SUPPLY_PROP_STATUS,
    POWER_SUPPLY_PROP_VOLTAGE_NOW,
    POWER_SUPPLY_PROP_CURRENT_NOW,
};

static enum power_supply_property usb_props[] = {
    POWER_SUPPLY_PROP_ONLINE,
};

static const struct power_supply_desc battery_desc = {
    .name = "tabserver-battery",
    .type = POWER_SUPPLY_TYPE_BATTERY,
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

static int __init tabserver_power_init(void)
{
    struct device_node *np;
    struct power_supply_config cfg = {};
    struct regmap *map;
    int ret;

    np = of_find_node_by_path(PMIC_PATH);

    if (!np)
        return -ENODEV;

    if (!of_device_is_compatible(np, "qcom,pmi632")) {
        of_node_put(np);
        return -ENODEV;
    }

    pmic = spmi_find_device_by_of_node(np);
    of_node_put(np);

    if (!pmic)
        return -ENODEV;

    device_lock(&pmic->dev);
    map = pmic->dev.driver ?
          dev_get_regmap(&pmic->dev, NULL) : NULL;
    device_unlock(&pmic->dev);

    if (!map) {
        ret = -ENODEV;
        goto release_pmic;
    }

    cfg.drv_data = pmic;

    battery = power_supply_register(&pmic->dev,
                                   &battery_desc, &cfg);

    if (IS_ERR(battery)) {
        ret = PTR_ERR(battery);
        goto release_pmic;
    }

    usb = power_supply_register(&pmic->dev,
                               &usb_desc, &cfg);

    if (IS_ERR(usb)) {
        ret = PTR_ERR(usb);
        power_supply_unregister(battery);
        goto release_pmic;
    }

    pr_info("tabserver_power: read-only supplies registered\n");
    INIT_DELAYED_WORK(&notify_work, notify_poll);
    schedule_delayed_work(&notify_work,
                          msecs_to_jiffies(3000));

    return 0;

release_pmic:
    put_device(&pmic->dev);
    return ret;
}

static void __exit tabserver_power_exit(void)
{
    WRITE_ONCE(stopping, true);
    cancel_delayed_work_sync(&notify_work);

    power_supply_unregister(usb);
    power_supply_unregister(battery);
    put_device(&pmic->dev);

    pr_info("tabserver_power: supplies unregistered\n");
}

module_init(tabserver_power_init);
module_exit(tabserver_power_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Tabserver Project");
MODULE_DESCRIPTION("Lenovo TB-X505X read-only battery reporting");

MODULE_VERSION("2.0");
