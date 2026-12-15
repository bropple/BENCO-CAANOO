/* What gputest uses from the Caanoo's own libraries, declared by hand: the
 * firmware's glibc 2.7 (ARM EABI, soft float) and GPH's OpenGL ES 1.1 "lite"
 * library (libopengles_lite.so: EGL and GL in one). Our musl headers describe
 * a different C library, and no GL headers came with the firmware, so only the
 * calls and structures this program needs are here, with glibc's layouts. */
#ifndef GLAPI_H
#define GLAPI_H
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>

/* ---- glibc ---- */
typedef long ssize_t;
typedef long off_t;
struct timeval { long tv_sec, tv_usec; };
struct rusage { struct timeval ru_utime, ru_stime; long more[14]; };
struct input_event { struct timeval time; uint16_t type, code; int32_t value; };

int open(const char *path, int flags, ...);
int close(int fd);
ssize_t read(int fd, void *buf, size_t n);
ssize_t write(int fd, const void *buf, size_t n);
int ioctl(int fd, unsigned long req, ...);
void *mmap(void *addr, size_t len, int prot, int flags, int fd, off_t off);
int munmap(void *addr, size_t len);
int getpagesize(void);
int gettimeofday(struct timeval *tv, void *tz);
int getrusage(int who, struct rusage *ru);
int usleep(unsigned usec);
unsigned alarm(unsigned secs);
typedef void (*sighandler_t)(int);
sighandler_t signal(int sig, sighandler_t handler);
void *malloc(size_t n);
void *calloc(size_t n, size_t size);
void free(void *p);
void *memset(void *d, int c, size_t n);
void *memcpy(void *d, const void *s, size_t n);
int memcmp(const void *a, const void *b, size_t n);
size_t strlen(const char *s);
int strcmp(const char *a, const char *b);
char *strstr(const char *h, const char *n);
int vsnprintf(char *buf, size_t n, const char *fmt, va_list ap);
int snprintf(char *buf, size_t n, const char *fmt, ...);
int setvbuf(void *stream, char *buf, int mode, size_t size);
extern void *stdout;
/* atexit is in glibc's static libc_nonshared.a, which we don't link: its real
   call, with the main program's handle (none) */
int __cxa_atexit(void (*fn)(void *), void *arg, void *dso);
void exit(int code) __attribute__((noreturn));
void _exit(int code) __attribute__((noreturn));
void sync(void);
long syscall(long n, ...);
#define ARM_CACHEFLUSH 0x0f0002     /* (start, end, 0): the data cache written back */

#define O_RDONLY 0
#define O_WRONLY 1
#define O_RDWR 2
#define O_CREAT 0100
#define O_TRUNC 01000
#define O_NONBLOCK 04000
#define O_SYNC 010000
#define PROT_READ 1
#define PROT_WRITE 2
#define MAP_SHARED 1
#define MAP_LOCKED 0x2000
#define MAP_POPULATE 0x8000
#define MAP_FAILED ((void *)-1)
#define SIGILL 4
#define SIGBUS 7
#define SIGFPE 8
#define SIGSEGV 11
#define SIGALRM 14
#define SIGTERM 15
#define SIGINT 2
#define SIG_DFL ((sighandler_t)0)
#define _IONBF 2
#define RUSAGE_SELF 0

/* ---- EGL 1.x ---- */
typedef int EGLint;
typedef unsigned EGLBoolean;
typedef void *EGLDisplay, *EGLConfig, *EGLSurface, *EGLContext;
typedef void *NativeWindowType;
#define EGL_DEFAULT_DISPLAY ((void *)0)
#define EGL_NO_CONTEXT ((EGLContext)0)
#define EGL_NO_SURFACE ((EGLSurface)0)
#define EGL_SUCCESS 0x3000
#define EGL_BUFFER_SIZE 0x3020
#define EGL_ALPHA_SIZE 0x3021
#define EGL_BLUE_SIZE 0x3022
#define EGL_GREEN_SIZE 0x3023
#define EGL_RED_SIZE 0x3024
#define EGL_DEPTH_SIZE 0x3025
#define EGL_STENCIL_SIZE 0x3026
#define EGL_CONFIG_ID 0x3028
#define EGL_SAMPLES 0x3031
#define EGL_SURFACE_TYPE 0x3033
#define EGL_NONE 0x3038
#define EGL_VENDOR 0x3053
#define EGL_VERSION 0x3054
#define EGL_EXTENSIONS 0x3055
#define EGL_HEIGHT 0x3056
#define EGL_WIDTH 0x3057
#define EGL_WINDOW_BIT 0x0004

EGLDisplay eglGetDisplay(void *native);
EGLBoolean eglInitialize(EGLDisplay d, EGLint *major, EGLint *minor);
const char *eglQueryString(EGLDisplay d, EGLint name);
EGLBoolean eglGetConfigs(EGLDisplay d, EGLConfig *cfgs, EGLint size, EGLint *n);
EGLBoolean eglChooseConfig(EGLDisplay d, const EGLint *attr, EGLConfig *cfgs, EGLint size, EGLint *n);
EGLBoolean eglGetConfigAttrib(EGLDisplay d, EGLConfig c, EGLint attr, EGLint *value);
EGLSurface eglCreateWindowSurface(EGLDisplay d, EGLConfig c, NativeWindowType w, const EGLint *attr);
EGLContext eglCreateContext(EGLDisplay d, EGLConfig c, EGLContext share, const EGLint *attr);
EGLBoolean eglMakeCurrent(EGLDisplay d, EGLSurface draw, EGLSurface read, EGLContext c);
EGLBoolean eglQuerySurface(EGLDisplay d, EGLSurface s, EGLint attr, EGLint *value);
EGLBoolean eglSwapBuffers(EGLDisplay d, EGLSurface s);
EGLBoolean eglSwapInterval(EGLDisplay d, EGLint interval);
EGLBoolean eglDestroySurface(EGLDisplay d, EGLSurface s);
EGLBoolean eglDestroyContext(EGLDisplay d, EGLContext c);
EGLBoolean eglTerminate(EGLDisplay d);
EGLint eglGetError(void);

/* ---- OpenGL ES 1.1 (common profile) ---- */
typedef unsigned GLenum, GLuint, GLbitfield;
typedef int GLint, GLsizei, GLfixed;
typedef unsigned char GLubyte, GLboolean;
#define GL_NO_ERROR 0
#define GL_TRIANGLES 0x0004
#define GL_TRIANGLE_STRIP 0x0005
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_CULL_FACE 0x0B44
#define GL_DEPTH_TEST 0x0B71
#define GL_DITHER 0x0BD0
#define GL_BLEND 0x0BE2
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_MAX_TEXTURE_SIZE 0x0D33
#define GL_TEXTURE_2D 0x0DE1
#define GL_UNSIGNED_BYTE 0x1401
#define GL_SHORT 0x1402
#define GL_FIXED 0x140C
#define GL_MODELVIEW 0x1700
#define GL_PROJECTION 0x1701
#define GL_RGB 0x1907
#define GL_RGBA 0x1908
#define GL_VENDOR 0x1F00
#define GL_RENDERER 0x1F01
#define GL_VERSION 0x1F02
#define GL_EXTENSIONS 0x1F03
#define GL_MODULATE 0x2100
#define GL_REPLACE 0x1E01
#define GL_TEXTURE_ENV_MODE 0x2200
#define GL_TEXTURE_ENV 0x2300
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_TEXTURE_MAG_FILTER 0x2800
#define GL_TEXTURE_MIN_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_UNSIGNED_SHORT_5_6_5 0x8363
#define GL_VERTEX_ARRAY 0x8074
#define GL_COLOR_ARRAY 0x8076
#define GL_TEXTURE_COORD_ARRAY 0x8078
#define GL_TEXTURE_CROP_RECT_OES 0x8B9D
#define GL_COLOR_BUFFER_BIT 0x4000
#define GL_DEPTH_BUFFER_BIT 0x0100

const GLubyte *glGetString(GLenum name);
GLenum glGetError(void);
void glGetIntegerv(GLenum name, GLint *v);
void glViewport(GLint x, GLint y, GLsizei w, GLsizei h);
void glMatrixMode(GLenum mode);
void glLoadIdentity(void);
void glOrthox(GLfixed l, GLfixed r, GLfixed b, GLfixed t, GLfixed n, GLfixed f);
void glClearColorx(GLfixed r, GLfixed g, GLfixed b, GLfixed a);
void glClear(GLbitfield mask);
void glEnable(GLenum cap);
void glDisable(GLenum cap);
void glBlendFunc(GLenum s, GLenum d);
void glGenTextures(GLsizei n, GLuint *t);
void glBindTexture(GLenum target, GLuint t);
void glTexParameteri(GLenum target, GLenum name, GLint v);
void glTexParameteriv(GLenum target, GLenum name, const GLint *v);
void glTexEnvi(GLenum target, GLenum name, GLint v);
/* version 6 */
#define GL_ZERO 0
#define GL_ONE 1
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_GREATER 0x0204
#define GL_ALPHA_TEST 0x0BC0
#define GL_UNSIGNED_SHORT_4_4_4_4 0x8033
#define GL_UNSIGNED_SHORT_5_5_5_1 0x8034
#define GL_COMBINE 0x8570
#define GL_COMBINE_RGB 0x8571
#define GL_RGB_SCALE 0x8573
#define GL_PRIMARY_COLOR 0x8577
#define GL_SRC0_RGB 0x8580
#define GL_SRC1_RGB 0x8581
#define GL_TEXTURE 0x1702
#define GL_IMPLEMENTATION_COLOR_READ_TYPE_OES 0x8B9A
#define GL_IMPLEMENTATION_COLOR_READ_FORMAT_OES 0x8B9B
void glAlphaFuncx(GLenum func, GLfixed ref);
void glTexEnvx(GLenum target, GLenum name, GLfixed v);
void glCopyTexSubImage2D(GLenum target, GLint level, GLint xo, GLint yo, GLint x, GLint y, GLsizei w, GLsizei h);
void glDeleteTextures(GLsizei n, const GLuint *t);
void glPixelStorei(GLenum name, GLint v);
void glTexImage2D(GLenum target, GLint level, GLint ifmt, GLsizei w, GLsizei h, GLint border,
                  GLenum fmt, GLenum type, const void *px);
void glTexSubImage2D(GLenum target, GLint level, GLint x, GLint y, GLsizei w, GLsizei h,
                     GLenum fmt, GLenum type, const void *px);
void glEnableClientState(GLenum a);
void glDisableClientState(GLenum a);
void glVertexPointer(GLint size, GLenum type, GLsizei stride, const void *p);
void glTexCoordPointer(GLint size, GLenum type, GLsizei stride, const void *p);
void glColorPointer(GLint size, GLenum type, GLsizei stride, const void *p);
void glColor4x(GLfixed r, GLfixed g, GLfixed b, GLfixed a);
void glDrawArrays(GLenum mode, GLint first, GLsizei n);
void glDrawTexiOES(GLint x, GLint y, GLint z, GLint w, GLint h);
void glReadPixels(GLint x, GLint y, GLsizei w, GLsizei h, GLenum fmt, GLenum type, void *px);
void glFinish(void);
#define GL_UNSIGNED_SHORT 0x1403
#define GL_ARRAY_BUFFER 0x8892
#define GL_STATIC_DRAW 0x88E4
#define GL_DYNAMIC_DRAW 0x88E8
void glDrawElements(GLenum mode, GLsizei n, GLenum type, const void *idx);
void glScalex(GLfixed x, GLfixed y, GLfixed z);
void glTranslatex(GLfixed x, GLfixed y, GLfixed z);
void glGenBuffers(GLsizei n, GLuint *b);
void glBindBuffer(GLenum target, GLuint b);
void glBufferData(GLenum target, long size, const void *data, GLenum usage);
void glFlush(void);
#endif
