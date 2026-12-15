#include "rt.h"

#ifdef RT_LIBC
/* linked with musl (for the USB code, src/usb.c): its start-up calls main();
   environ_ is taken from it, and abort/raise are its own. The system calls
   below stay as they are. */
char **environ_;
__attribute__((constructor)) static void rt_env(void)
{
    extern char **environ;
    environ_ = environ;
}
#else
/* ---- start-up: the kernel leaves argc, argv, envp on the stack ---- */
__asm__(
    ".text\n"
    ".global _start\n"
    "_start:\n"
    "  mov fp, #0\n"
    "  ldr r0, [sp]\n"            /* argc */
    "  add r1, sp, #4\n"          /* argv */
    "  add r2, r1, r0, lsl #2\n"
    "  add r2, r2, #4\n"          /* envp */
    "  bic sp, sp, #7\n"          /* 8-byte aligned stack for the EABI */
    "  bl rt_main\n"
    "  mov r7, #248\n"            /* exit_group */
    "  svc 0\n");

char **environ_;
int main(int argc, char **argv);
int rt_main(int argc, char **argv, char **envp)
{
    environ_ = envp;
    return main(argc, argv);
}
#endif

/* ---- system calls (ARM EABI: number in r7, arguments in r0-r5) ---- */
static long sc(long n, long a, long b, long c)
{
    register long r0 __asm__("r0") = a;
    register long r1 __asm__("r1") = b;
    register long r2 __asm__("r2") = c;
    register long r7 __asm__("r7") = n;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
    return r0;
}

long sys_read(int fd, void *buf, size_t n) { return sc(3, fd, (long)buf, n); }
long sys_write(int fd, const void *buf, size_t n) { return sc(4, fd, (long)buf, n); }
int sys_open(const char *p, int flags, int mode) { return sc(5, (long)p, flags, mode); }
int sys_close(int fd) { return sc(6, fd, 0, 0); }
long sys_lseek(int fd, long off, int whence) { return sc(19, fd, off, whence); }
int sys_ioctl(int fd, u32 req, void *arg) { return sc(54, fd, req, (long)arg); }
int sys_rename(const char *a, const char *b) { return sc(38, (long)a, (long)b, 0); }
void sys_sync(void) { sc(36, 0, 0, 0); }
void sys_exit(int code)
{
    sc(248, code, 0, 0);
    for (;;) {}
}

long long now_us(void)
{
    long tv[2];
    sc(78, (long)tv, 0, 0);       /* gettimeofday */
    return (long long)tv[0] * 1000000 + tv[1];
}

void sleep_us(long us)
{
    long ts[2] = {us / 1000000, (us % 1000000) * 1000};
    sc(162, (long)ts, 0, 0);      /* nanosleep */
}

/* ---- memory and strings (gcc also calls these for struct copies) ---- */
void *memset(void *d, int c, size_t n)
{
    u8 *p = d;
    while (n--) *p++ = (u8)c;
    return d;
}

void *memcpy(void *d, const void *s, size_t n)
{
    u8 *p = d;
    const u8 *q = s;
    if ((((u32)p | (u32)q | n) & 3) == 0) {
        u32 *pw = (u32 *)p;
        const u32 *qw = (const u32 *)q;
        for (n >>= 2; n; n--) *pw++ = *qw++;
        return d;
    }
    while (n--) *p++ = *q++;
    return d;
}

void *memmove(void *d, const void *s, size_t n)
{
    u8 *p = d;
    const u8 *q = s;
    if (p < q) {
        while (n--) *p++ = *q++;
    } else {
        p += n;
        q += n;
        while (n--) *--p = *--q;
    }
    return d;
}

int memcmp(const void *a, const void *b, size_t n)
{
    const u8 *p = a, *q = b;
    for (; n; n--, p++, q++)
        if (*p != *q) return *p - *q;
    return 0;
}

size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n]) n++;
    return n;
}

int strcmp(const char *a, const char *b)
{
    while (*a && *a == *b) a++, b++;
    return (u8)*a - (u8)*b;
}

char *getenv_(const char *name)
{
    size_t n = strlen(name);
    for (char **e = environ_; e && *e; e++)
        if (memcmp(*e, name, n) == 0 && (*e)[n] == '=') return *e + n + 1;
    return NULL;
}

char *fmt_int(char *buf, long v)
{
    char tmp[12];
    int i = 0;
    unsigned long u = v < 0 ? -(unsigned long)v : (unsigned long)v;
    if (v < 0) *buf++ = '-';
    do tmp[i++] = '0' + u % 10; while (u /= 10);
    while (i) *buf++ = tmp[--i];
    *buf = 0;
    return buf;
}

int parse_int(const char **p)
{
    const char *s = *p;
    int v = 0, neg = 0;
    while (*s == ' ') s++;
    if (*s == '-') neg = 1, s++;
    while (*s >= '0' && *s <= '9') v = v * 10 + (*s++ - '0');
    *p = s;
    return neg ? -v : v;
}

void put_str(int fd, const char *s) { sys_write(fd, s, strlen(s)); }
void put_int(int fd, long v)
{
    char b[16];
    fmt_int(b, v);
    put_str(fd, b);
}

/* libgcc's division helpers call these on divide by zero */
int __aeabi_idiv0(int r) { return r; }
long long __aeabi_ldiv0(long long r) { return r; }
void __aeabi_unwind_cpp_pr0(void) {}
#ifndef RT_LIBC
void abort(void) { sys_exit(134); }
int raise(int sig) { (void)sig; return 0; }
#endif

/* ---- math ---- */
float fabsf_(float x) { return x < 0 ? -x : x; }

float floorf_(float x)
{
    if (x >= 2147483647.0f || x <= -2147483647.0f) return x;
    int i = (int)x;
    float f = (float)i;
    return f > x ? f - 1.0f : f;
}

float ceilf_(float x) { return -floorf_(-x); }
float roundf_(float x) { return floorf_(x + 0.5f); }   /* like JavaScript's Math.round */

float sqrtf_(float x)
{
    if (x <= 0) return 0;
    union { float f; u32 i; } u = {x};
    u.i = 0x1fbd1df5 + (u.i >> 1);      /* first guess from the exponent */
    float y = u.f;
    y = 0.5f * (y + x / y);
    y = 0.5f * (y + x / y);
    y = 0.5f * (y + x / y);
    return y;
}

float hypotf_(float x, float y) { return sqrtf_(x * x + y * y); }

float sinf_(float x)
{
    /* reduce to [-pi, pi], then to [-pi/2, pi/2], then a degree-9 series */
    const float twopi = 6.28318531f;
    x -= twopi * floorf_((x + PI_F) / twopi);
    if (x > PI_F / 2) x = PI_F - x;
    else if (x < -PI_F / 2) x = -PI_F - x;
    float x2 = x * x;
    return x * (1.0f + x2 * (-1.0f / 6 + x2 * (1.0f / 120 + x2 * (-1.0f / 5040 + x2 * (1.0f / 362880)))));
}

float cosf_(float x) { return sinf_(x + PI_F / 2); }

static float atanf_unit(float t)   /* t in [0, 1] */
{
    /* atan(t) = t * P(t^2), max error about 1e-5 rad */
    float t2 = t * t;
    return t * (0.99997726f + t2 * (-0.33262347f + t2 * (0.19354346f + t2 * (-0.11643287f + t2 * (0.05265332f + t2 * -0.01172120f)))));
}

float atan2f_(float y, float x)
{
    float ax = fabsf_(x), ay = fabsf_(y);
    if (ax == 0 && ay == 0) return 0;
    float a = ay <= ax ? atanf_unit(ay / ax) : PI_F / 2 - atanf_unit(ax / ay);
    if (x < 0) a = PI_F - a;
    return y < 0 ? -a : a;
}

float expf_(float x)
{
    if (x < -80) return 0;
    if (x > 80) x = 80;
    /* e^x = 2^k * e^r, |r| <= ln2/2 */
    const float ln2 = 0.69314718f;
    int k = (int)floorf_(x / ln2 + 0.5f);
    float r = x - k * ln2;
    float e = 1 + r * (1 + r * (0.5f + r * (1.0f / 6 + r * (1.0f / 24 + r * (1.0f / 120 + r / 720)))));
    union { float f; u32 i; } u;
    u.i = (u32)(k + 127) << 23;
    return e * u.f;
}

float logf_(float x)
{
    if (x <= 0) return -1e30f;
    union { float f; u32 i; } u = {x};
    int e = (int)((u.i >> 23) & 255) - 127;
    u.i = (u.i & 0x007fffff) | 0x3f800000;    /* mantissa in [1, 2) */
    float m = u.f;
    if (m > 1.41421356f) m *= 0.5f, e++;
    /* ln(m) = 2 atanh(s), s = (m-1)/(m+1) */
    float s = (m - 1) / (m + 1), s2 = s * s;
    float l = 2 * s * (1 + s2 * (1.0f / 3 + s2 * (1.0f / 5 + s2 * (1.0f / 7 + s2 / 9))));
    return l + e * 0.69314718f;
}
