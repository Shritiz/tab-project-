// SPDX-License-Identifier: GPL-2.0-only

#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/device.h>
#include <linux/of.h>
#include <linux/spmi.h>
#include <linux/regmap.h>
#include <linux/math64.h>
#include <linux/errno.h>

#define PMIC_PATH "/soc@0/spmi@200f000/pmic@2"

#define CHG_STATUS1    0x1006
#define CHG_STATUS2    0x1007
#define POWER_PATH     0x110b
#define APSD_STATUS    0x1307
#define APSD_RESULT    0x1308
#define QG_VOLTAGE     0x48c0
#define QG_CURRENT     0x48c2

static void read_reg(struct regmap *map, unsigned int addr,
                     const char *name)
{
    unsigned int value;
    int ret;

    ret = regmap_read(map, addr, &value);

    if (ret) {
        pr_warn("tabserver_safety: %s read failed: %d\n",
                name, ret);
        return;
    }

    pr_info("tabserver_safety: %s [0x%04x] = 0x%02x (%u)\n",
            name, addr, value, value);
}

static int read_reg16(struct regmap *map, unsigned int addr,
                      u16 *value)
{
    u8 data[2];
    int ret;

    ret = regmap_bulk_read(map, addr, data, sizeof(data));

    if (ret)
        return ret;

    *value = ((u16)data[1] << 8) | data[0];

    return 0;
}

static int __init tabserver_power_init(void)
{
    struct device_node *np;
    struct spmi_device *sdev;
    struct regmap *map;
    u16 raw;
    int ret;
    int result = 0;

    pr_info("tabserver_safety: starting read-only diagnostic\n");

    np = of_find_node_by_path(PMIC_PATH);

    if (!np)
        return -ENODEV;

    if (!of_device_is_compatible(np, "qcom,pmi632")) {
        of_node_put(np);
        return -ENODEV;
    }

    sdev = spmi_find_device_by_of_node(np);
    of_node_put(np);

    if (!sdev)
        return -ENODEV;

    device_lock(&sdev->dev);

    if (!sdev->dev.driver) {
        result = -ENODEV;
        goto out;
    }

    map = dev_get_regmap(&sdev->dev, NULL);

    if (!map) {
        result = -ENODEV;
        goto out;
    }

    pr_info("tabserver_safety: PMI632 regmap located\n");

    read_reg(map, CHG_STATUS1, "CHG_STATUS1");
    read_reg(map, CHG_STATUS2, "CHG_STATUS2");
    read_reg(map, POWER_PATH, "POWER_PATH");
    read_reg(map, APSD_STATUS, "APSD_STATUS");
    read_reg(map, APSD_RESULT, "APSD_RESULT");

    read_reg(map, 0x100b, "CHG_MODE_STATUS");
    read_reg(map, 0x100d, "BAT_TEMP_STATUS");
    read_reg(map, 0x1051, "CHARGER_CFG2");
    read_reg(map, 0x1061, "FAST_CHARGE_CURRENT_CFG");
    read_reg(map, 0x1070, "FLOAT_VOLTAGE_CFG");
    read_reg(map, 0x1072, "CHARGE_INHIBIT_THRESHOLD");
    read_reg(map, 0x107d, "RECHARGE_SOC_CFG");
    read_reg(map, 0x107e, "RECHARGE_VBAT_MSB");
    read_reg(map, 0x107f, "RECHARGE_VBAT_LSB");
    read_reg(map, 0x1090, "JEITA_ENABLE_CFG");
    read_reg(map, 0x1092, "JEITA_HOT_COMPENSATION");
    read_reg(map, 0x1093, "JEITA_COLD_COMPENSATION");
    read_reg(map, 0x1094, "JEITA_SOFT_HOT_MSB");
    read_reg(map, 0x1095, "JEITA_SOFT_HOT_LSB");
    read_reg(map, 0x1096, "JEITA_SOFT_COLD_MSB");
    read_reg(map, 0x1097, "JEITA_SOFT_COLD_LSB");
    read_reg(map, 0x1098, "JEITA_HARD_HOT_MSB");
    read_reg(map, 0x1099, "JEITA_HARD_HOT_LSB");
    read_reg(map, 0x109a, "JEITA_HARD_COLD_MSB");
    read_reg(map, 0x109b, "JEITA_HARD_COLD_LSB");
    read_reg(map, 0x10a2, "FAST_CHARGE_SAFETY_TIMER_CFG");
    read_reg(map, 0x1210, "BATIF_REALTIME_STATUS");

    ret = read_reg16(map, QG_VOLTAGE, &raw);

    if (!ret) {
        pr_info("tabserver_safety: QG_VOLTAGE raw=0x%04x estimated_uV=%u\n",
                (unsigned int)raw,
                (unsigned int)div_u64((u64)raw * 194637, 1000));
    } else {
        pr_warn("tabserver_safety: QG voltage read failed: %d\n", ret);
    }

    ret = read_reg16(map, QG_CURRENT, &raw);

    if (ret) {
        pr_warn("tabserver_safety: QG current read failed: %d\n", ret);
    } else if (raw == 0x8000) {
        pr_warn("tabserver_safety: QG current sample unavailable\n");
    } else {
        pr_info("tabserver_safety: QG_CURRENT raw=0x%04x estimated_uA=%d\n",
                (unsigned int)raw,
                -(int)div_s64((s64)(s16)raw * 152588, 1000));
    }

    pr_info("tabserver_safety: diagnostic complete\n");

out:
    device_unlock(&sdev->dev);
    put_device(&sdev->dev);

    return result;
}

static void __exit tabserver_power_exit(void)
{
    pr_info("tabserver_safety: module unloaded\n");
}

module_init(tabserver_power_init);
module_exit(tabserver_power_exit);

MODULE_LICENSE("GPL");
MODULE_AUTHOR("Tabserver Project");
MODULE_DESCRIPTION("Lenovo TB-X505X read-only charging safety diagnostic");

MODULE_VERSION("4.3-pre1");
