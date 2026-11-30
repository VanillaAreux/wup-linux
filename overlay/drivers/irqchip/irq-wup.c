// SPDX-License-Identifier: GPL-2.0-or-later
/* Interrupt controller of the Wii U GamePad's SoC (0xF0001200), as the stock firmware drives it:
 *   +0x008 + 4n  per interrupt n < 32: bits 0-3 priority, bit 6 masked
 *   +0x1F0       read: acknowledges the highest-priority pending interrupt (bit 7 set: none)
 *   +0x1F8       written 0xF after a handler: the stock driver's "level" restore (here: the end of interrupt)
 */
#include <linux/init.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/irqchip.h>
#include <linux/irqdomain.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <asm/exception.h>

#define WUP_IC_NR	32
#define IC_CFG(n)	(0x008 + 4 * (n))
#define IC_ACK		0x1f0
#define IC_LEVEL	0x1f8
#define IC_UNK_1FC	0x1fc
#define IC_UNK_220(n)	(0x220 + 4 * (n))	/* the stock init writes 1 to each; meaning unknown */
#define IC_UNK_7D8	0x7d8
#define IC_UNK_7DC	0x7dc
#define CFG_PRIO_MASK	0x0f
#define CFG_MASKED	0x40
#define CFG_PRIO	8			/* what the pad's own kernel uses for its timer */

static void __iomem *ic_base;
static struct irq_domain *ic_domain;

static void wup_ic_mask(struct irq_data *d)
{
	void __iomem *r = ic_base + IC_CFG(d->hwirq);

	writel_relaxed(readl_relaxed(r) | CFG_MASKED, r);
}

static void wup_ic_unmask(struct irq_data *d)
{
	void __iomem *r = ic_base + IC_CFG(d->hwirq);

	writel_relaxed((readl_relaxed(r) & ~(CFG_PRIO_MASK | CFG_MASKED)) | CFG_PRIO, r);
}

static void wup_ic_eoi(struct irq_data *d)
{
	writel_relaxed(0xf, ic_base + IC_LEVEL);
}

static struct irq_chip wup_ic_chip = {
	.name		= "wup-ic",
	.irq_mask	= wup_ic_mask,
	.irq_unmask	= wup_ic_unmask,
	.irq_eoi	= wup_ic_eoi,
};

static void __exception_irq_entry wup_ic_handle_irq(struct pt_regs *regs)
{
	u32 n;

	while (!((n = readl_relaxed(ic_base + IC_ACK)) & 0x80)) {
		n &= 0xff;
		/* no handler (or not an interrupt of ours): still end it, or the controller stays busy */
		if (n >= WUP_IC_NR || generic_handle_domain_irq(ic_domain, n))
			writel_relaxed(0xf, ic_base + IC_LEVEL);
	}
}

static int wup_ic_map(struct irq_domain *d, unsigned int virq, irq_hw_number_t hw)
{
	irq_set_chip_and_handler(virq, &wup_ic_chip, handle_fasteoi_irq);
	irq_set_probe(virq);
	return 0;
}

static const struct irq_domain_ops wup_ic_ops = {
	.map	= wup_ic_map,
	.xlate	= irq_domain_xlate_onecell,
};

static int __init wup_ic_of_init(struct device_node *node, struct device_node *parent)
{
	int n;

	ic_base = of_iomap(node, 0);
	if (!ic_base)
		return -ENOMEM;

	/* every source masked at the lowest priority and nothing pending, as the pad's kernel leaves it */
	for (n = 0; n < WUP_IC_NR; n++) {
		writel_relaxed(CFG_MASKED | 0xf, ic_base + IC_CFG(n));
		writel_relaxed(1, ic_base + IC_UNK_220(n));
	}
	writel_relaxed(1, ic_base + IC_UNK_7D8);
	writel_relaxed(0, ic_base + IC_UNK_7DC);
	writel_relaxed(0, ic_base + IC_UNK_1FC);
	writel_relaxed(0xf, ic_base + IC_LEVEL);
	for (n = 0; n < WUP_IC_NR && !(readl_relaxed(ic_base + IC_ACK) & 0x80); n++)
		writel_relaxed(0xf, ic_base + IC_LEVEL);

	ic_domain = irq_domain_add_linear(node, WUP_IC_NR, &wup_ic_ops, NULL);
	if (!ic_domain)
		return -ENOMEM;

	set_handle_irq(wup_ic_handle_irq);
	return 0;
}
IRQCHIP_DECLARE(wup_ic, "nintendo,wup-ic", wup_ic_of_init);
