// tos lint: nothing to find here
// Preprocessor lines the compiler accepts.
#define GOOD_BIG 1000
#define GOOD_FLAGS (1<<3)
#define GOOD_PATH "/Home"
#assert GOOD_BIG>1
#if GOOD_BIG>100
#define GOOD_MODE 2
#else
#define GOOD_MODE 1
#endif
#ifaot
#define GOOD_BUILD 1
#else
#define GOOD_BUILD 2
#endif

I64 good_mode=GOOD_MODE;
I64 good_flags=GOOD_FLAGS;
U8 *good_path=GOOD_PATH;

U0 GoodPre()
{
  Print("%d %d %s\n",good_mode,GOOD_BIG,good_path);
}
