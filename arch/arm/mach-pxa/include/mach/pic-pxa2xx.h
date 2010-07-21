/*
 * arch/arm/mach-pxa/include/mach/pic-pxa2xx.h
 *
 * NEC MobilePro900/C and BSQUARE Maui platform PIC driver
 * PIC controller is a root device for keyboard, touchscreen,
 * backlight and battery devices
 *
 * 2010(c) Yulay Rakhmangulov <yulayr@gmail.com>
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#ifndef PIC_PXA2XX_H
#define PIC_PXA2XX_H

/* To PIC: Command packet IDs */
#define PIC_TS_SCAN_REQUEST		0x01
#define PIC_DISABLE_TOUCHSCREEN	0x02

#define PIC_KEY_SCAN_REQUEST		0x13
#define PIC_DISABLE_KEYBOARD		0x14

#define PIC_MAIN_BAT_STATE_REQUEST	0X70
#define PIC_BACKUP_BAT_STATE_REQUEST	0X71

#define PIC_SET_BACKLIGHT_CMD		0x81
#define PIC_BACKLIGHT_OFF_CMD		0x82

#define PIC_SUSPEND			0x92
#define PIC_FIRMWARE_DATE		0x90
#define PIC_MINOR_VER_REQUEST		0x93
#define PIC_MAJOR_VER_REQUEST		0x94

#define KBD_SCAN_BITMASK_SIZE		13
#define TS_COORD_BUFFER_SIZE		4

enum {
	PIC_KEYBOARD = 0,
	PIC_TOUCHSCREEN,
	PIC_BACKLIGHT,
	PIC_POWERMANAGER,
};

struct pic_keyboard_ops {
	void (*const update_keys)(const unsigned char *);
	void (*const notify_key_down)(void);
	int  (*notify_hot_key)(unsigned int code, int value);
};

struct pic_touchscreen_ops {
	void (*const update_position)(const unsigned char *);
	void (*const notify_pen_lifted)(void);
};

struct pic_backlight_ops {
	void (*const change_brightness)(int direction);
	void (*const toggle)(int value);
};

struct pic_powermanager_ops {
	void (*const update_battery_state)(const unsigned char *);
	void (*const notify_lid_closed)(void);
	void (*const suspend)(void);
};

extern int pic_register_device(int type, void *device_ops);
extern int pic_unregister_device(int type, void *device_ops);

extern void send_to_pic(const unsigned char *data, int size);

#endif /* PIC_PXA2XX_H */
