/*
 * drivers/pcmcia/pxa2xx_mp900c.c
 *
 * NEC MobilePro900/c platform specific part of PCMCIA driver.
 *
 * 2010(c) Yulay Rakhmangulov <yulayr@gmail.com>
 * based on (c) 2007 mp900_kbd.c driver by
 *    Michael Petchkovsky <mkpetch@internode.on.net>
 *
 * The MobilePro900 has one cf slot and one pcmcia slot
 * each managed by a NeoMagic NMC1110 companion chip
 *
 * Socket0 of the pxa255 (mapped to physical address 0x2000_0000)
 *   corresponds to the CF card
 *   with GPIO11 as nCD (card detect)
 *   and GPIO5 as PRDY (ready/busy)
 *   NMC1110 PRS/PRC register is at physical address 0x0900_0000
 *
 * Socket1 of the pxa255 (mapped to physical address 0x3000_0000)
 *   corresponds to the PCMCIA card
 *   with GPIO13 as nCD
 *   and GPIO7 as PRDY
 *   NMC1110 PRS/PRC register is at physical address 0x0a00_0000
 *
 * the NMC1110 PRS/PRC registers
 *   are single 16bit read and write (status and command)
 *   regs which are important for controlling slot power and RESET
 *
 * This driver depends on pxa2xx-pcmcia driver
 *
 * This program is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License version 2 as
 * published by the Free Software Foundation.
 */

#include <linux/module.h>
#include <linux/init.h>
#include <linux/kernel.h>
#include <linux/errno.h>
#include <linux/delay.h>
#include <linux/interrupt.h>
#include <linux/platform_device.h>
#include <linux/io.h>

#include <pcmcia/ss.h>

#include <mach/gpio.h>
#include <mach/io.h>
#include <mach/irqs.h>
#include <mach/pxa2xx-regs.h>

#include "soc_common.h"

#define CF_CARD_REG		0x09000000
#define PC_CARD_REG		0x0a000000

#define PCMCIA_S0_IRQ		IRQ_GPIO(5)		/* PRDY CF */
#define PCMCIA_S1_IRQ		IRQ_GPIO(7)		/* PRDY PCCARD */

#define PCMCIA_S0_CD_IRQ	IRQ_GPIO(11)	/* nCD CF */
#define PCMCIA_S1_CD_IRQ	IRQ_GPIO(13)	/* nCD PCCARD */

#define MST_PCMCIA_nIRQ		(1 << 10)  /* IRQ / ready signal */
#define MST_PCMCIA_nSPKR_BVD2	(1 << 9)   /* VDD sense / digital speaker */
#define MST_PCMCIA_nSTSCHG_BVD1	(1 << 8)   /* VDD sense / card status changed */
#define MST_PCMCIA_nVS2		(1 << 7)   /* VSS voltage sense */
#define MST_PCMCIA_nVS1		(1 << 6)   /* VSS voltage sense */
#define MST_PCMCIA_nCD		(1 << 5)   /* Card detection signal */

#define PCMCIA_PWR_MASK		(0x000f)   /* MAX1602 power-supply controls mask */

#define PCMCIA_PWR_VPP_VCC	(1 << 0) /* voltage VPP = VCC */
#define PCMCIA_PWR_VPP_120	(1 << 1) /* voltage VPP = 12V*/
#define PCMCIA_PWR_VCC_50	(1 << 2) /* voltage VCC = 5.0V */
#define PCMCIA_PWR_VCC_33	(1 << 3) /* voltage VCC = 3.3V */
#define PCMCIA_RESET		(1 << 4) /* Software Reset - Card reset signal */
#define PCMCIA_APOE			(1 << 5) /* Automatic power off enable bit */
#define PCMCIA_CFE			(1 << 6) /* Compact Flash enable bit */
#define PCMCIA_SOE			(1 << 7) /* PC Card socket signal output driver enable bit */
#define PCMCIA_SSP			(1 << 8) /* Socket select polarity bit: 0 for CF and 1 for PC Card */

#define PFX "pxa2xx-pcmcia: "

void *cf_prs_addr, *pc_prs_addr;

static struct pcmcia_irqs irqs[] = {
	{ 0, PCMCIA_S0_CD_IRQ, "PCMCIA0 CD" },
	{ 1, PCMCIA_S1_CD_IRQ, "PCMCIA1 CD" },
};

static int mp900_pcmcia_hw_init(struct soc_pcmcia_socket *skt)
{
	printk(KERN_INFO PFX "hw_init %d\n", skt->nr);
	/* PRDY signals for socket irqs */
	skt->socket.pci_irq = (skt->nr == 0) ? PCMCIA_S0_IRQ : PCMCIA_S1_IRQ;
	return soc_pcmcia_request_irqs(skt, &irqs[skt->nr], 1);
}

static void mp900_pcmcia_hw_shutdown(struct soc_pcmcia_socket *skt)
{
	printk(KERN_INFO PFX "hw_shutdown %d\n", skt->nr);
	soc_pcmcia_free_irqs(skt, &irqs[skt->nr], 1);
}

/* _socket_state gets polled every second or so as not all
 * signals generate interrupts, see soc_common.c
 */
static void mp900_pcmcia_socket_state(struct soc_pcmcia_socket *skt,
				    struct pcmcia_state *state)
{
	int status = 0;

	/* first read NMC1110's PRS register for the slot */
	status = skt->nr ? readw(pc_prs_addr) : readw(cf_prs_addr);
	status &= 0xffff;

	/* these are determined from gpios */
	state->detect = (skt->nr == 0) ? !(GPLR(11) & GPIO_bit(11)) : !(GPLR(13) & GPIO_bit(13));
	state->ready  = (skt->nr == 0) ? !!(GPLR(5) & GPIO_bit(5)) : !!(GPLR(7) & GPIO_bit(7));
	/* these are read from PRS register */
	state->bvd1   = !!(status & 0x10);
	state->bvd2   = !!(status & 0x20);
	state->vs_3v  = !(status & 0x40);
	state->vs_Xv  = !(status & 0x80); /* seems to detect 5V cards OK */
	state->wrprot = 0;  /* write protection is not available */
}

/*
 * Power and reset are handled through the NMC1110 PRC register
 */
static int mp900_pcmcia_configure_socket(struct soc_pcmcia_socket *skt,
				       const socket_state_t *state)
{
	int ret = 0;
	int status = 0;
	int power = 0;
	int is_powered = 0;
	void *address;

	address = skt->nr ? pc_prs_addr : cf_prs_addr;

	/* check current power state */
	status = readw(address);

	is_powered = status & PCMCIA_PWR_MASK;

	printk(KERN_INFO PFX "configure_socket %d\n", skt->nr);

	power |= PCMCIA_SOE; /* SOE bit = 1*/

	switch (state->Vcc) {
	case 0:
		power = 0x0;	/* you can clear whole reg when applying 0v */
		printk(KERN_INFO "    state->Vcc = 0V\n");
		break;
	case 33:
		power |= PCMCIA_PWR_VCC_33;
		printk(KERN_INFO "    state->Vcc = 3.3V\n");
		break;
	case 50:
		power |= PCMCIA_PWR_VCC_50;
		printk(KERN_INFO "    state->Vcc = 5.0V\n");
		break;
	default:
		printk(KERN_ERR "    bad Vcc %u\n", state->Vcc);
		ret = -1;
		break;
	}

	switch (state->Vpp) {
	case 0:
		printk(KERN_INFO "    state->Vpp = 0V\n");
		break;
	case 120:
		power |= PCMCIA_PWR_VPP_120;
		printk(KERN_INFO "    state->Vpp = 12.0V\n");
		break;
	default:
		if (state->Vpp == state->Vcc) {
			power |= PCMCIA_PWR_VPP_VCC;
			printk(KERN_INFO "    state->Vpp = %u.%uV\n", state->Vpp / 10, state->Vpp % 10);
		} else {
			printk(KERN_ERR "    bad Vpp %u\n", state->Vpp);
			ret = -1;
		}
		break;
	}

	if (state->flags & SS_RESET) {
		power |= PCMCIA_RESET;
		printk(KERN_INFO "    socket RESET requested\n");
	}

	if (!is_powered) {
		writew(power & (~(PCMCIA_PWR_VPP_VCC | PCMCIA_PWR_VPP_120)), address);
		printk(KERN_INFO "    PRC = 0x%04x\n", power & (~(PCMCIA_PWR_VPP_VCC | PCMCIA_PWR_VPP_120)));
		writew(power, address);
		printk(KERN_INFO "    PRC = 0x%04x\n", power);

		udelay(1000);

		/* for PC Card set SSP, for CF set CFE */
		power |= (skt->nr) ? PCMCIA_SSP : PCMCIA_CFE;
	}
	else {
		/* we are removing power or it's a reset */
		if (power & 0x0f) {
			/* for PC Card set SSP, for CF set CFE */
			power |= (skt->nr) ? PCMCIA_SSP : PCMCIA_CFE;
		}
	}

	writew(power, address);
	printk(KERN_INFO "    PRC = 0x%04x\n", power);

	udelay(10);
	status = readw(address) & 0xffff;

	printk(KERN_INFO "    PRS = 0x%04x\n", status);

	return ret;
}

/*
 * Enable card status IRQs on (re-)initialisation.  This can
 * be called at initialisation, power management event, or
 * pcmcia event.
 */
static void mp900_pcmcia_socket_init(struct soc_pcmcia_socket *skt)
{
	soc_pcmcia_enable_irqs(skt, &irqs[skt->nr], 1);
	printk(KERN_INFO PFX "socket_init %d\n", skt->nr);
}

/*
 * Disable card status IRQs and PCMCIA bus on suspend.
 */
static void mp900_pcmcia_socket_suspend(struct soc_pcmcia_socket *skt)
{
	soc_pcmcia_disable_irqs(skt, &irqs[skt->nr], 1);
	printk(KERN_INFO PFX "socket_suspend %d\n", skt->nr);
}

static struct pcmcia_low_level mp900_pcmcia_ops = {
	.owner			= THIS_MODULE,
	.hw_init		= mp900_pcmcia_hw_init,
	.hw_shutdown		= mp900_pcmcia_hw_shutdown,
	.socket_state		= mp900_pcmcia_socket_state,
	.configure_socket	= mp900_pcmcia_configure_socket,
	.socket_init		= mp900_pcmcia_socket_init,
	.socket_suspend		= mp900_pcmcia_socket_suspend,
	.nr			= 2,
};

static struct platform_device *mp900_pcmcia_device;

static int __init mp900_pcmcia_init(void)
{
	int ret;

	printk(KERN_INFO PFX "Initializing PCMCIA controllers...\n");

	/* request and ioremap NMC1110 registers */
	if (!request_mem_region(CF_CARD_REG, 4, "cfcard_prs")) {
		printk(KERN_ERR PFX "unable to reserve CF_CARD_REG\n");
		return -ENODEV;
	}
	cf_prs_addr = ioremap(CF_CARD_REG, 4);
	if (!cf_prs_addr) {
		printk(KERN_ERR PFX "unable to map cfcard_prs\n");
		return -ENODEV;
	}
	printk(KERN_INFO PFX "  CF card at %p\n", cf_prs_addr);

	if (!request_mem_region(PC_CARD_REG, 4, "pccard_prs")) {
		printk(KERN_ERR PFX "unable to reserve PC_CARD_REG\n");
		return -ENODEV;
	}
	pc_prs_addr = ioremap(PC_CARD_REG, 4);
	if (!pc_prs_addr) {
		printk(KERN_ERR PFX "unable to map pccard_prs\n");
		return -ENODEV;
	}
	printk(KERN_INFO PFX "  PC card at %p\n", pc_prs_addr);

	mp900_pcmcia_device = platform_device_alloc("pxa2xx-pcmcia", -1);
	if (!mp900_pcmcia_device)
		return -ENOMEM;

	ret = platform_device_add_data(mp900_pcmcia_device, &mp900_pcmcia_ops,
				       sizeof(mp900_pcmcia_ops));

	if (ret == 0)
		ret = platform_device_add(mp900_pcmcia_device);

	if (ret)
		platform_device_put(mp900_pcmcia_device);

	return ret;
}

static void __exit mp900_pcmcia_exit(void)
{
	/* release NMC1110 register memory */
	iounmap(cf_prs_addr);
	release_mem_region(CF_CARD_REG, 4);
	iounmap(pc_prs_addr);
	release_mem_region(PC_CARD_REG, 4);

	platform_device_unregister(mp900_pcmcia_device);
}

fs_initcall(mp900_pcmcia_init);
module_exit(mp900_pcmcia_exit);

MODULE_LICENSE("GPL");
MODULE_ALIAS("platform:pxa2xx-pcmcia");
