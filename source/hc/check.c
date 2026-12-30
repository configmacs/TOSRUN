/* check.c --- the compiler as a linter (tos lint): its rules, where in the
 * source things are, how it goes on after an error, and values without
 * running anything.  check.h says how it is meant.  Which files are checked,
 * and what is printed, is host/lint.c's. */
#include "prs_int.h"
#include <ctype.h>

Bool lint_on, lint_unknown;
LintPos lint_pos, lint_end, lint_name, lint_word, lint_op, lint_pre, lint_fun_at;
CHashClass *lint_any;

/* ------------------------------------------------------------ the rules
 *
 * An error is what the compiler ends with, or what fails when the program
 * comes there.  A warning is what it compiles, but hardly as it was meant.
 * A note says what the linter can't know. */

const LintRule lint_rules[] = {
    {101, LINT_ERROR, "unterminated-comment", "A /* comment has no end: the rest of the file is part of it.  Comments nest, so each /* in one needs its */ too."},
    {102, LINT_ERROR, "unterminated-string", "A string has no closing \", so the rest of the file is part of it."},
    {103, LINT_ERROR, "unterminated-char", "A character constant has no closing ' on its line."},
    {104, LINT_ERROR, "ident-too-long", "A name can have 143 characters: STR_LEN, with the 0 at its end, is 144."},
    {105, LINT_ERROR, "char-const-too-long", "A character constant is an I64, which has room for 8 characters."},
    {106, LINT_WARNING, "unknown-escape", "HolyC knows \\0 \\' \\` \\\" \\\\ \\d (a dollar) \\n \\r \\t and \\xHH.  Before any other character the backslash is just a backslash, and stays in the text."},
    {107, LINT_WARNING, "float-exponent-plus", "TempleOS reads 1e+5 as 1.0 and then +5, which is 6.0.  TOS reads it as a number, with its patch float-literals.  1e5 is the same for both."},
    {108, LINT_WARNING, "leading-zero-number", "HolyC has no octal numbers: 010 is ten."},
    {109, LINT_ERROR, "integer-suffix", "A number ends in letters, such as the L or U of C.  HolyC has none of those."},
    {110, LINT_WARNING, "unclosed-dolldoc", "In a source file a $ begins a DolDoc command, such as $FG,4$.  One in the text is written twice.  TOS takes a $ that is neither for a dollar, but TempleOS loses the text from there to the next $."},
    {111, LINT_WARNING, "bad-character", "A character that means nothing in HolyC.  The compiler skips it."},
    {112, LINT_WARNING, "empty-number", "0x or 0b without a digit is 0."},
    {113, LINT_ERROR, "lost-code", "A $ outside of strings and comments: the compiler skips what follows, up to the next $ or to the end of the file."},
    {114, LINT_WARNING, "missing-bin", "The file has no such bin (sprite or other data): at run time there is nothing at that address."},
    {201, LINT_ERROR, "unknown-directive", "HolyC has #include #define #if #ifdef #ifndef #ifaot #ifjit #else #endif #assert #exe #help_index #help_file, and no other directives."},
    {202, LINT_ERROR, "conditional-mismatch", "An #else or #endif without its #if, or an #if without its #endif.  The compiler doesn't say so: it skips code, or compiles code that it was to skip."},
    {203, LINT_WARNING, "define-syntax", "#define needs a name on its line.  The compiler takes one from the next lines, and skips a string: that is what #help_index is for."},
    {204, LINT_ERROR, "include-not-found", "There is no such file, neither there nor in the folders above.  HolyC looks for NAME and NAME.Z."},
    {205, LINT_NOTE, "include-outside-tree", "The file is in the user's home folder, and not there now.  It may define names."},
    {206, LINT_WARNING, "assert-failed", "The expression after #assert is 0."},
    {207, LINT_NOTE, "unknown-condition", "What this #if depends on is known only when the program is compiled for real.  Both branches are checked."},
    {208, LINT_ERROR, "macro-recursion", "A #define leads to itself, so the compiler never comes to its end."},
    {209, LINT_ERROR, "include-syntax", "#include needs a file name in \"\"."},
    {210, LINT_NOTE, "exe-generated-code", "An #exe{} block makes source text, with StreamPrint().  The linter runs nothing, so it doesn't see that text, and the names in it are unknown."},
    {211, LINT_ERROR, "include-recursion", "A file includes itself, directly or by way of others."},
    {212, LINT_WARNING, "define-arguments", "HolyC's #define has no arguments: the ( is part of the text."},
    {301, LINT_ERROR, "unknown-type", "There is no class or type of this name."},
    {302, LINT_ERROR, "expecting-name", "A name is missing."},
    {303, LINT_ERROR, "too-many-pointers", "A type can have up to 4 stars."},
    {304, LINT_ERROR, "bad-function-pointer", "A pointer to a function is written U0 (*name)(I64 arg)."},
    {305, LINT_ERROR, "bad-array-size", "The size of an array is negative, or too large for any memory."},
    {306, LINT_ERROR, "array-parameter", "A function can't take an array.  Give it a pointer: U8 *buf."},
    {307, LINT_ERROR, "duplicate-name", "Two members of a class, or two variables of a function, have the same name.  A function has one set of variables, with its arguments: a { } makes no new one."},
    {308, LINT_ERROR, "one-base-class", "A class can have one base class."},
    {309, LINT_WARNING, "empty-function", "U0 F(I64 a); without extern is no prototype, but a function that does nothing.  Code between it and the real one calls that."},
    {310, LINT_ERROR, "member-function", "HolyC's classes have no functions in them.  They can have pointers to functions."},
    {311, LINT_WARNING, "u0-pointer", "A U0 * points to things of size 0: p[1] is p[0], and *p is nothing.  The compiler asks for U8 *."},
    {312, LINT_ERROR, "not-allowed-in-fun", "extern, import, _extern, _import and _intern are not allowed in a function."},
    {313, LINT_ERROR, "nested-function", "A function in a function."},
    {314, LINT_WARNING, "duplicate-type", "Two variables of one type in a function, each with a type of its own (I64 i; I64 j;).  It is what OPTf_WARN_DUP_TYPES turns on.", TRUE},
    {315, LINT_WARNING, "unused-extern", "An extern that nothing used before the real one came."},
    {316, LINT_WARNING, "header-mismatch", "A function has other arguments, defaults or another type than its extern."},
    {317, LINT_WARNING, "unused-var", "A variable or argument that nothing uses.  no_warn says that it is meant."},
    {318, LINT_WARNING, "unneeded-no-warn", "no_warn for a variable that is used."},
    {319, LINT_ERROR, "no-warn-not-local", "no_warn is for the variables and arguments of the function."},
    {320, LINT_WARNING, "void-return-value", "A U0 function returns a value."},
    {321, LINT_WARNING, "missing-return-value", "A function that is not U0 returns nothing: its value is whatever RAX has."},
    {322, LINT_ERROR, "return-outside-function", "return is for functions."},
    {323, LINT_WARNING, "return-in-catch", "TempleOS runs a catch block from within throw(), on its stack.  A return there works only in a function that has variables, and none of them in registers; without any it ends up in the wrong place.  TOS gets that right."},
    {324, LINT_WARNING, "reg-var", "A variable that can't have the register it asks for, or only half as meant."},
    {329, LINT_ERROR, "brace-initializer-local", "A variable of a function can't begin with a list of values, nor an array with any.  A static one, or a global one, can."},
    {401, LINT_ERROR, "missing-semicolon", "A ; is missing."},
    {402, LINT_ERROR, "expected-paren", "A ( or ) is missing."},
    {403, LINT_ERROR, "break-not-allowed", "break outside a loop and a switch.  It doesn't leave one from within a try, a catch or a lock block either."},
    {404, LINT_ERROR, "for-without-condition", "for needs a condition: for (;TRUE;)."},
    {405, LINT_ERROR, "no-continue", "HolyC has no continue.  Use goto, with a label at the end of the loop's body."},
    {406, LINT_ERROR, "undefined-label", "The function has no such label."},
    {407, LINT_ERROR, "duplicate-label", "The function has this label twice."},
    {408, LINT_WARNING, "unused-label", "A label that no goto uses."},
    {409, LINT_ERROR, "label-outside-function", "Labels are for functions."},
    {411, LINT_WARNING, "goto-out-of-try", "A goto out of a try or a catch block leaves the try's handler behind, and one into it takes away another's: the next throw() goes to the wrong place."},
    {412, LINT_ERROR, "switch-syntax", "A switch, or a case, default, start or end in it, is not written right."},
    {413, LINT_ERROR, "duplicate-case", "A switch has two cases of the same value."},
    {414, LINT_ERROR, "switch-range", "The cases of a switch can be up to 65534 apart, from the lowest to the highest, for it makes a table.  And it needs at least one."},
    {415, LINT_ERROR, "ternary-operator", "HolyC has no ?: operator."},
    {416, LINT_ERROR, "do-while-syntax", "do needs its while (condition); at the end."},
    {417, LINT_ERROR, "try-syntax", "try needs its catch."},
    {418, LINT_ERROR, "undefined-identifier", "A name that nothing has defined, or not before this line.  HolyC compiles as it reads."},
    {419, LINT_ERROR, "c-type-name", "A word of C.  HolyC's types are U0 I8 U8 I16 U16 I32 U32 I64 U64 F64 and Bool, and it has class, not struct."},
    {420, LINT_ERROR, "c-style-cast", "HolyC's typecasts come behind: x(U8), not (U8)x."},
    {421, LINT_ERROR, "cast-syntax", "A ( ) behind a variable that is no pointer to a function has a type in it: a typecast."},
    {422, LINT_ERROR, "comma-expression", "HolyC has no comma operator."},
    {423, LINT_ERROR, "text-define", "A name next to a string, as in \"abc\" NAME \"def\": it is to be a #define with a string, but isn't known here."},
    {424, LINT_NOTE, "maybe-outside-define", "An undefined name that may be defined somewhere else: after an #include or #exe{} that the linter couldn't follow, or with --no-tree."},
    {425, LINT_ERROR, "unbalanced-brace", "A { without its }, or a } without its {."},
    {426, LINT_WARNING, "reversed-range", "case 5...2: is the same as case 2...5: here, and nothing in C."},
    {427, LINT_WARNING, "unneeded-paren", "Parentheses that change nothing.  It is what OPTf_WARN_PAREN turns on.", TRUE},
    {499, LINT_ERROR, "syntax", "This isn't HolyC here."},
    {501, LINT_ERROR, "missing-expression", "A value is missing."},
    {502, LINT_ERROR, "invalid-lvalue", "Only a variable, *p, a[i], s.m or p->m can be set, and not a whole array, class or union."},
    {503, LINT_ERROR, "invalid-member", "The class has no such member."},
    {504, LINT_ERROR, "member-of-value", "A . needs something in memory before it, not a value or an array."},
    {505, LINT_ERROR, "not-array-or-pointer", "[ ] is for arrays and pointers."},
    {506, LINT_ERROR, "arrow-on-value", "-> is for pointers."},
    {507, LINT_WARNING, "u0-expression", "The value of a U0 function is used.  It has none."},
    {508, LINT_WARNING, "assign-u0", "The value of a U0 function is assigned.  It has none."},
    {509, LINT_WARNING, "deref-u0", "What a U0 * points to has no size, and no value.  Nor has a variable that is a U0, or of a class without members."},
    {510, LINT_WARNING, "ignored-increment", "++ or -- of something that is no variable.  The compiler ignores it."},
    {511, LINT_ERROR, "offset-syntax", "offset() needs a class and a member: offset(CTask.task_name)."},
    {512, LINT_ERROR, "sizeof-syntax", "sizeof() needs a type or a variable, not an expression."},
    {601, LINT_ERROR, "too-many-arguments", "More arguments than the function has."},
    {602, LINT_ERROR, "missing-argument", "An argument without a default is missing."},
    {603, LINT_ERROR, "call-without-parens", "A function can be called without ( ) only if each argument has a default.  Its address is &F."},
    {604, LINT_ERROR, "print-header", "A string as a statement calls Print(), and a character constant PutChars().  That isn't declared here."},
    {701, LINT_ERROR, "format-missing-argument", "The format needs more arguments than there are: Print() throws 'StrPrint'."},
    {702, LINT_WARNING, "format-extra-argument", "There are more arguments than the format has use for.  Print() ignores them.", TRUE},
    {703, LINT_WARNING, "format-bad-code", "A % that prints nothing: no such code, or the format ends there.  A percent sign is %%."},
    {704, LINT_WARNING, "format-type", "Print() doesn't know what type an argument has, and converts nothing: %d of an F64, and %f of an integer, print a wrong number."},
    {901, LINT_ERROR, "asm-unclosed", "An asm block has no closing }."},
    {902, LINT_ERROR, "asm-syntax", "The assembler doesn't know this instruction, or not with these operands."},
    {903, LINT_WARNING, "asm-size", "An instruction whose size isn't given, or that could be shorter."},
};
const int lint_nrules = (int)ARRAY_LEN(lint_rules);

const LintRule *lint_rule(int num) {
  for (int i = 0; i < lint_nrules; i++)
    if (lint_rules[i].num == num) return &lint_rules[i];
  return NULL;
}

/* ------------------------------------------------------------ findings */

LintFinding *lint_finds;
I64 lint_nfinds;
static I64 cap_finds;
static I64 errors;                 /* so many so far: also those in files that nobody asked about */
static Bool skipping;              /* the lexer reads what an #if leaves out */

static Bool in_made;               /* the token is in text that #exe made */

/* Its number, or -1: nobody wants to know. */
static I64 finding(LintPos at, int rule, const char *fmt, va_list ap) {
  const LintRule *r = lint_rule(rule);
  if (skipping) return -1;
  if (r->severity == LINT_ERROR) errors++;
  if (!at.file || at.file->cut || !(at.file->wanted || (at.file->inside && r->severity == LINT_ERROR))) return -1;
  if (lint_nfinds == cap_finds) lint_finds = need_mem(realloc(lint_finds, (cap_finds = cap_finds ? 2 * cap_finds : 64) * sizeof *lint_finds));
  char msg[1024];
  vsnprintf(msg, sizeof msg, fmt, ap);
  if (in_made) strncat(msg, " (in the text that #exe makes)", sizeof msg - strlen(msg) - 1);
  for (char *s = msg; *s; s++)
    if ((U8)*s < 32 || *s == 127) *s = ' ';                       /* a finding is one line */
  lint_finds[lint_nfinds] = (LintFinding){.at = at, .rule = r, .order = lint_nfinds, .msg = need_mem(strdup(msg))};
  return lint_nfinds++;
}

void lint_at(LintPos at, int rule, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  finding(at, rule, fmt, ap);
  va_end(ap);
}

void lint(int rule, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  finding(lint_pos, rule, fmt, ap);
  va_end(ap);
}

/* The token that the compiler is at, for a message. */
static const char *token_text(CCmpCtrl *cc) {
  static char buf[200];
  static const struct { I64 t; const char *s; } two[] = {
      {TK_DBL_COLON, "'::'"}, {TK_SHL, "'<<'"}, {TK_SHR, "'>>'"}, {TK_EQU_EQU, "'=='"}, {TK_NOT_EQU, "'!='"},
      {TK_LESS_EQU, "'<='"}, {TK_GREATER_EQU, "'>='"}, {TK_AND_AND, "'&&'"}, {TK_OR_OR, "'||'"}, {TK_XOR_XOR, "'^^'"},
      {TK_PLUS_PLUS, "'++'"}, {TK_MINUS_MINUS, "'--'"}, {TK_DEREFERENCE, "'->'"}, {TK_ELLIPSIS, "'...'"}, {TK_DOT_DOT, "'..'"},
      {TK_SHL_EQU, "'<<='"}, {TK_SHR_EQU, "'>>='"}, {TK_MUL_EQU, "'*='"}, {TK_DIV_EQU, "'/='"}, {TK_MOD_EQU, "'%='"},
      {TK_AND_EQU, "'&='"}, {TK_OR_EQU, "'|='"}, {TK_XOR_EQU, "'^='"}, {TK_ADD_EQU, "'+='"}, {TK_SUB_EQU, "'-='"}};
  const I64 t = cc->token;
  if (t == TK_EOF) return "the end of the file";
  if (t == TK_IDENT) snprintf(buf, sizeof buf, "'%.150s'", cc->cur_str ? (char *)cc->cur_str : "");
  else if (t == TK_STR || t == TK_INS_BIN) return "a string";
  else if (t == TK_I64 || t == TK_F64 || t == TK_INS_BIN_SIZE) return "a number";
  else if (t == TK_CHAR_CONST) return "a character constant";
  else if (32 < t && t < 127) snprintf(buf, sizeof buf, "'%c'", (int)t);
  else {
    for (size_t i = 0; i < ARRAY_LEN(two); i++)
      if (two[i].t == t) return two[i].s;
    return "this";
  }
  return buf;
}

/* What to say of an exception that isn't the compiler's own. */
static void lint_thrown(I64 ch) {
  char name[9] = {0};
  memcpy(name, &ch, 8);
  if (ch == CH8("OutMem")) lint(305, "This needs more memory than there is");
  else if (ch != CH8("Compiler") && ch != CH8("LintFun")) lint(499, "The compiler ends here, with the exception '%s'", name);
}

/* The compiler's own words end in " at " where the source comes next. */
void lint_soft(CCmpCtrl *cc, int rule, const char *msg) {
  char buf[300];
  snprintf(buf, sizeof buf, "%s", msg ? msg : "Error");
  size_t n = strlen(buf);
  while (n && strchr(" \n:", buf[n - 1])) buf[--n] = 0;
  const Bool at = n > 3 && !strcmp(buf + n - 3, " at");
  if (at) buf[n - 3] = 0;
  if (!cc->token && rule == 425) return;               /* lint_file_end() says it, and where the { is */
  if (rule == 401)                                     /* it belongs behind the last thing there is, not before the next */
    lint_at(lint_end, rule, "%s before %s", strncmp(buf, "Missing ';'", 11) ? buf : "';' is missing", token_text(cc));
  else if (at) lint(rule, "%s at %s", buf, token_text(cc));
  else lint(rule, "%s", buf);
}

void lint_throw(CCmpCtrl *cc, int rule, const char *msg) {
  lint_soft(cc, rule, msg);
  throw_ex(CH8("Compiler"), TRUE);
}

/* What of the compiler's messages has a rule of its own, where no ERR() or
 * SOFT() says which. */
static int message_rule(const U8 *str) {
  static const struct { const char *msg; int rule; } t[] = {
      {"Missing ';'", 401}, {"Missing ')'", 402}, {"Expecting '('", 402}, {"Expecting ')'", 402}, {"Missing expression", 501},
      {"Expecting type", 301}, {"Invalid class", 301}, {"Invalid member", 503}, {"Invalid lval", 502}, {"Missing '}'", 425}};
  if (str)
    for (size_t i = 0; i < ARRAY_LEN(t); i++)
      if (!strncmp((const char *)str, t[i].msg, strlen(t[i].msg))) return t[i].rule;
  return 499;
}

void lint_except(CCmpCtrl *cc, const U8 *str) {
  const int rule = message_rule(str);
  lint_throw(cc, rule == 499 && cc->flags & CCF_ASM_EXPRESSIONS ? 902 : rule, (const char *)str);
}

static LintPos fun_at;             /* the name of the function that has just ended */

void lint_warned(CCmpCtrl *cc, const U8 *str) {
  if (!strncmp((const char *)str, "Dereference U0", 14)) lint_at(fun_at, 509, "'%s' reads a U0, or an empty class: it has no value", cc->htc.fun->str);
  else lint_soft(cc, message_rule(str), (const char *)str);
}

/* ------------------------------------------------------------ where the lexer is */

/* The files that are being read, the innermost first, and the #ifs that are
 * open in each. */
typedef struct Cond { LintPos at; Bool other, both; } Cond;      /* it is in its #else; it takes both branches */
typedef struct Open {
  struct Open *next;
  CLexFile *f;
  LintFile *file;
  I64 braces;                      /* so many { were open when it began */
  Cond conds[64];
  int nconds;
} Open;
static Open *opened;

static struct Brace { LintPos at; Bool is_asm; } *brace;     /* each { that is open */
static I64 braces, cap_braces, parens, skip_braces, skip_parens;
static LintPos extra;              /* the last } without a { */
static I64 tokens;                 /* so many so far */
static const U8 *token_start;
static CLexFile *token_file;
static struct { int rule; LintPos at; const char *what; } hold;

static LintFile *file_of(CLexFile *f) {
  for (Open *o = opened; o; o = o->next)
    if (o->f == f) return o->file;
  return NULL;
}

static LintPos pos_of(CLexFile *f, const U8 *at) {
  I64 line = f->line_num;
  for (const U8 *s = at; s < f->line_start && *s; s++) line -= *s == '\n';       /* new lines that were read already */
  const U8 *start = at;
  while (start > f->buf && start[-1] != '\n') start--;
  return (LintPos){file_of(f), line, at - start + 1};
}

/* Behind the last token: the lexer has only read the char behind that, if
 * any.  It is in a file, below the texts of #defines. */
LintPos lint_token_ends(CCmpCtrl *cc) {
  CLexFile *f = cc->lex_include_stk;
  const U8 *at = cc->cur_buf_ptr;
  Bool read = cc->flags & CCF_USE_LAST_U16 && cc->last_U16;
  while (!(f->flags & LFSF_TEXT_DOC) && f->next) {
    f = f->next;
    at = f->buf_ptr;
    read = f->last_U16 != 0;
  }
  if (!(f->flags & LFSF_TEXT_DOC) || !at) return lint_pos;
  at -= read && at > f->buf;
  while (at > f->buf && (at[-1] == ' ' || at[-1] == '\t')) at--;
  return pos_of(f, at);
}

/* So many #defines since the last token that was in a file: #define X a X goes
 * on for ever, one token at a time. */
static I64 expanded;
Bool lint_endless(void) { return ++expanded > 100000; }

/* A token begins with the char just read.  One in the text of a #define is
 * where its name is. */
void lint_token(CCmpCtrl *cc) {
  CLexFile *f = cc->lex_include_stk;
  token_start = cc->cur_buf_ptr - 1;
  token_file = f;
  in_made = FALSE;
  for (CLexFile *g = f; g && !(g->flags & LFSF_TEXT_DOC) && !in_made; g = g->next) in_made = (g->flags & LFSF_FROM_EXE) != 0;
  if (!(f->flags & LFSF_TEXT_DOC)) return;
  lint_pos = (LintPos){file_of(f), f->line_num, cc->cur_buf_ptr - f->line_start};
  expanded = 0;
}

/* A number, from s to before end. */
static void number_check(const U8 *s, const U8 *end) {
  const int n = (int)MinI64(end - s, 60);
  const U8 *d = s;
  if (end - s == 2 && s[0] == '0' && strchr("xXbB", s[1])) lint(112, "%.2s without a digit is 0", s);
  while (d < end && isdigit(*d)) d++;
  if (d == end && *s == '0') {
    while (*s == '0' && s + 1 < end) s++;
    if (end - s > 1) lint(108, "This is %.*s: HolyC has no octal numbers", (int)MinI64(end - s, 60), s);
  }
  for (const U8 *e = d; d < end && e + 1 < end; e++)
    if ((*e == 'e' || *e == 'E') && e[1] == '+')
      lint(107, "TempleOS reads %.*s as %.*s and then +%.*s", n, s, (int)MinI64(e - s, 40), s, (int)MinI64(end - e - 2, 20), e + 2);
}

/* A token was read, and not yet the char behind it, but for names and
 * numbers. */
void lint_token_got(CCmpCtrl *cc) {
  tokens++;
  switch (cc->token) {
    case '(': parens++; break;
    case ')': parens--; break;
    case '{':
      if (braces == cap_braces) brace = need_mem(realloc(brace, (cap_braces = cap_braces ? 2 * cap_braces : 64) * sizeof *brace));
      brace[braces++] = (struct Brace){lint_pos, FALSE};
      break;
    case '}':
      if (braces) braces--;
      else extra = lint_pos;                    /* lint_stmt_begin() */
      break;
    case TK_I64:
    case TK_F64: {
      const U8 *end = cc->cur_buf_ptr - 1, *s = end;
      if (!(cc->flags & CCF_USE_LAST_U16) || cc->lex_include_stk != token_file || end <= token_start || end - token_start > 1000 || cc->last_U16 != *end) break;
      number_check(token_start, end);
      while (isalnum(*s) || *s == '_') s++;
      if (s == end) break;
      lint(109, "A number, and right behind it '%.*s'", (int)MinI64(s - end, 40), end);
      cc->cur_buf_ptr = (U8 *)s;
      cc->flags &= ~CCF_USE_LAST_U16;
      LexGetChar(cc);
      cc->flags |= CCF_USE_LAST_U16;
    }
  }
}

/* ------------------------------------------------------------ files */

/* From here on something is open that has to end in the same file. */
void lint_hold(int rule, const char *what) {
  if (skipping) return;
  hold.rule = rule;
  hold.what = what;
  hold.at = lint_pos;
}

Bool lint_holds(CLexFile *f) { return (hold.rule || skipping) && f->flags & LFSF_TEXT_DOC; }

/* What was open has ended, or (eof) the file has.  Then nothing in it has
 * a meaning any more, and what was being compiled there ends. */
void lint_release(CCmpCtrl *cc, Bool eof) {
  const int rule = hold.rule;
  hold.rule = 0;
  if (!eof || !rule) return;
  lint_at(hold.at, rule, "%s has no end", hold.what);
  if (hold.at.file) hold.at.file->cut = TRUE;
  cc->flags &= ~(CCF_IN_QUOTES | CCF_USE_LAST_U16);
  Lex(cc);
  throw_ex(CH8("Compiler"), TRUE);
}

/* What an #if leaves out is no code: nothing is said about it, and what is
 * open in it isn't. */
void lint_skipping(Bool on) {
  if (on) {
    skip_braces = braces;
    skip_parens = parens;
  } else {
    braces = skip_braces;
    parens = skip_parens;
  }
  skipping = on;
}

static void open_push(CLexFile *f, LintFile *file) {
  Open *o = need_mem(calloc(1, sizeof *o));
  o->next = opened;
  o->f = f;
  o->file = file;
  o->braces = braces;
  file->inside = FALSE;
  for (const Open *by = opened; by; by = by->next) file->inside |= by->file->wanted;
  opened = o;
  file->seen = TRUE;
}

/* The lexer comes to the end of a file.  TRUE: something is open that began
 * in it, and that ends with it. */
Bool lint_file_end(CLexFile *f) {
  Open *o = opened;
  if (!o || o->f != f) return FALSE;
  for (int i = 0; i < o->nconds; i++) lint_at(o->conds[i].at, 202, "This has no #endif");
  const Bool open = braces > o->braces;
  if (open) {
    const struct Brace *const b = &brace[braces - 1];
    lint_at(b->at, b->is_asm ? 901 : 425, b->is_asm ? "This asm block has no '}'" : "'{' without its '}'");
    braces = o->braces;
  }
  opened = o->next;
  free(o);
  return open;
}

static Bool is_open(CLexFile *f, LintFile *file) {
  for (Open *o = opened; o; o = o->next)
    if (o->f == f && o->file == file) return TRUE;
  return FALSE;
}

/* ------------------------------------------------------------ the lexer's rules */

/* A backslash and ch, which mean nothing together. */
void lint_escape(CCmpCtrl *cc, I64 ch) {
  CLexFile *f = cc->lex_include_stk;
  const LintPos at = f->flags & LFSF_TEXT_DOC && cc->cur_buf_ptr >= f->buf + 2 ? pos_of(f, cc->cur_buf_ptr - 2) : lint_pos;
  if (ch == '\n') lint_at(at, 106, "A backslash at the end of a line is part of the text");
  else if (' ' < ch && ch < 127) lint_at(at, 106, "\\%c is no escape: the backslash is part of the text", (int)ch);
  else if (ch) lint_at(at, 106, "This backslash is part of the text");
}

/* The char behind a character constant should be its '. */
void lint_char_end(CCmpCtrl *cc, I64 ch) {
  I64 n = 0;
  for (; ch && ch != '\'' && ch != '\n'; n++) ch = LexGetChar(cc);
  hold.rule = 0;
  if (ch != '\'') {
    lint(103, "This character constant has no closing '");
    if (ch) cc->flags |= CCF_USE_LAST_U16;
  } else if (n > 1) lint(105, "A character constant can have 8 characters");
}

/* A $ that begins no DolDoc command, and isn't doubled. */
void lint_lone_dollar(CLexFile *f, const U8 *at) {
  lint_at(pos_of(f, at), 110, "A single $: TempleOS loses the text from here to the next one");
}

/* The compiler is behind a $ in the code, and skips what comes up to the next
 * one.  The linter does not: what it says about that is more use. */
void lint_lost_code(CCmpCtrl *cc) {
  static const U8 *end;
  const U8 *const at = cc->cur_buf_ptr - 2;
  if (at == end) return;                        /* that next one */
  I64 lines = 0;
  for (end = at + 1; *end && *end != '$'; end++) lines += *end == '\n';
  if (!*end) lint(113, "The compiler skips the rest of the file from this $ on");
  else if (!lines) lint(113, "The compiler skips the code from this $ to the next");
  else lint(113, "The compiler skips the code from this $ to the next, in line %ld", (long)(lint_pos.line + lines));
}

void lint_bad_char(I64 ch) {
  if (ch == '\\') lint(111, "The compiler skips this backslash");
  else if (ch != ' ' && !(8 < ch && ch < 14) && ch != CH_SHIFT_SPACE && ch != CH_CURSOR)
    lint(111, "The compiler skips this character, 0x%02X", (int)ch);
}

Bool lint_alone;
static Bool vague;                 /* names may come from text that the linter doesn't have */
#define UNKNOWN "_unknown_"        /* the name of a value that it doesn't know: lint_init() */
static U8 **made;                  /* source text that a program makes, and that isn't compiled here */
static I64 nmade, cap_made;
static I64 nested;                 /* so many statements around the token */

/* The text of the #define h, if it is an #exe{} whose result is known; or
 * NULL. */
U8 *lint_define(CCmpCtrl *cc, CHash *h) {
  const char *s = (char *)h->str;
  if (s[0] != '_' || s[1] != '_') return NULL;
  CLexFile *f = cc->lex_include_stk;
  while (f->next && !(f->flags & LFSF_TEXT_DOC)) f = f->next;
  if (!strcmp(s, "__DATE__")) return StrNew((U8 *)"\"01/01/01\"", NULL);
  if (!strcmp(s, "__TIME__")) return StrNew((U8 *)"\"00:00:00\"", NULL);
  if (!strcmp(s, "__CMD_LINE__")) return StrNew((U8 *)"0", NULL);
  if (!strcmp(s, "__LINE__")) return MStrPrint((U8 *)"%d", lint_pos.line);
  if (!strcmp(s, "__FILE__")) return MStrPrint((U8 *)"\"%s\"", f->full_name);
  if (strcmp(s, "__DIR__")) return NULL;
  U8 *name = StrNew(f->full_name, NULL), *slash = (U8 *)strrchr((char *)name, '/');
  if (slash) slash[slash > name && slash[-1] == ':'] = 0;       /* D:/ keeps it */
  U8 *res = MStrPrint((U8 *)"\"%s\"", name);
  Free(name);
  return res;
}

void lint_define_name(CCmpCtrl *cc) {
  if (cc->flags & CCF_USE_LAST_U16 && cc->last_U16 == '(')
    lint(212, "A #define has no arguments: the '(' behind '%s' is part of its text", cc->cur_str);
}

/* A directive that HolyC doesn't have, or (msg) one that isn't complete.
 * FALSE: the rest of its line was skipped; TRUE: the token that the compiler
 * is at is on another line. */
Bool lint_directive(CCmpCtrl *cc, LintPos at, int rule, const char *msg) {
  static const char *const known[][2] = {
      {"undef", "HolyC has no #undef: a new #define takes the place of the old one"},
      {"elif", "HolyC has no #elif: use #else and #if, with an #endif for each #if"},
      {"pragma", "HolyC has no #pragma: Option() sets what the compiler does"},
      {"error", "HolyC has no #error: #assert FALSE warns"},
      {"warning", "HolyC has no #warning: #assert FALSE warns"}};
  const Bool here = cc->token && lint_pos.line == at.line && lint_pos.file == at.file;
  const char *name = here && cc->token == TK_IDENT ? (char *)cc->cur_str : NULL;
  for (size_t i = 0; !msg && name && i < ARRAY_LEN(known); i++)
    if (!strcmp(name, known[i][0])) msg = known[i][1];
  if (msg) lint_at(at, rule, "%s", msg);
  else if (name) lint_at(at, rule, "There is no directive #%.100s", name);
  else lint_at(at, rule, "A # without a directive");
  if (!here) return TRUE;
  if (cc->token == '{') braces--;              /* it is no code */
  else if (cc->token == '}') braces++;
  else if (cc->token == '(') parens--;
  else if (cc->token == ')') parens++;
  LexSkipEol(cc);
  return FALSE;
}

/* #include, and its file name. */
void lint_include(CCmpCtrl *cc) {
  LintFile *file;
  I64 size;
  U8 *const asked = StrNew(cc->cur_str, NULL), *const name = ExtDft(asked, (U8 *)"HC"), *volatile abs = NULL, *volatile src = NULL;
  KTRY {
    abs = FileNameAbs(name, 0);
    src = lint_file_read(abs, &size, &file);
  } KCATCH {
    if (Fs->except_ch != CH8("Drv")) rethrow();          /* there is no such drive */
  } KEND
  if (!src && asked[0] == '~') {
    lint(205, "\"%s\" is in the home folder, and isn't there now", asked);
    vague = TRUE;
  } else if (!src)
    lint(204, "There is no file \"%s\"", asked);
  for (Open *o = src ? opened : NULL; o; o = o->next)
    if (o->file == file) {
      lint(211, "\"%s\" includes itself", asked);
      Free(src);
      src = NULL;
      break;
    }
  if (src) open_push(lex_attach(cc, abs, src, size), file);
  Free(abs);
  Free(name);
  Free(asked);
}

static Bool asm_exact;             /* no #if in this asm block had both its branches read */
static void asm_unknown(void);

/* The expression of an #if or #assert.  After an error in it, its line is
 * skipped, and its value is unknown. */
static I64 cond_value(CCmpCtrl *cc, LintPos at) {
  volatile I64 v = 0;
  volatile Bool failed = FALSE;
  const I64 flags = cc->flags, name = vague ? CCF_UNRESOLVED : 0;
  Open *const o = opened;
  CLexFile *const f = o->f;
  LintFile *const file = o->file;
  cc->flags &= ~name;
  KTRY {
    v = LexExpression(cc);
    if (cc->flags & name) {        /* a label, it seems, in an asm block */
      asm_unknown();
      lint_unknown = TRUE;
    }
    cc->flags = (cc->flags & ~name) | (flags & name);
  } KCATCH {
    if (Fs->except_ch != CH8("Compiler") || !is_open(f, file)) rethrow();
    cc->flags = (cc->flags & CCF_USE_LAST_U16) | (flags & ~CCF_USE_LAST_U16);
    failed = TRUE;
  } KEND
  if (!failed) return v;
  while (cc->token && lint_pos.line == at.line && lint_pos.file == at.file && !(TK_IF <= cc->token && cc->token <= TK_ELSE)) Lex(cc);
  lint_unknown = TRUE;
  return 0;
}

I64 lint_if(CCmpCtrl *cc, LintPos at) {
  const I64 was = errors, v = cond_value(cc, at);
  if (!lint_unknown) return v;
  if (errors == was) lint_at(at, 207, "This depends on what is known only at run time: both branches are checked");
  asm_exact = FALSE;
  return TRUE;
}

void lint_assert(CCmpCtrl *cc, LintPos at) {
  const I64 v = cond_value(cc, at);
  if (!v && !lint_unknown) lint_at(at, 206, "This #assert fails");
}

/* An #if and what belongs to it.  TRUE: go on in the other branch, too. */
Bool lint_cond(LintPos at, int what, Bool both) {
  Open *o = opened;
  if (!o) return FALSE;
  Cond *c = o->nconds ? &o->conds[o->nconds - 1] : NULL;
  switch (what) {
    case COND_OPEN:                /* the lexer is in its first branch */
    case COND_OTHER:               /* it has skipped that, and is behind the #else */
      if (o->nconds < (int)ARRAY_LEN(o->conds)) o->conds[o->nconds++] = (Cond){at, what == COND_OTHER, both};
      break;
    case COND_ELSE:                /* it comes to an #else: it skips to the #endif, if it doesn't take both */
      if (!c || c->other) {
        lint_at(at, 202, c ? "A second #else for one #if" : "#else without its #if");
        return TRUE;
      }
      if (!c->both) {
        o->nconds--;
        return FALSE;
      }
      c->other = TRUE;
      return TRUE;
    case COND_END:
      if (c) o->nconds--;
      else lint_at(at, 202, "#endif without its #if");
  }
  return FALSE;
}

/* What comes behind the token that the compiler is at.  White space and
 * comments are nothing; *_line: it is on another line. */
static const U8 *ahead(CCmpCtrl *cc, Bool *_line) {
  static const U8 end[1] = {0};
  CLexFile *f = cc->lex_include_stk;
  const U8 *s = cc->cur_buf_ptr;
  if (s && cc->flags & CCF_USE_LAST_U16 && cc->last_U16 && s > f->buf) s--;
  if (_line) *_line = FALSE;
  while (s) {
    if (*s == '\n' && _line) *_line = TRUE;
    if (isspace(*s) || *s == CH_SHIFT_SPACE) s++;
    else if (s[0] == '/' && s[1] == '/') s += strcspn((const char *)s, "\n");
    else if (s[0] == '/' && s[1] == '*') {
      const char *e = strstr((const char *)s + 2, "*/");
      if (!e) return end;
      s = (const U8 *)e + 2;
    } else if (*s || !(f = f->next)) return s;
    else s = f->buf_ptr - (f->last_U16 != 0);
  }
  return end;
}

I64 lint_peek(CCmpCtrl *cc) { return *ahead(cc, NULL); }

static size_t word_len(const U8 *s) {
  size_t n = 0;
  while (isalnum(s[n]) || s[n] == '_') n++;
  return n && !isdigit(*s) ? n : 0;
}

/* ------------------------------------------------------------ statements */

static I64 stmt_errors;            /* so many errors were there before this statement */
static I64 fun_errors;             /* and before this function */
static I64 catches;                /* so many catch blocks are around it */
static struct Block { struct Block *up; } *in_try;     /* the innermost try or catch block */

static Bool same_pos(LintPos a, LintPos b) { return a.file == b.file && a.line == b.line && a.col == b.col; }
static Bool is_extra(CCmpCtrl *cc) { return cc->token == '}' && same_pos(extra, lint_pos); }

/* So many { were open before the token. */
static I64 braces_before(CCmpCtrl *cc) { return braces - (cc->token == '{') + (cc->token == '}' && !is_extra(cc)); }

/* Behind a statement with an error: that is behind the next ;, or the } of
 * its last {; or before the } of the block that it is in.  depth and par:
 * so many { and ( were open when it began. */
static void skip_rest(CCmpCtrl *cc, I64 depth, I64 par) {
  Bool line;
  while (cc->token) {
    const I64 t = cc->token, before = braces_before(cc);
    if (t == '}' && before <= depth) {
      if (!depth) Lex(cc);                     /* of no block at all */
      break;
    }
    if (t == ')' && par > 0 && parens < par) break;            /* the last part of a for () */
    Lex(cc);
    if (t == '}' && before == depth + 1) break;
    if (t == ';' && before <= depth) {
      if (parens <= par) break;
      ahead(cc, &line);
      if (line || lint_pos.line > lint_end.line) break;        /* a ) is missing */
    }
  }
  parens = par - (cc->token == ')') + (cc->token == '(');
}

/* prs_stmt(): one statement, and after its first error what comes behind
 * it. */
Bool lint_stmt(Prs *p, I64 try_cnt, Label *lb_break, I64 cmp_flags) {
  CCmpCtrl *cc = p->cc;
  volatile Bool res = FALSE, again = FALSE;
  const I64 t = cc->token, depth = braces_before(cc), par = parens - (t == '(') + (t == ')'), first = tokens;
  const I64 keep = CCF_USE_LAST_U16 | CCF_HAS_RETURN | CCF_LAST_WAS_DOT, flags = cc->flags & ~keep;
  CLexFile *const volatile f = opened ? opened->f : NULL;
  LintFile *const volatile file = opened ? opened->file : NULL;
  CLexHashTableContext htc;
  struct Block *const blk = in_try;
  const I64 cat = catches, lock_cnt = p->lock_cnt;
  struct ExpCtx *const ec = p->ec;
  const I64 around = nested++;
  memcpy(&htc, &cc->htc, sizeof htc);
  do {
    KTRY {
      if (!again)
        res = prs_stmt2(p, try_cnt, lb_break, cmp_flags);
      else {
        again = FALSE;
        if (tokens == first) Lex(cc);          /* it has to come to an end */
        skip_rest(cc, depth, par);
      }
    } KCATCH {
      const I64 ch = Fs->except_ch;
      hold.rule = 0;
      skipping = FALSE;
      cc->flags = (cc->flags & keep) | flags;
      memcpy(&cc->htc, &htc, sizeof htc);
      p->pend_pre = 0;
      p->in_arg = FALSE;
      p->ec = ec;
      p->lock_cnt = lock_cnt;
      p->pend_warns = NULL;
      nested = around + 1;
      in_try = blk;
      catches = cat;
      if (ch == CH8("LintFun") && p->fun) rethrow();
      if (ch == CH8("LintFun")) {               /* lint_stmt_begin() */
        braces = depth + (cc->token == '{');
        parens = par;
      } else {
        lint_thrown(ch);
        if (f && !is_open(f, file)) rethrow();
        again = TRUE;
      }
    } KEND
  } while (again);
  nested = around;
  in_try = blk;                                  /* in: try U0 F() {} */
  catches = cat;
  stmt_errors = errors;
  return res;
}

/* ------------------------------------------------------------ asm blocks */

static Bool is_word(U8 ch) { return isalnum(ch) || ch == '_' || ch >= 128; }

/* May the text that a program makes have defined the name? */
static Bool may_be_made(const char *name) {
  const size_t n = strlen(name);
  for (I64 i = 0; i < nmade && !vague; i++)
    for (const char *t = (char *)made[i]; (t = strstr(t, name)); t++)
      if ((t == (char *)made[i] || !is_word(t[-1])) && !is_word(t[n])) return TRUE;
  return vague;
}

/* fmt: what to say of a label that isn't there. */
void lint_no_label(LintPos at, const U8 *name, const char *fmt) {
  const Bool made_here = may_be_made((char *)name);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-nonliteral"
  lint_at(at, made_here ? 424 : 418, made_here ? "'%s' isn't known here" : fmt, name);
#pragma GCC diagnostic pop
}

/* A name in an asm block that is no instruction, and has no ':' behind it. */
void lint_no_ins(LintPos at, const U8 *name) {
  if (may_be_made((char *)name)) lint_at(at, 424, "'%s' isn't known here", name);
  else lint_at(at, 902, "'%s' is no instruction, and a label needs a ':'", name);
}

/* Is the label that the compiler is at the one that entry is?  That is so in
 * a file that was compiled already, as a part of something else. */
Bool lint_same_label(CCmpCtrl *cc, void *entry) {
  CHashExport *e = entry;
  if (!e || !(e->type & HTT_EXPORT_SYS_SYM) || e->type & HTF_UNRESOLVED || !e->src_link) return FALSE;
  const char *const was = strrchr((char *)e->src_link, ','), *const file = (char *)cc->lex_include_stk->full_name;
  const size_t n = strlen(file);
  if (!was || (size_t)(was - (char *)e->src_link) != n + 3 || memcmp(e->src_link + 3, file, n)) return FALSE;
  const I64 lines = atoll(was + 1) - lint_pos.line;             /* 1 where it ends its line */
  return lines == 0 || lines == 1;
}

/* A name in an operand that is not defined yet, in a module: it may be at its
 * end. */
static struct AsmLater { CHashExport *e; LintPos at; } *asm_later;
static I64 nasm_later, cap_asm_later;

void lint_asm_later(CHashExport *e, LintPos at) {
  if (nasm_later == cap_asm_later) asm_later = need_mem(realloc(asm_later, (cap_asm_later = 2 * cap_asm_later + 64) * sizeof *asm_later));
  asm_later[nasm_later++] = (struct AsmLater){e, at};
}

static void asm_later_check(CCmpCtrl *cc) {
  for (struct AsmLater *l = asm_later; l < asm_later + nasm_later; l++)
    if (l->e->type & HTF_UNRESOLVED && !HashFind(l->e->str, cc->htc.glbl_hash_table, HTT_FUN | HTT_GLBL_VAR, 1))
      lint_no_label(l->at, l->e->str, "Nothing in this module defines '%s'");
  nasm_later = 0;
}

/* Where the next asm block begins: far from the others, so that no jump from
 * one to the other seems short.  A module's first one is at 0. */
static I64 asm_blocks;
I64 lint_asm_base(void) { return (asm_blocks++ % 2000) << 20; }

/* One begins; in_braces: the compiler is at its {. */
void lint_asm_block(Bool in_braces) {
  if (in_braces && braces) brace[braces - 1].is_asm = TRUE;
  asm_exact = TRUE;
}

/* Is it known how far one place in the block is from another? */
Bool lint_asm_exact(void) { return asm_exact && !vague; }

/* The first name in a line of an asm block that nothing has defined yet: as a
 * rule it is a label that comes later. */
static char *asm_name;
static LintPos asm_name_at;

static void asm_name_forget(void) {            /* that of another line */
  if (lint_pos.line == asm_name_at.line && lint_pos.file == asm_name_at.file) return;
  free(asm_name);
  asm_name = NULL;
}

void lint_asm_name(const U8 *name) {
  if (!vague) return;
  asm_name_forget();
  if (asm_name) return;
  asm_name = need_mem(strdup((char *)name));
  asm_name_at = lint_pos;
}

static void asm_vague(I64 had);

/* line() reads one thing in an asm block, and after an error in it the rest
 * of its line is skipped; numbers after DU8 and the like go on to a ; */
void lint_asm(Prs *p, void (*line)(Prs *p)) {
  CCmpCtrl *cc = p->cc;
  CLexFile *const volatile f = opened ? opened->f : NULL;
  LintFile *const volatile file = opened ? opened->file : NULL;
  const I64 keep = CCF_USE_LAST_U16, flags = cc->flags & ~keep, first = tokens;
  const I64 word = cc->token == TK_IDENT && cc->hash_entry && cc->hash_entry->type & HTT_ASM_KEYWORD ? cc->hash_entry->user_data0 : -1;
  const Bool data = word == AKW_DU8 || word == AKW_DU16 || word == AKW_DU32 || word == AKW_DU64 || word == AKW_IMPORT || word == AKW_BINFILE;
  const I64 had = lint_nfinds;
  volatile Bool failed = FALSE;
  asm_name_forget();
  KTRY {
    line(p);
  } KCATCH {
    if (Fs->except_ch == CH8("LintFun") || (f && !is_open(f, file))) rethrow();
    lint_thrown(Fs->except_ch);
    hold.rule = 0;
    skipping = FALSE;
    cc->flags = (cc->flags & keep) | flags;
    failed = TRUE;
  } KEND
  if (asm_name) asm_vague(had);
  if (!failed) return;
  const LintPos at = lint_pos;
  if (tokens == first) Lex(cc);
  if (data)
    while (cc->token && cc->token != ';' && cc->token != '}') Lex(cc);
  else if (lint_end.line == at.line)           /* it isn't the first thing in its line */
    for (I64 line = at.line, last = 0; cc->token && cc->token != '}' && lint_pos.file == at.file && (lint_pos.line == line || last == ','); Lex(cc)) {
      line = lint_pos.line;
      last = cc->token;
    }
}

/* The start of a function, in the text behind its type?  Its name: *_name. */
static Bool fun_ahead(CCmpCtrl *cc, const U8 **_name) {
  const U8 *s = ahead(cc, NULL);
  while (*s == '*' || *s == ' ') s++;
  const size_t n = word_len(s);
  *_name = s;
  s += n;
  if (!n || *s != '(') return FALSE;
  for (I64 depth = 0; *s; s++)
    if (*s == '(') depth++;
    else if (*s == ')' && !--depth) break;
    else if (*s == ';' || *s == '{') return FALSE;
  if (*s) s++;
  while (isspace(*s)) s++;
  return *s == '{';
}

/* A new statement, maybe one of several that prs_stmt2() reads.  If it looks
 * like the start of a function, in a function, then a } is missing. */
void lint_stmt_begin(Prs *p) {
  CCmpCtrl *cc = p->cc;
  const U8 *name;
  stmt_errors = errors;
  if (is_extra(cc)) lint_throw(cc, 425, "'}' without its '{'");
  if (!p->fun || lint_pos.col != 1 || cc->token != TK_IDENT || !cc->hash_entry || !braces ||
      !(cc->hash_entry->type & (HTT_CLASS | HTT_INTERNAL_TYPE)) || !fun_ahead(cc, &name))
    return;
  lint_at(brace[braces - 1].at, 425, "'{' without its '}': the function '%.*s' begins in line %ld", (int)word_len(name), name, (long)lint_pos.line);
  throw_ex(CH8("LintFun"), TRUE);
}

/* The statement should end here, with a ;.  If what comes next is on a line
 * of its own it is the next one. */
void lint_no_semicolon(CCmpCtrl *cc) {
  if (errors == stmt_errors) {
    lint_soft(cc, 401, "Missing ';'");
    if (lint_pos.line != lint_end.line && (cc->token == TK_IDENT || cc->token == '}' || cc->token == '{' || cc->token == TK_EOF ||
                                           lint_starts_exp(cc)))
      return;
  }
  throw_ex(CH8("Compiler"), TRUE);
}

/* The same for a member of a class: a name behind it can be that of meta
 * data, which has a value. */
Bool lint_member_ends(CCmpCtrl *cc) {
  const I64 k = PrsKeyWord(cc), next = lint_peek(cc);
  if (cc->hash_entry && (k == KW_UNION || k == KW_CLASS || cc->hash_entry->type & (HTT_CLASS | HTT_INTERNAL_TYPE))) {
    lint_soft(cc, 401, "Missing ';'");
    return TRUE;
  }
  if (next && !strchr(";,}[=*", (int)next)) return FALSE;
  lint_soft(cc, 401, "Missing ';'");
  lint_skip_value(cc);
  if (cc->token == ';') Lex(cc);
  return TRUE;
}

/* else, case, catch and others, where a statement has to begin. */
Bool lint_out_of_place(CCmpCtrl *cc, I64 keyword) {
  switch (keyword) {
    case KW_ELSE: lint(499, "else without its if"); break;
    case KW_CATCH: lint(417, "catch without its try"); break;
    case KW_CASE:
    case KW_DFT:
    case KW_START:
    case KW_END: {
      const I64 line = lint_pos.line;
      lint(412, "'%s' outside of a switch", cc->cur_str);
      while (cc->token && cc->token != ':' && lint_pos.line == line) Lex(cc);
      if (cc->token == ':') Lex(cc);
      return TRUE;
    }
    default: return FALSE;
  }
  Lex(cc);
  return TRUE;
}

/* Behind the ( ) or { } that begins here. */
static void skip_pair(CCmpCtrl *cc, I64 *count) {
  const I64 n = *count;
  while (cc->token && *count >= n) Lex(cc);
  Lex(cc);
}

void lint_skip_parens(CCmpCtrl *cc) {
  if (cc->token == '(') skip_pair(cc, &parens);
}

void lint_skip_block(CCmpCtrl *cc) {
  if (cc->token == '{') skip_pair(cc, &braces);
}

/* To the , or ; behind a value, or to the end of what it is in. */
void lint_skip_value(CCmpCtrl *cc) {
  const I64 b = braces - (cc->token == '{') + (cc->token == '}'), n = parens - (cc->token == '(') + (cc->token == ')');
  while (cc->token && !(cc->token == '}' && braces < b) && !(cc->token == ')' && parens < n)) {
    if (braces <= b && parens <= n && (cc->token == ',' || cc->token == ';')) return;
    Lex(cc);
  }
}

/* To the } that ends this list. */
void lint_skip_list(CCmpCtrl *cc) {
  const I64 b = braces - (cc->token == '{');
  while (cc->token && !(cc->token == '}' && braces < b)) Lex(cc);
}

/* An expression.  *_failed: there was an error in it, but the statement goes
 * on. */
static Node *some_expr(Prs *p, Bool *_failed) {
  Node *volatile n = lint_unknown_node(p);
  volatile Bool failed = FALSE;
  struct ExpCtx *const ec = p->ec;
  CLexFile *const f = opened ? opened->f : NULL;
  LintFile *const file = opened ? opened->file : NULL;
  KTRY {
    n = prs_expr(p);
  } KCATCH {
    if (Fs->except_ch != CH8("Compiler") || (f && !is_open(f, file))) rethrow();
    p->pend_pre = 0;
    p->ec = ec;
    p->in_arg = FALSE;
    failed = TRUE;
  } KEND
  *_failed = failed;
  return n;
}

/* To the ) or ] that ends what the compiler is in, if it isn't there. */
static void close_at(CCmpCtrl *cc, I64 close, Bool said) {
  if (cc->token == close) return;
  if (!said) lint_at(lint_end, 402, "'%c' is missing before %s", (int)close, token_text(cc));
  const I64 n = parens - (cc->token == '(') + (cc->token == ')');
  while (cc->token && cc->token != '{' && cc->token != '}' && cc->token != ';' &&
         !(cc->token == close && (close != ')' || parens < n))) Lex(cc);
}

void lint_close(CCmpCtrl *cc, I64 close) {
  close_at(cc, close, errors != stmt_errors);
  if (cc->token == ';' && lint_peek(cc) == close) Lex(cc);
}

/* ( condition ), of if, while, do and switch. */
Node *lint_condition(Prs *p, I64 open, I64 close) {
  CCmpCtrl *cc = p->cc;
  const Bool has = cc->token == open;
  Bool failed;
  if (has) Lex(cc);
  else lint_at(lint_end, 402, "'%c' is missing before %s", (int)open, token_text(cc));
  Node *n = some_expr(p, &failed);
  if (has) close_at(cc, close, failed);
  if (cc->token == close) Lex(cc);
  return n;
}

/* The one between the ; of a for. */
Node *lint_for_condition(Prs *p) {
  CCmpCtrl *cc = p->cc;
  Bool failed = FALSE;
  Node *n = lint_unknown_node(p);
  if (cc->token == ';' || cc->token == ')') lint(404, "A for has to have a condition: for (;TRUE;)");
  else n = some_expr(p, &failed);
  if (cc->token != ';' && !failed) lint_soft(cc, 401, "Missing ';'");
  if (cc->token != ';') lint_skip_value(cc);
  return n;
}

/* ------------------------------------------------------------ names that nobody knows */

static struct Said { struct Said *next; char name[1]; } *said;     /* those of which this function has heard */
static struct Later { I64 find; char *name; } *later;              /* findings about undefined names, which may come later */
static I64 nlater, cap_later;

static Bool said_before(const char *name) {
  for (struct Said *s = said; s; s = s->next)
    if (!strcmp(s->name, name)) return TRUE;
  struct Said *s = need_mem(malloc(sizeof *s + strlen(name)));
  strcpy(s->name, name);
  s->next = said;
  said = s;
  return FALSE;
}

static void said_forget(void) {
  while (said) {
    struct Said *s = said;
    said = s->next;
    free(s);
  }
}

static void undefined(const char *name, int rule, const char *fmt, ...) {
  if (said_before(name)) return;
  va_list ap;
  va_start(ap, fmt);
  const I64 i = finding(lint_pos, rule, fmt, ap);
  va_end(ap);
  if (i < 0) return;
  if (nlater == cap_later) later = need_mem(realloc(later, (cap_later = cap_later ? 2 * cap_later : 64) * sizeof *later));
  later[nlater++] = (struct Later){i, need_mem(strdup(name))};
}

/* All was read: is there something now that wasn't there when it was used? */
static void later_check(void) {
  for (I64 i = 0; i < nlater; i++) {
    LintFinding *l = &lint_finds[later[i].find];
    CHashSrcSym *h = (CHashSrcSym *)HashFind((U8 *)later[i].name, Fs->hash_table, HTG_ALL - HTT_IMPORT_SYS_SYM, 1);
    const char *line = h && h->type & (HTG_SRC_SYM & ~HTT_DEFINE_STR) && h->src_link ? strrchr((char *)h->src_link, ',') : NULL;
    const char *link = line ? (char *)h->src_link + 3 : NULL, *name = line ? strrchr(link, '/') : NULL, *file = strrchr(l->at.file->name, '/');
    file = file ? file + 1 : l->at.file->name;
    if (l->msg && name && !strncasecmp(name + 1, file, MinI64(line - name - 1, strlen(file)))) {
      char *msg = NULL;
      if (asprintf(&msg, "%s before line %s", l->msg, line + 1) >= 0) {
        free(l->msg);
        l->msg = need_mem(msg);
      }
    }
    free(later[i].name);
  }
  nlater = 0;
}

/* A line of an asm block has an undefined name, asm_name. */
static void asm_unknown(void) {
  if (asm_name && !said_before(asm_name)) lint_at(asm_name_at, 424, "'%s' isn't known here", asm_name);
}

/* Where the names of other files aren't known it can be a class, a number or a
 * register as well as a label, so what seems to be wrong with the line, the
 * findings from had on, may be right: they are taken back. */
static void asm_vague(I64 had) {
  Bool any = FALSE;
  for (LintFinding *f = lint_finds + had; f < lint_finds + lint_nfinds; f++)
    if (f->rule->num >= 400 && f->rule->num != 424) {
      free(f->msg);
      f->msg = NULL;
      any = TRUE;
    }
  if (any) asm_unknown();
}

/* A word of C where HolyC has another, or none ("").  *_c: the class that is
 * meant, or NULL. */
static const char *c_word(const char *s, size_t n, CHashClass **_c) {
  const struct { const char *name, *use; CHashClass *c; } w[] = {
      {"int", "I64", ht_i64}, {"char", "U8", ht_u8}, {"void", "U0", ht_u0}, {"short", "I16", ht_i16}, {"long", "I64", ht_i64},
      {"unsigned", "U64", ht_u64}, {"signed", "I64", ht_i64}, {"float", "F64", ht_f64}, {"double", "F64", ht_f64},
      {"bool", "Bool", ht_bool}, {"size_t", "I64", ht_i64}, {"uint8_t", "U8", ht_u8}, {"int8_t", "I8", ht_i8},
      {"uint16_t", "U16", ht_u16}, {"int16_t", "I16", ht_i16}, {"uint32_t", "U32", ht_u32}, {"int32_t", "I32", ht_i32},
      {"uint64_t", "U64", ht_u64}, {"int64_t", "I64", ht_i64}, {"F32", "F64", ht_f64}, {"struct", "class", NULL},
      {"const", "", NULL}, {"volatile", "", NULL}, {"register", "reg", NULL}, {"inline", "", NULL}};
  for (size_t i = 0; i < ARRAY_LEN(w); i++)
    if (strlen(w[i].name) == n && !memcmp(s, w[i].name, n)) {
      if (_c && w[i].c) *_c = w[i].c;
      return w[i].use;
    }
  return NULL;
}

static Bool is_type(CCmpCtrl *cc) {
  return cc->token == TK_IDENT && cc->hash_entry && cc->hash_entry->type & (HTT_CLASS | HTT_INTERNAL_TYPE);
}

static Bool is_new(CCmpCtrl *cc) { return cc->token == TK_IDENT && !cc->hash_entry && !cc->local_var_entry; }

/* There has to be a type here, and what the compiler is at is none: the
 * class to go on with.  It is at the last word of it then. */
CHashClass *lint_type(CCmpCtrl *cc) {
  CHashClass *c = NULL;
  if (cc->token != TK_IDENT || (cc->hash_entry && cc->hash_entry->type & HTT_KEYWORD)) lint_throw(cc, 301, "A type is missing at ");
  const char *name = (char *)cc->cur_str, *use = is_new(cc) ? c_word(name, strlen(name), &c) : NULL;
  if (use) {
    lint(419, *use ? "HolyC has no '%s': use %s" : "HolyC has no '%s'", name, use);
    while (TRUE) {                 /* unsigned long int, const U8 */
      const U8 *s = ahead(cc, NULL);
      const size_t n = word_len(s);
      char word[STR_LEN];
      if (!n || n >= sizeof word) break;
      memcpy(word, s, n);
      word[n] = 0;
      CHashClass *h = (CHashClass *)HashFind((U8 *)word, cc->htc.hash_table_lst, HTT_CLASS | HTT_INTERNAL_TYPE, 1);
      if (!h && !c_word(word, n, NULL)) break;
      Lex(cc);
      if (h) return h;
      c_word(word, n, &c);
    }
    return c ? c : lint_any;
  }
  if (cc->local_var_entry) lint(301, "'%s' is a variable, and no type", name);
  else if (cc->hash_entry) lint(301, "'%s' is no type", name);
  else if (may_be_made(name)) undefined(name, 424, "'%s' isn't known here", name);
  else undefined(name, 301, "There is no type '%s'", name);
  return lint_any;
}

/* It is at a name that nothing has defined, where a value is due. */
void lint_name_unknown(CCmpCtrl *cc) {
  const char *name = (char *)cc->cur_str, *use = c_word(name, strlen(name), NULL);
  if (use) lint(419, *use ? "HolyC has no '%s': use %s" : "HolyC has no '%s'", name, use);
  else if (!strcmp(name, "continue")) lint(405, "HolyC has no continue: use goto, and a label at the end of the loop's body");
  else if (may_be_made(name)) undefined(name, 424, "'%s' isn't known here", name);
  else if (lint_peek(cc) == '"') undefined(name, 423, "'%s' has to be a #define with a string here, and is nothing", name);
  else undefined(name, 418, "'%s' is not defined", name);
}

/* Behind a name that nothing has defined: is this another one, and can both be
 * #defines with strings, as in F(NAME NAME "abc")? */
Bool lint_is_text(CCmpCtrl *cc) {
  const I64 next = is_new(cc) ? lint_peek(cc) : 0;
  return next == '"' || (vague && next && strchr(",)", (int)next));
}

void lint_no_member(CCmpCtrl *cc, CHashClass *c) {
  if (cc->token != TK_IDENT) lint_throw(cc, 503, "The name of a member is missing at ");
  for (CHashClass *b = c; b; b = b->base_class)
    if (lint_is_any(b)) return;
  const U8 *name = cls_base(c)->str;
  if (Bt(&c->flags, Cf_EXTERN)) lint(503, "The class '%s' is only declared, and not defined yet", name);
  else lint(503, "'%s' has no member '%s'", name ? (char *)name : "This", cc->cur_str);
}

/* The class of the token's name: gives it one, or a #define. */
static void declare(CCmpCtrl *cc, const char *name, Bool type) {
  if (!*name) return;
  if (type) {
    CHashClass *c = cls_new();
    c->fwd_class = lint_any;
    c->size = 8;
    c->str = StrNew((U8 *)name, NULL);
    HashAdd((CHash *)c, cc->htc.glbl_hash_table);
  } else {
    CHashDefineStr *d = CAlloc(sizeof *d, NULL);
    d->str = StrNew((U8 *)name, NULL);
    d->type = HTT_DEFINE_STR;
    d->data = StrNew((U8 *)"0", NULL);
    d->cnt = -1;
    HashAdd((CHash *)d, cc->htc.define_hash_table);
  }
}

/* A statement begins with an unknown name.  A label, a type, or a word of C? */
int lint_unknown_stmt(Prs *p, CHashExport **_type) {
  CCmpCtrl *cc = p->cc;
  const char *name = (char *)cc->cur_str;
  const Bool is_enum = !strcmp(name, "enum");
  const U8 *s = ahead(cc, NULL);
  if (s[0] == ':' && s[1] != ':') {
    if (p->fun) return LINT_IS_LABEL;
    lint(409, "The label '%s' is in no function", name);
    Lex(cc);
    Lex(cc);
    return LINT_NEXT;
  }
  if (!strcmp(name, "struct")) {
    lint(419, "HolyC has no struct: use class");
    Lex(cc);
    const I64 next = lint_peek(cc);
    if (cc->token == TK_IDENT && (next == '{' || next == ':')) return LINT_IS_CLASS;
    if (cc->token != TK_IDENT || next != ';') return LINT_NEXT;
    Lex(cc);
    return LINT_IS_DONE;
  }
  if (is_enum || !strcmp(name, "typedef")) {
    const I64 depth = braces;
    char last[STR_LEN] = "";
    lint(419, is_enum ? "HolyC has no enum: use #define" : "HolyC has no typedef: a class has its name behind the word class");
    Lex(cc);
    while (cc->token && !(cc->token == ';' && braces <= depth) && !(cc->token == '}' && braces < depth)) {
      const I64 before = cc->token;
      if (is_new(cc) && braces == depth) snprintf(last, sizeof last, "%s", cc->cur_str);
      Lex(cc);
      if (is_enum && (before == '{' || before == ',') && braces > depth && is_new(cc)) declare(cc, (char *)cc->cur_str, FALSE);
    }
    if (!is_enum) declare(cc, last, TRUE);
    return LINT_IS_DONE;
  }
  const size_t reg = strncmp((char *)s, "noreg ", 6) ? strncmp((char *)s, "reg ", 4) ? 0 : 4 : 6;
  s += reg;                                    /* T reg *x, T reg R12 *x */
  while (*s == ' ') s++;
  const U8 *after = s + word_len(s);
  while (*after == ' ') after++;
  if (reg == 4 && (*after == '*' || word_len(after))) s = after;
  while (*s == '*' || *s == ' ') s++;          /* T x; T *x= T *x[ */
  s += word_len(s);
  const Bool decl = word_len(ahead(cc, NULL)) || *ahead(cc, NULL) == '*';
  while (*s == ' ' || *s == '\t') s++;
  if (!c_word(name, strlen(name), NULL) && !(decl && *s && strchr(";=[,(", *s))) return LINT_IS_EXP;
  CHashClass *c = lint_type(cc);
  cc->hash_entry = (CHashGeneric *)c;
  *_type = (CHashExport *)c;
  return LINT_IS_TYPE;
}

/* ------------------------------------------------------------ expressions */

Bool lint_is_any(CHashClass *c) { return cls_base(fwdc(c)) == lint_any; }

/* Can a value begin with the token that the compiler is at? */
Bool lint_starts_exp(CCmpCtrl *cc) {
  switch (cc->token) {
    case TK_I64: case TK_F64: case TK_CHAR_CONST: case TK_STR: case TK_INS_BIN: case TK_INS_BIN_SIZE: case TK_PLUS_PLUS:
    case TK_MINUS_MINUS: case '(': case '~': case '!': case '-': case '*': case '&': case '+': case '$': return TRUE;
    case TK_IDENT: {
      const I64 k = PrsKeyWord(cc);
      return !cc->hash_entry || !(cc->hash_entry->type & HTT_KEYWORD) || k == KW_SIZEOF || k == KW_OFFSET || k == KW_DEFINED;
    }
  }
  return FALSE;
}

/* Behind a (: a type, as in C's (U8 *)x? */
Bool lint_is_cast(CCmpCtrl *cc) {
  if (is_type(cc)) return TRUE;
  if (!is_new(cc)) return FALSE;
  const char *name = (char *)cc->cur_str;
  CHashClass *c = NULL;
  c_word(name, strlen(name), &c);
  const U8 *s = ahead(cc, NULL);
  if (*s != '*') return c && *s == ')';
  while (*s == '*' || *s == ' ') s++;
  return *s == ')';                            /* (Name *)x */
}

/* The value of n is used, and is U0. */
void lint_no_value(Node *n, int rule, LintPos at) {
  if (n->kind == N_CALL && n->fun && n->fun->str) lint_at(at, rule, "'%s' is a U0 function: it has no value", n->fun->str);
  else lint_at(at, rule, "This is U0: it has no value");
}

void lint_too_many(CHashFun *f) {
  if (!f->arg_cnt) lint(601, "'%s' has no arguments", f->str ? (char *)f->str : "The function");
  else lint(601, "'%s' has %ld argument%s", f->str ? (char *)f->str : "The function", (long)f->arg_cnt, f->arg_cnt == 1 ? "" : "s");
}

/* A value about which nothing is known, not even its type. */
Node *lint_unknown_node(Prs *p) {
  static I64 nowhere;
  Node *n = node_new(p, N_GLOBAL);
  n->gaddr = (U8 *)&nowhere;
  n->base = (I64)&nowhere;
  n->cls = lint_any;
  return n;
}

static F64 as_f64(I64 v, Bool f) { return f ? i2f(v) : (F64)v; }

/* The value of n: FALSE if that takes running it.  *_f: it is an F64, and
 * *_v has its bits. */
static Bool value_of(Node *n, I64 *_v, Bool *_f) {
  I64 a, b;
  Bool fa, fb;
  *_f = FALSE;
  switch (n->kind) {
    case N_NUM:
      *_v = n->ival;
      return !n->is_addr;
    case N_FNUM:
      *_v = f2i(n->fval);
      return *_f = TRUE;
    case N_I2F:
      if (!value_of(n->a, &a, &fa)) return FALSE;
      *_v = f2i(as_f64(a, fa));
      return *_f = TRUE;
    case N_F2I:
      if (!value_of(n->a, &a, &fa)) return FALSE;
      *_v = fa ? (I64)i2f(a) : a;
      return TRUE;
    case N_NOT:
      if (!value_of(n->a, &a, &fa) || fa) return FALSE;
      *_v = !a;
      return TRUE;
    case N_NEG:
      if (!value_of(n->a, &a, &fa)) return FALSE;
      *_v = fa ? f2i(-i2f(a)) : -a;
      *_f = fa;
      return TRUE;
    case N_COM:
      if (!value_of(n->a, &a, &fa) || fa) return FALSE;
      *_v = ~a;
      return TRUE;
    case N_CAST:
      if (n->op != IC_NOP1 || !value_of(n->a, &a, &fa)) return FALSE;
      *_v = a;
      *_f = fa;
      return TRUE;
    case N_LAND:
    case N_LOR:
    case N_LXOR:
      if (!value_of(n->a, &a, &fa)) return FALSE;
      a = fa ? i2f(a) != 0 : a != 0;
      if (n->kind != N_LXOR && a == (n->kind == N_LOR)) {       /* the other one doesn't matter */
        *_v = a;
        return TRUE;
      }
      if (!value_of(n->b, &b, &fb)) return FALSE;
      b = fb ? i2f(b) != 0 : b != 0;
      *_v = n->kind == N_LXOR ? a ^ b : b;
      return TRUE;
    case N_CMP: {
      if (!value_of(n->a, &a, &fa) || !value_of(n->b, &b, &fb)) return FALSE;
      const F64 x = as_f64(a, fa), y = as_f64(b, fb);
      const Bool f = fa || fb, u = n->cmpmode == 1;
      switch (n->op) {
        case IC_EQU_EQU: *_v = f ? x == y : a == b; return TRUE;
        case IC_NOT_EQU: *_v = f ? x != y : a != b; return TRUE;
        case IC_LESS: *_v = f ? x < y : u ? (U64)a < (U64)b : a < b; return TRUE;
        case IC_LESS_EQU: *_v = f ? x <= y : u ? (U64)a <= (U64)b : a <= b; return TRUE;
        case IC_GREATER: *_v = f ? x > y : u ? (U64)a > (U64)b : a > b; return TRUE;
        case IC_GREATER_EQU: *_v = f ? x >= y : u ? (U64)a >= (U64)b : a >= b; return TRUE;
      }
    }
  }
  return FALSE;
}

/* The value of an expression, as LexExpression() would give it: that of a
 * string is its address.  Else 0, and lint_unknown. */
I64 lint_value(Node *n) {
  I64 v = 0;
  Bool f;
  lint_unknown = FALSE;
  if (n->kind == N_STR) return (I64)n->str;
  if (value_of(n, &v, &f)) return v;
  lint_unknown = TRUE;
  return 0;
}

/* ------------------------------------------------------------ functions */

static struct VarPos { CMemberLst *m; LintPos at, no_warn; } *vars;       /* where the names of its variables are */
static I64 nvars, cap_vars;
static I64 first_var;              /* the first that is of this function, and not of one with a #exe block around it */

void lint_var(CMemberLst *m) {
  if (nvars == cap_vars) vars = need_mem(realloc(vars, (cap_vars = cap_vars ? 2 * cap_vars : 64) * sizeof *vars));
  vars[nvars++] = (struct VarPos){m, lint_name, lint_name};
}

static struct VarPos *var_named(CMemberLst *m) {
  for (I64 i = nvars - 1; i >= 0; i--)
    if (vars[i].m == m) return &vars[i];
  return NULL;
}

static LintPos var_pos(CMemberLst *m) {
  const struct VarPos *v = var_named(m);
  return v ? v->at : lint_pos;
}

/* no_warn has its name. */
void lint_no_warn(CMemberLst *m) {
  struct VarPos *v = var_named(m);
  if (v) v->no_warn = lint_pos;
}

/* What the compiler says when it chooses registers. */
void lint_reg_var(const char *what, CMemberLst *m) {
  const char *const name = (char *)m->str;
  if (!strcmp(what, "Can't reg var")) lint_at(var_pos(m), 324, "'%s' can't be in a register", name);
  else if (!strcmp(what, "Reg in use")) lint_at(var_pos(m), 324, "Another variable has the register that '%s' asks for", name);
  else lint_at(var_pos(m), 324, "'%s' is in a register, which has 64 bits: it doesn't wrap around as its type does", name);
}

/* A function begins, or a statement outside of functions. */
void lint_fun_begin(void) {
  nvars = first_var;
  fun_errors = errors;
  in_try = NULL;
  catches = 0;
  said_forget();
}

/* All of f was read, and its name was at at: what the compiler says about it
 * then.  Not after an error, for then something of it is missing: FALSE. */
Bool lint_fun_end(Prs *p, CHashFun *f, LintPos at) {
  CCmpCtrl *cc = p->cc;
  said_forget();
  fun_at = at;
  if (errors != fun_errors) return FALSE;
  if (f->return_class->size && !(cc->flags & CCF_HAS_RETURN) && !lint_is_any(f->return_class))
    lint_at(at, 321, "'%s' returns no value", f->str);
  for (CMemberLst *m = f->member_lst_and_root; m; m = m->next)
    if (m->flags & MLF_NO_UNUSED_WARN) {
      const struct VarPos *v = var_named(m);
      if (m->use_cnt > 1 && StrCmp(m->str, (U8 *)"_anon_")) lint_at(v ? v->no_warn : lint_pos, 318, "'%s' is used, so no_warn has no use", m->str);
    } else if (!m->use_cnt && Bt(&cc->opts, OPTf_WARN_UNUSED_VAR))
      lint_at(var_pos(m), 317, "'%s' is never used", m->str);
  return TRUE;
}

/* ------------------------------------------------------------ labels, and the blocks they are in */

void lint_block_begin(Prs *p, Bool is_catch) {
  struct Block *b = palloc(p, sizeof *b);
  b->up = in_try;
  in_try = b;
  catches += is_catch;
}

void lint_block_end(Bool is_catch) {
  in_try = in_try->up;
  catches -= is_catch;
}

/* TRUE: that was all. */
Bool lint_return(Prs *p) {
  CCmpCtrl *cc = p->cc;
  if (catches) lint(323, "A return in a catch block: on TempleOS it can end up in the wrong place");
  if (p->fun) return FALSE;
  lint(322, "return is for functions");
  if (Lex(cc) != ';') prs_expr(p);
  return TRUE;
}

/* A goto whose label was still to come. */
typedef struct LintGoto { struct LintGoto *next; LintPos at; struct Block *blk; } LintGoto;

static Bool within(const struct Block *inner, const struct Block *outer) {
  for (; inner; inner = inner->up)
    if (inner == outer) return TRUE;
  return !outer;
}

static void goto_check(const struct Block *from, const struct Block *to, LintPos at, const U8 *name) {
  if (from != to) lint_at(at, 411, "This goto %s a try or catch block, to '%s'", within(from, to) ? "leaves" : "enters", name);
}

static void goto_at(Prs *p, GotoLbl *g, LintPos at) {
  if (g->defined) {
    goto_check(in_try, g->blk, at, g->name);
    return;
  }
  LintGoto *j = palloc(p, sizeof *j);
  *j = (LintGoto){g->gotos, at, in_try};
  g->gotos = j;
}

void lint_goto(Prs *p, GotoLbl *g) { goto_at(p, g, lint_pos); }

/* An asm block in a function has a label that is none of its own. */
void lint_asm_goto(Prs *p, const U8 *name, LintPos at) {
  GotoLbl *g = goto_find(p, name);
  if (!g) g = goto_new(p, StrNew(name, NULL));
  g->use_cnt++;
  goto_at(p, g, at);
}

void lint_label(GotoLbl *g, LintPos at) {
  g->at = at;
  g->blk = in_try;
  for (LintGoto *j = g->gotos; j; j = j->next) goto_check(j->blk, in_try, j->at, g->name);
}

/* The labels of a function, once all of it was read. */
void lint_labels(Prs *p, Bool (*asm_uses)(Prs *p, const U8 *name)) {
  if (errors != fun_errors) return;
  for (GotoLbl *g = p->gotos; g; g = g->next)
    if (!g->defined) {
      LintGoto *j = g->gotos;
      while (j && j->next) j = j->next;
      if (j) lint_at(j->at, 406, "The function has no label '%s'", g->name);
    } else if (!g->use_cnt && !asm_uses(p, g->name))
      lint_at(g->at, 408, "No goto uses the label '%s'", g->name);
}

/* ------------------------------------------------------------ Print()'s formats */

/* What StrPrintJoin() takes for the code of a format that begins with the %
 * at s: *_code, 0 at the format's end, and an argument for each * before it.
 * It returns what is behind the code. */
static const U8 *fmt_code(const U8 *s, U8 *_code, I64 *_stars) {
  *_stars = 0;
#define NUMBER() do { while (isdigit(*s)) s++; if (*s == '*') { s++; ++*_stars; } } while (0)
  if (*++s == '-') s++;
  NUMBER();
  if (*s == '.') {
    s++;
    NUMBER();
  }
  while (*s && strchr("$/,tlh", *s))
    if (*s++ == 'h') {
      if (*s == '?') s++;
      else if (*s == '*') {
        s++;
        ++*_stars;
      } else {
        if (*s == '-') s++;
        while (isdigit(*s)) s++;
      }
    }
#undef NUMBER
  *_code = *s;
  return s + (*s != 0);
}

/* The arguments of the format s: a letter for each, f for an F64, i for a
 * number that is none, and x for others.  The first code that Print()
 * doesn't know: *bad. */
static I64 fmt_args(const U8 *s, char *kinds, I64 max, char *bad, size_t size) {
  I64 n = 0, stars;
  U8 code;
#define TAKES(k) do { if (n < max) kinds[n] = (k); n++; } while (0)
  *bad = 0;
  while (*s) {
    if (*s != '%') {
      s++;
      continue;
    }
    s = fmt_code(s, &code, &stars);
    while (stars--) TAKES('i');
    if (code && strchr("du", code)) TAKES('i');
    else if (code && strchr("feg", code)) TAKES('f');
    else if (code && strchr("nxXbBcCsSqQDTFpP", code)) TAKES('x');
    else if (code == 'z' || code == 'Z') {
      TAKES('i');
      TAKES('x');
    } else if (code != '%' && !*bad) {
      if (!code) snprintf(bad, size, "The format ends behind a %%");
      else if (32 < code && code < 127) snprintf(bad, size, "A format has no code '%c'", code);
      else snprintf(bad, size, "A %% without a code");
    }
  }
#undef TAKES
  return n;
}

/* May the integer n hold the bits of an F64?  In TempleOS's own code those
 * that come from memory do: Fs->answer. */
static Bool may_hold_f64(Node *n) {
  CHashClass *c = fwdc(n->cls);
  if (c->ptr_stars_cnt || (c->raw_type != RT_I64 && c->raw_type != RT_U64)) return FALSE;
  return n->kind == N_DEREF || (n->kind == N_LOCAL && n->var && fwdc(n->var->member_class) != c) ||
         (n->kind == N_GLOBAL && (U8 *)n->base != n->gaddr);
}

/* The call of F(...,U8 *fmt,...), or a string as a statement. */
static void format_check(CHashFun *f, Node *call, LintPos at) {
  I64 i = 0;
  CMemberLst *m = f->member_lst_and_root;
  while (m && m->next && !(m->next->flags & MLF_DOT_DOT_DOT)) m = m->next, i++;
  if (!m || !m->next || i >= call->nfixed || StrCmp(m->str, (U8 *)"fmt") || call->args[i]->kind != N_STR) return;
  char kinds[256], bad[100];
  const I64 has = call->nargs - call->nfixed, n = fmt_args(call->args[i]->str, kinds, sizeof kinds, bad, sizeof bad);
  if (*bad) lint_at(at, 703, "%s", bad);
  if (n > has) lint_at(at, 701, "The format needs %ld argument%s, and there %s %ld", (long)n, n == 1 ? "" : "s", has == 1 ? "is" : "are", (long)has);
  else if (n < has) lint_at(at, 702, "The format has no use for the last %ld of the %ld arguments", (long)(has - n), (long)has);
  for (I64 k = 0; k < has && k < n && k < (I64)sizeof kinds; k++) {
    CHashClass *c = fwdc(call->args[call->nfixed + k]->cls);
    if (lint_is_any(c) || call->args[call->nfixed + k]->dim) continue;
    const Bool f64 = c->raw_type == RT_F64 && !c->ptr_stars_cnt;
    if (kinds[k] == 'f' && !f64 && !may_hold_f64(call->args[call->nfixed + k])) lint_at(at, 704, "The format takes argument %ld for an F64, and it is none", (long)k + 1);
    if (kinds[k] == 'i' && f64) lint_at(at, 704, "The format takes argument %ld for an integer, and it is an F64", (long)k + 1);
  }
}

/* Nothing runs here, but a program can make #defines as it runs, with
 * DefinePrint("NAME","%d",n), and source text, with #exe {StreamPrint(...)}.
 * Much of that can be told without running it.
 *
 * A function that does so does it where it is called: */
typedef struct Makes {
  struct Makes *next;
  CHashFun *in;
  const U8 *name, *text;        /* a #define, or without a name source text; NULL: any */
} Makes;
static Makes *makes;

static Makes *makes_add(CHashFun *in, const U8 *name, const U8 *text) {
  Makes *m = need_mem(calloc(1, sizeof *m));
  *m = (Makes){makes, in, name ? StrNew(name, NULL) : NULL, text ? StrNew(text, NULL) : NULL};
  return makes = m;
}

static void define(const U8 *name, const U8 *text) {
  if (HashFind(name, Fs->hash_table, HTT_DEFINE_STR, 1)) return;
  CHashDefineStr *d = CAlloc(sizeof *d, NULL);
  d->str = StrNew(name, NULL);
  d->type = HTT_DEFINE_STR;
  d->data = StrNew(text, NULL);
  d->cnt = -1;
  HashAdd((CHash *)d, Fs->hash_table);
}

/* Is n the call of one that makes a #define?  *_text: a string, or a number
 * that nobody knows. */
static Bool is_define(Node *n, const U8 **_text) {
  const char *f = (char *)n->fun->str;
  if ((strcmp(f, "DefinePrint") && strcmp(f, "DefineLoad") && strcmp(f, "DefineLstLoad")) || n->nargs < 2 || n->args[0]->kind != N_STR) return FALSE;
  const Bool str = !strcmp(f, "DefineLstLoad") || (n->args[1]->kind == N_STR && *n->args[1]->str == '"');
  *_text = (U8 *)(str ? "\"\"" : UNKNOWN);
  return TRUE;
}

/* The text of the #exe block that is being compiled. */
static struct LintExe exe;

/* The names in text that isn't compiled here: they may be defined. */
static void made_add(const U8 *text) {
  if (nmade == cap_made) made = need_mem(realloc(made, (cap_made = 2 * cap_made + 16) * sizeof *made));
  made[nmade++] = StrNew(text, NULL);
}

/* What StreamPrint() makes of the format s: UNKNOWN stands for a number that
 * nobody knows, and inside of quotes nothing does.  NULL: that isn't enough
 * to go on with, and then vague says whether it can declare any name. */
static U8 *stream_text(const U8 *s) {
  static const char hex[] = "xXbB";
  U8 *const res = MAlloc(StrLen(s) * (I64)sizeof UNKNOWN + 1, NULL), *d = res, code;
  I64 parens_in = 0, stars;
  while (*s) {
    if (*s != '%') {
      if (*s == '\\' && exe.quote && s[1]) *d++ = *s++;
      else if (exe.quote) exe.quote = *s == exe.quote ? 0 : exe.quote;
      else if (*s == '"' || *s == '\'') exe.quote = *s;
      else if (*s == '(') parens_in++;
      else if (*s == ')') parens_in--;
      *d++ = *s++;
      continue;
    }
    s = fmt_code(s, &code, &stars);
    if (code == '%') *d++ = '%';
    if (code == '%' || exe.quote) continue;
    const Bool number = code && strchr("duxXbBnfeg", code);
    if (number && d - res >= 2 && d[-2] == '0' && strchr(hex, d[-1]) && (d - res == 2 || !is_word(d[-3]))) d -= 2;      /* 0x%X */
    if (!number || (d > res && is_word(d[-1])) || is_word(*s) || *s == '.') {
      const U8 *before = d;
      while (before > res && isspace(before[-1])) before--;
      if (parens_in <= 0 && (before == res || before[-1] != '=')) vague = TRUE;
      Free(res);
      return NULL;
    }
    d = (U8 *)stpcpy((char *)d, UNKNOWN);
  }
  *d = 0;
  return res;
}

/* A part of a #exe block's text, the format fmt or (NULL) any.  sure: this
 * runs, and once. */
static void stream_part(const U8 *fmt, Bool sure, LintPos at) {
  U8 *text = fmt ? stream_text(fmt) : NULL;
  if ((!text || !sure) && !exe.unknown) {
    exe.unknown = TRUE;
    exe.at = at;
    if (exe.text) made_add(exe.text);
  }
  if (!fmt) vague = TRUE;
  else if (exe.unknown) made_add(fmt);
  else renew(&exe.text, MStrPrint((U8 *)"%s%s", exe.text ? exe.text : (U8 *)"", text));
  Free(text);
}

void lint_exe_begin(struct LintExe *was) {
  *was = exe;
  was->nested = nested;
  was->catches = catches;
  was->first_var = first_var;
  was->fun_errors = fun_errors;
  was->stmt_errors = stmt_errors;
  was->in_try = in_try;
  exe = (struct LintExe){0};
  nested = catches = 0;
  first_var = nvars;
  in_try = NULL;
}

/* Its text, to be compiled next; NULL: there is none, or it isn't known. */
U8 *lint_exe_end(struct LintExe *was) {
  U8 *text = exe.text;
  if (exe.unknown) {
    lint_at(exe.at, 210, "The source text that this makes isn't checked");
    Free(text);
    text = NULL;
  }
  exe = *was;
  nested = was->nested;
  catches = was->catches;
  nvars = first_var;
  first_var = was->first_var;
  fun_errors = was->fun_errors;
  stmt_errors = was->stmt_errors;
  in_try = was->in_try;
  return text;
}

/* A call, in the function in or (NULL) in what runs right away. */
static void makes_note(Prs *p, Node *call, LintPos at) {
  const U8 *text, *const f = call->fun->str;
  Makes *const had = makes;
  const Bool prints = !StrCmp(f, (U8 *)"StreamPrint") && call->nargs;
  const U8 *fmt = prints && call->args[0]->kind == N_STR ? call->args[0]->str : NULL;
  if (!p->fun && !(p->cc->flags & CCF_EXE_BLK)) return;         /* lint_ran() */
  if (prints && p->fun) makes_add(p->fun, NULL, fmt);
  else if (prints) stream_part(fmt, nested == 1, at);
  else if (p->fun && is_define(call, &text)) makes_add(p->fun, call->args[0]->str, text);
  else if (call->fun != p->fun)
    for (Makes *m = had; m; m = m->next) {
      if (m->in != call->fun) continue;
      if (p->fun) makes_add(p->fun, m->name, m->text);
      else if (!m->name) stream_part(m->text, FALSE, at);
    }
}

/* A call, of a function whose name is at at. */
void lint_called(Prs *p, CHashFun *f, Node *call, LintPos at) {
  if (Bt(&f->flags, Ff_DOT_DOT_DOT)) format_check(f, call, at);
  if (call->kind == N_CALL && call->fun && call->fun->str) makes_note(p, call, at);
}

/* A statement outside of functions, just before its ;.  Some calls have to
 * do with the source that follows: these are carried out. */
void lint_ran(Prs *p, Node *n) {
  CCmpCtrl *cc = p->cc;
  const U8 *text;
  if (n->kind != N_CALL || !n->fun || !n->fun->str) return;
  for (Makes *m = makes; m; m = m->next)
    if (m->in == n->fun && m->name) define(m->name, m->text);
  if (n->nargs < 1) return;
  const char *name = (char *)n->fun->str;
  const I64 a = lint_value(n->args[0]);
  const Bool known = !lint_unknown, str = n->args[0]->kind == N_STR;
  if (!strcmp(name, "Cd")) {
    if (str) Cd((U8 *)a, FALSE);
  } else if (!strcmp(name, "Option") && n->nargs > 1 && known) {
    const I64 on = lint_value(n->args[1]);
    if (!lint_unknown && 0 <= a && a < 64) BEqu(&cc->opts, a, on != 0);
  } else if (is_define(n, &text))
    define(n->args[0]->str, text);
  else if (!strcmp(name, "RegDft") && n->nargs > 1 && n->args[1]->kind == N_STR && cc->token == ';')
    LexIncludeStr(cc, (U8 *)"RegDft", StrNew(n->args[1]->str, NULL), FALSE);
}

/* ------------------------------------------------------------ all of it */

void lint_init(void) {
  lint_any = cls_new();
  lint_any->str = StrNew((U8 *)"?", NULL);
  lint_any->raw_type = RT_I64;
  lint_any->size = 8;
  Bts(&lint_any->flags, Cf_INTERNAL_TYPE);
  CHashGlblVar *g = CAlloc(sizeof *g, NULL);
  g->str = StrNew((U8 *)UNKNOWN, NULL);
  g->type = HTT_GLBL_VAR;
  g->var_class = lint_any;
  g->data_addr = CAlloc(8, NULL);
  HashAdd((CHash *)g, cmp.asm_hash);
}

/* Reads all that cc has, which is the text of file, and says what is wrong
 * with it. */
void lint_compile(CCmpCtrl *cc, LintFile *file) {
  volatile Bool begun = FALSE;
  volatile I64 stuck = 0, last = -1;
  const I64 flags = cc->flags & ~CCF_USE_LAST_U16;
  braces = parens = nested = nmade = first_var = 0;
  asm_blocks = !(cc->flags & CCF_AOT_COMPILE);
  vague = lint_alone;
  skipping = FALSE;
  hold.rule = 0;
  open_push(cc->lex_include_stk, file);
  QueIns(cc, Fs->last_cc);
  do {
    KTRY {
      if (!begun) {
        begun = TRUE;
        Lex(cc);
      }
      while (cc->token) {
        lint_fun_begin();
        LexStmt2Bin(cc, NULL, CMPF_PRS_SEMICOLON);
        if (tokens == last) Lex(cc);
        last = tokens;
      }
    } KCATCH {
      lint_thrown(Fs->except_ch);
      hold.rule = 0;
      skipping = FALSE;
      cc->flags = (cc->flags & CCF_USE_LAST_U16) | flags;
      if (tokens == last && ++stuck > 100) cc->token = TK_EOF;
      last = tokens;
    } KEND
  } while (cc->token);
  QueRem(cc);
  while (opened) lint_file_end(opened->f);
  asm_later_check(cc);
  later_check();
}
