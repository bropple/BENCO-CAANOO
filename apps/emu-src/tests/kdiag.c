/* Kernel diagnostic for the Caanoo, with no C library (MATCH FILED's rt.c):
 * what the kernel hands a program at start (the aux vector), which sound
 * devices exist and how they answer, and last of all the ARM "kuser helper"
 * version that musl reads at start-up (reading it may crash: if the log stops
 * at that line, it did).
 * Build: see emu-src/tests/build_tests.sh. Every line goes out at once (stderr). */
#include "../../matchfiled-src/src/rt.h"

static long sc(long n, long a, long b, long c)
{
    register long r0 __asm__("r0") = a, r1 __asm__("r1") = b, r2 __asm__("r2") = c, r7 __asm__("r7") = n;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
    return r0;
}

static void out(const char *s) { put_str(2, s); }
static void num(long v) { put_int(2, v); }
static void hex(unsigned long v)
{
    char b[11] = "0x";
    for (int i = 0; i < 8; i++) b[2 + i] = "0123456789abcdef"[(v >> (28 - 4 * i)) & 15];
    b[10] = 0;
    out(b);
}

static int contains(const char *s, const char *w)
{
    for (; *s; s++) {
        const char *a = s, *b = w;
        while (*a && *b && *a == *b) a++, b++;
        if (!*b) return 1;
    }
    return 0;
}

/* list a directory's entries whose names contain one of the words */
static void scan(const char *dir, const char *const *words)
{
    int fd = sys_open(dir, O_RDONLY | 040000 /* O_DIRECTORY */, 0);
    if (fd < 0) { out("  (can't open "); out(dir); out(")\n"); return; }
    static char buf[4096];
    long n;
    while ((n = sc(217 /* getdents64 */, fd, (long)buf, sizeof buf)) > 0)
        for (long off = 0; off < n;) {
            unsigned short reclen = *(unsigned short *)(buf + off + 16);
            const char *name = buf + off + 19;
            for (const char *const *w = words; *w; w++)
                if (contains(name, *w)) { out("  "); out(dir); out("/"); out(name); out("\n"); break; }
            off += reclen;
        }
    sys_close(fd);
}

static void try_ioctl(int fd, const char *what, u32 req, int value)
{
    int v = value, r = sys_ioctl(fd, req, &v);
    out("  "); out(what); out(": returned "); num(r); out(", value "); num(v); out("\n");
}

int main(int argc, char **argv)
{
    (void)argc; (void)argv;
    char **envp = environ_;
    out("kernel diagnostic\n");
    /* the aux vector follows the environment */
    char **e = envp;
    while (*e) e++;
    unsigned long *aux = (unsigned long *)(e + 1);
    for (; aux[0]; aux += 2) {
        out("  auxv "); num((long)aux[0]); out(" = "); hex(aux[1]);
        if (aux[0] == 16) out("  (AT_HWCAP)");
        if (aux[0] == 15) { out("  (AT_PLATFORM \""); out((const char *)aux[1]); out("\")"); }
        if (aux[0] == 25) out("  (AT_RANDOM)");
        if (aux[0] == 33) out("  (AT_SYSINFO_EHDR)");
        out("\n");
    }

    out("sound devices in /dev and /dev/sound:\n");
    static const char *const snd[] = {"dsp", "snd", "sound", "mixer", "audio", "pcm", 0};
    scan("/dev", snd);
    scan("/dev/sound", snd);

    /* (Three test tones used to be here: the driver answers 2 channels to a mono
       request, stereo 22050 plays cleanly and 44100 is noise. Device, 2026-12-12.) */
    static const char *const mixers[] = {"/dev/mixer", "/dev/sound/mixer", 0};
    for (const char *const *p = mixers; *p; p++) {
        int fd = sys_open(*p, O_RDONLY, 0);
        out("open "); out(*p); out(": "); num(fd); out("\n");
        if (fd < 0) continue;
        try_ioctl(fd, "READ_VOLUME", 0x80044d00, -1);
        try_ioctl(fd, "READ_PCM", 0x80044d04, -1);
        try_ioctl(fd, "READ_DEVMASK", 0x80044dfe, -1);
        sys_close(fd);
    }

    out("kuser helper version at 0xffff0ffc (musl needs 2 or more): ");
    num(*(volatile int *)0xffff0ffc);
    out("\nkernel diagnostic done\n");
    return 0;
}
