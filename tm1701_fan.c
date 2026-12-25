// SPDX-License-Identifier: GPL-2.0
/*
 * Read-only fan, charger input and throttling sensor for the Xiaomi Mi Notebook Pro 15.6 (TM1701).
 *
 * The embedded controller exposes 256 bytes of state in memory at 0xFE800100
 * (ACPI DSDT region \_SB.PCI0.LPCB.WNBD). The offsets are undocumented;
 * they were found by comparing the window at idle and under CPU load, on
 * battery and on the charger.
 *
 * The controller reports the charger current only. Power is calculated for a
 * 20 V supply, which is what 45 W and larger USB-C chargers normally provide.
 * The throttle levels come from the DSDT, where the firmware uses them to limit
 * the CPU and the NVIDIA GPU.
 *
 * This driver never writes to the controller.
 */
#include <linux/dmi.h>
#include <linux/err.h>
#include <linux/hwmon.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/platform_device.h>
#include <linux/sysfs.h>

#define DRV_NAME	"tm1701_fan"
#define EC_BASE		0xFE800100
#define EC_SIZE		0x100

static const u8 fan_reg[] = { 0x02, 0x24 };	/* RPM, little endian */
static const char * const fan_label[] = { "Fan A", "Fan B" };

#define AC_CURR_REG	0x9a	/* mA, little endian, 0 on battery */
#define AC_VOLTS	20	/* assumed, see above */

static const u8 temp_reg[] = { 0x2a, 0xd0 };	/* degrees C, location unknown */
static const char * const temp_label[] = { "Inside 1", "Inside 2" };

#define CPU_LIMIT_REG	0xfa	/* W, short-term CPU power limit */

#define STATUS_REG	0x40	/* DSDT EC92 */
#define STATUS_AC	BIT(3)
#define THROTTLE_AC	0xa2	/* DSDT ACTL, used on the charger */
#define THROTTLE_BAT	0x97	/* DSDT DCTL, used on battery */

static void __iomem *ec;
static struct platform_device *pdev;

static int ec_read_word(u8 reg, long *val)
{
	u8 hi, lo, again;
	int tries = 5;

	/* The two bytes are not latched: retry if the high one moved. */
	do {
		hi = readb(ec + reg + 1);
		lo = readb(ec + reg);
		again = readb(ec + reg + 1);
	} while (hi != again && --tries);

	if (hi != again)
		return -EAGAIN;
	if (hi == 0xff && lo == 0xff)
		return -ENODATA;

	*val = hi << 8 | lo;
	return 0;
}

static int ec_read_byte(u8 reg, long scale, long *val)
{
	u8 v = readb(ec + reg);

	if (v == 0xff)
		return -ENODATA;
	*val = v * scale;
	return 0;
}

static umode_t fan_is_visible(const void *data, enum hwmon_sensor_types type,
			      u32 attr, int channel)
{
	return 0444;
}

static int fan_read(struct device *dev, enum hwmon_sensor_types type,
		    u32 attr, int channel, long *val)
{
	int ret;

	switch (type) {
	case hwmon_fan:
		return ec_read_word(fan_reg[channel], val);
	case hwmon_curr:
		return ec_read_word(AC_CURR_REG, val);
	case hwmon_temp:
		return ec_read_byte(temp_reg[channel], 1000, val);
	case hwmon_power:
		if (channel == 1)
			return ec_read_byte(CPU_LIMIT_REG, 1000000, val);
		ret = ec_read_word(AC_CURR_REG, val);
		if (!ret)
			*val *= AC_VOLTS * 1000;	/* mA to uW */
		return ret;
	default:
		return -EOPNOTSUPP;
	}
}

static int fan_read_string(struct device *dev, enum hwmon_sensor_types type,
			   u32 attr, int channel, const char **str)
{
	switch (type) {
	case hwmon_fan:
		*str = fan_label[channel];
		return 0;
	case hwmon_curr:
		*str = "AC input";
		return 0;
	case hwmon_temp:
		*str = temp_label[channel];
		return 0;
	case hwmon_power:
		*str = channel ? "CPU boost limit" : "AC input (at 20 V)";
		return 0;
	default:
		return -EOPNOTSUPP;
	}
}

static const struct hwmon_ops fan_ops = {
	.is_visible = fan_is_visible,
	.read = fan_read,
	.read_string = fan_read_string,
};

static const struct hwmon_channel_info * const fan_info[] = {
	HWMON_CHANNEL_INFO(fan,
			   HWMON_F_INPUT | HWMON_F_LABEL,
			   HWMON_F_INPUT | HWMON_F_LABEL),
	HWMON_CHANNEL_INFO(curr, HWMON_C_INPUT | HWMON_C_LABEL),
	HWMON_CHANNEL_INFO(power,
			   HWMON_P_INPUT | HWMON_P_LABEL,
			   HWMON_P_INPUT | HWMON_P_LABEL),
	HWMON_CHANNEL_INFO(temp,
			   HWMON_T_INPUT | HWMON_T_LABEL,
			   HWMON_T_INPUT | HWMON_T_LABEL),
	NULL
};

static const struct hwmon_chip_info fan_chip = {
	.ops = &fan_ops,
	.info = fan_info,
};

/* 0 is no limit; hwmon has no standard attribute for this. */
static ssize_t throttle_level_show(struct device *dev,
				   struct device_attribute *attr, char *buf)
{
	bool ac = readb(ec + STATUS_REG) & STATUS_AC;

	return sysfs_emit(buf, "%u\n",
			  readb(ec + (ac ? THROTTLE_AC : THROTTLE_BAT)));
}
static DEVICE_ATTR_RO(throttle_level);

static struct attribute *tm1701_attrs[] = {
	&dev_attr_throttle_level.attr,
	NULL
};
ATTRIBUTE_GROUPS(tm1701);

static const struct dmi_system_id tm1701_dmi[] = {
	{
		.matches = {
			DMI_EXACT_MATCH(DMI_SYS_VENDOR, "Timi"),
			DMI_EXACT_MATCH(DMI_PRODUCT_NAME, "TM1701"),
		},
	},
	{ }
};
MODULE_DEVICE_TABLE(dmi, tm1701_dmi);

static int __init tm1701_fan_init(void)
{
	struct device *hwmon;
	int ret;

	if (!dmi_check_system(tm1701_dmi))
		return -ENODEV;

	/* ACPI uses this window too, so it is mapped but not claimed. */
	ec = ioremap(EC_BASE, EC_SIZE);
	if (!ec)
		return -ENOMEM;

	pdev = platform_device_register_simple(DRV_NAME, PLATFORM_DEVID_NONE,
					       NULL, 0);
	if (IS_ERR(pdev)) {
		ret = PTR_ERR(pdev);
		goto err_unmap;
	}

	hwmon = devm_hwmon_device_register_with_info(&pdev->dev, DRV_NAME, NULL,
						     &fan_chip, tm1701_groups);
	if (IS_ERR(hwmon)) {
		ret = PTR_ERR(hwmon);
		goto err_pdev;
	}
	return 0;

err_pdev:
	platform_device_unregister(pdev);
err_unmap:
	iounmap(ec);
	return ret;
}

static void __exit tm1701_fan_exit(void)
{
	platform_device_unregister(pdev);	/* also removes the hwmon device */
	iounmap(ec);
}

module_init(tm1701_fan_init);
module_exit(tm1701_fan_exit);

MODULE_DESCRIPTION("Xiaomi TM1701 fan, charger input and throttling sensor (read-only)");
MODULE_LICENSE("GPL");
