# wup-linux

Linux 6.12 for the Wii U GamePad (WUP-010: ARM926EJ-S, MMU, 4 MiB of RAM), started from the Homebrew Menu as an app.
**Status: source updated for the public libwup API; still untested on real hardware.** Console only (UART1 on the battery-cover header, 115200 8N1).

| Folder | What |
|---|---|
| `overlay/` | what goes into a Linux tree: `arch/arm/mach-wup`, the device tree (`dts/nintendo/wup-gamepad.dts`), the interrupt controller (`irq-wup.c`), the timers (`timer-wup.c`), the UART with earlycon (`wup-uart.c`), `wup_defconfig` |
| `apply.sh` | copies the overlay into a Linux 6.12 tree and hooks it into Kconfig/Makefiles |
| `init/` | a 3 KB static init (raw syscalls: `help mem ls cat echo uname reboot halt`) and its initramfs list |
| `build.sh` | init + kernel (zImage, XZ, `allnoconfig` + the fragment) + dtb -> `out/` (clang/LLVM, no cross gcc) |
| `app/` | the launcher: `python3 ../libwup/tools/wupbuild.py app` -> `libwup/build/apps/linux.wup`; copy to `/apps/` (FTP) |

```
./build.sh                                   # clones Linux v6.12 next to it (or: ./build.sh /path/to/linux)
cd ../libwup && python3 tools/wupbuild.py ../wup-linux/app
```

In the Homebrew Menu: **Linux**, A. The pad's kernel and the menu are gone once it starts: power-cycle to come back.

## Homebrew compatibility

The launcher uses only the public `libwup` API for device shutdown/preparation
(`wup_mic_close`, `wup_audio_close`, `wup_rumble`, and `wup_backlight`). It does
not include or call the newer private `WUPK` interface. Build it against the
oldest SDK you intend to support, then test the resulting `.wup` on each
Homebrew Menu loader version.

The `.wup` container and app-image headers are loader formats, not just app
metadata. A source build against the v1.0.4 SDK is the compatibility baseline
provided here; compatibility with every v1.x.x and v2.x.x loader cannot be
guaranteed from the SDK source alone. Keep separate build artifacts if a
loader release requires a different image format. This Linux payload has not
been validated on hardware; use UART output and a recoverable power-cycle.

## Memory (4 MiB, 0 to 0x400000)

Linux unpacks to 0x8000 and ends at ~0x1B3000 (1.7 MB; its init sections free ~116 KB after boot). The launcher copies the
zImage to 0x300000 and the device tree to 0x3F0000 first. Everything else, including the old screens and sound ring,
is Linux's RAM: the backlight is turned off and the codec muted.

## Hardware used (from `kernel/src`)

| | |
|---|---|
| interrupts | 0xF0001200: per-IRQ config at +0x08+4n (bit 6 masked, bits 0-3 priority), ack read at +0x1F0, end-of-interrupt write 0xF at +0x1F8 |
| timers | free-running ~997 kHz counter at 0xF0000408 (clocksource); timer 1 (0xF0000420, 125 kHz, IRQ 1) periodic at HZ=100 (the tick) |
| UART | 0xF0004C40: RX +0, TX +4, status +0x1C (bit 0 rx ready, bit 5 tx room); polled, already set up |

## Not known, so the first things to check on a pad

- **The power chip (UIC).** The pad's kernel polls it every 4 ms. If it has a watchdog, the pad powers off a moment after
  Linux starts. A UIC driver (SPI, `kernel/src/uic.c`) would be the fix.
- **Interrupt acknowledge.** The "end of interrupt" write of 0xF is copied from what the stock driver does after each handler;
  its meaning is inferred. If the tick never arrives, start there. `earlycon` output works without any interrupt.
- **Timer 1's base clock.** 125 kHz comes from the pad's kernel comments; a wrong value only changes how fast time runs.
- **The jump.** No MMU and no caches when the zImage starts, r0 = 0, r1 = -1, r2 = device tree: Linux's boot protocol. If
  nothing appears on the UART at all, the quickest test is an `earlycon`-less zImage that just prints a character.
- **What is not there:** screen, buttons, touch, sound, Wi-Fi, flash, battery, power off. `reboot` and `halt` do nothing useful.
