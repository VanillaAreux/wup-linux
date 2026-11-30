// SPDX-License-Identifier: GPL-2.0-or-later
/* UART1 of the Wii U GamePad (the battery-cover header), 115200 8N1. Its clock, baud rate and pins are set up before
 * Linux starts (by the pad's own kernel, kernel/src/uart.c) and are left as they are.
 *   +0x00 received byte   +0x04 byte to send   +0x1C status: bit 0 a byte waiting, bit 1 overrun, bit 5 room to send
 * No interrupts are used (the pad's kernel runs it with none either): receiving is polled every millisecond, the
 * transmitter is filled from the same poll when it was full.
 */
#include <linux/console.h>
#include <linux/hrtimer.h>
#include <linux/io.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/platform_device.h>
#include <linux/serial_core.h>
#include <linux/tty_flip.h>

#define WUP_RX		0x00
#define WUP_TX		0x04
#define WUP_STATUS	0x1c
#define ST_RXRDY	BIT(0)
#define ST_OVERRUN	BIT(1)
#define ST_TXROOM	BIT(5)

#define WUP_NR_PORTS	1
#define POLL_NS		1000000

struct wup_uart {
	struct uart_port port;
	struct hrtimer poll;
};

static struct wup_uart *wup_ports[WUP_NR_PORTS];
static struct uart_driver wup_uart_driver;

static inline u32 wup_st(struct uart_port *p) { return readl_relaxed(p->membase + WUP_STATUS); }

/* wait (bounded: nothing hangs without a cable) for room, then send */
static void wup_putc(struct uart_port *p, unsigned char c)
{
	int i;

	for (i = 0; i < 100000 && !(wup_st(p) & ST_TXROOM); i++)
		cpu_relax();
	writel_relaxed(c, p->membase + WUP_TX);
}

static void wup_tx_pump(struct uart_port *p)
{
	unsigned char ch;

	/* as many as fit now; a full transmitter is finished by the next poll */
	uart_port_tx(p, ch, wup_st(p) & ST_TXROOM, writel_relaxed(ch, p->membase + WUP_TX));
}

static void wup_rx_pump(struct uart_port *p)
{
	int n;

	for (n = 0; n < 64; n++) {
		u32 st = wup_st(p);
		unsigned int flag = TTY_NORMAL;
		u8 c;

		if (!(st & ST_RXRDY))
			break;
		c = readl_relaxed(p->membase + WUP_RX);
		p->icount.rx++;
		if (st & ST_OVERRUN) {
			p->icount.overrun++;
			tty_insert_flip_char(&p->state->port, 0, TTY_OVERRUN);
		}
		if (uart_handle_sysrq_char(p, c))
			continue;
		tty_insert_flip_char(&p->state->port, c, flag);
	}
}

static enum hrtimer_restart wup_poll(struct hrtimer *t)
{
	struct wup_uart *u = container_of(t, struct wup_uart, poll);
	struct uart_port *p = &u->port;
	unsigned long flags;

	uart_port_lock_irqsave(p, &flags);
	wup_rx_pump(p);
	wup_tx_pump(p);
	uart_port_unlock_irqrestore(p, flags);
	tty_flip_buffer_push(&p->state->port);

	hrtimer_forward_now(t, ns_to_ktime(POLL_NS));
	return HRTIMER_RESTART;
}

static unsigned int wup_tx_empty(struct uart_port *p)
{
	return (wup_st(p) & ST_TXROOM) ? TIOCSER_TEMT : 0;
}
static void wup_set_mctrl(struct uart_port *p, unsigned int m) { }
static unsigned int wup_get_mctrl(struct uart_port *p) { return TIOCM_CAR | TIOCM_DSR | TIOCM_CTS; }
static void wup_stop_tx(struct uart_port *p) { }
static void wup_start_tx(struct uart_port *p) { wup_tx_pump(p); }
static void wup_stop_rx(struct uart_port *p) { }
static void wup_break_ctl(struct uart_port *p, int b) { }

static int wup_startup(struct uart_port *p)
{
	struct wup_uart *u = container_of(p, struct wup_uart, port);

	hrtimer_init(&u->poll, CLOCK_MONOTONIC, HRTIMER_MODE_REL);
	u->poll.function = wup_poll;
	hrtimer_start(&u->poll, ns_to_ktime(POLL_NS), HRTIMER_MODE_REL);
	return 0;
}

static void wup_shutdown(struct uart_port *p)
{
	struct wup_uart *u = container_of(p, struct wup_uart, port);

	hrtimer_cancel(&u->poll);
}

static void wup_set_termios(struct uart_port *p, struct ktermios *new, const struct ktermios *old)
{
	/* the line is fixed: 115200 8N1 */
	tty_termios_encode_baud_rate(new, 115200, 115200);
	new->c_cflag &= ~(CSIZE | PARENB | CSTOPB | CRTSCTS);
	new->c_cflag |= CS8 | CLOCAL;
	uart_update_timeout(p, new->c_cflag, 115200);
}

static const char *wup_type(struct uart_port *p) { return "wup-uart"; }
static void wup_config_port(struct uart_port *p, int flags) { p->type = PORT_GENERIC; }
static int wup_verify_port(struct uart_port *p, struct serial_struct *s) { return -EINVAL; }

static const struct uart_ops wup_uart_ops = {
	.tx_empty	= wup_tx_empty,
	.set_mctrl	= wup_set_mctrl,
	.get_mctrl	= wup_get_mctrl,
	.stop_tx	= wup_stop_tx,
	.start_tx	= wup_start_tx,
	.stop_rx	= wup_stop_rx,
	.break_ctl	= wup_break_ctl,
	.startup	= wup_startup,
	.shutdown	= wup_shutdown,
	.set_termios	= wup_set_termios,
	.type		= wup_type,
	.config_port	= wup_config_port,
	.verify_port	= wup_verify_port,
};

static void wup_console_putchar(struct uart_port *p, unsigned char c)
{
	wup_putc(p, c);
}

#ifdef CONFIG_SERIAL_WUP_CONSOLE
static void wup_console_write(struct console *co, const char *s, unsigned int n)
{
	struct uart_port *p = &wup_ports[co->index]->port;
	unsigned long flags;
	int locked = 1;

	if (oops_in_progress)
		locked = uart_port_trylock_irqsave(p, &flags);
	else
		uart_port_lock_irqsave(p, &flags);
	uart_console_write(p, s, n, wup_console_putchar);
	if (locked)
		uart_port_unlock_irqrestore(p, flags);
}

static int __init wup_console_setup(struct console *co, char *options)
{
	if (co->index < 0 || co->index >= WUP_NR_PORTS || !wup_ports[co->index])
		return -ENODEV;
	return 0;		/* the line is set up already, and fixed */
}

static struct console wup_console = {
	.name	= "ttyWUP",
	.write	= wup_console_write,
	.device	= uart_console_device,
	.setup	= wup_console_setup,
	.flags	= CON_PRINTBUFFER,
	.index	= -1,
	.data	= &wup_uart_driver,
};
#define WUP_CONSOLE (&wup_console)
#else
#define WUP_CONSOLE NULL
#endif

static struct uart_driver wup_uart_driver = {
	.owner		= THIS_MODULE,
	.driver_name	= "wup-uart",
	.dev_name	= "ttyWUP",
	.major		= 0,		/* dynamic */
	.minor		= 0,
	.nr		= WUP_NR_PORTS,
	.cons		= WUP_CONSOLE,
};

static int wup_uart_probe(struct platform_device *pdev)
{
	struct wup_uart *u;
	struct resource *res;
	int line = of_alias_get_id(pdev->dev.of_node, "serial");

	if (line < 0)
		line = 0;
	if (line >= WUP_NR_PORTS)
		return -EINVAL;

	u = devm_kzalloc(&pdev->dev, sizeof(*u), GFP_KERNEL);
	if (!u)
		return -ENOMEM;
	u->port.membase = devm_platform_get_and_ioremap_resource(pdev, 0, &res);
	if (IS_ERR(u->port.membase))
		return PTR_ERR(u->port.membase);

	u->port.mapbase = res->start;
	u->port.iotype = UPIO_MEM;
	u->port.uartclk = 115200 * 16;
	u->port.fifosize = 16;
	u->port.flags = UPF_BOOT_AUTOCONF;
	u->port.ops = &wup_uart_ops;
	u->port.dev = &pdev->dev;
	u->port.line = line;
	u->port.has_sysrq = IS_ENABLED(CONFIG_SERIAL_WUP_CONSOLE);
	wup_ports[line] = u;
	platform_set_drvdata(pdev, u);
	return uart_add_one_port(&wup_uart_driver, &u->port);
}

static void wup_uart_remove(struct platform_device *pdev)
{
	struct wup_uart *u = platform_get_drvdata(pdev);

	uart_remove_one_port(&wup_uart_driver, &u->port);
	wup_ports[u->port.line] = NULL;
}

static const struct of_device_id wup_uart_of_match[] = {
	{ .compatible = "nintendo,wup-uart" },
	{ }
};
MODULE_DEVICE_TABLE(of, wup_uart_of_match);

static struct platform_driver wup_uart_platform_driver = {
	.probe	= wup_uart_probe,
	.remove	= wup_uart_remove,
	.driver	= {
		.name		= "wup-uart",
		.of_match_table	= wup_uart_of_match,
	},
};

static int __init wup_uart_init(void)
{
	int ret = uart_register_driver(&wup_uart_driver);

	if (ret)
		return ret;
	ret = platform_driver_register(&wup_uart_platform_driver);
	if (ret)
		uart_unregister_driver(&wup_uart_driver);
	return ret;
}

static void __exit wup_uart_exit(void)
{
	platform_driver_unregister(&wup_uart_platform_driver);
	uart_unregister_driver(&wup_uart_driver);
}
module_init(wup_uart_init);
module_exit(wup_uart_exit);

#ifdef CONFIG_SERIAL_EARLYCON
static void early_wup_write(struct console *con, const char *s, unsigned int n)
{
	struct earlycon_device *dev = con->data;

	uart_console_write(&dev->port, s, n, wup_console_putchar);
}

static int __init early_wup_setup(struct earlycon_device *dev, const char *opt)
{
	if (!dev->port.membase)
		return -ENODEV;
	dev->con->write = early_wup_write;
	return 0;
}
OF_EARLYCON_DECLARE(wup_uart, "nintendo,wup-uart", early_wup_setup);
#endif

MODULE_DESCRIPTION("Wii U GamePad UART");
MODULE_LICENSE("GPL");
