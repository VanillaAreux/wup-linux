# Homebrew Menu compatibility

## What changed

The launcher previously included `wupk.h` and called the `WUPK` kernel
function table directly. That interface is absent from the supplied libwup
v1.0.4 SDK. The launcher now uses the public libwup calls:

- `wup_mic_close()`
- `wup_audio_close()`
- `wup_rumble(0)`
- `wup_backlight(0)`

The Linux handoff sequence, interrupt-controller setup, memory destinations,
and zImage/DTB payload format are unchanged.

## Build strategy

Build against the oldest libwup SDK you want to support. The supplied
v1.0.4 SDK is the baseline for this source. Since older Homebrew Menu versions
contain their own loaders, one `.wup` cannot be declared compatible with all
v1.x.x and v2.x.x releases without testing those loaders' accepted header
versions and image layouts.

Before distributing a build, verify it on each target menu version. Do not
treat a successful compile or valid CRC as proof that the Linux handoff is
safe. The Linux payload has not yet been tested on a real GamePad.
