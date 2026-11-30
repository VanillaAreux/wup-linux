/* A tiny init for the GamePad: no C library, raw ARM EABI system calls, a few built-in commands on the UART.
 * (Put busybox in the initramfs instead if you have a static ARMv5 build: set INITRAMFS_LIST in build.sh.) */
typedef unsigned int u32;
typedef unsigned char u8;

static long sys(long n, long a, long b, long c) {
    register long r7 __asm__("r7") = n, r0 __asm__("r0") = a, r1 __asm__("r1") = b, r2 __asm__("r2") = c;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r7), "r"(r1), "r"(r2) : "memory");
    return r0;
}
enum { EXIT = 1, READ = 3, WRITE = 4, OPEN = 5, CLOSE = 6, MOUNT = 21, REBOOT = 88, SYSINFO = 116, UNAME = 122, GETDENTS64 = 217, MKDIR = 39 };

/* the compiler's zeroing of local arrays */
void __aeabi_memclr(void *p, unsigned n) { volatile u8 *q = p; while (n--) *q++ = 0; }
void __aeabi_memclr4(void *p, unsigned n) { __aeabi_memclr(p, n); }
void __aeabi_memclr8(void *p, unsigned n) { __aeabi_memclr(p, n); }

static int slen(const char *s) { int n = 0; while (s[n]) n++; return n; }
static void out(const char *s) { sys(WRITE, 1, (long)s, slen(s)); }
static int eq(const char *a, const char *b) { while (*a && *a == *b) { a++; b++; } return *a == *b; }
static void num(u32 v) { char b[12]; int i = 11; b[i] = 0; do { b[--i] = '0' + v % 10; v /= 10; } while (v); out(b + i); }

static void cat(const char *path) {
    char b[256]; long fd = sys(OPEN, (long)path, 0, 0), n;
    if (fd < 0) { out("cannot open\n"); return; }
    while ((n = sys(READ, fd, (long)b, sizeof b)) > 0) sys(WRITE, 1, (long)b, n);
    sys(CLOSE, fd, 0, 0);
}
static void ls(const char *path) {
    char b[512]; long fd = sys(OPEN, (long)path, 0x10000 /* O_DIRECTORY */, 0), n;
    if (fd < 0) { out("cannot open\n"); return; }
    while ((n = sys(GETDENTS64, fd, (long)b, sizeof b)) > 0)
        for (long o = 0; o < n; ) { u8 *d = (u8 *)b + o; out((char *)d + 19); out("\n"); o += d[16] | d[17] << 8; }
    sys(CLOSE, fd, 0, 0);
}
static void mem(void) {
    u32 si[16] = {0};   /* struct sysinfo: uptime, loads[3], totalram, freeram, sharedram, bufferram, ... mem_unit */
    sys(SYSINFO, (long)si, 0, 0);
    u32 unit = si[13] ? si[13] : 1;
    out("up "); num(si[0]); out(" s, ram "); num(si[4] * unit >> 10); out(" KiB, free "); num(si[5] * unit >> 10); out(" KiB\n");
}

void init_main(void) {
    char line[128];
    sys(MKDIR, (long)"/proc", 0755, 0); sys(MKDIR, (long)"/sys", 0755, 0);
    sys(MOUNT, (long)"proc", (long)"/proc", (long)"proc");
    sys(MOUNT, (long)"sysfs", (long)"/sys", (long)"sysfs");
    sys(OPEN, (long)"/dev/console", 2, 0); sys(OPEN, (long)"/dev/console", 2, 0); sys(OPEN, (long)"/dev/console", 2, 0);
    out("\r\nLinux on the Wii U GamePad. 'help' lists the commands.\r\n");
    mem();
    for (;;) {
        int n = 0;
        out("# ");
        for (;;) {
            char c;
            if (sys(READ, 0, (long)&c, 1) <= 0) continue;
            if (c == '\r' || c == '\n') { out("\r\n"); break; }
            if ((c == 0x7f || c == 8) && n) { n--; out("\b \b"); continue; }
            if (c >= ' ' && n < (int)sizeof line - 1) { line[n++] = c; sys(WRITE, 1, (long)&c, 1); }
        }
        line[n] = 0;
        char *arg = line; while (*arg && *arg != ' ') arg++;
        if (*arg) { *arg++ = 0; while (*arg == ' ') arg++; }
        if (!line[0]) continue;
        else if (eq(line, "help")) out("help mem ls [dir] cat <file> echo <text> uname reboot halt\r\n");
        else if (eq(line, "mem")) mem();
        else if (eq(line, "ls")) ls(*arg ? arg : "/");
        else if (eq(line, "cat")) cat(arg);
        else if (eq(line, "echo")) { out(arg); out("\r\n"); }
        else if (eq(line, "uname")) { char u[390] = {0}; sys(UNAME, (long)u, 0, 0); out(u); out(" "); out(u + 65 * 2); out(" "); out(u + 65 * 4); out("\r\n"); }
        else if (eq(line, "reboot")) sys(REBOOT, 0xfee1dead, 672274793, 0x01234567);
        else if (eq(line, "halt")) sys(REBOOT, 0xfee1dead, 672274793, 0xcdef0123);
        else out("?\r\n");
    }
}
__attribute__((naked, noreturn)) void _start(void) { __asm__ volatile("bl init_main"); }
