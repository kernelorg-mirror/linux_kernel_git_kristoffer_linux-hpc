/*
 *  linux/arch/arm/mach-pxa/bsquare.c
 *
 *  Support for the Maui Bsquare platform
 *
 *  Copyright 2010 Kristoffer Ericson <kristoffer.ericson@gmail.com>
 *  Based on mp900.c (C) Michael Petchkovsky <mkpetch@internode.on.net>
 *
 *  This program is free software; you can redistribute it and/or modify
 *  it under the terms of the GNU General Public License version 2 as
 *  published by the Free Software Foundation.
 */

#include <asm/types.h>

#include <linux/init.h>
#include <linux/device.h>
#include <linux/platform_device.h>
#include <linux/usb/isp116x.h>

#include <asm/hardware.h>
#include <asm/mach-types.h>
#include <asm/mach/arch.h>
#include <asm/arch/pxa-regs.h>

#include "generic.h"

static void __init bsquare_init(void)
{
	printk (KERN_NOTICE "Maui Bsquare init routine\n");
}

MACHINE_START(MAUI, "Bsquare Maui")
//	.phys_ram	= 0xa0000000,
	.phys_io	= 0x40000000,
	.boot_params	= 0xa0220100,
	.io_pg_offst	= (io_p2v(0x40000000) >> 18) & 0xfffc,
	.timer          = &pxa_timer,
	.map_io		= pxa_map_io,
	.init_irq	= pxa25x_init_irq,
	.init_machine	= bsquare_init,
MACHINE_END
