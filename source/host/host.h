/* host.h --- the host side of TOS: screen, sound, keyboard and mouse.
 *
 * TempleOS sees a VGA card, a PC speaker, a PS/2 keyboard and a PS/2
 * mouse.  These are made from an SDL2 window (or nothing, headless),
 * PulseAudio or ALSA, and SDL's input events. */
#ifndef HOST_H
#define HOST_H
#include "../tos.h"
#include <pthread.h>
#include <setjmp.h>

/* Written down like those of spin_lock_bit(). */
static inline void mu_lock(pthread_mutex_t *m) {
#ifndef TOS_RT
  HeldLock *h = lock_wanted();
#endif
  pthread_mutex_lock(m);
#ifndef TOS_RT
  h->bit = -1;
  h->at = m;
#endif
}
static inline void mu_unlock(pthread_mutex_t *m) {
#ifndef TOS_RT
  lock_back(m, -1);
#endif
  pthread_mutex_unlock(m);
}

/* kernel/canvas.c: the screen past TempleOS's 640x480, and the view, the
 * part of it that shows */
#define CANVAS_LIM 32768                           /* pixels from -32768 to 32767, both ways */
#define VIEW_MIN 8
#define VIEW_MAX 8192                              /* the view's largest width and height */
typedef struct HostView { I64 x, y, w, h; } HostView;
void canvas_init(void);
void view_set(I64 x, I64 y, I64 w, I64 h);         /* from the next frame on */
HostView view_get(void);
extern Bool view_fit;                              /* the view takes the window's shape */
void view_fit_to(I64 w, I64 h);
void view_span(I64 *x0, I64 *y0, I64 *x1, I64 *y1);
Bool canvas_take(U8 *dst, HostView *v);

char *scrn_text(void);                             /* the text in view, as UTF-8; malloc'ed */

/* vga.c: TempleOS's 640x480, one byte per pixel (a color 0-15), the DAC,
 * and the picture: what the view shows */
extern U8 vga_mem[GR_WIDTH * GR_HEIGHT];
extern U32 vga_gen;                                /* changes with the picture or the palette */
extern U32 vga_frames;                             /* counts the window manager's frames */
extern const U32 pal_std[16];                      /* the standard colors, 0x00RRGGBB */
typedef struct HostFrame {
  U8 *px;                                          /* v.w bytes per row, each a color 0-15 */
  size_t cap;
  HostView v;
  U32 pal[16];                                     /* 0x00RRGGBB */
  U32 gen;
} HostFrame;
void vga_init(void);
void vga_port_out(I64 port, I64 val);
I64 vga_port_in(I64 port);
void vga_bits_put(I64 at, const U8 *s, I64 n);     /* the planes, a bit per pixel */
void vga_bits_get(U8 *d, I64 at, I64 n);
void vga_raw_cell(const U8 *bits1, I64 row, I64 col);
void vga_raw_all(const U8 *bits1);
void HostScrnUpdate(U8 *src, Bool flush);          /* a frame from the window manager */
void HostScrnUpdatePlanar(U8 *planes, Bool flush); /* a zoomed one: four bit planes */
Bool scrn_get(HostFrame *f);
char *scrn_png_mem(const HostFrame *f, int level, size_t *n);
Bool HostScrnShot(U8 *filename);                   /* PNG of the picture */

/* image.c */
Bool png_make(const U8 *px, I64 w, I64 h, const U32 pal[16], Bool see_through, int level, void (*out)(void *arg, const U8 *p, size_t n), void *arg);

/* video.c: the window */
extern Bool host_headless;                         /* no window at the start */
extern I64 host_scale;
extern HostView host_win;                          /* --window; w is 0 if not given */
Bool video_possible(void);                         /* there is a display */
Bool video_shown(void);
char *video_env(void);
const char *video_show(const char *env);           /* these say why not, or NULL */
const char *video_hide(void);
const char *video_place(HostView r);

/* xkeys.c: the keys that are down, from the X server */
typedef struct XKeys XKeys;
XKeys *xkeys_open(const char *display);
void xkeys_close(XKeys *k);
int xkeys_codes(XKeys *k, U32 sym, U8 *codes, int max);
Bool xkeys_get(XKeys *k, U8 down[32]);

/* front.c: the screen in another program, such as Emacs */
extern const char *host_emacs_socket;
extern int fronts;                                 /* how many are there */
const char *front_connect(const char *path, Bool ends);
void front_main(int fd, const char *had, size_t n);

/* sound.c: the PC speaker */
extern U8 *snd_wav_filename;                       /* record to a WAV file instead of playing */
void snd_start(void);
void snd_set_period(I64 ticks);
void snd_stop(void);

/* kernel/kbd.c: input as interrupts, from any thread */
#define HK_E0 0x100                                /* with an E0 prefix */
#define HK_PAUSE 0xFFFF
void host_key(I64 sc, Bool up);                    /* a PC scan code, set 1; TOS repeats it while it is down */
void host_ms_move(I64 x, I64 y);                   /* to a pixel of the canvas, in view */
void host_ms_bttn(I64 mask, Bool down);            /* 1 left, 2 right, 4 middle */
void host_ms_wheel(I64 delta);                     /* +1 down, -1 up */

/* keyscript.c */
void key_script(const char *text);                 /* type it; returns when done */
extern __thread int step_client;                    /* the connection of the client whose steps this thread does, or -1 */

/* output.c: the text of programs */
typedef struct TextOut {
  void (*put)(struct TextOut *o, const char *s, size_t n);     /* UTF-8 */
  Bool (*full)(struct TextOut *o);         /* or NULL: a task that prints more is to wait (kbd.c, text_out()) */
  U8 lock;
  int st, ncmd;                    /* where in a DolDoc command the text is */
  char cmd[512];
} TextOut;
extern TextOut out_std, out_log;       /* stdout; the log, where all of stdout's text goes too */
extern TextOut out_err;                /* stderr (programs: rt/main.c) */
void out_text(TextOut *o, const U8 *s, I64 n);
void out_plain(TextOut *o, const U8 *s, I64 n);                /* text without DolDoc */
void out_raw(TextOut *o, U8 ch);
int utf8_put(U8 ch, char *d);
int utf8_cell(U8 ch, char *d);
char *log_take(size_t *n);
void std_start(void);
void std_write(const char *s, size_t n);   /* to stdout, but not to the log */
Bool std_wait(double secs);        /* until that is written, or for so long: FALSE */
void std_end(void);                /* what comes after this is not written */
extern Bool std_failed;

/* kernel/prog.c: programs for TempleOS */
typedef struct Prog { const char *str; Bool code; } Prog;   /* a file, or HolyC */
typedef struct HostJob {
  struct HostJob *next;
  Prog *progs;
  int n, status;                   /* status: 1 after an error or an exception */
  Bool first;                      /* what TOS was started with */
  Bool attended;                   /* somebody types to it: a fault may stop in the debugger */
  Bool answers;                    /* print what the code gives, as a command line does */
  Bool alone;                      /* it got a terminal of its own, as the main one was busy */
  TextOut *out;
  void (*over)(struct HostJob *j); /* called once, when it ended */
  void *arg;
  I64 num;                         /* its place in a terminal, and how long it has had it: prog.c */
  int looks, moves;
  volatile Bool begun;
  U8 *host_file;
  I64 since;
} HostJob;
void job_start(HostJob *j);
Bool job_waits(HostJob *j, char *why, size_t max);      /* it hasn't begun yet, and why */
Bool on_cpu0(void (*fn)(void *arg), void *arg, double secs);

/* remote.c: the TOS instances of this user, and the tos commands that ask them */
void remote_claim(void);
void remote_start(void);
const char *remote_id(void);       /* "" if it has none */
char **remote_reboot(char **args);
char **reboot_args(Bool progs);
Bool id_ok(const char *id);
Bool host_watched(void);           /* somebody sees the screen */
Bool client_types(void);
Bool sock_send(int fd, const void *p, size_t n);
void background(void);
void background_ready(void);
void background_log_cut(void);
int client_main(void);

/* lint.c: tos lint */
typedef struct Lint {
  const char *tree, *explain;
  Bool all, no_tree, aot, werror, quiet, list, debug;
} Lint;
int lint_main(void);
void lint_select(const char *opt, const char *rule, Bool on);
extern char *host_over;            /* kernel/file.c: a folder laid over C:, or NULL */

/* main.c: the start of a TempleOS */
void compiler_init(void);
void adam_task_create(void);
void adam_run(void (*fn)(void));

/* extract.c: tos extract; Draw is how it draws a picture */
typedef struct Draw {
  const char *format, *label;      /* format: NULL for a PNG, or a GIF if there are more frames */
  int scale, bg, color, label_color, margin, frames, delay, dither, max_size;           /* bg: a color or TRANSPARENT */
  Bool label_from_start, grid, header;
  F64 time, rates[3];              /* rates: the turns about Z, Y and X */
  I64 max_work;
} Draw;
int extract_main(void);

/* opts.c: the command line; help.c: the text of tos help for each command */
enum {
  CMD_RUN, CMD_BUILD, CMD_START, CMD_SEND, CMD_LIST, CMD_STOP, CMD_LINT, CMD_EXTRACT, CMD_INSTALL, CMD_RESET, CMD_PATCHES, CMD_HELP, CMD_NUM
};
extern const char *const cmd_help[CMD_NUM];
enum { STEP_TYPE, STEP_WAIT, STEP_SHOT, STEP_SCREEN, STEP_READ, STEP_VIEW, STEP_WINDOW, STEP_SHOW, STEP_HIDE, STEP_FRONT };
typedef struct Step { int kind; const char *str; double num; HostView view; } Step;
typedef struct Opts {
  int cmd, nwords;
  const char **words;              /* its arguments, but for programs: the IDs, the folder, what to extract */
  char *root;                      /* the folder with C:, which need not be there yet; NULL: none */
  char *drives[26];                /* the host folder of each drive, or NULL */
  char boot;                       /* the drive to boot from */
  I64 b_blks;                      /* the size of B: */
  Bool light, dump, background, no_embed, cpus_given, window_given, many;
  const char *exit_shot, *id, *output;
  const char *rebooted;            /* the ID that this process had before Reboot(), or ""; NULL: it is new */
  double quit;
  int cpus, nsteps, nprogs, nmounts, nembeds;
  const char *embeds[256];
  char *mounts[26];                /* tos send: for the next free drives there */
  Step steps[256];
  Prog progs[256];
  Lint lint;
  Draw draw;
} Opts;
extern Opts opts;
#define B_BLKS 0x20000             /* 64 MB, as TempleOS's installer has it */
void opts_parse(int argc, char **argv);
void opts_request(int n, char **words);
char *stdin_get(size_t *_n);
int host_out(int status);

/* link.c: the program that was compiled last, as an executable */
void link_program(const char *file);
extern U8 *link_dir, *link_cd;     /* its source's folder, and the current one when that was read */

/* prog.c: a host file's name in TempleOS, "D:/Src/Main.HC"; NULL if it is on no drive */
U8 *drive_name(const char *file);

/* steps.c */
void host_sleep(double secs);
void frames_wait(int n);
void steps_start(void);
void steps_go(void);
const char *step_do(const Step *s, char **data, size_t *n);
Bool step_result(const Step *s, const char *data, size_t n);
extern Bool steps_failed;
extern volatile Bool steps_over;

/* install.c: TempleOS's files in a host folder, and patches */
__attribute__((noreturn, format(printf, 1, 2))) void host_die(const char *fmt, ...);
extern int host_failed;            /* the exit status of host_die() */
extern jmp_buf *host_die_to;       /* or where it goes instead, with what it had to say in host_die_why */
extern char host_die_why[1000];
char *host_data_dir(const char *name);
char *host_user_dir(void);
U8 *host_file_get(const char *path, I64 *_size);
U8 *host_expand(const U8 *file, I64 size, I64 *_size);         /* compress.c */
U8 *host_compress(const U8 *src, I64 size, I64 *_size);
U8 *host_text_get(const char *path, I64 *_size);    /* a .Z file expanded */
Bool install_c(const char *root, Bool light, Bool reset);
void install_to(const char *dir, Bool light);
Bool host_is_installed(const char *dir);
void patches_select(const char *list, Bool only);
void patches_apply(const char *dir, const char *drive_name);
void patches_hold(const char *dir, const char *drive_name);      /* until patches_release() */
void patches_release(void);
void patches_list(void);

#endif
