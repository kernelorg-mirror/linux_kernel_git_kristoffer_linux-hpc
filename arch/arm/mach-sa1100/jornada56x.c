/*
 *  linux/arch/arm/mach-sa1100/jornada56x.c
 *
 *  HP Jornada560 Series init code
 *
 *  Copyright (C) 2008 Michael J Kaye <mjkaye@ippimail.com>
 *   Based on jornada56x.c from the Handhelds.org tree, copyright Alex Lange,
 *   and jornada720.c, copyright Kristoffer Ericson, Filip Zyzniewski, and
 *   Michael Gernoth.
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 2 as published
 *  by the Free Software Foundation.
 *
 *  This program is distributed in the hope that it will be useful,
 *  but WITHOUT ANY WARRANTY; without even the implied warranty of
 *  MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 *  GNU General Public License for more details.
 *
 *  You should have received a copy of the GNU General Public License
 *  along with this program; if not, write to the Free Software
 *  Foundation, Inc., 59 Temple Place - Suite 330, Boston, MA 02111-1307, USA.
 *
 *  Changelog:
 *	20080516	MJK	Added gpio_keys implementation of Power and LED buttons.
 */

#include <linux/backlight.h>
#include <linux/delay.h>
#include <linux/fb.h>
#include <linux/gpio_keys.h>
#include <linux/init.h>
#include <linux/ioport.h>
#include <linux/interrupt.h>
#include <linux/input.h>
#include <linux/irq.h>
#include <linux/kernel.h>
#include <linux/lcd.h>
#include <linux/platform_device.h>
#include <linux/tty.h>
#include <linux/mtd/mtd.h>
#include <linux/mtd/partitions.h>

#include <asm/hardware.h>
#include <asm/irq.h>
#include <asm/mach-types.h>
#include <asm/setup.h>

#include <asm/arch/gpio.h>
#include <asm/arch/jornada56x.h>
#include <asm/arch/SA-1100.h>

#include <asm/mach/arch.h>
#include <asm/mach/flash.h>
#include <asm/mach/map.h>
#include <asm/mach/serial_sa1100.h>

#include <../drivers/video/sa1100fb.h>

#include "generic.h"

static struct resource jornada56x_asic_resources[] = {
    [0] = {
        .start      = JORNADA56X_ASIC_REGSTART,
        .end        = JORNADA56X_ASIC_REGSTART + JORNADA56X_ASIC_REGLEN,
        .flags      = IORESOURCE_MEM,
    },
    [1] = {
        .start      = GPIO_JORNADA56X_ASIC_IRQ,
        .end        = GPIO_JORNADA56X_ASIC_IRQ,
        .flags      = IORESOURCE_IRQ,
    },
};

static u64 jornada56x_asic_dmamask = 0xffffffffUL;
static struct platform_device jornada56x_asic_device = {
    .name           = "jornada56x_asic",
    .id             = 0,
    .dev            = {
                       .dma_mask            = &jornada56x_asic_dmamask,
                       .coherent_dma_mask   = 0xffffffff,
                      },
    .num_resources  = ARRAY_SIZE(jornada56x_asic_resources),
    .resource       = jornada56x_asic_resources,
};

static struct platform_device jornada56x_bllcd_device = {
	.name	= "jornada56x_bllcd",
	.id		= -1,
};

static struct gpio_keys_button jornada56x_gpio_keys[] = {
	{
		.type   = EV_PWR,
		.code   = KEY_SUSPEND,
		.gpio   = GPIO_JORNADA56X_POWER_SWITCH,
		.desc   = "Power button",
		.wakeup = 1,
		.active_low = 1,
	},
};

static struct gpio_keys_platform_data jornada56x_gpio_keys_platform_data = {
	.buttons        = jornada56x_gpio_keys,
	.nbuttons       = ARRAY_SIZE(jornada56x_gpio_keys),
};

static struct platform_device jornada56x_gpio_keys_device = {
	.name   = "gpio-keys",
	.id     = -1,
	.dev    = {
			.platform_data  = &jornada56x_gpio_keys_platform_data,
	},
};

static struct platform_device *devices[] __initdata = {
	&jornada56x_bllcd_device,
    &jornada56x_asic_device,
	&jornada56x_gpio_keys_device,
};

static void jornada56x_init_irq(void)
{
	sa1100_init_irq();
    jornada56x_asic_init_irq();
}

static int __init jornada56x_init(void)
{
	int ret = -ENODEV;

	if (machine_is_jornada56x()) {
        GPCR = 0x0f424000;
        GPSR = 0x00100000;
        GAFR = 0x080803fc;
        GPDR = 0x0f5243fc;
        GRER = 0x00448C00;
        GFER = 0x00448800;

        TUCR = 0xA0000000;

        jornada56x_asic_setup(); /* initialize default ASIC configuration */

        if (ret = request_irq(GPIO_JORNADA56X_ASIC_IRQ, jornada56x_IRQ_demux,
            IRQF_DISABLED, "Jornada56x ASIC", NULL)) {
            printk("%s(): request_irq failed\n", __FUNCTION__);
            return ret;
        }
        set_irq_type(GPIO_JORNADA56X_ASIC_IRQ, IRQT_BOTHEDGE);
		/* AL's file also has an apm function call, but we'll deal with that later */

		ret = platform_add_devices(devices, ARRAY_SIZE(devices));
	}
	return ret;
}

arch_initcall(jornada56x_init);

static struct map_desc jornada56x_io_desc[] __initdata = {
	{	/* HP ASIC registers */
		.virtual	= JORNADA56X_ASIC_BASE,
		.pfn		= __phys_to_pfn(JORNADA56X_ASIC_REGSTART),
		.length		= JORNADA56X_ASIC_REGLEN,
		.type		= MT_DEVICE
	}
};

static void __init jornada56x_map_io(void)
{
	sa1100_map_io();
	iotable_init(jornada56x_io_desc, ARRAY_SIZE(jornada56x_io_desc));

	sa1100_register_uart(0, 3);
	sa1100_register_uart(1, 1);

	/* configure suspend conditions */
	PGSR = 0;
	PWER = 0;
	PCFR = 0;
	PSDR = 0;

	PGSR |= 0x0f5243fc; /* preserve vital GPIO */
	PWER |= GPIO_JORNADA56X_POWER_SWITCH | PWER_RTC;
	PCFR |= PCFR_OPDE;
}

static struct mtd_partition jornada56x_partitions[] = {
	{
		name:		"bootldr",
		size:		0x00040000,
		offset:		0,
		mask_flags:	MTD_WRITEABLE,  /* force read-only */
	}, {
		name:		"rootfs",
		size:		MTDPART_SIZ_FULL,
		offset:		0x00040000,
	}
};

static void jornada56x_set_vpp(int vpp)
{
	if (vpp)
		/* enable flash write */
		GPSR = GPIO_GPIO26;
	else
		/* enable flash write */
		GPCR = GPIO_GPIO26;
	GPDR |= GPIO_GPIO26;
}

static struct flash_platform_data jornada56x_flash_data = {
	.map_name	= "cfi_probe",
	.set_vpp	= jornada56x_set_vpp,
	.parts		= jornada56x_partitions,
	.nr_parts	= ARRAY_SIZE(jornada56x_partitions),
};

static struct resource jornada56x_flash_resource = {
	.start	= SA1100_CS0_PHYS,
	.end	= SA1100_CS0_PHYS + SZ_32M - 1,
	.flags	= IORESOURCE_MEM,
};

static void __init jornada56x_mach_init(void)
{
	sa11x0_set_flash_data(&jornada56x_flash_data, &jornada56x_flash_resource, 1);
}

MACHINE_START(JORNADA56X, "HP Jornada 56x")
	/* Maintainer: Michael J Kaye <mjkaye@ippimail.com> */
	.phys_io		= 0x80000000,
	.io_pg_offst	= ((0xf8000000) >> 18) & 0xfffc,
	.boot_params	= 0xc0000100,
	.map_io			= jornada56x_map_io,
	.init_irq		= jornada56x_init_irq,
	.timer			= &sa1100_timer,
	.init_machine	= jornada56x_mach_init,
MACHINE_END
