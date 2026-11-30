/* Linux on the GamePad, started from the Homebrew Menu.
 *
 * The app image holds the kernel (zImage, XZ) and its device tree. On A it takes the pad over for good: the pad's own
 * kernel and this app are gone once Linux runs (power-cycle to come back). The steps, from the pad's kernel to
 * Linux's own boot protocol (Documentation/arch/arm/booting.rst):
 *   1. sound, microphone and rumble off, the codec muted, the backlight off (Linux has no driver for any of them, and
 *      what the screen and the sound ring would show or play is whatever Linux puts in that memory);
 *   2. interrupts off, every source in the controller masked, timer 1 stopped; a few ms for any transfer the pad's
 *      kernel had in flight (SPI, SDIO: they are all started by its tasks, which stop here) to end;
 *   3. the zImage and the device tree copied high (the zImage unpacks Linux to 0x8000, over this app);
 *   4. the D-cache cleaned and invalidated, the caches and the MMU off, r0 = 0, r1 = -1, r2 = the device tree, jump.
 * Output: the UART on the battery-cover header, 115200 8N1, from the first moment (earlycon). */
#include "wup.h"
#include "armcpu.h"
#include "wupk.h"
#include <stdio.h>
#include <string.h>

WUP_APP("Linux");

extern const uint8_t zimage_start[], zimage_end[], dtb_start[], dtb_end[];   /* payload.S */

#define ZIMAGE_DST   0x00300000u    /* the unpacked kernel ends below 0x1C0000; the zImage's own stack and heap above it */
#define ZIMAGE_MAX   0x000a0000u
#define DTB_DST      0x003f0000u    /* a page of its own at the top of RAM */
#define DTB_MAX      0x00004000u
#define ZIMAGE_MAGIC 0x016f2818u    /* at +0x24 of every ARM zImage */

#define R(a) (*(volatile uint32_t *)(a))
#define IC_CFG(n)  R(0xf0001208u + 4u * (n))
#define IC_UNK(n)  R(0xf0001420u + 4u * (n))
#define IC_ACK     R(0xf00013f0u)
#define IC_LEVEL   R(0xf00013f8u)
#define TIMER1_CTL R(0xf0000420u)
#define US_COUNTER R(0xf0000408u)
#define AUDIO_CTL  R(0xf0005420u)

static void draw(const char *l1, const char *l2, const char *l3) {
    gfx_vgrad24(0, 0, GFX_W, GFX_H, C24(20, 20, 24), C24(6, 6, 10));
    gfx_text_c(&font_big, GFX_W / 2, 150, "Linux", RGB(255, 255, 255));
    gfx_text_c(&font_body, GFX_W / 2, 230, l1, RGB(200, 205, 220));
    gfx_text_c(&font_body, GFX_W / 2, 270, l2, RGB(200, 205, 220));
    gfx_text_c(&font_body, GFX_W / 2, 340, l3, RGB(255, 255, 255));
    gfx_present_all();
}

static void delay_us(uint32_t us) { uint32_t t = US_COUNTER; while (US_COUNTER - t < us) ; }

__attribute__((naked, noreturn, target("arm"))) static void jump_to_linux(uint32_t entry, uint32_t dtb) {
    __asm__ volatile(
        "mov    r4, r0\n"
        "mov    r5, r1\n"
        "msr    cpsr_c, #0xd3\n"                /* SVC, IRQ and FIQ off */
        "1: mrc p15, 0, APSR_nzcv, c7, c14, 3\n"       /* test, clean and invalidate the D-cache */
        "bne    1b\n"
        "mov    r0, #0\n"
        "mcr    p15, 0, r0, c7, c10, 4\n"       /* drain the write buffer */
        "mcr    p15, 0, r0, c7, c5, 0\n"        /* invalidate the I-cache */
        "mrc    p15, 0, r0, c1, c0, 0\n"
        "bic    r0, r0, #0x1000\n"              /* I-cache off */
        "bic    r0, r0, #0x0005\n"              /* D-cache, MMU off (RAM is mapped 1:1: the next instruction is where it was) */
        "mcr    p15, 0, r0, c1, c0, 0\n"
        "nop\n nop\n nop\n"
        "mov    r0, #0\n"
        "mcr    p15, 0, r0, c8, c7, 0\n"        /* invalidate the TLBs */
        "mvn    r1, #0\n"                       /* machine type: -1, the device tree decides */
        "mov    r2, r5\n"
        "mov    pc, r4\n");
}

int main(void) {
    uint32_t zsize = (uint32_t)(zimage_end - zimage_start), dsize = (uint32_t)(dtb_end - dtb_start);
    char l1[64], l2[64];
    wup_screen();
    snprintf(l1, sizeof l1, "kernel %u KB, device tree %u bytes", zsize >> 10, dsize);
    snprintf(l2, sizeof l2, "console: UART1, 115200 8N1 (battery-cover header)");
    if (zsize > ZIMAGE_MAX || dsize > DTB_MAX || *(const uint32_t *)(zimage_start + 0x24) != ZIMAGE_MAGIC) {
        draw("the embedded kernel is not usable (size or format)", l1, "B: back");
        while (!(wup_buttons() & WUP_B)) wup_sleep(16);
        return 1;
    }
    draw(l1, l2, "A: start Linux (power-cycle to return)    B: back");
    while (wup_buttons() & (WUP_A | WUP_B)) wup_sleep(16);
    for (;;) {
        unsigned b = wup_buttons();
        if (b & WUP_B) return 0;
        if (b & WUP_A) break;
        wup_sleep(16);
    }
    draw("starting Linux...", l2, "");
    wup_sleep(100);

    /* 1. */
    WUPK->mic_close();
    WUPK->audio_stop();                         /* (the ring played silence from here on) */
    WUPK->rumble(0);
    AUDIO_CTL = (AUDIO_CTL & ~4u) | 1u;         /* the codec's input muted, as the pad's kernel does while it sets up */
    WUPK->backlight(0);

    /* 2. from here nothing of the pad's kernel runs */
    __asm__ volatile("mrs r0, cpsr\n orr r0, r0, #0xc0\n msr cpsr_c, r0" ::: "r0", "memory");
    for (int n = 0; n < 32; n++) { IC_CFG(n) = 0x4f; IC_UNK(n) = 1; }
    for (int i = 0; i < 32 && !(IC_ACK & 0x80); i++) IC_LEVEL = 0xf;
    TIMER1_CTL = 0x20;
    delay_us(5000);

    /* 3. */
    memcpy((void *)ZIMAGE_DST, zimage_start, zsize);
    memcpy((void *)DTB_DST, dtb_start, dsize);

    /* 4. */
    jump_to_linux(ZIMAGE_DST, DTB_DST);
}
