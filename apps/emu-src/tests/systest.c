/* Caanoo system test for musl-built programs: does everything an emulator needs
 * work on the real kernel (2.6.24)? Prints one line per check, "ok" or "FAIL",
 * then a few speed figures. Plays a short beep through /dev/dsp. */
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

/* The few Linux definitions used (musl carries no kernel headers). */
#define FBIOGET_VSCREENINFO 0x4600
struct fb_var_screeninfo {
    uint32_t xres, yres, xres_virtual, yres_virtual, xoffset, yoffset, bits_per_pixel, rest[33];
};
#define SNDCTL_DSP_SPEED 0xc0045002
#define SNDCTL_DSP_SETFMT 0xc0045005
#define SNDCTL_DSP_CHANNELS 0xc0045006
#define AFMT_S16_LE 0x10

static int fails;
static void check(const char *what, int ok, const char *detail)
{
    printf("%-4s %s%s%s\n", ok ? "ok" : "FAIL", what, detail ? ": " : "", detail ? detail : "");
    if (!ok) fails++;
    fflush(stdout);
}

static double now(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return t.tv_sec + t.tv_nsec / 1e9;
}

/* lines of a /proc file that start with one of the given prefixes (nothing else:
   /proc/cpuinfo can carry the unit's serial number) */
static void proc_lines(const char *path, const char *const *keys)
{
    FILE *f = fopen(path, "r");
    char line[256];
    if (!f) { printf("     (no %s)\n", path); return; }
    while (fgets(line, sizeof line, f))
        for (const char *const *k = keys; *k; k++)
            if (!strncmp(line, *k, strlen(*k))) { printf("     %s", line); break; }
    fclose(f);
}

static __thread int tls_value = 1;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static int handed;

static void *worker(void *arg)
{
    tls_value = 99;                        /* its own copy: main's must stay 1 */
    pthread_mutex_lock(&mu);
    handed = *(int *)arg + 1;
    pthread_cond_signal(&cv);
    pthread_mutex_unlock(&mu);
    return (void *)(intptr_t)tls_value;
}

int main(void)
{
    char buf[160];
    setvbuf(stdout, NULL, _IONBF, 0);      /* every line reaches the log, even if we crash */
    struct utsname u;
    uname(&u);
    printf("Caanoo system test (musl %s)\nkernel %s on %s\n", "1.2.5", u.release, u.machine);
    static const char *const cpu_keys[] = {"Processor", "model name", "BogoMIPS", "Features", "CPU part", "CPU revision", "Hardware", 0};
    static const char *const mem_keys[] = {"MemTotal", "MemFree", "Cached", 0};
    proc_lines("/proc/cpuinfo", cpu_keys);
    proc_lines("/proc/meminfo", mem_keys);

    /* memory: emulators want tens of MB */
    size_t big = 48u << 20;
    char *m = malloc(big);
    if (m) memset(m, 0x5a, big);
    snprintf(buf, sizeof buf, "48 MB");
    check("malloc", m && m[big - 1] == 0x5a, buf);
    free(m);

    /* clock and sleep: a 60 Hz frame loop */
    double t0 = now(), worst = 0;
    for (int i = 0; i < 30; i++) {
        double a = now();
        struct timespec d = {0, 16666667};
        nanosleep(&d, NULL);
        double late = now() - a - 0.016666667;
        if (late > worst) worst = late;
    }
    snprintf(buf, sizeof buf, "30 frames in %.1f ms, worst %.2f ms late", (now() - t0) * 1e3, worst * 1e3);
    check("clock_gettime + nanosleep", now() - t0 > 0.45 && now() - t0 < 1.0, buf);

    /* threads, thread-local storage, mutex and condition variable (futex) */
    pthread_t th;
    int seed = 41, rc = pthread_create(&th, NULL, worker, &seed);
    void *ret = NULL;
    if (!rc) {
        pthread_mutex_lock(&mu);
        while (!handed) pthread_cond_wait(&cv, &mu);
        pthread_mutex_unlock(&mu);
        pthread_join(th, &ret);
    }
    snprintf(buf, sizeof buf, "rc %d, handed %d, thread tls %d, main tls %d", rc, handed, (int)(intptr_t)ret, tls_value);
    check("threads + TLS + futex", !rc && handed == 42 && (intptr_t)ret == 99 && tls_value == 1, buf);

    /* generated code: what a recompiler (dynarec) does. Write "mov r0, #N; bx lr"
       into an executable page, flush the caches, call it. */
    uint32_t *code = mmap(NULL, 4096, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    int got = -1, got2 = -1;
    if (code != MAP_FAILED) {
        code[0] = 0xe3a0002a;              /* mov r0, #42 */
        code[1] = 0xe12fff1e;              /* bx lr */
        __builtin___clear_cache((char *)code, (char *)(code + 2));
        got = ((int (*)(void))code)();
        code[0] = 0xe3a00007;              /* rewrite it: mov r0, #7 (needs the flush) */
        __builtin___clear_cache((char *)code, (char *)(code + 2));
        got2 = ((int (*)(void))code)();
    }
    snprintf(buf, sizeof buf, "returned %d then %d (want 42 then 7)", got, got2);
    check("run generated code (mmap RWX + cache flush)", got == 42 && got2 == 7, buf);

    /* the hardware (SYSTEST_NO_DEVICES=1 skips it: for qemu on a PC) */
    if (getenv("SYSTEST_NO_DEVICES")) goto speed;
    int fb = open("/dev/fb0", O_RDWR);
    struct fb_var_screeninfo var;
    if (fb >= 0 && !ioctl(fb, FBIOGET_VSCREENINFO, &var))
        snprintf(buf, sizeof buf, "%ux%u, %u bpp, virtual %ux%u", var.xres, var.yres, var.bits_per_pixel, var.xres_virtual, var.yres_virtual);
    else
        snprintf(buf, sizeof buf, "%s", strerror(errno));
    check("/dev/fb0", fb >= 0, buf);
    if (fb >= 0) close(fb);
    int ev = open("/dev/input/event1", O_RDONLY | O_NONBLOCK);
    check("/dev/input/event1", ev >= 0, ev >= 0 ? NULL : strerror(errno));
    if (ev >= 0) close(ev);

    int dsp = open("/dev/dsp", O_WRONLY);
    if (dsp >= 0) {
        int fmt = AFMT_S16_LE, ch = 2, rate = 22050;   /* the driver plays stereo only */
        int r1 = ioctl(dsp, SNDCTL_DSP_SETFMT, &fmt), r2 = ioctl(dsp, SNDCTL_DSP_CHANNELS, &ch), r3 = ioctl(dsp, SNDCTL_DSP_SPEED, &rate);
        static int16_t beep[22050];        /* half a second of stereo, 880 Hz square, quiet */
        for (int i = 0; i < 22050; i++) beep[i] = (((i / 2) * 880 * 2 / 22050) & 1) ? 3000 : -3000;
        ssize_t w = write(dsp, beep, sizeof beep);
        /* The driver plays whole 32 KB fragments: a half-filled one is played out to
           its end on close, with leftovers from earlier sounds (a noise burst, heard
           2026-12-12). Fill it with silence first. */
        static int16_t quiet[16384];
        write(dsp, quiet, 32768 - sizeof beep % 32768);
        snprintf(buf, sizeof buf, "ioctls %d %d %d, %d Hz, %d ch, fmt %#x, wrote %zd bytes (you should hear a beep)",
                 r1, r2, r3, rate, ch, fmt, w);
        check("/dev/dsp", r1 == 0 && r2 == 0 && r3 == 0 && ch == 2 && w == (ssize_t)sizeof beep, buf);
        close(dsp);
    } else {
        check("/dev/dsp", 0, strerror(errno));
    }

speed:;
    /* speed: an integer loop (about 4 instructions an iteration), soft-float, memcpy */
    volatile uint32_t sink = 0;
    double a = now();
    uint32_t x = 1;
    for (int i = 0; i < 20000000; i++) x = x * 1664525u + 1013904223u;
    sink = x;
    double ti = now() - a;
    a = now();
    volatile float f = 1.0f;
    for (int i = 0; i < 1000000; i++) f = f * 1.000001f + 0.5f;
    double tf = now() - a;
    char *s1 = malloc(1 << 20), *s2 = malloc(1 << 20);
    memset(s1, 1, 1 << 20);
    a = now();
    for (int i = 0; i < 64; i++) {
        s1[i] = (char)i;
        memcpy(s2, s1, 1 << 20);
        sink += (unsigned char)s2[i * 997];       /* use the copy, so it isn't dropped */
    }
    double tm = now() - a;
    printf("speed: 20M integer steps %.0f ms (%.0f M/s); 1M float mul-add %.0f ms; memcpy %.0f MB/s\n",
           ti * 1e3, 20 / ti, tf * 1e3, 64 / tm);
    (void)sink;
    printf("%s: %d check(s) failed\n", fails ? "FAILED" : "ALL OK", fails);
    return fails != 0;
}
