#include "plat.h"

int test_frames;
int audio_rate;

static int fb_fd = -1, ev_fd = -1, dsp_fd = -1;
static int fb_bpp = 24, fb_stride = SCR_W * 3;
static long fb_offset;
static u8 fb_line[SCR_W * 4 * SCR_H];
static const char *dump_dir;
static const char *shots;
static int dsp_is_file;
static int dsp_channels = 1;       /* the Caanoo's driver plays stereo only: it answers 2 */

void log_s(const char *s)
{
    put_str(2, s);
    put_str(2, "\n");
}

void log_i(const char *s, long v)
{
    put_str(2, s);
    put_int(2, v);
    put_str(2, "\n");
}

static const char *env_or(const char *name, const char *def)
{
    const char *v = getenv_(name);
    return v && *v ? v : def;
}

/* ---- framebuffer ---- */
#define FBIOGET_VSCREENINFO 0x4600
#define FBIOGET_FSCREENINFO 0x4602

static int fb_open(void)
{
    const char *path = env_or("MF_FB", "/dev/fb0");
    fb_fd = sys_open(path, O_RDWR, 0);
    if (fb_fd < 0) {
        log_s("no framebuffer");
        return -1;
    }
    u32 var[40], fix[20];
    memset(var, 0, sizeof var);
    memset(fix, 0, sizeof fix);
    if (sys_ioctl(fb_fd, FBIOGET_VSCREENINFO, var) == 0 && sys_ioctl(fb_fd, FBIOGET_FSCREENINFO, fix) == 0) {
        /* var: xres, yres, xres_virtual, yres_virtual, xoffset, yoffset, bits_per_pixel
           fix: id[16], smem_start, smem_len, type, type_aux, visual, 3 x u16, line_length */
        u32 xres = var[0], yres = var[1], yoff = var[5], bpp = var[6];
        u32 line = *(u32 *)((u8 *)fix + 44);
        log_i("fb xres ", xres);
        log_i("fb yres ", yres);
        log_i("fb bpp ", bpp);
        log_i("fb line ", line);
        log_i("fb yoffset ", yoff);
        if (xres < SCR_W || yres < SCR_H || (bpp != 24 && bpp != 16 && bpp != 32)) {
            log_s("framebuffer is not 320x240 at 16, 24 or 32 bits");
            return -1;
        }
        fb_bpp = bpp;
        fb_stride = line ? (int)line : (int)(xres * bpp / 8);
        fb_offset = (long)yoff * fb_stride;
    } else {
        log_s("fb is a plain file: 320x240, 24 bits");
    }
    return 0;
}

static void save_ppm(const u32 *pix, int frame)
{
    char path[256], *p = path;
    size_t n = strlen(dump_dir);
    if (n > 200) return;
    memcpy(p, dump_dir, n);
    p += n;
    memcpy(p, "/frame_", 7);
    p += 7;
    char num[12];
    fmt_int(num, frame);
    for (int i = strlen(num); i < 5; i++) *p++ = '0';
    p = fmt_int(p, frame);
    memcpy(p, ".ppm", 5);
    int fd = sys_open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    if (fd < 0) return;
    put_str(fd, "P6\n320 240\n255\n");
    u8 *o = fb_line;
    for (int i = 0; i < SCR_W * SCR_H; i++) {
        u32 c = pix[i];
        *o++ = c >> 16;
        *o++ = c >> 8;
        *o++ = c;
    }
    sys_write(fd, fb_line, SCR_W * SCR_H * 3);
    sys_close(fd);
}

static int wanted_shot(int frame)
{
    if (!shots || !dump_dir) return 0;
    const char *s = shots;
    while (*s) {
        if (parse_int(&s) == frame) return 1;
        if (*s == ',') s++;
        else if (*s) s++;
    }
    return 0;
}

void plat_present(const u32 *pix, int frame)
{
    if (wanted_shot(frame)) save_ppm(pix, frame);
    if (fb_fd < 0) return;
    if (test_frames && !getenv_("MF_FB")) return;
    u8 *o = fb_line;
    int stride = fb_stride;
    for (int y = 0; y < SCR_H; y++) {
        const u32 *s = pix + y * SCR_W;
        u8 *row = fb_line + y * stride;
        o = row;
        if (fb_bpp == 24) {
            for (int x = 0; x < SCR_W; x++) {
                u32 c = s[x];
                o[0] = c;            /* B, G, R */
                o[1] = c >> 8;
                o[2] = c >> 16;
                o += 3;
            }
        } else if (fb_bpp == 32) {
            for (int x = 0; x < SCR_W; x++, o += 4) *(u32 *)o = s[x];
        } else {
            for (int x = 0; x < SCR_W; x++, o += 2) {
                u32 c = s[x];
                *(u16 *)o = ((c >> 8) & 0xf800) | ((c >> 5) & 0x07e0) | ((c >> 3) & 0x1f);
            }
        }
    }
    sys_lseek(fb_fd, fb_offset, 0);
    sys_write(fb_fd, fb_line, SCR_H * stride);
}

/* ---- input ---- */
static int stick_x = 128, stick_y = 128;
static u32 held;
static u8 pending[16];
static int have_pending;

static void apply_event(const u8 *e, u32 *pressed)
{
    u16 type = e[8] | e[9] << 8, code = e[10] | e[11] << 8;
    s32 value = e[12] | e[13] << 8 | e[14] << 16 | e[15] << 24;
    if (type == 1) {               /* EV_KEY */
        u32 b = 0;
        switch (code) {
        case 288: b = BTN_A; break;
        case 289: b = BTN_Y; break;
        case 290: b = BTN_B; break;
        case 291: b = BTN_X; break;
        case 292: b = BTN_L; break;
        case 293: b = BTN_R; break;
        case 294: b = BTN_HOME; break;
        case 296: case 297: b = BTN_HELP; break;
        }
        if (value) {
            if (!(held & b)) *pressed |= b;
            held |= b;
        } else {
            held &= ~b;
        }
    } else if (type == 3) {        /* EV_ABS */
        if (code == 0) stick_x = value;
        else if (code == 1) stick_y = value;
    }
}

/* USB keyboards and pads (src/usb.c): Caanoo buttons in the apps' order
   (A, B, X, Y, L, R, HELP I, HELP II, HOME, up, down, left, right) */
void plat_usb_init(int testing);
unsigned plat_usb_poll(int frame);
static u32 usb_prev;

void plat_input(Input *in, int frame)
{
    u32 pressed = 0;
    if (ev_fd >= 0) {
        for (;;) {
            if (!have_pending) {
                if (sys_read(ev_fd, pending, 16) != 16) break;
                have_pending = 1;
            }
            if (test_frames) {
                s32 when = pending[0] | pending[1] << 8 | pending[2] << 16 | pending[3] << 24;
                if (when > frame) break;
            }
            apply_event(pending, &pressed);
            have_pending = 0;
        }
    }
    unsigned u = plat_usb_poll(frame);
    u32 ub = (u & 0x3f) | (u & 0x100 ? BTN_HOME : 0) | (u & 0xc0 ? BTN_HELP : 0);
    pressed |= ub & ~usb_prev & ~held;
    usb_prev = ub;
    in->held = held | ub;
    in->pressed = pressed;
    in->sx = u & 1 << 11 ? 40 : u & 1 << 12 ? 216 : stick_x;     /* a D-pad or arrows: a full push */
    in->sy = u & 1 << 9 ? 40 : u & 1 << 10 ? 216 : stick_y;
}

/* ---- sound (OSS) ---- */
#define SNDCTL_DSP_SPEED 0xC0045002
#define SNDCTL_DSP_SETFMT 0xC0045005
#define SNDCTL_DSP_CHANNELS 0xC0045006
#define SNDCTL_DSP_SETFRAGMENT 0xC004500A
#define SNDCTL_DSP_GETOSPACE 0x8010500C
#define AFMT_S16_LE 0x10

static int dsp_open(void)
{
    const char *path = env_or("MF_DSP", "/dev/dsp");
    dsp_fd = sys_open(path, O_WRONLY | O_NONBLOCK | (getenv_("MF_DSP") ? O_CREAT | O_TRUNC : 0), 0644);
    if (dsp_fd < 0) {
        log_s("no sound device: playing silent");
        return -1;
    }
    int frag = (8 << 16) | 9;      /* 8 fragments of 512 bytes */
    int fmt = AFMT_S16_LE, ch = 1, rate = 22050;
    sys_ioctl(dsp_fd, SNDCTL_DSP_SETFRAGMENT, &frag);
    if (sys_ioctl(dsp_fd, SNDCTL_DSP_SETFMT, &fmt) < 0) {
        dsp_is_file = 1;            /* a plain file in a test */
        audio_rate = 22050;
        log_s("sound goes to a file at 22050 Hz");
        return 0;
    }
    sys_ioctl(dsp_fd, SNDCTL_DSP_CHANNELS, &ch);
    sys_ioctl(dsp_fd, SNDCTL_DSP_SPEED, &rate);
    /* The Caanoo's driver answers 2 when asked for mono, and plays the data as
       stereo (device, 2026-12-12): MATCH FILED was silent while this refused it. */
    if (fmt != AFMT_S16_LE || ch < 1 || ch > 2 || rate < 8000) {
        log_i("sound device refused 16-bit mono or stereo: fmt ", fmt);
        sys_close(dsp_fd);
        dsp_fd = -1;
        return -1;
    }
    audio_rate = rate;
    dsp_channels = ch;
    log_i("sound rate ", rate);
    log_i("sound channels ", ch);
    return 0;
}

void plat_audio(void (*gen)(s16 *out, int n))
{
    static s16 buf[4096], st[8192];
    static long long made;
    static int frames;
    if (dsp_fd < 0 || !audio_rate) return;
    int n;
    if (dsp_is_file) {
        /* exactly one game frame of sound per call */
        frames++;
        long long want = (long long)frames * audio_rate / 60;
        n = (int)(want - made);
    } else {
        int info[4];                /* fragments, fragstotal, fragsize, bytes free */
        int target = audio_rate / 15;   /* keep about 70 ms queued */
        if (sys_ioctl(dsp_fd, SNDCTL_DSP_GETOSPACE, info) == 0) {
            int bpf = 2 * dsp_channels;     /* bytes per sample frame */
            int queued = (info[1] * info[2] - info[3]) / bpf;
            n = target - queued;
            if (n > info[3] / bpf) n = info[3] / bpf;
        } else {
            n = audio_rate / 60;
        }
    }
    if (n <= 0) return;
    if (n > 4096) n = 4096;
    gen(buf, n);
    made += n;
    if (dsp_channels == 2 && !dsp_is_file) {
        for (int i = 0; i < n; i++) st[2 * i] = st[2 * i + 1] = buf[i];
        sys_write(dsp_fd, st, n * 4);
    } else {
        sys_write(dsp_fd, buf, n * 2);
    }
}

/* ---- set-up ---- */
u32 plat_seed(void)
{
    const char *s = getenv_("MF_SEED");
    if (s) return (u32)parse_int(&s) | 1;
    return (u32)now_us() | 1;
}

int plat_init(void)
{
    const char *t = getenv_("MF_TEST");
    if (t) test_frames = parse_int(&t);
    dump_dir = getenv_("MF_DUMP");
    shots = getenv_("MF_SHOTS");
    if (fb_open() < 0 && !test_frames) return -1;
    const char *ev = env_or("MF_EV", "/dev/input/event1");
    ev_fd = sys_open(ev, O_RDONLY | O_NONBLOCK, 0);
    if (ev_fd < 0) log_s("no input device");
    plat_usb_init(test_frames);
    dsp_open();
    return 0;
}

void plat_close(void)
{
    if (fb_fd >= 0) sys_close(fb_fd);
    if (ev_fd >= 0) sys_close(ev_fd);
    if (dsp_fd >= 0) {
        /* finish the driver's fragment with silence: a half-filled one is played out
           on close with leftovers in it (a noise burst) */
        if (!dsp_is_file) {
            static s16 quiet[16384];
            int info[4];
            int frag = sys_ioctl(dsp_fd, SNDCTL_DSP_GETOSPACE, info) == 0 && info[2] > 0 && info[2] <= 32768 ? info[2] : 32768;
            sys_write(dsp_fd, quiet, frag);
        }
        sys_close(dsp_fd);
    }
    fb_fd = ev_fd = dsp_fd = -1;
}
