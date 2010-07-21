/* drivers/input/keyboard/mp900_kbd.c
 *
 * input driver for the NEC MobilePro900/c keyboard
 *
 * 2010(c) Yulay Rakhmangulov <yulayr@gmail.com>
 *
 * based on (c) 2007 mp900_kbd.c driver by
 *	Michael Petchkovsky <mkpetch@internode.on.net>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/input.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/init.h>
#include <linux/errno.h>
#include <linux/workqueue.h>
#include <linux/platform_device.h>
#include <mach/pic-pxa2xx.h>

#define PFX "mp900-kbd: "

/* We want to scan keyboard for changes each 100 mS
 * Note: scan happens only if at least one key is down
 */
#define NEXT_KEYBOARD_SCAN_DELAY	(msecs_to_jiffies(100))

static struct input_dev *dev_kb;

static struct workqueue_struct *mp900_kbd_workqueue;
static struct delayed_work mp900_kbd_work;

/*
 * mapid - module parameter to select key map table
 *	0 is default value, standard key map
 *	1 to select alternative key map (see below)
 *
 * can be set in kernel command line:
 *	mp900_kbd.mapid=1
 *
 * or in sysfs at /sys/module/mp900_kbd/parameters/mapid
 */
static int mapid;
module_param(mapid, int, S_IRUGO | S_IWUSR); /* root has permission to change mapid in sysfs */

static int exiting;
static int keydown;

static unsigned short mp900_keymap[2][128] = {
	/* standard keymapping, where special function keys are read as keys F1-F10 */
	{							/* Scan code */
	KEY_F1, KEY_F5, KEY_F9, KEY_FN,				/* 0..3 */
	KEY_ESC, KEY_1, KEY_9, KEY_Q,				/* 4..7 */
	KEY_A, KEY_Z, KEY_O, KEY_L,				/* 8..11 */
	0, 0, 0, 0,						/* 12..15 */
	KEY_F2, KEY_F6, KEY_F10, KEY_TAB,			/* 16..19 */
	KEY_DELETE, KEY_2, KEY_0, KEY_W,			/* 20..23 */
	KEY_S, KEY_X, KEY_DOT, KEY_ENTER,			/* 24..27 */
	0, 0, 0, 0,						/* 28..31 */
	KEY_F3, KEY_F7, KEY_BRIGHTNESSUP, KEY_P,		/* 32..35 */
	KEY_CAPSLOCK, KEY_3, 0, KEY_E,				/* 36..39 */
	KEY_D, KEY_C, KEY_DOWN, KEY_RIGHT,			/* 40..43 */
	0, 0, 0, 0,						/* 44..47 */
	KEY_F4, KEY_F8, KEY_BRIGHTNESSDOWN, KEY_BACKSPACE,	/* 48..51 */
	0, KEY_4, 0, KEY_R,					/* 52..55 */
	KEY_F, KEY_V, KEY_UP, KEY_LEFT,				/* 56..59 */
	0, 0, 0, 0,						/* 60..63 */
	KEY_LEFTSHIFT, 0, 0, 0,					/* 64..67 */
	KEY_T, KEY_G, KEY_B, KEY_5,				/* 68..71 */
	KEY_GRAVE, KEY_MSDOS, KEY_SEMICOLON, KEY_SLASH,		/* 72..75 */
	0, 0, 0, 0,						/* 76..79 */
	0, KEY_LEFTCTRL, 0, 0,					/* 80..83 */
	KEY_Y, KEY_H, KEY_N, KEY_6,				/* 84..87 */
	KEY_MINUS, 0, KEY_APOSTROPHE, KEY_BACKSLASH,		/* 88..91 */
	0, 0, 0, 0,						/* 92..95 */
	0, 0, KEY_LEFTALT, 0,					/* 96..99 */
	KEY_U, KEY_J, KEY_M, KEY_7,				/* 100..103 */
	KEY_EQUAL, 0, KEY_LEFTBRACE, KEY_RIGHTBRACE,		/* 104..107 */
	KEY_DISPLAYTOGGLE, 0, 0, 0,				/* 108..111 */
	0, 0, 0, KEY_RIGHTALT,					/* 112..115 */
	KEY_I, KEY_K, KEY_COMMA, KEY_8,				/* 116..119 */
	0, 0, 0, KEY_SPACE,					/* 120..123 */
	KEY_POWER, 0, 0, 0					/* 124..127 */
	},

	/* alternative keymapping, where special function keys are 'special functions' */
	{
	KEY_MAIL, KEY_CYCLEWINDOWS, KEY_RECORD, KEY_FN,
	KEY_ESC, KEY_1, KEY_9, KEY_Q,
	KEY_A, KEY_Z, KEY_O, KEY_L,
	0, 0, 0, 0,
	KEY_WWW, KEY_PROG1, KEY_CALC, KEY_TAB,
	KEY_DELETE, KEY_2, KEY_0, KEY_W,
	KEY_S, KEY_X, KEY_DOT, KEY_ENTER,
	0, 0, 0, 0,
	KEY_CALENDAR, KEY_PROG2, KEY_BRIGHTNESSUP, KEY_P,
	KEY_CAPSLOCK, KEY_3, 0,  KEY_E,
	KEY_D, KEY_C, KEY_DOWN, KEY_RIGHT,
	0, 0, 0, 0,
	KEY_EMAIL, KEY_PROG3, KEY_BRIGHTNESSDOWN, KEY_BACKSPACE,
	0, KEY_4, 0, KEY_R,
	KEY_F, KEY_V, KEY_UP, KEY_LEFT,
	0, 0, 0, 0,
	KEY_LEFTSHIFT, 0, 0, 0,
	KEY_T, KEY_G, KEY_B, KEY_5,
	KEY_GRAVE, KEY_MSDOS, KEY_SEMICOLON, KEY_SLASH,
	0, 0, 0, 0,
	0, KEY_LEFTCTRL, 0, 0,
	KEY_Y, KEY_H, KEY_N, KEY_6,
	KEY_MINUS, 0, KEY_APOSTROPHE, KEY_BACKSLASH,
	0, 0, 0, 0,
	0, 0, KEY_LEFTALT, 0,
	KEY_U, KEY_J, KEY_M, KEY_7,
	KEY_EQUAL, 0, KEY_LEFTBRACE, KEY_RIGHTBRACE,
	KEY_DISPLAYTOGGLE, 0, 0, 0,
	0, 0, 0, KEY_RIGHTALT,
	KEY_I, KEY_K, KEY_COMMA, KEY_8,
	0, 0, 0, KEY_SPACE,
	KEY_POWER, 0, 0, 0
	}
};

static void notify_key_down(void);
static void keyboard_update(const unsigned char *buf);

static struct pic_keyboard_ops keyboard_ops = {
	.update_keys		= keyboard_update,
	.notify_key_down	= notify_key_down
};

static inline void request_key_bitmask(void)
{
	unsigned char cmd = PIC_KEY_SCAN_REQUEST;
	send_to_pic(&cmd, 1);
}

static inline void disable_keyboard_scan(void)
{
	unsigned char cmd = PIC_DISABLE_KEYBOARD;
	send_to_pic(&cmd, 1);
}

static inline void kbd_schedule_poll(void)
{
	if (0 == exiting)
		schedule_delayed_work(&mp900_kbd_work, NEXT_KEYBOARD_SCAN_DELAY);
}

static void notify_key_down(void)
{
	keydown = 1;
	request_key_bitmask();
}

/* workqueue function polls for keyboard state,
 * queue it with delay
 */
static void mp900_kbd_poll(struct work_struct *work)
{
	request_key_bitmask();
}

static inline unsigned int get_key_code(unsigned char scan_code)
{
	return mp900_keymap[(mapid ? 1 : 0)][scan_code];
}

/* key decoding function
 *
 * takes 13 bytes buffer of key bit mask
 * and determines keyboard state, reports that to input layer
 * check if all keys are released
 *
 */
static void keyboard_update(const unsigned char *buf)
{
	int i, j;
	unsigned char mask, keys_mask;
	int keycount = 0;
	unsigned char changed_keys[16];
	unsigned int key_code;
	int hotkey_handled;

	static unsigned char last_buffer[KBD_SCAN_BITMASK_SIZE] = {
			0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff, 0xff,
			0xff, 0xff, 0xff, 0xff, 0xff };

	/* gather keys with changed state */
	for (i = 0, mask = 0xff; i < KBD_SCAN_BITMASK_SIZE; ++i) {
		mask &= buf[i];
		keys_mask = buf[i] ^ last_buffer[i];

		for (j = 0; keys_mask && keycount < 16; ++j) {
			if (keys_mask & 1) { /* key state has changed */
				changed_keys[keycount] = j * 16 + i;

				if (!((1<<j) & buf[i])) /* if key down */
					changed_keys[keycount] |= 0x80;

				++keycount;
			}
			keys_mask >>= 1;
		}
	}

	if (keycount)	/* update keys state */
		memcpy(last_buffer, buf, KBD_SCAN_BITMASK_SIZE);

	for (i = 0; i < keycount; ++i) {
		j = changed_keys[i] >> 7;	/* is key down or up ? */
		changed_keys[i] &= 0x7f;	/* remove value flag */

		key_code = get_key_code(changed_keys[i]);

		hotkey_handled = 0;
		if (keyboard_ops.notify_hot_key)
			hotkey_handled = keyboard_ops.notify_hot_key(key_code, j);

		if (!hotkey_handled) {
			input_event(dev_kb, EV_MSC, MSC_SCAN, changed_keys[i]);
			input_report_key(dev_kb, key_code, j);
			input_sync(dev_kb);
		}
	}

	if (0xff == mask) /* stop scanning if all keys released */
		keydown = 0;

	if (keydown)
		kbd_schedule_poll();
}

#ifdef CONFIG_PM
static int suspend_kbd(struct device *dev)
{
	disable_keyboard_scan();
	return 0;
}

static int resume_kbd(struct device *dev)
{
	kbd_schedule_poll();
	return 0;
}

static const struct dev_pm_ops mp900_kbd_pm_ops = {
	.suspend	= suspend_kbd,
	.resume		= resume_kbd,
};
#endif

static int __devinit mp900_kbd_probe(struct platform_device *pdev)
{
	int i, ret;
	unsigned short key_code;

	mp900_kbd_workqueue = create_workqueue("poll4key");
	INIT_DELAYED_WORK(&mp900_kbd_work, mp900_kbd_poll);

	printk(KERN_INFO PFX "initializing keyboard\n");

	/* Keyboard */
	dev_kb = input_allocate_device();
	dev_kb->evbit[0] = BIT(EV_KEY) | BIT(EV_REP) | BIT_MASK(EV_PWR) | BIT_MASK(EV_SW);
	dev_kb->name = "MobilePro900/c keyboard";
	dev_kb->phys = "mp900-kbd/input0";
	dev_kb->keycode = mp900_keymap[(mapid ? 1 : 0)];
	dev_kb->keycodesize = sizeof(unsigned short);
	dev_kb->keycodemax = ARRAY_SIZE(mp900_keymap[0]);
	dev_kb->id.bustype = BUS_HOST;
	dev_kb->dev.parent = &pdev->dev;

	for (i = 0; i < ARRAY_SIZE(mp900_keymap[0]); i++) {
		key_code = get_key_code(i);
		if (key_code)
			set_bit(key_code, dev_kb->keybit);
	}

	/* TODO decide if we need this
	set_bit(KEY_SUSPEND, dev_kb->keybit);
	set_bit(SW_LID, dev_kb->swbit);
	*/

	input_set_capability(dev_kb, EV_MSC, MSC_SCAN);

	ret = input_register_device(dev_kb);
	if (ret) {
		printk(KERN_ERR PFX "failed to register keyboard device!\n");
		return ret;
	}

	pic_register_device(PIC_KEYBOARD, (void *)&keyboard_ops);
	return 0;
}

static int __devexit mp900_kbd_remove(struct platform_device *pdev)
{
	exiting = 1;
	pic_unregister_device(PIC_KEYBOARD, (void *)&keyboard_ops);

	cancel_delayed_work(&mp900_kbd_work);
	flush_workqueue(mp900_kbd_workqueue);
	destroy_workqueue(mp900_kbd_workqueue);

	input_unregister_device(dev_kb);
	printk(KERN_INFO PFX "keyboard device removed\n");

	return 0;
}

static struct platform_driver mp900_kbd_driver = {
	.probe   = mp900_kbd_probe,
	.remove  = __devexit_p(mp900_kbd_remove),

	.driver  = {
		.name    = "mp900-kbd",
		.owner	= THIS_MODULE,
#ifdef CONFIG_PM
		.pm	= &mp900_kbd_pm_ops,
#endif
	 },
};

static int __init mp900_kbd_init(void)
{
	return platform_driver_register(&mp900_kbd_driver);
}

static void __exit mp900_kbd_exit(void)
{
	platform_driver_unregister(&mp900_kbd_driver);
}

module_init(mp900_kbd_init);
module_exit(mp900_kbd_exit);

MODULE_AUTHOR("Yulay Rakhmangulov");
MODULE_DESCRIPTION("MobilePro900/c keyboard driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:mp900-kbd");
