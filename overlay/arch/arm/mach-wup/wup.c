// SPDX-License-Identifier: GPL-2.0-or-later
/* Nintendo Wii U GamePad (WUP-010). Everything is described by the device tree (wup-gamepad.dts); the interrupt
 * controller, the timer and the UART have their own drivers. */
#include <asm/mach/arch.h>

static const char *const wup_dt_compat[] __initconst = { "nintendo,wup-010", NULL };

DT_MACHINE_START(WUP, "Nintendo Wii U GamePad (WUP-010)")
	.dt_compat = wup_dt_compat,
MACHINE_END
