#!/bin/sh
# apply.sh LINUX_TREE: copies the Wii U GamePad support into a Linux 6.12 tree and hooks it into the build (idempotent).
set -e
T=${1:?usage: apply.sh LINUX_TREE}
HERE=$(cd "$(dirname "$0")" && pwd)
cp -r "$HERE"/overlay/. "$T"/
cd "$T"
python3 - <<'PY'
import re
def edit(path, fn):
    s = open(path).read(); t = fn(s)
    if t != s: open(path, 'w').write(t)
def before(anchor, text, last=False):
    def f(s):
        if text.split('\n', 1)[0] in s: return s
        i = s.rindex(anchor) if last else s.index(anchor)
        return s[:i] + text + s[i:]
    return f
def after_line(anchor, text):
    def f(s):
        if text in s: return s
        i = s.index(anchor); j = s.index('\n', i) + 1
        return s[:j] + text + '\n' + s[j:]
    return f
edit('arch/arm/Kconfig', after_line('source "arch/arm/mach-versatile/Kconfig"', 'source "arch/arm/mach-wup/Kconfig"'))
edit('arch/arm/Makefile', after_line('machine-$(CONFIG_PLAT_VERSATILE)', 'machine-$(CONFIG_ARCH_WUP)\t\t+= wup'))
edit('arch/arm/boot/dts/Makefile', after_line('subdir-y += nspire', 'subdir-y += nintendo'))
edit('drivers/irqchip/Kconfig', before('endmenu', 'config WUP_IRQ\n\tbool\n\tselect IRQ_DOMAIN\n\tselect GENERIC_IRQ_MULTI_HANDLER\n\n', last=True))
edit('drivers/clocksource/Kconfig', before('endmenu', 'config WUP_TIMER\n\tbool\n\tselect CLKSRC_MMIO\n\tselect TIMER_OF\n\tselect SCHED_CLOCK\n\n', last=True))
edit('drivers/tty/serial/Kconfig', before('config SERIAL_AMBA_PL011\n',
    'config SERIAL_WUP\n\ttristate "Wii U GamePad UART"\n\tdepends on ARCH_WUP || COMPILE_TEST\n\tselect SERIAL_CORE\n\thelp\n\t  The GamePad\'s UART1 (the battery-cover header), polled, 115200 8N1.\n\n'
    'config SERIAL_WUP_CONSOLE\n\tbool "Console on the Wii U GamePad UART"\n\tdepends on SERIAL_WUP=y\n\tselect SERIAL_CORE_CONSOLE\n\n'))
for mk, line in (('drivers/irqchip/Makefile', 'obj-$(CONFIG_WUP_IRQ)\t\t+= irq-wup.o\n'),
                 ('drivers/clocksource/Makefile', 'obj-$(CONFIG_WUP_TIMER)\t\t+= timer-wup.o\n'),
                 ('drivers/tty/serial/Makefile', 'obj-$(CONFIG_SERIAL_WUP)\t\t+= wup-uart.o\n')):
    edit(mk, lambda s, line=line: s if line in s else s + line)
PY
echo "applied to $T"
