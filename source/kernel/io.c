/* io.c --- emulated I/O ports.
 *
 * HolyC programs may poke hardware with InU8/OutU8.  The ones that
 * matter on a PC are emulated: the PIT (0x40-0x43) and port 0x61 for
 * the PC speaker, the CMOS clock (0x70/0x71).  Other ports read 0xFF. */
#include "../tosrun.h"
#include "kernel.h"

#include "../host/host.h"

static U8 port61;
static U16 pit2_reload;
static int pit2_lohi;           /* next byte of a lo/hi write */
static U8 cmos_index;

static void speaker_update(void) {
  snd_set_period((port61 & 3) == 3 ? pit2_reload : 0);
}

I64 port_in(I64 port, I64 size) {
  (void)size;
  if (0x3C0 <= port && port <= 0x3DA) return vga_port_in(port);
  switch (port) {
    case 0x61: return port61;
    case 0x71: {
      CDateStruct ds;
      void NowDateTimeStruct(CDateStruct *ds);
      NowDateTimeStruct(&ds);
      I64 v;
      switch (cmos_index & 0x7F) {
        case 0: v = ds.sec; break;
        case 2: v = ds.min; break;
        case 4: v = ds.hour; break;
        case 6: v = ds.day_of_week + 1; break;
        case 7: v = ds.day_of_mon; break;
        case 8: v = ds.mon; break;
        case 9: v = ds.year % 100; break;
        case 0x0A: return 0;
        case 0x0B: return 6;      /* binary, 24 hour */
        default: return 0;
      }
      return v;
    }
  }
  return size == 1 ? 0xFF : size == 2 ? 0xFFFF : 0xFFFFFFFF;
}

void port_out(I64 port, I64 val, I64 size) {
  if (0x3C0 <= port && port <= 0x3DA) {          /* a wide one goes to the ports behind it, too */
    for (I64 i = 0; i < size; i++) vga_port_out(port + i, val >> 8 * i & 0xFF);
    return;
  }
  switch (port) {
    case 0x43:
      if ((val & 0xC0) == 0x80) pit2_lohi = 0;   /* channel 2 */
      break;
    case 0x42:
      if (!pit2_lohi) {
        pit2_reload = (pit2_reload & 0xFF00) | (val & 0xFF);
        pit2_lohi = 1;
      } else {
        pit2_reload = (pit2_reload & 0xFF) | (val & 0xFF) << 8;
        pit2_lohi = 0;
        speaker_update();
      }
      break;
    case 0x61:
      port61 = val;
      speaker_update();
      break;
    case 0x70:
      cmos_index = val;
      break;
  }
}
