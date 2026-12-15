/* USB keyboards and pads (../../common/usbin.h), in their own file: it needs the
 * C library's headers, which rt.h's own definitions would clash with. */
#include "../../common/usbin.h"

void plat_usb_init(int testing) { usbin_init(testing, 1); }
unsigned plat_usb_poll(int frame) { return usbin_poll(frame); }
