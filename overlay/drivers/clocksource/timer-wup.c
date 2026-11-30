// SPDX-License-Identifier: GPL-2.0-or-later
/* Timers of the Wii U GamePad's SoC (0xF0000400).
 *   +0x08               a free-running counter, ~1 MHz (really 997.3 kHz: the firmware's TSF sync measures it so)
 *   +0x10 + 0x10 * n    timer n: +0 control, +4 count, +8 compare. Control 0x22 = running, prescaler 2 (1 MHz / 8 =
 *                       125 kHz); 0x20 = stopped. At the compare value the count restarts and IRQ n is raised.
 * The counter is the clocksource, timer 1 (125 kHz, periodic) the tick: what the pad's own kernel does with them.
 */
#include <linux/clockchips.h>
#include <linux/clocksource.h>
#include <linux/init.h>
#include <linux/interrupt.h>
#include <linux/io.h>
#include <linux/irq.h>
#include <linux/of.h>
#include <linux/of_address.h>
#include <linux/of_irq.h>
#include <linux/sched_clock.h>

#define WUP_US_COUNTER	0x08
#define WUP_TMR_CTRL	0x20		/* timer 1 */
#define WUP_TMR_COUNT	0x24
#define WUP_TMR_CMP	0x28
#define CTRL_STOP	0x20
#define CTRL_RUN	0x22
#define US_HZ		997300
#define TICK_HZ		125000

static void __iomem *base;

static u64 wup_sched_clock_read(void)
{
	return readl_relaxed(base + WUP_US_COUNTER);
}

static int wup_ce_shutdown(struct clock_event_device *ce)
{
	writel_relaxed(CTRL_STOP, base + WUP_TMR_CTRL);
	return 0;
}

static int wup_ce_periodic(struct clock_event_device *ce)
{
	writel_relaxed(CTRL_STOP, base + WUP_TMR_CTRL);
	writel_relaxed(TICK_HZ / HZ - 1, base + WUP_TMR_CMP);
	writel_relaxed(CTRL_RUN, base + WUP_TMR_CTRL);
	return 0;
}

static struct clock_event_device wup_ce = {
	.name			= "wup-timer1",
	.features		= CLOCK_EVT_FEAT_PERIODIC,
	.rating			= 300,
	.set_state_shutdown	= wup_ce_shutdown,
	.set_state_periodic	= wup_ce_periodic,
	.tick_resume		= wup_ce_shutdown,
};

static irqreturn_t wup_timer_irq(int irq, void *dev_id)
{
	wup_ce.event_handler(&wup_ce);
	return IRQ_HANDLED;
}

static int __init wup_timer_init(struct device_node *np)
{
	int irq, ret;

	base = of_iomap(np, 0);
	if (!base)
		return -ENOMEM;

	ret = clocksource_mmio_init(base + WUP_US_COUNTER, "wup-us", US_HZ, 300, 32,
				    clocksource_mmio_readl_up);
	if (ret)
		return ret;
	sched_clock_register(wup_sched_clock_read, 32, US_HZ);

	irq = irq_of_parse_and_map(np, 0);
	if (!irq)
		return -EINVAL;
	writel_relaxed(CTRL_STOP, base + WUP_TMR_CTRL);
	ret = request_irq(irq, wup_timer_irq, IRQF_TIMER, "wup-timer1", NULL);
	if (ret)
		return ret;

	wup_ce.cpumask = cpumask_of(0);
	wup_ce.irq = irq;
	clockevents_config_and_register(&wup_ce, TICK_HZ, 2, 0xffff);
	return 0;
}
TIMER_OF_DECLARE(wup_timer, "nintendo,wup-timer", wup_timer_init);
