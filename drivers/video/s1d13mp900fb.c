/* drivers/video/s1d13mp900fb.c
 *
 * a just-the-basics attempt at getting the NEC MobilePro900's
 * Epson s1d13806 based LCD interface to work as a standard
 * framebuffer device
 *
 * almost entirely derived from the jlime project's
 * 
 *  linux/drivers/video/epson1356fb.c for the Jornada 720
 *  thanks ;)
 *
 * I do some memory accesses differently and base memory addresses differ
 *  
 * and informed by 
 *
 *  linux/drivers/video/s1d13xxxfb.c
 *  linux/drivers/video/epson1355fb.c
 *  linux/drivers/video/skeletonfb.c :)
 *
 * it's dumb to have yet another kernel driver for this chipset
 * so this should merge into epson1356fb.c or s1d13xxxfb.c later
 * 
 * for now this is a standalone driver for testing the 
 * specifics of the MobilePro->S1D13806 interface
 * and a work in progress
 *
 * Michael Petchkovsky mkpetch@internode.on.net May 2007
 */

#include <linux/config.h>
#include <linux/module.h>
#include <linux/kernel.h>
#include <linux/sched.h>
#include <linux/errno.h>
#include <linux/string.h>
#include <linux/interrupt.h>
//#include <linux/mm.h>
//#include <linux/tty.h>
#include <linux/slab.h>
#include <linux/delay.h>
#include <linux/fb.h>
#include <linux/init.h>

#include <linux/ioport.h>
#include <linux/device.h>
#include <linux/dma-mapping.h>

//#include <linux/platform_device.h>
//#include <linux/types.h>
//#include <linux/mman.h>

#include <asm/io.h>
#include <asm/uaccess.h>
#include <asm/hardware.h>

//#include <video/s1d13mp900fb.h>

#include "console/fbcon.h"

#define PFX "s1d13mp900fb: "
#define S1D13MP900_FB_PHYS 	0x0C200000
#define S1D13MP900_REG_PHYS 	0x0C000000
#define S1D13MP900_FB_SIZE	0x00140000

u32 pseudo_pal[16];
static char *base_addy;
struct fb_info fb_info;

static int s1d13mp900fb_setcolreg(unsigned regno, unsigned red, unsigned green,
				unsigned blue, unsigned transp, 
				struct fb_info *fb_info)
{
	int bpp, m = 0;

	bpp = fb_info->var.bits_per_pixel;
	m = (bpp <= 8) ? (1 << bpp) : 256;
	if (regno >= m) {
		printk("regno %d out of range (max %d)\n", regno, m);
		return -EINVAL;
	}
	switch (bpp) {
		case 8:
			break;
		case 16:
			pseudo_pal[regno] = ((red & 0xF800) |
					((green & 0xFC00) >> 5) |
					((blue & 0xF800) >> 11));
			break;
	}

	return 0;
}

static int s1d13mp900fb_blank(int blank, struct fb_info *info)
{
	/* TODO write this bit in ;) */
	printk (KERN_INFO PFX "the _blank function got called\n");
	return 0;
}

struct s1d13mp900fb_par {
	void __iomem	*regs;
	unsigned char	display;
};

/*
 * here's the default struct fb_fix_screeninfo then
 */
static struct fb_fix_screeninfo s1d13mp900fb_fix __initdata = {
	.id =		"S1DMP_FBID",
//	.smem_len =	(640 * 240 * 16) / 8, //TODO check this
	.smem_len =	S1D13MP900_FB_SIZE, 
	.smem_start =	S1D13MP900_FB_PHYS,
	.type =		FB_TYPE_PACKED_PIXELS,
	.visual =	FB_VISUAL_TRUECOLOR,
	.line_length =	(640 * 16) / 8,
	.type_aux =	0,
	.xpanstep =	0,
	.ypanstep =	1,
	.ywrapstep =	0,
	.accel =	FB_ACCEL_NONE,
};

static struct fb_var_screeninfo s1d13mp900fb_screeninfo = {
	.xres =			640,
	.yres =			240,
	.xres_virtual =		640,
	.yres_virtual =		240,
	.bits_per_pixel =	16,
	.red.length =		5,
	.green.length =		6,
	.blue.length = 		5,
	.transp.length =	0,
	.red.offset =		11,
	.green.offset =		5,
	.blue.offset =		0,
	.transp.offset =	0,
	.activate =		FB_ACTIVATE_NOW,
	.height =		-1,
	.width =		-1,
	.vmode =		FB_VMODE_NONINTERLACED,
	.accel_flags =		0,
	.nonstd =		0,
};

static struct fb_ops s1d13mp900fb_ops = {
	.owner =	THIS_MODULE,
	.fb_setcolreg =	s1d13mp900fb_setcolreg,
	.fb_fillrect =	cfb_fillrect,
	.fb_copyarea =	cfb_copyarea,
	.fb_imageblit =	cfb_imageblit,
	/* TODO hardware cursors and some other accel would be nice */
//	.fb_cursor =	soft_cursor,
	.fb_blank =	s1d13mp900fb_blank,
};

/*
 * colour lookup tables? l8r if we need them
 */

unsigned char LUT8[256*3];

static char lut_base[90];

void s1d13mp900fb_init_hardware (void)
{
	void *reg_addy;
//	unsigned char *pLUT = LUT8;
//	unsigned char *pseed = lut_base;
//	unsigned char plast[3];
//	int i, j, rgb;
	int rval;

	/* OK let's assume chip has been set up by bootloader for now
	 * this would be a good chance to take a peek at the regs ;)
	 */

	printk (KERN_INFO PFX "the hardware init function was called\n");
	
	if (!request_mem_region(S1D13MP900_REG_PHYS, 512, "s1d13806_regs"))
		printk (KERN_ERR PFX "unable to reserve regs\n");
	else {
		reg_addy = ioremap(S1D13MP900_REG_PHYS, 512);
		if (!reg_addy)
			printk (KERN_ERR PFX "unable to map regs\n");
		else {
			rval = readb(reg_addy);
			printk (KERN_INFO PFX 
					"reg[0x000] revision code is 0x%X\n",
					rval);
			iounmap(reg_addy);
		}

		release_mem_region(S1D13MP900_REG_PHYS, 512);
	}
			
}

int __init s1d13mp900fb_init(void)
{
	if (fb_get_options("s1d13mp900fb", NULL))
		return -ENODEV;

	printk (KERN_INFO PFX "initing now...\n");

	/* is this the way to access memory ? */
	if (!request_mem_region(S1D13MP900_FB_PHYS,
				S1D13MP900_FB_SIZE, "s1d13806_fb"))
		printk (KERN_ERR PFX "unable to reserve framebuffer\n");
	else {
		base_addy = ioremap(S1D13MP900_FB_PHYS, S1D13MP900_FB_SIZE);
		
		if (!base_addy)
			printk (KERN_INFO PFX "unable to map framebuffer\n");
	}

	fb_info.screen_base = base_addy;
	
	fb_info.screen_size = S1D13MP900_FB_SIZE; //TODO should be right ;)
	memset(&fb_info.var, 0, sizeof(fb_info.var));

	s1d13mp900fb_init_hardware();
	/* you could zero out the display here with memset */

	fb_info.fbops =		&s1d13mp900fb_ops;
	fb_info.var =		s1d13mp900fb_screeninfo;
	fb_info.fix =		s1d13mp900fb_fix;
	fb_info.flags =		FBINFO_DEFAULT;
	fb_info.pseudo_palette=	&pseudo_pal;

	if (register_framebuffer(&fb_info) < 0)
		return 1;

	return 0;
}

static void __exit s1d13mp900fb_exit(void)
{
	printk (KERN_INFO PFX "unregistering framebuffer device\n");
	iounmap(base_addy);
	release_mem_region(S1D13MP900_FB_PHYS, S1D13MP900_FB_SIZE);
	unregister_framebuffer(&fb_info);
}

module_init(s1d13mp900fb_init);
module_exit(s1d13mp900fb_exit);
MODULE_AUTHOR("Michael Petchkovsky");
MODULE_DESCRIPTION("Epson S1D13806 fb interface for NEC MobilePro900/c");
MODULE_LICENSE("GPL");
