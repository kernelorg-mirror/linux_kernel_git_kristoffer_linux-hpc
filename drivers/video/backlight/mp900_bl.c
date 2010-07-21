/* drivers/video/backlight/mp900_bl.c
 *
 * Backlight driver for the NEC MobilePro900/c
 *
 * 2010(c) Yulay Rakhmangulov <yulayr@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/backlight.h>
#include <linux/device.h>
#include <linux/fb.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/platform_device.h>

#include <mach/hardware.h>

#include <video/s1d13xxxfb.h>

#include <mach/pic-pxa2xx.h>

#define MAX_BRIGHTNESS		0x64
#define MIN_BRIGHTNESS		0x34
#define DEFAULT_BRIGHTNESS	0x52
#define BRIGHTNESS_CHANGE_STEP	0x8

#define PFX "mp900-bl: "

static int brightness = DEFAULT_BRIGHTNESS;
static struct backlight_device *backlight_device;

static inline void set_hw_brightness(void)
{
	unsigned char cmd[2];

	cmd[0] = PIC_SET_BACKLIGHT_CMD;
	cmd[1] = (unsigned char)brightness;

	send_to_pic(cmd, 2);
}

static inline void switch_off_backlight(void)
{
	unsigned char cmd[2] = { PIC_BACKLIGHT_OFF_CMD, 0xff};

	send_to_pic(cmd, 2);
}

static int get_brightness(struct backlight_device *bd)
{
	return brightness;
}

static void change_brightness(int direction)
{
	brightness += direction * BRIGHTNESS_CHANGE_STEP;

	if (brightness < MIN_BRIGHTNESS)
		brightness = MIN_BRIGHTNESS;

	if (brightness > MAX_BRIGHTNESS)
		brightness = MAX_BRIGHTNESS;

	set_hw_brightness();

	backlight_force_update(backlight_device, BACKLIGHT_UPDATE_HOTKEY);
}

static void toggle_backlight(int value)
{
	if (value)
		set_hw_brightness(); /* restore backlight */

	else
		switch_off_backlight();
}

static int update_backlight_status(struct backlight_device *bd)
{
	/* If backlight is off then really turn it off */
	if ((bd->props.power != FB_BLANK_UNBLANK)
		|| (bd->props.fb_blank != FB_BLANK_UNBLANK))
		switch_off_backlight();
	else {
		brightness = bd->props.brightness;
		set_hw_brightness();
	}
	return 0;
}

#ifdef CONFIG_PM
static int suspend_backlight(struct device *dev)
{
	switch_off_backlight();
	return 0;
}

static int resume_backlight(struct device *dev)
{
	set_hw_brightness();
	return 0;
}

static const struct dev_pm_ops mp900_bl_pm_ops = {
	.suspend	= suspend_backlight,
	.resume		= resume_backlight,
};
#endif

static struct pic_backlight_ops pic_backlight_ops = {
	.change_brightness = change_brightness,
	.toggle	= toggle_backlight,
};

static const struct backlight_ops backlight_ops = {
	.get_brightness = get_brightness,
	.update_status = update_backlight_status,
	.options = BL_CORE_SUSPENDRESUME,
};

static int mp900_bl_probe(struct platform_device *pdev)
{
	struct backlight_properties props;

	memset(&props, 0, sizeof(struct backlight_properties));

	props.power = FB_BLANK_UNBLANK;
	props.brightness = DEFAULT_BRIGHTNESS;
	props.max_brightness = MAX_BRIGHTNESS;

	backlight_device = backlight_device_register(S1D_DEVICENAME, &pdev->dev,
						NULL, &backlight_ops, &props);

	if (IS_ERR(backlight_device))
		return PTR_ERR(backlight_device);

	platform_set_drvdata(pdev, backlight_device);

	pic_register_device(PIC_BACKLIGHT, (void *)&pic_backlight_ops);

	update_backlight_status(backlight_device);

	return 0;
}

static int __devexit mp900_bl_remove(struct platform_device *pdev)
{
	if(backlight_device) {
		backlight_device_unregister(backlight_device);
		backlight_device = NULL;
	}

	pic_unregister_device(PIC_BACKLIGHT, (void *)&pic_backlight_ops);

	return 0;
}

static struct platform_driver mp900_bl_driver = {
	.probe		= mp900_bl_probe,
	.remove		= __devexit_p(mp900_bl_remove),
	.driver	= {
		.name	= "mp900-bl",
		.owner	= THIS_MODULE,
#ifdef CONFIG_PM
		.pm	= &mp900_bl_pm_ops,
#endif
	},
};

int __init mp900_bl_init(void)
{
	return platform_driver_register(&mp900_bl_driver);
}

void __exit mp900_bl_exit(void)
{
	platform_driver_unregister(&mp900_bl_driver);
}

module_init(mp900_bl_init);
module_exit(mp900_bl_exit);

MODULE_AUTHOR("Yulay Rakhmangulov");
MODULE_DESCRIPTION("MobilePro900/c backlight driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:mp900-bl");
