/* usbin.h: USB keyboards and controllers for the Caanoo apps, as Caanoo buttons.
 * Header-only: one app includes it once (all static). DESIGN_RULES.md has the facts.
 *
 * The USB-A port (bottom edge) is a full-speed USB host; the kernel has usbhid
 * but no xpad. So:
 *  - keyboards and DirectInput pads are input devices: /dev/input/event0-15 are
 *    tried once a second (the static /dev has the nodes; ENODEV when nothing is
 *    there), only USB ones (EVIOCGID), and grabbed (EVIOCGRAB: their keys go
 *    to us alone, not the console or the firmware's menu behind us);
 *  - XInput pads (Xbox 360 style: interface class ff/5d/01, no driver bound)
 *    are read raw through usbfs: sysfs gives the bus and address, a device
 *    node (char 189) is made in /usr/ramfs (RAM), the interface claimed, and
 *    its 20-byte reports read with interrupt URBs, reaped without blocking.
 *
 * Everything becomes Caanoo buttons by position (X top, A left, B right, Y
 * bottom; DESIGN_RULES.md), so an app's own handling, and the emulators' button
 * mapping, work unchanged:
 *   keyboard: arrows = stick; Enter and Backspace = the app's open and back
 *     buttons (B and Y, as the emulators; usbin_enter_back() for others: the
 *     MIDI player's are A and B), Esc = HOME; game keys by position as RetroArch's: S top (X), A left (A),
 *     X right (B), Z bottom (Y); Q/W and PgUp/PgDn = L/R; Space = HELP I
 *     (Start), Right Shift = HELP II (Select): the emulators' defaults make
 *     HELP I the games' Start.
 *   XInput: face buttons by position, LB/RB = L/R, Start/Back = HELP I/II,
 *     Guide = HOME, D-pad and left stick = stick.
 *   DirectInput: buttons are numbered, and makers order them differently: a
 *     layout learned once (usbin_learn_*, the emulators' settings) is kept per
 *     vendor:product in usbpads.txt on the card; else button 1 left, 2 bottom,
 *     3 right, 4 top, 5/6 L/R, 7/8 L/R too, 9 Select (HELP II), 10 Start
 *     (HELP I), 13 HOME (Logitech's order). Hat and left stick = stick.
 *
 * Use: usbin_init(testing, keyboards), then each frame held = usbin_poll() and
 * OR it into the buttons from event1. keyboards 0: the app reads keyboards
 * itself (BENCterm types with them); pads only.
 * Tests: never /dev/input or USB; USBIN_KBD=file and USBIN_PAD=file give event
 * files (seconds field = the frame, as the apps' other test inputs) for a
 * keyboard and a DirectInput pad (axes 0-255); USBIN_PADS=file instead of
 * /mnt/sd/usbpads.txt.
 */
#ifndef USBIN_H
#define USBIN_H
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

/* the Caanoo buttons, the apps' own bit order */
enum { UB_A = 1 << 0, UB_B = 1 << 1, UB_X = 1 << 2, UB_Y = 1 << 3, UB_L = 1 << 4, UB_R = 1 << 5,
       UB_H1 = 1 << 6, UB_H2 = 1 << 7, UB_HOME = 1 << 8,
       UB_UP = 1 << 9, UB_DOWN = 1 << 10, UB_LEFT = 1 << 11, UB_RIGHT = 1 << 12 };

/* an app with the same K_ names checks its order once: USBIN_CHECK_BITS(); */
#define USBIN_SAME(k, u) ((int)(k) == (int)(u))
#define USBIN_CHECK_BITS()                                                                          \
    _Static_assert(USBIN_SAME(K_A, UB_A) && USBIN_SAME(K_B, UB_B) && USBIN_SAME(K_X, UB_X) &&       \
                   USBIN_SAME(K_Y, UB_Y) && USBIN_SAME(K_L, UB_L) && USBIN_SAME(K_R, UB_R) &&       \
                   USBIN_SAME(K_H1, UB_H1) && USBIN_SAME(K_H2, UB_H2) && USBIN_SAME(K_HOME, UB_HOME) && \
                   USBIN_SAME(K_UP, UB_UP) && USBIN_SAME(K_DOWN, UB_DOWN) &&                        \
                   USBIN_SAME(K_LEFT, UB_LEFT) && USBIN_SAME(K_RIGHT, UB_RIGHT), "K_ bits as usbin's UB_")

#define USBIN_MAX 6
#define USBIN_NBTN 32                     /* a DirectInput pad's buttons: codes 0x120-0x13f */
enum { USBIN_KBD_DEV = 1, USBIN_PAD_DEV, USBIN_XPAD_DEV };

typedef struct {                          /* struct usbdevfs_urb, 32-bit ARM */
    uint8_t type, endpoint;
    int32_t status;
    uint32_t flags;
    void *buffer;
    int32_t buffer_length, actual_length, start_frame, number_of_packets, error_count;
    uint32_t signr;
    void *usercontext;
} UsbinUrb;

typedef struct {                          /* a slot; kind 0: free. Slots never move: the kernel
                                             holds an XInput pad's URB by its address */
    int kind, fd, node, have, gone;       /* node: N of eventN; -1 a test file; XInput: -1 */
    uint8_t ev[16];
    char name[64];
    unsigned vid, pid;
    uint32_t held;                         /* buttons (not directions) held */
    uint32_t bmap[USBIN_NBTN];             /* DirectInput: button index -> Caanoo bit */
    int ax[2], hat[2];                     /* stick (0-255) and hat (-1..1) */
    int amin[2], amax[2];
    uint32_t stick_dirs;
    uint32_t raw_down;                     /* DirectInput: which button indexes are down */
    /* XInput */
    char sysname[32];
    int ep_in, ep_out;
    UsbinUrb urb_in, urb_out;
    uint8_t buf_in[32], buf_out[4];
    int out_busy;
} UsbDev;

static UsbDev usbin_dev[USBIN_MAX];
static int usbin_testing, usbin_keyboards, usbin_scan_in, usbin_learning, usbin_learn_pad = -1;
static int usbin_learned = -1;             /* learn mode: the last button index pressed */
static uint32_t usbin_enter = UB_B, usbin_back = UB_Y;

#define USBIN_EVIOCGID _IOC(_IOC_READ, 'E', 0x02, 8)          /* struct input_id */
#define USBIN_EVIOCGNAME(len) _IOC(_IOC_READ, 'E', 0x06, len)
#define USBIN_EVIOCGBIT(ev, len) _IOC(_IOC_READ, 'E', 0x20 + (ev), len)
#define USBIN_EVIOCGABS(abs) _IOC(_IOC_READ, 'E', 0x40 + (abs), 20)   /* struct input_absinfo (2.6.24) */
#define USBIN_EVIOCGRAB _IOW('E', 0x90, int)

static const char *usbin_pads_path(void)
{
    const char *p = getenv("USBIN_PADS");
    return p && *p ? p : "/mnt/sd/usbpads.txt";
}

/* ------------------------------------------------------------------ DirectInput layouts */
static const char *const usbin_bnames[9] = {"A", "B", "X", "Y", "L", "R", "HELP1", "HELP2", "HOME"};
static const uint32_t usbin_bbits[9] = {UB_A, UB_B, UB_X, UB_Y, UB_L, UB_R, UB_H1, UB_H2, UB_HOME};

static __attribute__((unused)) void usbin_default_map(UsbDev *d)
{
    static const uint32_t def[13] = {UB_A, UB_Y, UB_B, UB_X, UB_L, UB_R, UB_L, UB_R, UB_H2, UB_H1, 0, 0, UB_HOME};
    memset(d->bmap, 0, sizeof d->bmap);
    for (int i = 0; i < 13; i++) d->bmap[i] = def[i];
}
/* usbpads.txt: one line a pad, "046d:c216 A=1 B=3 X=4 Y=2 L=5 R=6 HELP1=9 HELP2=10 HOME=13"
   (buttons numbered from 1, as the pad's maker does; a name left out does nothing) */
static __attribute__((unused)) int usbin_load_map(UsbDev *d)
{
    FILE *f = fopen(usbin_pads_path(), "r");
    if (!f) return 0;
    char line[256];
    int found = 0;
    while (!found && fgets(line, sizeof line, f)) {
        unsigned v, p;
        int used;
        if (sscanf(line, "%x:%x%n", &v, &p, &used) != 2 || v != d->vid || p != d->pid) continue;
        found = 1;
        memset(d->bmap, 0, sizeof d->bmap);
        for (char *t = strtok(line + used, " \t\r\n"); t; t = strtok(NULL, " \t\r\n")) {
            char *eq = strchr(t, '=');
            if (!eq) continue;
            *eq = 0;
            int n = atoi(eq + 1);
            for (int i = 0; i < 9; i++)
                if (!strcmp(t, usbin_bnames[i]) && n >= 1 && n <= USBIN_NBTN) d->bmap[n - 1] |= usbin_bbits[i];
        }
    }
    fclose(f);
    return found;
}
static __attribute__((unused)) int usbin_save_map(const UsbDev *d)
{
    const char *path = usbin_pads_path();
    char tmp[300], line[256], mine[256];
    int n = snprintf(mine, sizeof mine, "%04x:%04x", d->vid, d->pid);
    for (int i = 0; i < 9; i++)
        for (int b = 0; b < USBIN_NBTN; b++)
            if (d->bmap[b] & usbin_bbits[i]) { n += snprintf(mine + n, sizeof mine - (size_t)n, " %s=%d", usbin_bnames[i], b + 1); break; }
    snprintf(tmp, sizeof tmp, "%s.new", path);
    FILE *in = fopen(path, "r"), *out = fopen(tmp, "w");
    if (!out) { if (in) fclose(in); return 0; }
    fprintf(out, "%s  # %s\n", mine, d->name);
    while (in && fgets(line, sizeof line, in)) {            /* the other pads' lines stay */
        unsigned v, p;
        if (sscanf(line, "%x:%x", &v, &p) == 2 && v == d->vid && p == d->pid) continue;
        fputs(line, out);
    }
    if (in) fclose(in);
    int ok = fflush(out) == 0 && fsync(fileno(out)) == 0;
    ok &= fclose(out) == 0;
    return ok && rename(tmp, path) == 0;
}

/* ------------------------------------------------------------------ input devices */
static UsbDev *usbin_free_slot(void)
{
    for (int i = 0; i < USBIN_MAX; i++)
        if (!usbin_dev[i].kind) return &usbin_dev[i];
    return NULL;
}
static __attribute__((unused)) void usbin_add_evdev(int fd, int node, int kind, const char *name, unsigned vid, unsigned pid)
{
    UsbDev *d = usbin_free_slot();
    if (!d) { close(fd); return; }
    memset(d, 0, sizeof *d);
    d->kind = kind, d->fd = fd, d->node = node, d->vid = vid, d->pid = pid;
    snprintf(d->name, sizeof d->name, "%s", name);
    d->ax[0] = d->ax[1] = 128;
    for (int a = 0; a < 2; a++) d->amin[a] = 0, d->amax[a] = 255;
    if (kind == USBIN_PAD_DEV) {
        struct { int32_t v, min, max, fuzz, flat; } ai;
        for (int a = 0; a < 2 && node >= 0; a++)
            if (ioctl(fd, USBIN_EVIOCGABS(a), &ai) == 0 && ai.max > ai.min) d->amin[a] = ai.min, d->amax[a] = ai.max;
        if (!usbin_load_map(d)) usbin_default_map(d);
    }
    fprintf(stderr, "usb: %s %s (%04x:%04x)%s\n", kind == USBIN_KBD_DEV ? "keyboard" : "pad", name, vid, pid,
            node >= 0 ? "" : " (test)");
}
static __attribute__((unused)) void usbin_scan_evdev(void)
{
    for (int n = 2; n < 16 && usbin_free_slot(); n++) {    /* 0, 1: the touchscreen and buttons, never grabbed */
        int taken = 0;
        for (int i = 0; i < USBIN_MAX; i++)
            taken |= usbin_dev[i].kind && usbin_dev[i].kind != USBIN_XPAD_DEV && usbin_dev[i].node == n;
        if (taken) continue;
        char path[32];
        snprintf(path, sizeof path, "/dev/input/event%d", n);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) continue;
        struct { uint16_t bus, vendor, product, version; } id;
        uint8_t keyb[96] = {0}, absb[8] = {0};
        if (ioctl(fd, USBIN_EVIOCGID, &id) < 0 || id.bus != 3 /* BUS_USB */ ||
            ioctl(fd, USBIN_EVIOCGBIT(1, sizeof keyb), keyb) < 0) { close(fd); continue; }
        ioctl(fd, USBIN_EVIOCGBIT(3, sizeof absb), absb);
#define USBIN_HAS(b, k) ((b)[(k) / 8] >> ((k) % 8) & 1)
        int kbd = USBIN_HAS(keyb, 30) && USBIN_HAS(keyb, 44) && USBIN_HAS(keyb, 28) && USBIN_HAS(keyb, 57);
        int sticks = (USBIN_HAS(absb, 0) && USBIN_HAS(absb, 1)) || (USBIN_HAS(absb, 16) && USBIN_HAS(absb, 17));
        int btns = 0;
        for (int k = 0x120; k < 0x140; k++) btns |= USBIN_HAS(keyb, k);
        int kind = kbd ? (usbin_keyboards ? USBIN_KBD_DEV : 0) : sticks && btns ? USBIN_PAD_DEV : 0;
        if (!kind) { close(fd); continue; }                  /* a mouse, or a keyboard the app reads */
        char name[64] = "?";
        ioctl(fd, USBIN_EVIOCGNAME(sizeof name - 1), name);
        int one = 1;
        ioctl(fd, USBIN_EVIOCGRAB, &one);
        usbin_add_evdev(fd, n, kind, name, id.vendor, id.product);
    }
}

/* ------------------------------------------------------------------ XInput, through usbfs */
#define USBIN_SUBMITURB _IOR('U', 10, UsbinUrb)
#define USBIN_DISCARDURB _IO('U', 11)
#define USBIN_REAPURBNDELAY _IOW('U', 13, void *)
#define USBIN_CLAIMINTERFACE _IOR('U', 15, unsigned int)

static __attribute__((unused)) int usbin_sysfs(const char *dir, const char *attr, unsigned *v, int hex)
{
    char p[160], s[32];
    snprintf(p, sizeof p, "/sys/bus/usb/devices/%.60s/%.40s", dir, attr);
    FILE *f = fopen(p, "r");
    if (!f) return 0;
    int ok = fgets(s, sizeof s, f) != NULL;
    fclose(f);
    if (ok) *v = (unsigned)strtoul(s, NULL, hex ? 16 : 10);
    return ok;
}
static __attribute__((unused)) int usbin_submit(UsbDev *d, int out)
{
    UsbinUrb *u = out ? &d->urb_out : &d->urb_in;
    memset(u, 0, sizeof *u);
    u->type = 1;                           /* interrupt */
    u->endpoint = (uint8_t)(out ? d->ep_out : d->ep_in);
    u->buffer = out ? (void *)d->buf_out : (void *)d->buf_in;
    u->buffer_length = out ? 3 : (int)sizeof d->buf_in;
    return ioctl(d->fd, USBIN_SUBMITURB, u);
}
static __attribute__((unused)) void usbin_scan_xinput(void)
{
    DIR *dir = opendir("/sys/bus/usb/devices");
    if (!dir) return;
    struct dirent *e;
    while ((e = readdir(dir)) && usbin_free_slot()) {
        const char *colon = strchr(e->d_name, ':');                /* interfaces: "1-1:1.0" */
        if (!colon || strcmp(colon, ":1.0") != 0) continue;
        unsigned cls, sub, proto;
        if (!usbin_sysfs(e->d_name, "bInterfaceClass", &cls, 1) || cls != 0xff ||
            !usbin_sysfs(e->d_name, "bInterfaceSubClass", &sub, 1) || sub != 0x5d ||
            !usbin_sysfs(e->d_name, "bInterfaceProtocol", &proto, 1) || proto != 0x01) continue;
        char devname[32];
        snprintf(devname, sizeof devname, "%.*s", (int)(colon - e->d_name), e->d_name);
        int taken = 0;
        for (int i = 0; i < USBIN_MAX; i++) taken |= usbin_dev[i].kind == USBIN_XPAD_DEV && !strcmp(usbin_dev[i].sysname, devname);
        if (taken) continue;
        unsigned bus = (unsigned)atoi(devname), addr, vid = 0, pid = 0, ep_in = 0x81, ep_out = 0x01;
        if (!usbin_sysfs(devname, "devnum", &addr, 0) || !bus) continue;
        usbin_sysfs(devname, "busnum", &bus, 0);
        usbin_sysfs(devname, "idVendor", &vid, 1);
        usbin_sysfs(devname, "idProduct", &pid, 1);
        DIR *ed;                                                   /* its endpoints: ep_81, ep_02... */
        char ep_dir[140];
        snprintf(ep_dir, sizeof ep_dir, "/sys/bus/usb/devices/%.100s", e->d_name);
        if ((ed = opendir(ep_dir))) {
            struct dirent *f;
            while ((f = readdir(ed))) {
                unsigned a;
                if (strncmp(f->d_name, "ep_", 3) || sscanf(f->d_name + 3, "%x", &a) != 1) continue;
                if (a & 0x80) ep_in = a;
                else ep_out = a;
            }
            closedir(ed);
        }
        char node[64];
        snprintf(node, sizeof node, "/usr/ramfs/usbin-%u-%u", bus, addr);
        unlink(node);
        if (mknod(node, S_IFCHR | 0600, makedev(189, (bus - 1) * 128 + addr - 1)) != 0) {
            fprintf(stderr, "usb: XInput pad %s: mknod %s: %s\n", devname, node, strerror(errno));
            continue;
        }
        int fd = open(node, O_RDWR | O_CLOEXEC);
        unlink(node);                                              /* the open file is enough */
        unsigned ifc = 0;
        if (fd < 0 || ioctl(fd, USBIN_CLAIMINTERFACE, &ifc) != 0) {
            fprintf(stderr, "usb: XInput pad %s: %s\n", devname, strerror(errno));
            if (fd >= 0) close(fd);
            continue;
        }
        UsbDev *d = usbin_free_slot();
        memset(d, 0, sizeof *d);
        d->kind = USBIN_XPAD_DEV, d->fd = fd, d->node = -1, d->vid = vid, d->pid = pid;
        d->ep_in = (int)ep_in, d->ep_out = (int)ep_out;
        snprintf(d->sysname, sizeof d->sysname, "%s", devname);
        snprintf(d->name, sizeof d->name, "XInput pad");
        if (usbin_submit(d, 0) != 0) {
            fprintf(stderr, "usb: XInput pad %s: no reports: %s\n", devname, strerror(errno));
            close(fd);
            continue;
        }
        d->buf_out[0] = 0x01, d->buf_out[1] = 0x03, d->buf_out[2] = 0x06;   /* the ring: player 1 */
        d->out_busy = usbin_submit(d, 1) == 0;
        fprintf(stderr, "usb: XInput pad on %s (%04x:%04x, bus %u address %u)\n", devname, vid, pid, bus, addr);
    }
    closedir(dir);
}
/* a 360 report: 00 14, buttons (2 bytes), triggers, sticks (s16, up positive) */
static __attribute__((unused)) void usbin_xinput_report(UsbDev *d, const uint8_t *r, int n)
{
    if (n < 14 || r[0] != 0x00 || r[1] < 14) return;
    uint32_t h = 0;
    if (r[2] & 0x10) h |= UB_H1;                                   /* Start */
    if (r[2] & 0x20) h |= UB_H2;                                   /* Back */
    if (r[3] & 0x01) h |= UB_L;
    if (r[3] & 0x02) h |= UB_R;
    if (r[3] & 0x04) h |= UB_HOME;                                 /* Guide */
    if (r[3] & 0x10) h |= UB_Y;                                    /* A: bottom */
    if (r[3] & 0x20) h |= UB_B;                                    /* B: right */
    if (r[3] & 0x40) h |= UB_A;                                    /* X: left */
    if (r[3] & 0x80) h |= UB_X;                                    /* Y: top */
    d->held = h;
    d->hat[0] = (r[2] & 0x08 ? 1 : 0) - (r[2] & 0x04 ? 1 : 0);
    d->hat[1] = (r[2] & 0x02 ? 1 : 0) - (r[2] & 0x01 ? 1 : 0);
    int lx = (int16_t)(r[6] | r[7] << 8), ly = (int16_t)(r[8] | r[9] << 8);
    d->ax[0] = (lx + 32768) >> 8;
    d->ax[1] = (32767 - ly) >> 8;                                  /* down is high, as the Caanoo's */
}
static __attribute__((unused)) void usbin_poll_xinput(UsbDev *d)
{
    for (int i = 0; i < 8; i++) {
        void *got = NULL;
        if (ioctl(d->fd, USBIN_REAPURBNDELAY, &got) != 0) {
            if (errno == ENODEV || errno == ESHUTDOWN) d->gone = 1;
            return;
        }
        UsbinUrb *u = (UsbinUrb *)got;
        if (u == &d->urb_out) { d->out_busy = 0; continue; }
        if (u != &d->urb_in) continue;
        if (u->status == 0) usbin_xinput_report(d, d->buf_in, u->actual_length);
        else if (u->status == -ENODEV || u->status == -ESHUTDOWN || u->status == -EPROTO) { d->gone = 1; return; }
        if (usbin_submit(d, 0) != 0) { d->gone = 1; return; }
    }
}

/* ------------------------------------------------------------------ events */
static __attribute__((unused)) int usbin_ev_next(UsbDev *d, int frame, uint16_t *type, uint16_t *code, int32_t *value)
{
    if (!d->have) {
        ssize_t n = read(d->fd, d->ev, 16);
        if (n < 0 && errno == ENODEV) d->gone = 1;
        if (n != 16) return 0;
        d->have = 1;
    }
    if (usbin_testing) {
        int32_t when;
        memcpy(&when, d->ev, 4);
        if (when > frame) return 0;
    }
    *type = d->ev[8] | d->ev[9] << 8, *code = d->ev[10] | d->ev[11] << 8;
    memcpy(value, d->ev + 12, 4);
    d->have = 0;
    return 1;
}
static __attribute__((unused)) uint32_t usbin_key_bit(int code)
{
    switch (code) {
    case 103: return UB_UP;
    case 108: return UB_DOWN;
    case 105: return UB_LEFT;
    case 106: return UB_RIGHT;
    case 28: case 96: return usbin_enter;   /* Enter */
    case 14: return usbin_back;             /* Backspace */
    case 1: return UB_HOME;                 /* Esc */
    case 31: return UB_X;                   /* S: top */
    case 30: return UB_A;                   /* A: left */
    case 45: return UB_B;                   /* X: right */
    case 44: return UB_Y;                   /* Z: bottom */
    case 16: case 104: return UB_L;         /* Q, PgUp */
    case 17: case 109: return UB_R;         /* W, PgDn */
    case 57: return UB_H1;                  /* Space: Start */
    case 54: return UB_H2;                  /* Right Shift: Select */
    }
    return 0;
}
static __attribute__((unused)) void usbin_poll_evdev(UsbDev *d, int frame)
{
    uint16_t type, code;
    int32_t value;
    while (usbin_ev_next(d, frame, &type, &code, &value)) {
        if (d->kind == USBIN_KBD_DEV) {
            uint32_t b = type == 1 ? usbin_key_bit(code) : 0;
            if (b) d->held = value ? d->held | b : d->held & ~b;
            continue;
        }
        if (type == 1 && code >= 0x120 && code < 0x140) {
            int i = code - 0x120;
            if (value) d->raw_down |= 1u << i;
            else d->raw_down &= ~(1u << i);
            if (value == 1 && usbin_learning) usbin_learned = i, usbin_learn_pad = (int)(d - usbin_dev);
        } else if (type == 3) {
            if (code < 2) d->ax[code] = (int)((value - d->amin[code]) * 255LL / (d->amax[code] - d->amin[code]));
            else if (code == 16 || code == 17) d->hat[code - 16] = value < 0 ? -1 : value > 0;
        }
    }
    if (d->kind == USBIN_PAD_DEV) {
        d->held = 0;
        for (int i = 0; i < USBIN_NBTN; i++)
            if (d->raw_down >> i & 1) d->held |= d->bmap[i];
    }
}
/* the stick: latch past 80 / 176, let go back inside 100-156 (as the Caanoo's) */
static __attribute__((unused)) uint32_t usbin_axis(int v, uint32_t old, uint32_t lo, uint32_t hi)
{
    if (v < 80) return lo;
    if (v > 176) return hi;
    if (v >= 100 && v <= 156) return 0;
    return old & (lo | hi);
}

/* ------------------------------------------------------------------ the app's side */
static __attribute__((unused)) void usbin_init(int testing, int keyboards)
{
    usbin_testing = testing, usbin_keyboards = keyboards;
    const char *k = getenv("USBIN_KBD"), *p = getenv("USBIN_PAD");
    int fd;
    if (k && keyboards && (fd = open(k, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) >= 0)
        usbin_add_evdev(fd, -1, USBIN_KBD_DEV, "test keyboard", 0, 0);
    if (p && (fd = open(p, O_RDONLY | O_NONBLOCK | O_CLOEXEC)) >= 0)
        usbin_add_evdev(fd, -1, USBIN_PAD_DEV, "test pad", 0x1234, 0x5678);
}
static __attribute__((unused)) void usbin_enter_back(uint32_t enter, uint32_t back)
{
    usbin_enter = enter, usbin_back = back;
}
static __attribute__((unused)) uint32_t usbin_poll(int frame)
{
    if (!usbin_testing && --usbin_scan_in <= 0) usbin_scan_in = 30, usbin_scan_evdev(), usbin_scan_xinput();
    uint32_t all = 0;
    for (int i = 0; i < USBIN_MAX; i++) {
        UsbDev *d = &usbin_dev[i];
        if (!d->kind) continue;
        if (d->kind == USBIN_XPAD_DEV) usbin_poll_xinput(d);
        else usbin_poll_evdev(d, frame);
        if (d->gone) {
            fprintf(stderr, "usb: %s gone\n", d->name);
            if (d->kind == USBIN_XPAD_DEV) ioctl(d->fd, USBIN_DISCARDURB, &d->urb_in);
            close(d->fd);
            d->kind = 0;
            continue;
        }
        if (d->kind != USBIN_KBD_DEV) {
            d->stick_dirs = usbin_axis(d->ax[0], d->stick_dirs, UB_LEFT, UB_RIGHT) |
                            usbin_axis(d->ax[1], d->stick_dirs, UB_UP, UB_DOWN);
            all |= d->stick_dirs | (d->hat[0] < 0 ? UB_LEFT : 0) | (d->hat[0] > 0 ? UB_RIGHT : 0) |
                   (d->hat[1] < 0 ? UB_UP : 0) | (d->hat[1] > 0 ? UB_DOWN : 0);
            if (usbin_learning && d->kind == USBIN_PAD_DEV) continue;   /* its buttons are being learned */
        }
        all |= d->held;
    }
    return all;
}

/* learning a DirectInput pad's layout: usbin_learn_start(); for each of
   usbin_bnames' 9 (A, B, X, Y, L, R, HELP1, HELP2, HOME), take the next press with
   usbin_learn_take(); usbin_learn_save(the 9 indexes, -1 for skipped) */
static __attribute__((unused)) int usbin_dinput_pad(void)          /* the first DirectInput pad, or -1 */
{
    for (int i = 0; i < USBIN_MAX; i++)
        if (usbin_dev[i].kind == USBIN_PAD_DEV) return i;
    return -1;
}
static __attribute__((unused)) void usbin_learn_start(void) { usbin_learning = 1, usbin_learned = -1, usbin_learn_pad = -1; }
static __attribute__((unused)) int usbin_learn_take(void)          /* a button index pressed since the last call, or -1 */
{
    int b = usbin_learned;
    usbin_learned = -1;
    return b;
}
static __attribute__((unused)) int usbin_learn_save(const int idx[9])
{
    usbin_learning = 0;
    int p = usbin_learn_pad >= 0 && usbin_dev[usbin_learn_pad].kind == USBIN_PAD_DEV ? usbin_learn_pad : usbin_dinput_pad();
    if (p < 0) return 0;
    UsbDev *d = &usbin_dev[p];
    memset(d->bmap, 0, sizeof d->bmap);
    for (int i = 0; i < 9; i++)
        if (idx[i] >= 0 && idx[i] < USBIN_NBTN) d->bmap[idx[i]] |= usbin_bbits[i];
    int ok = usbin_save_map(d);
    fprintf(stderr, "usb: layout of %s (%04x:%04x) %s %s\n", d->name, d->vid, d->pid, ok ? "saved in" : "NOT saved in",
            usbin_pads_path());
    return ok;
}
static __attribute__((unused)) void usbin_learn_cancel(void) { usbin_learning = 0; }
#endif
