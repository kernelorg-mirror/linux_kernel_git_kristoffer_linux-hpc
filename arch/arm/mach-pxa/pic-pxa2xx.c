/* arch/arm/mach-pxa/pic-pxa2xx.c
 *
 * NEC MobilePro900/C and BSQUARE Maui platform PIC driver
 * PIC controller is a root device for keyboard, touchscreen,
 * backlight and battery devices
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
#include <linux/delay.h>
#include <linux/errno.h>
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/io.h>
#include <linux/apm-emulation.h>

#include <mach/pxa25x.h>
#include <mach/io.h>
#include <mach/irqs.h>
#include <mach/regs-uart.h>
#include <mach/pic-pxa2xx.h>

#include <linux/circ_buf.h>
#include <linux/mutex.h>

#define PFX "pic-pxa2xx: "

#define CMD_PACKET_SIZE			1
#define KBD_PACKET_SIZE			(KBD_SCAN_BITMASK_SIZE + 1)
#define TS_PACKET_SIZE			(TS_COORD_BUFFER_SIZE + 1)

#define BATTERY_PACKET_SIZE		3

#define PIC_MAJOR_VER_PACKET_SIZE	3
#define PIC_MINOR_VER_PACKET_SIZE	2
#define PIC_FIRMWARE_DATE_PACKET_SIZE	3

#define PIC_MAX_PACKET_SIZE	(KBD_PACKET_SIZE + 1)

/* From PIC: packet IDs */
#define PIC_TS_POSITION			0x04
#define PIC_TS_TOUCH_END		0x05
#define PIC_KEY_DOWN			0x12
#define PIC_KEY_SCAN			0x13
#define PIC_BATTERY_STATE		0x70

#define PIC_RCV_BUF_SIZE		64

#define CKEN_BTUART_ENABLE		(1 << CKEN_BTUART)

static unsigned char rcv_buffer[PIC_RCV_BUF_SIZE];
static struct circ_buf rcv_fifo = {
	.buf = rcv_buffer,
	};
static DEFINE_MUTEX(tx_mutex);

static struct pic_keyboard_ops *keyboard;
static struct pic_touchscreen_ops *touchscreen;
static struct pic_backlight_ops *backlight;
static struct pic_powermanager_ops *power_manager;

/* Circular Buffer Functions */

/*
 * fifo_data_avail
 *
 * Return the number of bytes of data available in the circular
 * buffer.
 */
static inline int fifo_data_avail(struct circ_buf *cb)
{
	return CIRC_CNT(cb->head, cb->tail, PIC_RCV_BUF_SIZE);
}

/*
 * fifo_space_avail
 *
 * Return the number of bytes of space available in the circular
 * buffer.
 */
static inline int fifo_space_avail(struct circ_buf *cb)
{
	return CIRC_SPACE(cb->head, cb->tail, PIC_RCV_BUF_SIZE);
}

/*
 * fifo_push_byte
 *
 * Push one byte to circular buffer.
 * Restrict to the amount of space available.
 *
 * Return 0 if success, otherwise -1.
 */
static inline int fifo_push_byte(struct circ_buf *cb, char val)
{
	if (fifo_space_avail(cb)) {
		cb->buf[cb->head] = val;
		cb->head = (cb->head + 1) & (PIC_RCV_BUF_SIZE-1);
		return 0;
	}
	return -1;
}

/*
 * fifo_peek_byte
 *
 * Peek next byte from buffer.
 *
 * Return 0 if success, otherwise -1.
 */
static inline int fifo_peek_byte(struct circ_buf *cb, char* retval)
{
	if (fifo_data_avail(cb)) {
		*retval = cb->buf[cb->tail];
		return 0;
	}
	return -1;
}

/*
 * fifo_get
 *
 * Get data from the circular buffer and copy to the given buffer.
 * Restrict to the amount of data available.
 *
 * Return the number of bytes copied.
 */
static int fifo_get(struct circ_buf *cb, char *buf, int count)
{
	int c, ret = 0;

	while (1) {
		c = CIRC_CNT_TO_END(cb->head, cb->tail, PIC_RCV_BUF_SIZE);
		if (count < c)
			c = count;
		if (c <= 0)
			break;
		memcpy(buf, cb->buf + cb->tail, c);
		cb->tail = (cb->tail + c) & (PIC_RCV_BUF_SIZE-1);
		buf += c;
		count -= c;
		ret += c;
	}

	return ret;
}

/*  notify_hot_key callback
 *
 *  Notifies about hot keys interested parties
 *	value == 1 if key is down, otherwise value == 0
 *
 *  Returns 0 if hot key was not handled
 */
static int notify_hot_key(unsigned int key_code, int value)
{
	int handled = 1;

	switch (key_code) {
	case KEY_BRIGHTNESSUP:
		if (value && backlight)
			backlight->change_brightness(1);
		break;
	case KEY_BRIGHTNESSDOWN:
		if (value && backlight)
			backlight->change_brightness(-1);
		break;
	case KEY_DISPLAYTOGGLE:
		if (backlight)
			backlight->toggle(!value);

		if (value && power_manager)
			power_manager->notify_lid_closed();
		break;
	case KEY_POWER:
		if (value && power_manager)
			power_manager->suspend();
		break;
	default:
		handled = 0;
		break;
	}

	return handled;
}

/*  pic_register_device
 *
 *  Registers child device
 */
int pic_register_device(int type, void *device_ops)
{
	switch (type) {
	case PIC_KEYBOARD:
		if (keyboard) {
			printk(KERN_ERR PFX "Keyboard already registered\n");
			return -EBUSY;
		}
		keyboard = (struct pic_keyboard_ops *)device_ops;
		keyboard->notify_hot_key = notify_hot_key;
		break;
	case PIC_TOUCHSCREEN:
		if (touchscreen) {
			printk(KERN_ERR PFX "Touchscreen already registered\n");
			return -EBUSY;
		}
		touchscreen = (struct pic_touchscreen_ops *)device_ops;
		break;
	case PIC_BACKLIGHT:
		if (backlight) {
			printk(KERN_ERR PFX "Backlight already registered\n");
			return -EBUSY;
		}
		backlight = (struct pic_backlight_ops *)device_ops;
		break;
	case PIC_POWERMANAGER:
		if (power_manager) {
			printk(KERN_ERR PFX "PowerManager already registered\n");
			return -EBUSY;
		}
		power_manager = (struct pic_powermanager_ops *)device_ops;
		break;
	default:
		printk(KERN_ERR PFX "Device <%d> not supported!\n", type);
		return -EFAULT;
		break;
	}
	return 0;
}
EXPORT_SYMBOL(pic_register_device);

/*  pic_unregister_device
 *
 *  Unregisters child device
 */
int pic_unregister_device(int type, void *device_ops)
{
	switch (type) {
	case PIC_KEYBOARD:
		if ((void *)keyboard == device_ops) {
			keyboard->notify_hot_key = NULL;
			keyboard = NULL;
		}
		break;
	case PIC_TOUCHSCREEN:
		if ((void *)touchscreen == device_ops)
			touchscreen = NULL;
		break;
	case PIC_BACKLIGHT:
		if ((void *)backlight == device_ops)
			backlight = NULL;
		break;
	case PIC_POWERMANAGER:
		if ((void *)power_manager == device_ops)
			power_manager = NULL;
		break;
	default:
		printk(KERN_ERR PFX "Device not supported\n");
		return -EFAULT;
		break;
	}
	return 0;
}
EXPORT_SYMBOL(pic_unregister_device);

/*
 *  send_to_pic
 *
 *  Sends command to PIC controller
 */
void send_to_pic(const unsigned char *data, int size)
{
	int i;

	mutex_lock(&tx_mutex);

	for (i = 0; i < size; ++i)
		writel(data[i], (void *)&BTTHR);

	mutex_unlock(&tx_mutex);
}
EXPORT_SYMBOL(send_to_pic);

/*
 *  process_packets tasklet
 *
 *  Process complete packets and deliver them to registered devices
 */
static void process_packets(unsigned long data)
{
	struct circ_buf *fifo = (struct circ_buf *)data;
	int bytes_avail;
	unsigned char val;
	unsigned char packet[PIC_MAX_PACKET_SIZE];

	for (;;) {
		bytes_avail = fifo_data_avail(fifo);

		if(0 == bytes_avail)
			return;

		fifo_peek_byte(fifo, &val);

		switch (val) {
		case PIC_TS_POSITION:
			if (bytes_avail < TS_PACKET_SIZE)
				return;

			fifo_get(fifo, packet, TS_PACKET_SIZE);
			if (touchscreen)
				touchscreen->update_position(packet + 1);
			break;
		case PIC_TS_TOUCH_END:
			fifo_get(fifo, packet, CMD_PACKET_SIZE);
			if (touchscreen)
				touchscreen->notify_pen_lifted();
			break;
		case PIC_KEY_DOWN:
			fifo_get(fifo, packet, CMD_PACKET_SIZE);
			if (keyboard)
				keyboard->notify_key_down();
			break;
		case PIC_KEY_SCAN:
			if (bytes_avail < KBD_PACKET_SIZE)
				return;

			fifo_get(fifo, packet, KBD_PACKET_SIZE);
			if (keyboard)
				keyboard->update_keys(packet + 1);
			break;
		case PIC_BATTERY_STATE:
			if (bytes_avail < BATTERY_PACKET_SIZE)
				return;

			fifo_get(fifo, packet, BATTERY_PACKET_SIZE);
			if (power_manager)
				power_manager->update_battery_state(packet + 1);
			break;
		case PIC_FIRMWARE_DATE:
			if (bytes_avail < PIC_FIRMWARE_DATE_PACKET_SIZE)
				return;

			fifo_get(fifo, packet, PIC_FIRMWARE_DATE_PACKET_SIZE);
			printk(KERN_INFO PFX "PIC firmware date: %d day of %d year\n",
				(packet[1] << 3) + (packet[2] >> 5), 1999 + (packet[2] & 0xf));
			break;
		case PIC_MINOR_VER_REQUEST:
			if (bytes_avail < PIC_MINOR_VER_PACKET_SIZE)
				return;

			fifo_get(fifo, packet, PIC_MINOR_VER_PACKET_SIZE);
			printk(KERN_INFO PFX "PIC firmware minor ver %d\n", packet[1]);
			break;
		case PIC_MAJOR_VER_REQUEST:
			if (bytes_avail < PIC_MAJOR_VER_PACKET_SIZE)
				return;

			fifo_get(fifo, packet, PIC_MAJOR_VER_PACKET_SIZE);
			printk(KERN_INFO PFX "PIC firmware major ver %d.%d\n", packet[1], packet[2]);
			break;
		default:
			fifo_get(fifo, packet, 1);
			printk(KERN_ERR PFX "Unsupported packet type [%x]!\n", packet[0]);
			break;
		}
	}
}

static DECLARE_TASKLET(pic_tasklet, process_packets, (unsigned long)&rcv_fifo);

/*  keyboard_interrupt
 *
 *  Receive interrupt handler
 *  - Character timeout interrupt occurs on receipt of a string from BTUART
 *  - Trigger at 32 bytes in BTUART FIFO
 */
static irqreturn_t keyboard_interrupt(int irq, void *dev_id)
{
	/* check for BTUART FIFO overflow */
	if (readl((void *)&BTLSR) & LSR_OE) {
		/* flush Rcv and Tx FIFOs */
		writel(FCR_ITL_32 | FCR_RESETTF | FCR_RESETRF | FCR_TRFIFOE, (void *)&BTFCR);
		printk(KERN_ERR PFX "btuart FIFO overflow\n");
		writel(PIC_KEY_SCAN, (void *)&BTTHR);;
		return IRQ_HANDLED;
	}

	/* read out UART FIFO contents */
	while (readl((void *)&BTLSR) & LSR_DR) {
		if (fifo_push_byte(&rcv_fifo, readl((void *)&BTRBR))) {
			printk(KERN_ERR PFX "receive FIFO overflow\n");
			break;
		}
	}

	tasklet_schedule(&pic_tasklet);

	return IRQ_HANDLED;
}

/* initialize PIC controller with magic byte sequence */
static void initialize_pic_controller(void)
{
	const unsigned char pic_init[] = {
			0x13, 0x13, 0x13,
			0x94, 0x93, 0x90,
			0x80, 0x00, 0x29, 0x70, 0x71,
			0x10, 0x2F, 0x51, 0x7D, 0x50, 0xC8,
			0x21, 0x21, 0x21, 0x02,
			0x03, 0x03 };
	int i;

	for (i = 0; i < ARRAY_SIZE(pic_init); ++i)
		writel(pic_init[i], (void *)&BTTHR);
}

/* set up BTUART regs */
static void initialize_btuart(void)
{
	int cken, flags;

	/* set clock divider for 57600 baud */
	writel(LCR_DLAB | LCR_WLS0 | LCR_WLS1, (void *)&BTLCR);
	writel(0, (void *)&BTDLH);
	writel(16, (void *)&BTDLL);

	/* enable BTUART clock */
	cken = readl((void *)&CKEN) & 0xFFFF;
	writel(cken | CKEN_BTUART_ENABLE, (void *)&CKEN);

	/* LCR DLAB bit=0, 8 bit communication */
	writel(LCR_WLS0 | LCR_WLS1, (void *)&BTLCR);

	/* Tx/Rcv FIFO enable, trigger level 32 bytes */
	flags = FCR_ITL1 | FCR_ITL2 | FCR_TRFIFOE;
	writel(flags, (void *)&BTFCR);

	/* Reset Tx/Rcv FIFO */
	writel(flags | FCR_RESETTF | FCR_RESETRF, (void *)&BTFCR);
	readl((void *)&BTLSR);		/* read to clear LSR */
	readl((void *)&BTRBR);		/* read to clear RX */
	readl((void *)&BTIIR);		/* read to clear IIR */
	readl((void *)&BTMSR);		/* read to clear MSR */
	writel(LCR_WLS0 | LCR_WLS1, (void *)&BTLCR);	/* setup LCR config again */

	/* once OUT2 bit is set interrupt is LIVE */
	writel(MCR_OUT2 | MCR_RTS, (void *)&BTMCR);

	/* Enable UART, character timeout and receiver data interrupts */
	writel(IER_UUE | IER_RTIOE | IER_RAVIE, (void *)&BTIER);

	/* read once again to clear */
	readl((void *)&BTLSR);
	readl((void *)&BTRBR);
	readl((void *)&BTIIR);
	readl((void *)&BTMSR);

	printk(KERN_INFO PFX "BTUART initialized\n");
}

#ifdef CONFIG_PM
static int suspend_pic(struct device *dev)
{
	unsigned char cmd[2] = { PIC_SUSPEND, 0};

	send_to_pic(cmd, 2);

	/* wait for Tx fifo to send out */
	while ((readl((void *)&BTLSR) & LSR_TEMT) == 0);

	return 0;
}

static int resume_pic(struct device *dev)
{
	initialize_btuart();
	return 0;
}

static const struct dev_pm_ops pic_pm_ops = {
	.suspend	= suspend_pic,
	.resume		= resume_pic,
};
#endif

static int __devinit pic_probe(struct platform_device *pdev)
{
	struct resource *mmres, *irqres;
	int err;

	mmres = platform_get_resource(pdev, IORESOURCE_MEM, 0);
	irqres = platform_get_resource(pdev, IORESOURCE_IRQ, 0);
	if (!mmres || !irqres)
		return -ENODEV;

	printk(KERN_INFO PFX "Initializing PIC driver\n");

	err = request_irq(irqres->start, keyboard_interrupt, 0,
				"BTUART PIC", NULL);
	if (err) {
		printk(KERN_ERR PFX "request irq failed!\n");
		return err;
	}

	initialize_btuart();

	initialize_pic_controller();

	return 0;
}

static int __devexit pic_remove(struct platform_device *pdev)
{
	struct resource *irqres;
	int cken;

	/* disable BTUART clock */
	cken = readl((void *)&CKEN) & 0xFFFF;
	writel(cken & (~CKEN_BTUART_ENABLE), (void *)&CKEN);

	irqres = platform_get_resource(pdev, IORESOURCE_IRQ, 0);

	if (irqres)
		free_irq(irqres->start, NULL);
	return 0;
}

static struct platform_driver pic_driver = {
	.probe   = pic_probe,
	.remove  = __devexit_p(pic_remove),

	.driver  = {
		.name    = "pic-pxa2xx",
		.owner	= THIS_MODULE,
#ifdef CONFIG_PM
		.pm	= &pic_pm_ops,
#endif
	 },
};

static int __init pic_init(void)
{
	return platform_driver_register(&pic_driver);
}

static void __exit pic_exit(void)
{
	platform_driver_unregister(&pic_driver);
}

module_init(pic_init);
module_exit(pic_exit);

MODULE_AUTHOR("Yulay Rakhmangulov");
MODULE_DESCRIPTION("MobilePro900/c PIC driver");
MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:pic-pxa2xx");
