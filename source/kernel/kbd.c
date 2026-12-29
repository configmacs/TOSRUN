/* kbd.c --- keyboard, mouse, the StdOut chain and raw text output:
 * Kernel/SerialDev/Keyboard.HC, Kernel/SerialDev/Mouse.HC,
 * Kernel/KeyDev.HC and Kernel/Display.HC.
 *
 * The host's input thread turns key presses into PC scan code set 1 bytes
 * (with 0xE0 prefixes) and mouse motion into absolute positions, and puts
 * them in two rings.  CPU 0 takes them out between tasks, as the PS/2
 * interrupt handlers would (host_irq_poll); from there on it is the
 * TempleOS code path: fifo, fifo2, KbdHndlr, scan_code_fifo and
 * KbdMsgsQue posting MSG_KEY_DOWN/UP to the focus task.
 *
 * Raw mode output (the boot console and the debugger) goes to the
 * one-bit VGA image the host shows before the window manager runs, and is
 * echoed to the host's stdout. */
#include "../tosrun.h"
#include "kernel.h"
#include "../host/host.h"
#include "../hc/hc.h"
#include <math.h>

void core_wake(CCPU *c);
CTask *User_hc(U8 *fmt, I64 argc, I64 *argv);
Bool Mute(Bool val);
Bool IsMute(void);
void Msg(I64 msg_code, I64 arg1, I64 arg2, I64 flags);

/* ------------------------------------------------------------ scan code tables */

static U8 NORMAL_KEY_SCAN_DECODE_TABLE[0x50] = {
    0, CH_ESC, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', CH_BACKSPACE, '\t',
    'q', 'w', 'e', 'r', 't', 'y', 'u', 'i', 'o', 'p', '[', ']', '\n', 0, 'a', 's',
    'd', 'f', 'g', 'h', 'j', 'k', 'l', ';', '\'', '`', 0, '\\', 'z', 'x', 'c', 'v',
    'b', 'n', 'm', ',', '.', '/', 0, '*', 0, CH_SPACE, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '-', 0, 0, 0, '+', 0};
static U8 SHIFT_KEY_SCAN_DECODE_TABLE[0x50] = {
    0, CH_SHIFT_ESC, '!', '@', '#', '$', '%', '^', '&', '*', '(', ')', '_', '+', CH_BACKSPACE, '\t',
    'Q', 'W', 'E', 'R', 'T', 'Y', 'U', 'I', 'O', 'P', '{', '}', '\n', 0, 'A', 'S',
    'D', 'F', 'G', 'H', 'J', 'K', 'L', ':', '"', '~', 0, '|', 'Z', 'X', 'C', 'V',
    'B', 'N', 'M', '<', '>', '?', 0, '*', 0, CH_SHIFT_SPACE, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '-', 0, 0, 0, '+', 0};
static U8 CTRL_KEY_SCAN_DECODE_TABLE[0x50] = {
    0, CH_ESC, '1', '2', '3', '4', '5', '6', '7', '8', '9', '0', '-', '=', CH_BACKSPACE, '\t',
    CH_CTRLQ, CH_CTRLW, CH_CTRLE, CH_CTRLR, CH_CTRLT, CH_CTRLY, CH_CTRLU, CH_CTRLI,
    CH_CTRLO, CH_CTRLP, '[', ']', '\n', 0, CH_CTRLA, CH_CTRLS,
    CH_CTRLD, CH_CTRLF, CH_CTRLG, CH_CTRLH, CH_CTRLJ, CH_CTRLK, CH_CTRLL, ';',
    '\'', '`', 0, '\\', CH_CTRLZ, CH_CTRLX, CH_CTRLC, CH_CTRLV,
    CH_CTRLB, CH_CTRLN, CH_CTRLM, ',', '.', '/', 0, '*', 0, CH_SPACE, 0, 0, 0, 0, 0, 0,
    0, 0, 0, 0, 0, 0, 0, 0, 0, 0, '-', 0, 0, 0, '+', 0};

/* E0-prefixed codes (0x80|code) to their plain twins. */
static U8 scan_code_map[0x100], num_lock_map[0x100];

static void scan_maps_init(void) {
  static const U8 hi[0x50] = {
      [0x1C] = SC_ENTER, [0x1D] = SC_CTRL, [0x35] = 0x35, [0x38] = SC_ALT,
      [0x47] = SC_HOME, [0x48] = SC_CURSOR_UP, [0x49] = SC_PAGE_UP, [0x4B] = SC_CURSOR_LEFT,
      [0x4D] = SC_CURSOR_RIGHT, [0x4F] = SC_END};
  for (int i = 0; i < 0x50; i++) scan_code_map[0x80 + i] = num_lock_map[0x80 + i] = hi[i];
  /* 0xDB (left GUI) is SC_GUI already; 0xDC is the right one. */
  static const U8 hi2[0x10] = {SC_CURSOR_DOWN, SC_PAGE_DOWN, SC_INS, SC_DELETE, 0, 0, 0, 0,
                               0, 0, 0, 0, SC_GUI, 0, 0, 0};
  for (int i = 0; i < 0x10; i++) scan_code_map[0xD0 + i] = num_lock_map[0xD0 + i] = hi2[i];
  scan_code_map[0x36] = SC_SHIFT;          /* right shift */
  static const U8 num[0x14] = {0, 0, 0, 0, 0, 0, 0, 8, 9, 10, 0, 5, 6, 7, 0, 2, 3, 4, 11, 0x34};
  for (int i = 0; i < 0x14; i++) num_lock_map[0x40 + i] = num[i];
}

I64 Char2ScanCode(I64 ch, I64 sc_flags) {
  I64 i;
  U8 *table;
  if (sc_flags) {
    table = NORMAL_KEY_SCAN_DECODE_TABLE;
    if (sc_flags & SCF_CTRL || ch < 26)
      table = CTRL_KEY_SCAN_DECODE_TABLE;
    else if (sc_flags & SCF_SHIFT || ('A' <= ch && ch <= 'Z')) {
      if (!(sc_flags & SCF_CAPS)) table = SHIFT_KEY_SCAN_DECODE_TABLE;
    } else {
      if (sc_flags & SCF_CAPS) table = SHIFT_KEY_SCAN_DECODE_TABLE;
    }
    for (i = 0; i < 0x50; i++)
      if (table[i] == ch) return i | sc_flags;
    return sc_flags;
  }
  for (i = 0; i < 0x50; i++)
    if (NORMAL_KEY_SCAN_DECODE_TABLE[i] == ch) return i;
  for (i = 0; i < 0x50; i++)
    if (SHIFT_KEY_SCAN_DECODE_TABLE[i] == ch) return i | SCF_SHIFT;
  for (i = 0; i < 0x50; i++)
    if (CTRL_KEY_SCAN_DECODE_TABLE[i] == ch) return i | SCF_CTRL;
  return 0;
}

U8 ScanCode2Char(I64 sc) {
  U8 *table = NORMAL_KEY_SCAN_DECODE_TABLE;
  if (sc & SCF_E0_PREFIX) return 0;
  if (sc & SCF_CTRL)
    table = CTRL_KEY_SCAN_DECODE_TABLE;
  else if (sc & SCF_SHIFT) {
    if (!(sc & SCF_CAPS)) table = SHIFT_KEY_SCAN_DECODE_TABLE;
  } else {
    if (sc & SCF_CAPS) table = SHIFT_KEY_SCAN_DECODE_TABLE;
  }
  sc &= 0x7F;
  if (sc >= 0x50) return 0;
  return table[sc];
}

U8 *Char2KeyName(I64 ch, Bool include_ctrl) {
  U8 buf[STR_LEN];
  I64 i;
  *buf = 0;
  if (ch <= CH_SPACE) {
    switch (ch) {
      case '\n': StrCpy(buf, (U8 *)"ENTER"); break;
      case CH_BACKSPACE: StrCpy(buf, (U8 *)"BACKSPACE"); break;
      case '\t': StrCpy(buf, (U8 *)"TAB"); break;
      case CH_ESC: StrCpy(buf, (U8 *)"ESC"); break;
      case CH_SHIFT_ESC: StrCpy(buf, (U8 *)"SHIFT_ESC"); break;
      case 0:
      case 29:
      case 30: *buf = 0; break;
      case CH_SHIFT_SPACE: StrCpy(buf, (U8 *)"SHIFT_SPACE"); break;
      case CH_SPACE: StrCpy(buf, (U8 *)"SPACE"); break;
      default:
        if (include_ctrl) StrCpy(buf, (U8 *)"CTRL ");
        buf[i = StrLen(buf)] = ch - 1 + 'a';
        buf[i + 1] = 0;
        break;
    }
  } else if (Bt(char_bmp_printable, ch)) {
    *buf = ch;
    buf[1] = 0;
  }
  return StrNew(buf, NULL);
}

U8 *ScanCode2KeyName(I64 sc) {
  I64 ch;
  U8 buf[STR_LEN], *st;
  *buf = 0;
  if (sc & SCF_CTRL) CatPrint(buf, (U8 *)"CTRL ");
  if (sc & SCF_ALT) CatPrint(buf, (U8 *)"ALT ");
  if (sc & SCF_SHIFT) CatPrint(buf, (U8 *)"SHIFT ");
  if (sc & SCF_NO_SHIFT) CatPrint(buf, (U8 *)"      ");
  if ((ch = ScanCode2Char(sc & 255))) {
    st = Char2KeyName(ch, FALSE);
    StrCpy(buf + StrLen(buf), st);
    Free(st);
  } else {
    static const struct { U8 sc; const char *name; } names[] = {
        {SC_BACKSPACE, "BACK"}, {SC_CAPS, "CAPS"}, {SC_NUM, "NUM"}, {SC_SCROLL, "SCROLL"},
        {SC_CURSOR_UP, "UP"}, {SC_CURSOR_DOWN, "DOWN"}, {SC_CURSOR_LEFT, "LEFT"},
        {SC_CURSOR_RIGHT, "RIGHT"}, {SC_PAGE_UP, "PAGE_UP"}, {SC_PAGE_DOWN, "PAGE_DOWN"},
        {SC_HOME, "HOME"}, {SC_END, "END"}, {SC_INS, "INS"}, {SC_DELETE, "DELETE"},
        {SC_F1, "F1"}, {SC_F2, "F2"}, {SC_F3, "F3"}, {SC_F4, "F4"}, {SC_F5, "F5"}, {SC_F6, "F6"},
        {SC_F7, "F7"}, {SC_F8, "F8"}, {SC_F9, "F9"}, {SC_F10, "F10"}, {SC_F11, "F11"},
        {SC_F12, "F12"}, {SC_GUI, "WINDOWS"}, {SC_PRTSCRN1, "PRTSCRN1"}, {SC_PRTSCRN2, "PRTSCRN2"}};
    for (size_t i = 0; i < ARRAY_LEN(names); i++)
      if (names[i].sc == (sc & 255)) {
        CatPrint(buf, (U8 *)names[i].name);
        break;
      }
  }
  return StrNew(buf, NULL);
}

void KbdLEDsSet(I64 sc) { (void)sc; }          /* the host keyboard has its own LEDs */
void KbdMsCmdAck_hc(I64 argc, I64 *argv) { (void)argc; (void)argv; }

void CtrlAltDel(I64 sc);

/* The Ctrl-Alt key callbacks are HolyC functions (kernel ones are thunks). */
static void KbdBuildSC(U8 raw_byte, Bool in_irq, U8 *_last_raw_byte, I64 *_last_sc) {
  I64 ch, sc_flags, sc, sc2, sc_raw, new_key_f;
  Bool set_LEDs = FALSE;
  if (raw_byte == 0xE0) {
    *_last_sc &= ~0x1FF;
    *_last_raw_byte = raw_byte;
    return;
  }
  sc = raw_byte;
  BEqu(&sc, SCf_E0_PREFIX, *_last_raw_byte == 0xE0);
  BEqu(&sc, SCf_KEY_UP, raw_byte & 0x80);
  *_last_raw_byte = raw_byte;

  sc_flags = (I64)(U32)*_last_sc & ~0x1FF;
  sc_raw = sc;

  if (sc_flags & SCF_NUM) {
    if ((sc2 = num_lock_map[sc & 0xFF])) sc = (sc & ~0xFF) | sc2;
  } else {
    if ((sc2 = scan_code_map[sc & 0xFF])) sc = (sc & ~0xFF) | sc2;
  }

  new_key_f = SCF_NEW_KEY;
  if (sc & SCF_KEY_UP)
    switch (sc & ~SCF_KEY_UP) {
      case SC_SHIFT: sc_flags &= ~SCF_SHIFT; break;
      case SC_CTRL: sc_flags &= ~SCF_CTRL; break;
      case SC_ALT: sc_flags &= ~SCF_ALT; break;
      case SC_DELETE: sc_flags &= ~SCF_DELETE; break;
      case SC_INS: sc_flags &= ~SCF_INS; break;
      case SC_CAPS: sc_flags ^= SCF_CAPS; set_LEDs = TRUE; break;
      case SC_NUM: sc_flags ^= SCF_NUM; set_LEDs = TRUE; break;
      case SC_SCROLL: sc_flags ^= SCF_SCROLL; set_LEDs = TRUE; break;
    }
  else
    switch (sc) {
      case SC_SHIFT: if (Bts(&sc_flags, SCf_SHIFT)) new_key_f = 0; break;
      case SC_CTRL: if (Bts(&sc_flags, SCf_CTRL)) new_key_f = 0; break;
      case SC_ALT: if (Bts(&sc_flags, SCf_ALT)) new_key_f = 0; break;
      case SC_DELETE: sc_flags |= SCF_DELETE; break;
      case SC_INS: sc_flags |= SCF_INS; break;
    }

  sc_flags |= new_key_f;
  sc = sc_flags | sc | (sc_flags | sc_raw) << 32;
  if (sc_flags & SCF_CTRL && sc_flags & SCF_ALT) {
    if (!(sc & SCF_KEY_UP)) {
      if ((sc & 255) == SC_DELETE && !(sc_flags & SCF_SHIFT))
        CtrlAltDel(sc);
      else {
        if ((sc & 255) == SC_ESC)
          ch = 't';
        else if ((sc & 255) == SC_TAB)
          ch = 'n';
        else
          ch = ScanCode2Char(sc & 255);
        if ('a' <= ch && ch <= 'z') {
          sc &= ~(SCF_NEW_KEY | (I64)SCF_NEW_KEY << 32);
          ch -= 'a';
          kbd.last_down_scan_code = sc;
          void **cbs = keydev.fp_ctrl_alt_cbs;
          U8 **ns = keydev.ctrl_alt_no_shift_descs, **ss = keydev.ctrl_alt_shift_descs;
          /* Same grouping as the HolyC: (a && b && (c && d)) || (e && f). */
          if ((cbs[ch] && Bt(&keydev.ctrl_alt_in_irq_flags, ch) == in_irq &&
               (!(sc_flags & SCF_SHIFT) && ns[ch])) ||
              (sc_flags & SCF_SHIFT && ss[ch]))
            if (cbs[ch]) hc_call1(cbs[ch], sc);
        }
      }
    }
  }
  if (set_LEDs && !in_irq) KbdLEDsSet(sc);
  *_last_sc = sc;
}

static I64 irq_ret_addr;      /* where keydev.ctrl_alt_ret_addr points */

/* IRQKbd + KbdPktRead for one byte from the host. */
static void kbd_irq(U8 raw_byte) {
  static U8 last_raw_byte;
  static I64 last_sc;
  kbd.irqs_working = TRUE;
  if (ms_hard.install_in_progress) {
    kbd.rst = TRUE;
    return;
  }
  keydev.ctrl_alt_ret_addr = (I64 **)&irq_ret_addr;   /* set by irq.c in an interrupt, else 0 */
  if (GetTSC() > kbd.timestamp + (cnts.time_stamp_freq >> 3)) FifoU8Flush(kbd.fifo);
  kbd.timestamp = GetTSC();
  KbdBuildSC(raw_byte, TRUE, &last_raw_byte, &last_sc);
  if (!FifoU8Cnt(kbd.fifo)) {
    FifoU8Ins(kbd.fifo, raw_byte);
    if (raw_byte != 0xE0) {
      while (FifoU8Rem(kbd.fifo, &raw_byte)) FifoU8Ins(kbd.fifo2, raw_byte);
    }
  } else {
    FifoU8Ins(kbd.fifo, raw_byte);
    while (FifoU8Rem(kbd.fifo, &raw_byte)) FifoU8Ins(kbd.fifo2, raw_byte);
  }
}

void KbdInit(void) {}

void KbdHndlr(void) {
  static U8 last_raw_byte;
  U8 raw_byte = 0;
  FifoU8Rem(kbd.fifo2, &raw_byte);
  KbdBuildSC(raw_byte, FALSE, &last_raw_byte, &kbd.scan_code);
  if (raw_byte == 0xE0) {
    FifoU8Rem(kbd.fifo2, &raw_byte);
    KbdBuildSC(raw_byte, FALSE, &last_raw_byte, &kbd.scan_code);
  }
  if (Btr(&kbd.scan_code, SCf_NEW_KEY)) {
    kbd.new_key_timestamp = kbd.timestamp;
    Btr(&kbd.scan_code, 32 + SCf_NEW_KEY);
    FifoI64Ins(kbd.scan_code_fifo, kbd.scan_code);
    kbd.cnt++;
    if (!(kbd.scan_code & SCF_KEY_UP)) {
      kbd.last_down_scan_code = kbd.scan_code;
      Bts(kbd.down_bitmap, kbd.scan_code & 0xFF);
      Bts(kbd.down_bitmap2, kbd.scan_code >> 32 & 0xFF);
    } else {
      Btr(kbd.down_bitmap, kbd.scan_code & 0xFF);
      Btr(kbd.down_bitmap2, kbd.scan_code >> 32 & 0xFF);
    }
  }
}

I64 KbdMsgsQue(void) {
  I64 arg1, arg2, msg_code = MSG_NULL;
  CTask *task_focus;
  if ((task_focus = sys_focus_task)) {
    while (FifoI64Rem(kbd.scan_code_fifo, &arg2)) {
      arg1 = ScanCode2Char(arg2);
      if (arg2 & SCF_KEY_UP) {
        TaskMsg(task_focus, NULL, MSG_KEY_UP, arg1, arg2, 0);
        msg_code = MSG_KEY_UP;
      } else {
        TaskMsg(task_focus, NULL, MSG_KEY_DOWN, arg1, arg2, 0);
        msg_code = MSG_KEY_DOWN;
      }
    }
  }
  return msg_code;
}

I64 KbdMsEvtTime(void) {
  if (ms_hard.timestamp > kbd.timestamp) return ms_hard.timestamp;
  return kbd.new_key_timestamp;
}

/* ------------------------------------------------------------ mouse */

void GridInit(void) {
  ms_grid.x = ms_grid.y = ms_grid.z = 8;
  ms_grid.x_offset = ms_grid.y_offset = ms_grid.z_offset = 0;
  ms_grid.x_speed = ms_grid.y_speed = ms_grid.z_speed = 1;
  ms_grid.show = ms_grid.snap = ms_grid.coord = FALSE;
}

void MsUpdate(I64 x, I64 y, I64 z, Bool l, Bool r) {
  ms.presnap.x = (I64)(ms.scale.x * x) + ms.offset.x;
  ms.presnap.y = (I64)(ms.scale.y * y) + ms.offset.y;
  ms.presnap.z = (I64)(ms.scale.z * z) + ms.offset.z;
  if (ms_grid.snap) {
    ms.pos.x = (I64)(trunc(ms.presnap.x / ms_grid.x) * ms_grid.x + ms_grid.x_offset);
    ms.pos.y = (I64)(trunc(ms.presnap.y / ms_grid.y) * ms_grid.y + ms_grid.y_offset);
    ms.pos.z = (I64)(trunc(ms.presnap.z / ms_grid.z) * ms_grid.z + ms_grid.z_offset);
  } else {
    ms.pos.x = ms.presnap.x;
    ms.pos.y = ms.presnap.y;
    ms.pos.z = ms.presnap.z;
  }
  I64 x0, y0, x1, y1;                           /* 0, 0, GR_WIDTH, GR_HEIGHT, or more if more shows */
  view_span(&x0, &y0, &x1, &y1);
  ms.pos.x = ClampI64(ms.pos.x, x0, x1 - 1);
  ms.pos.y = ClampI64(ms.pos.y, y0, y1 - 1);
  ms.pos_text.x = ms.pos.x >> 3;
  ms.pos_text.y = ms.pos.y >> 3;
  ms.lb = l;
  ms.rb = r;
  LBEqu(&kbd.scan_code, SCf_MS_L_DOWN, ms.lb);
  LBEqu(&kbd.scan_code, SCf_MS_R_DOWN, ms.rb);
}

static void MsHardSpeedSet(void) {
  I64 dx = ms_hard_last.pos.x - ms_hard.pos.x, dy = ms_hard_last.pos.y - ms_hard.pos.y, dd, tmp;
  if ((dd = dx * dx + dy * dy) && (tmp = ms_hard.timestamp - ms_hard_last.timestamp))
    ms_hard.speed = sqrt((F64)dd) * cnts.time_stamp_freq / tmp;
  ms_hard_last.timestamp = ms_hard.timestamp;
}

static void MsHardSetPre(void) {
  I64 old_timestamp = ms_hard_last.timestamp;
  memcpy(&ms_hard_last, &ms_hard, sizeof(CMsHardStateGlbls));
  ms_hard_last.timestamp = old_timestamp;
}

static void MsHardSetPost(void) {
  I64 i;
  ms_hard.pos.x = (I64)(ms_hard.prescale.x * ms_hard.scale.x * ms_grid.x_speed);
  ms_hard.pos.y = (I64)(ms_hard.prescale.y * ms_hard.scale.y * ms_grid.y_speed);
  ms_hard.pos.z = (I64)(ms_hard.prescale.z * ms_hard.scale.z * ms_grid.z_speed);

  I64 x0, y0, x1, y1;
  view_span(&x0, &y0, &x1, &y1);
  i = (I64)(trunc(ms.scale.x * ms_hard.pos.x / ms_grid.x) * ms_grid.x + ms.offset.x);
  if (i < x0)
    ms.offset.x += x0 - i;
  else if (i >= x1)
    ms.offset.x += x1 - 1 - i;

  i = (I64)(trunc(ms.scale.y * ms_hard.pos.y / ms_grid.y) * ms_grid.y + ms.offset.y);
  if (i < y0)
    ms.offset.y += y0 - i;
  else if (i >= y1)
    ms.offset.y += y1 - 1 - i;

  if (ms_hard.pos.x != ms_hard_last.pos.x || ms_hard.pos.y != ms_hard_last.pos.y ||
      ms_hard.pos.z != ms_hard_last.pos.z) {
    ms_hard.evt = TRUE;
    MsHardSpeedSet();
  } else
    for (i = 0; i < 5; i++)
      if (ms_hard.bttns[i] != ms_hard_last.bttns[i]) {
        ms_hard.evt = TRUE;
        break;
      }
}

void MsHardSet(I64 x, I64 y, I64 z, I64 l, I64 r) {
  ms_hard.timestamp = GetTSC();
  MsHardSetPre();
  ms_hard.prescale.x = (I64)(x / ms_hard.scale.x / ms_grid.x_speed);
  ms_hard.prescale.y = (I64)(y / ms_hard.scale.y / ms_grid.y_speed);
  ms_hard.prescale.z = (I64)(z / ms_hard.scale.z / ms_grid.z_speed);
  ms_hard.bttns[0] = l;
  ms_hard.bttns[1] = r;
  MsHardSetPost();
}

void MsSet(I64 x, I64 y, I64 z, I64 l, I64 r) {
  I64 x0, y0, x1, y1;
  view_span(&x0, &y0, &x1, &y1);
  if (!(x0 <= x && x < x1)) x = ms.pos.x;
  if (!(y0 <= y && y < y1)) y = ms.pos.y;
  if (z == I64_MAX) z = ms.pos.z;
  if (!(FALSE <= l && l <= TRUE)) l = ms.lb;
  if (!(FALSE <= r && r <= TRUE)) r = ms.rb;
  x = (I64)((x - ms.offset.x) / ms.scale.x);
  y = (I64)((y - ms.offset.y) / ms.scale.y);
  z = (I64)((z - ms.offset.z) / ms.scale.z);
  MsUpdate(x, y, z, l, r);
  MsHardSet(x, y, z, l, r);
}

void MsInit(void) {
  memset(&ms, 0, sizeof(CMsStateGlbls));
  memset(&ms_last, 0, sizeof(CMsStateGlbls));
  ms.offset.x = ms.offset.y = ms.offset.z = 0;
  ms.scale.x = ms.scale.y = ms.scale.z = 1.0;
  ms.pos_text.x = ms.pos_text.y = ms.pos_text.z = 0;
  ms.has_wheel = FALSE;
  ms.show = TRUE;
  ms.speed = 0;
  ms.timestamp = GetTSC();
  ms.dbl_time = 0.350;
  GridInit();
}

void KbdMsRst(void) {
  FifoU8Flush(kbd.fifo2);
  FifoU8Flush(ms_hard.fifo2);
  FifoI64Flush(kbd.scan_code_fifo);
  kbd.scan_code = 0;
  kbd.rst = FALSE;
}

/* The host mouse: a wheel and three buttons, absolute positions. */
Bool MsHardDrvrInstall(I64 dummy) {
  (void)dummy;
  ms_hard.install_in_progress = TRUE;
  ms_hard.installed = ms_hard.irqs_working = FALSE;
  for (int i = 0; i < 5; i++) ms_hard.bttns[i] = 0;
  ms_hard.has_wheel = TRUE;
  ms_hard.has_ext_bttns = FALSE;
  ms_hard.pkt_size = 4;
  KbdMsRst();
  ms_hard.install_attempts++;
  ms_hard.installed = ms_hard.evt = TRUE;
  ms_hard.irqs_working = TRUE;
  ms_hard.install_in_progress = FALSE;
  return ms_hard.installed;
}

void KbdMsInit(void) {
  memset(&kbd, 0, sizeof(CKbdStateGlbls));
  kbd.fifo = FifoU8New(8, adam_task);
  kbd.fifo2 = FifoU8New(0x1000, adam_task);
  kbd.scan_code_fifo = FifoI64New(0x1000, adam_task);
  kbd.irqs_working = FALSE;
  memset(&ms_hard, 0, sizeof(CMsHardStateGlbls));
  ms_hard.fifo = FifoU8New(8, adam_task);
  ms_hard.fifo2 = FifoU8New(0x1000, adam_task);
  ms_hard.scale.x = 0.5;
  ms_hard.scale.y = 0.5;
  ms_hard.scale.z = 1.0;
  ms_hard.prescale.x = (I64)(GR_WIDTH / ms_hard.scale.x / 2.0);
  ms_hard.prescale.y = (I64)(GR_HEIGHT / ms_hard.scale.y / 2.0);
  ms_hard.prescale.z = 0;
  ms_hard.pos.x = GR_WIDTH >> 1;
  ms_hard.pos.y = GR_HEIGHT >> 1;
  memcpy(&ms_hard_last, &ms_hard, sizeof(CMsHardStateGlbls));
}

/* ------------------------------------------------------------ host input */

/* Rings: the window, Emacs, a key script and other TOSRUN commands write,
 * one at a time (host_in_lock); CPU 0 reads. */
#define RING 4096
static U8 kbd_ring[RING];
static I64 kbd_in, kbd_out;
typedef struct { I32 x, y, z, bttns; } MsEvt;
static MsEvt ms_ring[RING];
static I64 ms_in, ms_out;

static U8 host_in_lock;
static MsEvt host_ms = {GR_WIDTH / 2, GR_HEIGHT / 2, 0, 0};    /* the host's mouse */

static void kbd_bytes(const U8 *b, I64 n) {
  I64 in = __atomic_load_n(&kbd_in, __ATOMIC_RELAXED);
  if (in + n - __atomic_load_n(&kbd_out, __ATOMIC_ACQUIRE) > RING) return;   /* full: drop, like a PS/2 overrun */
  for (I64 i = 0; i < n; i++) kbd_ring[(in + i) % RING] = b[i];
  __atomic_store_n(&kbd_in, in + n, __ATOMIC_RELEASE);
}

static void kbd_code(I64 sc, Bool up) {
  U8 b[2] = {0xE0, (U8)((sc & 0x7F) | (up ? 0x80 : 0))};
  kbd_bytes(sc & HK_E0 ? b : b + 1, sc & HK_E0 ? 2 : 1);
}

/* A PS/2 keyboard sends a key that is held again and again; KbdTypeMatic()
 * sets after how long, and how often.  TempleOS asks for 250 ms and 30 a
 * second, and its games are made for that, so it is done here, and not
 * left to the host, whose desktop may be set to twice as long.  Unlike
 * with that keyboard, a key that is held goes on when another one is
 * pressed; and Shift, Ctrl, Alt and the lock keys have no repeat. */
#define HELD_MAX 32
static struct { I64 sc; F64 next; } held[HELD_MAX];      /* next: in jiffies */
static int nheld;
static F64 rep_delay = 500, rep_every = 1000 / 10.9;     /* ms; a keyboard's own */

void KbdTypeMatic(U8 delay) {
  rep_delay = 250 * ((delay >> 5 & 3) + 1);
  rep_every = 1000 / 240.0 * (8 + (delay & 7)) * (1 << (delay >> 3 & 3));
}

void host_key(I64 sc, Bool up) {
  static const U8 pause[6] = {0xE1, 0x1D, 0x45, 0xE1, 0x9D, 0xC5};      /* make only */
  const I64 k = sc & 0x7F;
  spin_lock_bit(&host_in_lock, 0);
  if (sc == HK_PAUSE) {
    if (!up) kbd_bytes(pause, 6);
  } else {
    int i = 0;
    while (i < nheld && held[i].sc != sc) i++;
    if (up) {
      if (i < nheld) held[i] = held[--nheld];
    } else if (!memchr("\x1D\x2A\x36\x38\x3A\x45\x46", (int)k, 7) && i < HELD_MAX) {
      held[i].sc = sc;
      held[i].next = cnts.jiffies + rep_delay;
      if (i == nheld) nheld++;
    }
    kbd_code(sc, up);
  }
  spin_unlock_bit(&host_in_lock, 0);
  core_wake(&cpu_structs[0]);
}

void kbd_tick(void) {
  Bool any = FALSE;
  if (!__atomic_load_n(&nheld, __ATOMIC_ACQUIRE)) return;
  spin_lock_bit(&host_in_lock, 0);
  for (int i = 0; i < nheld; i++) {
    if (cnts.jiffies < held[i].next) continue;
    held[i].next += rep_every;
    if (held[i].next < cnts.jiffies) held[i].next = cnts.jiffies + rep_every;
    if (!any && host_irq_pending()) continue;            /* TempleOS is behind: don't pile them up */
    kbd_code(held[i].sc, FALSE);
    any = TRUE;
  }
  spin_unlock_bit(&host_in_lock, 0);
  if (any) core_wake(&cpu_structs[0]);
}

static void ms_put(void) {
  I64 in = __atomic_load_n(&ms_in, __ATOMIC_RELAXED);
  if (in - __atomic_load_n(&ms_out, __ATOMIC_ACQUIRE) < RING) {
    ms_ring[in % RING] = host_ms;
    __atomic_store_n(&ms_in, in + 1, __ATOMIC_RELEASE);
  }
  spin_unlock_bit(&host_in_lock, 0);
  core_wake(&cpu_structs[0]);
}

void host_ms_move(I64 x, I64 y) {
  HostView v = view_get();
  spin_lock_bit(&host_in_lock, 0);
  host_ms.x = (I32)ClampI64(x, v.x, v.x + v.w - 1);
  host_ms.y = (I32)ClampI64(y, v.y, v.y + v.h - 1);
  ms_put();
}

void host_ms_bttn(I64 mask, Bool down) {
  spin_lock_bit(&host_in_lock, 0);
  host_ms.bttns = (I32)(down ? host_ms.bttns | mask : host_ms.bttns & ~mask);
  ms_put();
}

void host_ms_wheel(I64 delta) {
  spin_lock_bit(&host_in_lock, 0);
  host_ms.z += (I32)delta;
  ms_put();
}

Bool host_irq_pending(void) {
  return __atomic_load_n(&kbd_in, __ATOMIC_ACQUIRE) != kbd_out ||
         __atomic_load_n(&ms_in, __ATOMIC_ACQUIRE) != ms_out;
}

/* IRQMsHard + MsHardHndlr for an absolute position: ms_hard is set so
 * that MsUpdate() puts the pointer at (x,y). */
static void ms_irq(MsEvt *e) {
  ms_hard.irqs_working = TRUE;
  if (ms_hard.install_in_progress || !ms_hard.installed) {
    kbd.rst = TRUE;
    return;
  }
  ms_hard.timestamp = GetTSC();
  MsHardSetPre();
  F64 x = (e->x - ms.offset.x) / ms.scale.x, y = (e->y - ms.offset.y) / ms.scale.y,
      z = (e->z - ms.offset.z) / ms.scale.z;
  ms_hard.prescale.x = (I64)(x / ms_hard.scale.x / ms_grid.x_speed);
  ms_hard.prescale.y = (I64)(y / ms_hard.scale.y / ms_grid.y_speed);
  ms_hard.prescale.z = (I64)(z / ms_hard.scale.z / ms_grid.z_speed);
  for (int i = 0; i < 5; i++) ms_hard.bttns[i] = e->bttns >> i & 1;
  MsHardSetPost();
}

static U8 irq_lock;

/* Pending host input, as interrupts on CPU 0 (between tasks). */
void host_irq_poll(void) {
  if (CPU_NUM || !host_irq_pending()) return;
  if (LBts(&irq_lock, 0)) return;
  const U32 csr = __builtin_ia32_stmxcsr();      /* Fstsw()'s flags are the running task's own */
  KTRY {
    I64 in = __atomic_load_n(&kbd_in, __ATOMIC_ACQUIRE);
    while (kbd_out != in) {
      U8 b = kbd_ring[kbd_out % RING];
      __atomic_store_n(&kbd_out, kbd_out + 1, __ATOMIC_RELEASE);
      kbd_irq(b);
    }
    in = __atomic_load_n(&ms_in, __ATOMIC_ACQUIRE);
    while (ms_out != in) {
      MsEvt e = ms_ring[ms_out % RING];
      __atomic_store_n(&ms_out, ms_out + 1, __ATOMIC_RELEASE);
      ms_irq(&e);
    }
  } KCATCH {                       /* a program's CtrlAltCBSet() function, say */
    LBtr(&irq_lock, 0);
    rethrow();
  } KEND
  __builtin_ia32_ldmxcsr(csr);
  LBtr(&irq_lock, 0);
}

void KbdMsHndlr(Bool poll_kbd, Bool poll_ms) {
  (void)poll_ms;
  if (ms_hard.install_in_progress) {
    Yield();
    return;
  }
  if (kbd.rst)
    KbdMsRst();
  else {
    if (poll_kbd) host_irq_poll();
    if (kbd.rst)
      KbdMsRst();
    else
      while (FifoU8Cnt(kbd.fifo2)) KbdHndlr();
  }
}

Bool desktop_ready(void) {
  CTask *t = sys_focus_task;
  return Bt(&sys_run_level, RLf_ADAM_SERVER) && TaskValidate(t) && Bt(&t->task_flags, TASKf_AWAITING_MSG);
}

/* ------------------------------------------------------------ raw output */

/* --tee: a copy of all TempleOS text output on the host's stdout, each
 * run of it headed by the task that printed it. */
#ifdef TOSRUN_RT
#define tosrun_tee FALSE
RT_WEAK(prog_out);              /* a program without graphics prints with a key device (rt/term.c) */
#define prog_out(t) (prog_out ? prog_out(t) : NULL)
#else
Bool tosrun_tee;
#endif
int tosrun_raw_echo = 1;        /* copy raw output to the host's stdout */

static void echo_char(U8 ch) {
  TextOut *o = prog_out(Fs);
  if (!tosrun_raw_echo || tosrun_tee) return;
#ifndef TOSRUN_RT
  if (o == &out_log) o = NULL;
#endif
  out_raw(o ? o : &out_std, ch);
}

/* The raw screen, in one bit per pixel. */
static U8 raw_image[GR_WIDTH * GR_HEIGHT / 8] __attribute__((aligned(64)));

/* It stays where and as large as it is.  But every program can write to
 * text: what stands there now is no place to write characters to. */
void text_right(void) {
  text.cols = RAW_COLS;
  text.rows = RAW_ROWS;
  text.vga_alias = vga_win();
  text.raw_scrn_image = raw_image;
  if (text.raw_col < 0) text.raw_col = 0;
}

/* The font to draw with.  A program may have set its own: that can be gone. */
U64 *font_now(void) {
  static U64 *good;                     /* outside of TempleOS's memory, where nothing goes away */
  if (text.font == good || in_mem((U64)text.font, 256 * FONT_HEIGHT)) return text.font;
  if (!mem_readable(text.font, 256 * FONT_HEIGHT)) text.font = sys_font_std;
  return good = text.font;
}

/* The characters on the raw screen, for scrn_text(). */
static U8 raw_chars[RAW_ROWS * RAW_COLS];
static U32 raw_frame;              /* vga_frames at the last one */

/* The raw screen's text, if that is what shows: the window manager has
 * drawn nothing since; else NULL. */
char *raw_text(void) {
  if (__atomic_load_n(&vga_frames, __ATOMIC_ACQUIRE) - __atomic_load_n(&raw_frame, __ATOMIC_ACQUIRE) > 1) return NULL;
  char *s = malloc(sizeof raw_chars * 3 + RAW_ROWS + 1);
  size_t n = 0, end = 0;
  for (int y = 0; s && y < RAW_ROWS; y++) {
    size_t keep = n;
    for (int x = 0; x < RAW_COLS; x++) {
      U8 ch = raw_chars[y * RAW_COLS + x];
      n += utf8_cell(ch, s + n);
      if (ch > ' ') keep = n;
    }
    if (keep > n) keep = n;
    n = keep;
    s[n++] = '\n';
    if (n > 1 && s[n - 2] != '\n') end = n;
  }
  if (s) s[end] = 0;
  return s;
}

static void raw_put(I64 ch) {
  I64 i, row, col;
  text_right();
  if (!(text.raw_flags & RWF_SHOW_DOLLAR)) {
    if (ch == '$') {
      if (text.raw_flags & RWF_IN_DOLLAR) {
        text.raw_flags &= ~RWF_IN_DOLLAR;
        if (!(text.raw_flags & RWF_LAST_DOLLAR)) {
          text.raw_flags &= ~RWF_LAST_DOLLAR;
          return;
        }
      } else {
        text.raw_flags |= RWF_IN_DOLLAR | RWF_LAST_DOLLAR;
        return;
      }
    }
    text.raw_flags &= ~RWF_LAST_DOLLAR;
    if (text.raw_flags & RWF_IN_DOLLAR) return;
  }
  if (ch == '\t') {
    raw_put(CH_SPACE);
    for (i = 0; i < 8 && text.raw_col & 7; i++) raw_put(CH_SPACE);
  } else if (ch == CH_BACKSPACE) {
    text.raw_col--;                     /* not before the start, unlike in TempleOS */
    raw_put(CH_SPACE);
    text.raw_col--;
    echo_char(CH_BACKSPACE);
  } else if (ch == '\n') {
    I64 save = tosrun_raw_echo;
    tosrun_raw_echo = 0;
    raw_put(CH_SPACE);
    for (i = 0; i < RAW_COLS && text.raw_col % RAW_COLS; i++) raw_put(CH_SPACE);
    tosrun_raw_echo = save;
    echo_char('\n');
  } else if (Bt(char_bmp_displayable, ch & 255)) {
    const I64 at = MaxI64(text.raw_col, 0);        /* another CPU may set it now */
    row = at / RAW_COLS % RAW_ROWS;
    col = at % RAW_COLS;
    if (text.raw_flags & RWF_SCROLL && at && !row && !col) {
      memmove(raw_image, raw_image + (GR_WIDTH * FONT_HEIGHT >> 3), GR_WIDTH * (GR_HEIGHT - FONT_HEIGHT) >> 3);
      memset(raw_image + (GR_WIDTH * (GR_HEIGHT - FONT_HEIGHT) >> 3), 0, GR_WIDTH * FONT_HEIGHT >> 3);
      vga_raw_all(raw_image);
      memmove(raw_chars, raw_chars + RAW_COLS, sizeof raw_chars - RAW_COLS);
      memset(raw_chars + sizeof raw_chars - RAW_COLS, 0, RAW_COLS);
      text.raw_col -= RAW_COLS;
      row = RAW_ROWS - 1;
    }
    I64 off = col + (row * GR_WIDTH * FONT_HEIGHT >> 3);
    U8 *ptr = raw_image + off, *ptr2 = (U8 *)&font_now()[ch & 255];
    for (i = 0; i < FONT_HEIGHT; i++) {
      *ptr = rev_bits_table[*ptr2++];
      ptr += GR_WIDTH >> 3;
    }
    vga_raw_cell(raw_image, row, col);
    raw_chars[row * RAW_COLS + col] = (U8)ch;
    __atomic_store_n(&raw_frame, vga_frames, __ATOMIC_RELEASE);
    text.raw_col++;
    echo_char(ch);
  }
}

static U8 raw_lock;

void RawPutChar(I64 ch) {
  spin_lock_bit(&raw_lock, 0);
  raw_put(ch);
  spin_unlock_bit(&raw_lock, 0);
}

void VGAFlush(void) { LBts(&sys_semas[SEMA_FLUSH_VGA_IMAGE], 0); }

/* ------------------------------------------------------------ StdOut chain */

/* The device after k, whose function has just run and may have removed it
 * (KeyDevRem()) or waited while another task did. */
static CKeyDevEntry *keydev_after(CKeyDevEntry *k, CKeyDevEntry *next) {
  CKeyDevEntry *head = &keydev.put_key_head;
  for (CKeyDevEntry *i = head->next; i != head; i = i->next)
    if (i == k) return k->next;
  for (CKeyDevEntry *i = head->next; i != head; i = i->next)
    if (i == next) return next;
  return head;
}

void PutKey(I64 ch, I64 sc) {
  CKeyDevEntry *tmpk;
  if (ch || sc) {
    tmpk = keydev.put_key_head.next;
    if (!Bt(&Fs->display_flags, DISPLAYf_SILENT)) {
      if (kbd.scan_code & SCF_SCROLL && sys_focus_task == Fs)
        while (kbd.scan_code & SCF_SCROLL) Yield();   /* wait on SCROLL LOCK */
      while (tmpk != &keydev.put_key_head) {
        CKeyDevEntry *next = tmpk->next;
        if ((!(sc & SCF_KEY_DESC) || tmpk->flags & KDF_HAS_DESCS) && tmpk->put_key && (U8)hc_call2(tmpk->put_key, ch, sc))
          break;
        tmpk = keydev_after(tmpk, next);
      }
    }
  }
}

void SleepUntil(I64 wake_jiffy);

/* The text of a terminal, for the host.  In raw mode raw_put() does it. */
static void text_out(const U8 *s, I64 n) {
  TextOut *o = IsRaw() ? NULL : prog_out(Fs);
  if (!o) return;
  while (o->full && o->full(o)) SleepUntil(cnts.jiffies + 2);      /* its reader is slow: this task waits */
  out_text(o, s, n);
}

static void tee(const U8 *s, I64 n) {
  static CTask *last;
  static U8 lock;
  if (Bt(&Fs->display_flags, DISPLAYf_SILENT)) return;
  spin_lock_bit(&lock, 0);
  if (Fs != last) {
    std_write("\n[", 2);
    std_write((char *)Fs->task_name, strlen((char *)Fs->task_name));
    std_write("] ", 2);
    last = Fs;
  }
  std_write((const char *)s, (size_t)n);
  spin_unlock_bit(&lock, 0);
}

/* Text reaches a task's document three ways: PutS() and PutChars(),
 * through the key devices, and DocPrint() (DocPutS()) straight into it.
 * The first two are copied to stdout here; DocPutS() calls
 * TosrunDocPutS() (adam_patch.c), unless it runs inside one of them (a
 * DolDoc command that PutS() gives a character at a time ends in
 * DocPrint()).  Inside is: one of this task's PutS()/PutChars() frames
 * that are giving text to the key devices, listed here, is in its caller
 * chain.  The list is shared by all CPUs, since a key device can yield
 * to another task that prints too.  A frame leaves the list when its
 * call ends, when a throw lands above it (doc_out_unwound()) and when its
 * task is freed (doc_out_task_gone()): its stack is used again. */
#define DOC_OUT_SLOTS 64
typedef struct DocOutSlot { CTask *task; void *frame; } DocOutSlot;
static DocOutSlot doc_out[DOC_OUT_SLOTS];

static I64 doc_out_begin(void *frame) {
  for (I64 i = 0; i < DOC_OUT_SLOTS; i++) {
    void *expect = NULL;
    if (__atomic_compare_exchange_n(&doc_out[i].frame, &expect, frame, FALSE, __ATOMIC_ACQ_REL,
                                    __ATOMIC_RELAXED)) {
      __atomic_store_n(&doc_out[i].task, Fs, __ATOMIC_RELEASE);
      return i;
    }
  }
  return -1;
}

static void doc_out_free(I64 i) {
  __atomic_store_n(&doc_out[i].task, NULL, __ATOMIC_RELAXED);
  __atomic_store_n(&doc_out[i].frame, NULL, __ATOMIC_RELEASE);
}

static void doc_out_end(I64 slot) {
  if (slot >= 0 && __atomic_load_n(&doc_out[slot].task, __ATOMIC_ACQUIRE) == Fs) doc_out_free(slot);
}

static Bool chain_has(void **fp, void *frame) {
  for (int n = 0; n < 512 && fp; n++) {
    if ((void *)fp == frame) return TRUE;
    void **up = (void **)*fp;
    if (up <= fp) break;
    fp = up;
  }
  return FALSE;
}

/* Slot i is the running task's. */
static Bool doc_out_mine(I64 i) {
  return __atomic_load_n(&doc_out[i].frame, __ATOMIC_ACQUIRE) &&
         __atomic_load_n(&doc_out[i].task, __ATOMIC_ACQUIRE) == Fs;
}

static Bool in_doc_out(void) {
  for (I64 i = 0; i < DOC_OUT_SLOTS; i++)
    if (doc_out_mine(i) && chain_has(__builtin_frame_address(0), doc_out[i].frame)) return TRUE;
  return FALSE;
}

Bool rbp_chain_has(void *fp, void *frame) { return chain_has(fp, frame); }

/* except.c: a throw is about to land in the frame at rbp. */
void doc_out_unwound(void *rbp) {
  for (I64 i = 0; i < DOC_OUT_SLOTS; i++)
    if (doc_out_mine(i) && !chain_has(rbp, doc_out[i].frame)) doc_out_free(i);
}

/* sched.c: TaskDel(). */
void doc_out_task_gone(CTask *task) {
  for (I64 i = 0; i < DOC_OUT_SLOTS; i++)
    if (__atomic_load_n(&doc_out[i].task, __ATOMIC_ACQUIRE) == task) doc_out_free(i);
}

#define DOC_OUT_BEGIN I64 doc_out_slot = doc_out_begin(__builtin_frame_address(0))
#define DOC_OUT_END doc_out_end(doc_out_slot)

void TosrunDocPutS(CDoc *doc, U8 *st) {
  if (!st || !Fs || in_doc_out()) return;
  if (!doc) doc = Fs->put_doc;
  if (!doc || doc != Fs->put_doc) return;
  if (tosrun_tee)
    tee(st, (I64)strlen((const char *)st));
  else
    text_out(st, (I64)strlen((const char *)st));
}

/* DocInsDoc() (Type(), for one) copies a document's entries into
 * another: as text, through TosrunDocPutS(). */
void TosrunDocInsDoc(CDoc *doc, CDoc *doc2) {
  if (!doc2 || !Fs) return;
  if (!doc) doc = Fs->put_doc;
  if (!doc || doc != Fs->put_doc || !(tosrun_tee || prog_out(Fs))) return;
  RT_NEED_HC("DocSave");
  I64 size = 0, argv[2] = {(I64)doc2, (I64)&size};
  U8 *st = (U8 *)k_call_ext_str((U8 *)"DocSave", 2, argv);
  if (!st) return;
  TosrunDocPutS(doc, st);  /* the text: binary data follow its zero */
  Free(st);
}

OWN_FRAME void PutChars(U64 ch) {
  U8 b[8];
  I64 n = 0;
  for (U64 c = ch; c && n < 8; c >>= 8) b[n++] = c & 255;
  if (tosrun_tee)
    tee(b, n);
  else if (!Bt(&Fs->display_flags, DISPLAYf_SILENT))
    text_out(b, n);
  DOC_OUT_BEGIN;
  while (ch) {
    PutKey(ch & 255, 0);
    ch >>= 8;
  }
  DOC_OUT_END;
}

OWN_FRAME void PutS(const U8 *st) {
  I64 ch;
  const U8 *ptr;
  Bool cont = TRUE;
  if (!st) return;
  if (tosrun_tee)
    tee(st, (I64)strlen((const char *)st));
  else if (!Bt(&Fs->display_flags, DISPLAYf_SILENT))
    text_out(st, (I64)strlen((const char *)st));
  CKeyDevEntry *tmpk = keydev.put_key_head.next;
  if (!Bt(&Fs->display_flags, DISPLAYf_SILENT)) {
    if (kbd.scan_code & SCF_SCROLL && sys_focus_task == Fs)
      while (kbd.scan_code & SCF_SCROLL) Yield();
    DOC_OUT_BEGIN;
    while (cont && tmpk != &keydev.put_key_head) {
      CKeyDevEntry *next = tmpk->next;
      if (tmpk->put_s) {
        if ((U8)hc_call1(tmpk->put_s, (I64)st)) break;
      } else if (tmpk->put_key) {
        ptr = st;
        while ((ch = *ptr++))
          if ((U8)hc_call2(tmpk->put_key, ch, 0)) cont = FALSE;
      }
      if (cont) tmpk = keydev_after(tmpk, next);
    }
    DOC_OUT_END;
  }
  IRQ_POLL();
}

OWN_FRAME void KeyDescSet_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  strncpy((char *)keydev.desc, (char *)buf, sizeof(keydev.desc) - 1);
  keydev.desc[sizeof(keydev.desc) - 1] = 0;
  keydev.hndlr = Caller(1);
  Free(buf);
}

void KeyDevRem(CKeyDevEntry *tmpk) {
  QueRem(tmpk);
  Free(tmpk);
}

/* fp_put_key and fp_puts are HolyC functions. */
CKeyDevEntry *KeyDevAdd(void *fp_put_key, void *fp_puts, I64 priority, Bool key_descs) {
  /* Is there anything?  If not, it is a fault here, and not in the program that prints next. */
  if (fp_put_key) (void)*(volatile U8 *)fp_put_key;
  if (fp_puts) (void)*(volatile U8 *)fp_puts;
  CKeyDevEntry *tmpk = keydev.put_key_head.last, *tmpk1 = ACAlloc(sizeof(CKeyDevEntry));
  tmpk1->put_key = fp_put_key;
  tmpk1->put_s = fp_puts;
  tmpk1->priority = priority;
  if (key_descs) tmpk1->flags |= KDF_HAS_DESCS;
  /* TempleOS's goes past the head for a priority below 0, and frees it for 0. */
  while (tmpk != &keydev.put_key_head && tmpk->priority > priority) tmpk = tmpk->last;
  QueIns(tmpk1, tmpk);
  if (tmpk != &keydev.put_key_head && tmpk->priority == priority) KeyDevRem(tmpk);
  return tmpk1;
}

HC_THUNK(KDRawPutKey, 2, B);
__attribute__((used)) static Bool KDRawPutKey(I64 ch, I64 sc) {
  (void)sc;
  if (IsRaw()) {
    RawPutChar(ch);
    return TRUE;
  }
  return FALSE;
}

HC_THUNK(KDRawPutS, 1, B);
__attribute__((used)) static Bool KDRawPutS(U8 *st) {
  I64 ch;
  if (IsRaw()) {
    spin_lock_bit(&raw_lock, 0);
    while ((ch = *st++)) raw_put(ch);
    spin_unlock_bit(&raw_lock, 0);
    return TRUE;
  }
  return FALSE;
}

HC_THUNK(KDInputFilterPutKey, 2, B);
__attribute__((used)) static Bool KDInputFilterPutKey(I64 ch, I64 scan_code) {
  if (Bt(&Fs->task_flags, TASKf_INPUT_FILTER_TASK)) {
    Msg(MSG_KEY_DOWN, ch, scan_code, 0);
    return TRUE;
  }
  return FALSE;
}

HC_THUNK(KDInputFilterPutS, 1, B);
__attribute__((used)) static Bool KDInputFilterPutS(U8 *st) {
  I64 ch;
  if (Bt(&Fs->task_flags, TASKf_INPUT_FILTER_TASK)) {
    while ((ch = *st++)) Msg(MSG_KEY_DOWN, ch, 0, 0);
    return TRUE;
  }
  return FALSE;
}

void CtrlAltDel(I64 sc) {
  (void)sc;
  LBts(&sys_ctrl_alt_flags, CTRL_ALT_DEL);
  core_wake(&cpu_structs[0]);
}
HC_THUNK(CtrlAltC, 1, v);
__attribute__((used)) static void CtrlAltC(I64 sc) {
  (void)sc;
  LBts(&sys_ctrl_alt_flags, CTRL_ALT_C);
}
void Dbg_hc(U8 *msg, I64 msg_num);
Bool BptS(U8 *addr, CTask *task, Bool live);

void kbd_irq_ret(I64 rip) { irq_ret_addr = rip; }

#ifndef TOSRUN_RT
static void dbg_ctrl_alt_d(void) { Dbg_hc(NULL, 0); }

/* Enter the debugger: a break point where the keyboard interrupt came
 * (irq.c), or, between tasks, in the window manager as it goes on. */
static void CtrlAltD(I64 sc) {
  (void)sc;
  if (IsDbgMode()) return;
  if (irq_ret_addr)
    BptS((U8 *)irq_ret_addr, NULL, TRUE);
  else if (TaskValidate(sys_winmgr_task) && !sys_winmgr_task->rip)
    sys_winmgr_task->rip = (I64)c2hc(dbg_ctrl_alt_d, "", 'v');
}
static void CtrlAltT(I64 sc) {
  (void)sc;
  User_hc(NULL, 0, NULL);
}
#endif
HC_THUNK(CtrlAltF, 1, v);
__attribute__((used)) static void CtrlAltF(I64 sc) {
  (void)sc;
  U64 *t = text.font;
  text.font = text.aux_font;
  text.aux_font = t;
}
HC_THUNK(CtrlAltM, 1, v);
__attribute__((used)) static void CtrlAltM(I64 sc) {
  (void)sc;
  Mute(!IsMute());
}
HC_THUNK(CtrlAltN, 1, v);
__attribute__((used)) static void CtrlAltN(I64 sc) {
  (void)sc;
  LBts(&sys_ctrl_alt_flags, CTRL_ALT_TAB);
}
HC_THUNK(CtrlAltV, 1, v);
__attribute__((used)) static void CtrlAltV(I64 sc) {
  (void)sc;
  VGAFlush();
}
HC_THUNK(CtrlAltX, 1, v);
__attribute__((used)) static void CtrlAltX(I64 sc) {
  (void)sc;
  LBts(&sys_ctrl_alt_flags, CTRL_ALT_X);
}

/* fp_hndlr is a HolyC function. */
void CtrlAltCBSet(U8 ch, void *fp_hndlr, U8 *no_shift_desc, U8 *shift_desc, Bool in_irq) {
  ch = ToUpper(ch) - 'A';
  if (ch < 26) {
    ((void **)keydev.fp_ctrl_alt_cbs)[ch] = fp_hndlr;
    renew(&keydev.ctrl_alt_no_shift_descs[ch], no_shift_desc ? AStrNew(no_shift_desc) : NULL);
    renew(&keydev.ctrl_alt_shift_descs[ch], shift_desc ? AStrNew(shift_desc) : NULL);
    BEqu(&keydev.ctrl_alt_in_irq_flags, ch, in_irq);
  }
}

RT_INIT(19, scan_code_map) { scan_maps_init(); }

RT_INIT(20, keydev) {
  memset(&keydev.put_key_head, 0, sizeof(CKeyDevEntry));
  QueInit(&keydev.put_key_head);
}

RT_INIT(20, CtrlAltCBSet) {
  keydev.fp_ctrl_alt_cbs = CAlloc(26 * sizeof(U8 *), adam_task);
  keydev.ctrl_alt_no_shift_descs = CAlloc(26 * sizeof(U8 *), adam_task);
  keydev.ctrl_alt_shift_descs = CAlloc(26 * sizeof(U8 *), adam_task);
}

RT_INIT(21, InputFilterTask) {
  KeyDevAdd(C2HC(KDInputFilterPutKey, "ii", 'B'), C2HC(KDInputFilterPutS, "i", 'B'), 0x40000000, FALSE);
}

RT_INIT(22, rt_gfx) {
  KeyDevAdd(C2HC(KDRawPutKey, "ii", 'B'), C2HC(KDRawPutS, "i", 'B'), 0x60000000, FALSE);
  CtrlAltCBSet('C', C2HC(CtrlAltC, "i", 'v'), (U8 *)"Cmd /Break Execution", NULL, TRUE);
  CtrlAltCBSet('F', C2HC(CtrlAltF, "i", 'v'), (U8 *)"Cmd /Toggle Aux Font", NULL, FALSE);
  CtrlAltCBSet('M', C2HC(CtrlAltM, "i", 'v'), (U8 *)"Cmd /Toggle Mute", NULL, FALSE);
  CtrlAltCBSet('N', C2HC(CtrlAltN, "i", 'v'), (U8 *)"Cmd /Next Focus Task", NULL, TRUE);
  CtrlAltCBSet('V', C2HC(CtrlAltV, "i", 'v'), (U8 *)"Cmd /VGA Flush", NULL, TRUE);
  CtrlAltCBSet('X', C2HC(CtrlAltX, "i", 'v'), (U8 *)"Cmd /Kill Focused Task", NULL, TRUE);
}

#ifndef TOSRUN_RT
void KeyDevInit(void) {
  scan_maps_init();
  init_keydev();
  init_CtrlAltCBSet();
  init_InputFilterTask();
  init_rt_gfx();
  CtrlAltCBSet('D', c2hc(CtrlAltD, "i", 'v'), (U8 *)"Cmd /Enter Debugger", NULL, TRUE);
  CtrlAltCBSet('T', c2hc(CtrlAltT, "i", 'v'), (U8 *)"Cmd /Terminal Window", NULL, FALSE);
}
#endif
