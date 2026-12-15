/* A tiny runtime for a static ARM Linux program with no C library.
 * The Caanoo's own glibc (2.7) is too old to link against with a modern
 * toolchain, and a static modern glibc refuses kernel 2.6.24, so the game
 * talks to the kernel itself (EABI system calls) and carries its own math.
 */
#ifndef RT_H
#define RT_H

typedef unsigned int u32;
typedef int s32;
typedef unsigned short u16;
typedef short s16;
typedef unsigned char u8;
typedef unsigned int size_t;

#define NULL ((void *)0)

/* open() flags and friends, ARM Linux values */
#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0100
#define O_TRUNC 01000
#define O_NONBLOCK 04000

long sys_read(int fd, void *buf, size_t n);
long sys_write(int fd, const void *buf, size_t n);
int sys_open(const char *path, int flags, int mode);
int sys_close(int fd);
long sys_lseek(int fd, long off, int whence);
int sys_ioctl(int fd, u32 req, void *arg);
int sys_rename(const char *a, const char *b);
void sys_exit(int code) __attribute__((noreturn));
void sys_sync(void);
long long now_us(void);              /* gettimeofday, in microseconds */
void sleep_us(long us);              /* nanosleep */

void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
void *memmove(void *d, const void *s, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
char *getenv_(const char *name);     /* from the environment main() was given */
extern char **environ_;

/* text output for the log (stderr) */
void put_str(int fd, const char *s);
void put_int(int fd, long v);
char *fmt_int(char *buf, long v);    /* writes decimal, returns end */
int parse_int(const char **p);

/* math, single precision, good enough for a game */
#define PI_F 3.14159265f
float fabsf_(float x);
float floorf_(float x);
float ceilf_(float x);
float roundf_(float x);
float sqrtf_(float x);
float sinf_(float x);
float cosf_(float x);
float atan2f_(float y, float x);
float expf_(float x);
float logf_(float x);
float hypotf_(float x, float y);
static inline float minf(float a, float b) { return a < b ? a : b; }
static inline float maxf(float a, float b) { return a > b ? a : b; }
static inline int mini(int a, int b) { return a < b ? a : b; }
static inline int maxi(int a, int b) { return a > b ? a : b; }

#endif
