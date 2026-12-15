/* usbin.h on the PC: an XInput (Xbox 360) report decoded, and a DirectInput
 * layout saved to usbpads.txt and read back, the other pads' lines kept.
 *   apps/common/test_usbin.sh */
#include "usbin.h"

static int bad;
static void check(int ok, const char *what)
{
    printf("%s %s\n", ok ? "ok  " : "FAIL", what);
    bad += !ok;
}
static uint32_t dirs(UsbDev *d)
{
    d->stick_dirs = usbin_axis(d->ax[0], 0, UB_LEFT, UB_RIGHT) | usbin_axis(d->ax[1], 0, UB_UP, UB_DOWN);
    return d->stick_dirs | (d->hat[0] < 0 ? UB_LEFT : 0) | (d->hat[0] > 0 ? UB_RIGHT : 0) |
           (d->hat[1] < 0 ? UB_UP : 0) | (d->hat[1] > 0 ? UB_DOWN : 0);
}

int main(int argc, char **argv)
{
    UsbDev d;
    memset(&d, 0, sizeof d);
    uint8_t r[20] = {0x00, 0x14};
    r[3] = 0x10 | 0x80 | 0x04;                    /* A, Y, Guide */
    r[2] = 0x01 | 0x10;                           /* D-pad up, Start */
    usbin_xinput_report(&d, r, 20);
    check(d.held == (UB_Y | UB_X | UB_HOME | UB_H1), "XInput: A bottom (Y), Y top (X), Guide HOME, Start HELP I");
    check(dirs(&d) == UB_UP, "XInput: the D-pad up");
    memset(r + 2, 0, 18);
    r[6] = 0xff, r[7] = 0x7f;                     /* left stick: right */
    r[8] = 0x00, r[9] = 0x80;                     /* and down (-32768) */
    usbin_xinput_report(&d, r, 20);
    check(d.held == 0 && dirs(&d) == (UB_RIGHT | UB_DOWN), "XInput: the left stick right and down");
    usbin_xinput_report(&d, (const uint8_t[]){0x01, 0x03, 0x02}, 3);   /* a ring status message */
    check(dirs(&d) == (UB_RIGHT | UB_DOWN), "XInput: other messages leave it alone");

    if (argc < 2) return 1;
    setenv("USBIN_PADS", argv[1], 1);
    FILE *f = fopen(argv[1], "w");
    fputs("aaaa:bbbb A=2 B=1  # another pad\n1234:5678 A=9\n", f);
    fclose(f);
    memset(&d, 0, sizeof d);
    d.kind = USBIN_PAD_DEV, d.vid = 0x1234, d.pid = 0x5678;
    snprintf(d.name, sizeof d.name, "Test Pad");
    check(usbin_load_map(&d) && d.bmap[8] == UB_A, "a layout read: button 9 is A");
    memset(d.bmap, 0, sizeof d.bmap);
    d.bmap[2] = UB_B, d.bmap[0] = UB_Y, d.bmap[12] = UB_HOME;
    check(usbin_save_map(&d), "saved");
    char text[256] = {0};
    f = fopen(argv[1], "r");
    size_t n = fread(text, 1, sizeof text - 1, f);
    fclose(f);
    text[n] = 0;
    check(!strcmp(text, "1234:5678 B=3 Y=1 HOME=13  # Test Pad\naaaa:bbbb A=2 B=1  # another pad\n"),
          "usbpads.txt: this pad's line first, the other pad's kept");
    memset(d.bmap, 0, sizeof d.bmap);
    check(usbin_load_map(&d) && d.bmap[2] == UB_B && d.bmap[0] == UB_Y && d.bmap[12] == UB_HOME && !d.bmap[8],
          "read back");
    printf("%s\n", bad ? "FAILED" : "ALL OK");
    return bad != 0;
}
