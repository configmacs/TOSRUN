/* flow.c --- where the steps of a function lead, before gen.c makes code of
 * them.
 *
 * As TempleOS does, it leaves out a condition whose value is known, lets a
 * jump to a jump go to where that one goes (OptPass012.HC, OptPass3.HC),
 * and leaves out what nothing gets to (OptPass4.HC).  regs.c has counted
 * the variables by then: TempleOS counts those in there, too.
 *
 * (To test a loop's condition at its end, for one jump less each time
 * around, made no difference that could be measured.) */
#include "gen.h"

/* Is n, a condition, always true (1), or never (0)?  -1: that depends. */
static int known(Prs *p, Node *n) {
  Bool no = FALSE;
  while (n->kind == N_CAST || n->kind == N_NOT) {
    no ^= n->kind == N_NOT;
    n = n->a;
  }
  if (n->kind == N_NUM && !n->is_addr) return (n->ival != 0) ^ no;
  if (n->kind != N_FNUM) return -1;
  const I64 v = f2i(n->fval);                  /* -0.0 is true in TempleOS: see truth() */
  return ((fix_on(p->cc, FIX_FLOAT_COMPARE) ? v & I64_MAX : v) != 0) ^ no;
}

/* Conditions that are known go, or become jumps.  And each label gets to
 * know the first step after it that is none. */
static void conditions(Prs *p) {
  Step *first = NULL, *s;                      /* first: of the labels just before s */
  for (Step **at = &p->steps; (s = *at); at = &s->next) {
    for (int k; s && s->kind == S_COND && (k = known(p, s->n)) >= 0; s = *at) {
      if (k == s->sense) {
        s->kind = S_JMP;
        s->n = NULL;
        break;
      }
      *at = s->next;
    }
    if (!s) break;
    if (s->kind == S_LABEL) {
      if (!first) first = s;
    } else
      for (; first; first = first->next == s ? NULL : first->next) first->to = s;
  }
}

/* Where a jump to l gets to, past all jumps that are there. */
static Label *goal(Prs *p, Label *l) {
  if (l->goal) return l->goal;
  Label *g = l;
  for (I64 n = 0; n < 100 && g->at; n++) {     /* a loop may do nothing but jump */
    const Step *s = g->at->to;
    if (s && s->kind == S_JMP) g = s->l;
    else {
      if (p->fun && (!s || (s->kind == S_LEAVE && !s->n))) g = p->lb_return;
      break;
    }
  }
  return l->goal = g;
}

static void goals(Prs *p) {
  for (Step *s = p->steps; s; s = s->next)
    if (s->kind == S_JMP || s->kind == S_COND) s->l = goal(p, s->l);
    else if (s->kind == S_SWITCH) {
      Switch *sw = s->sw;
      sw->dft = goal(p, sw->dft);
      for (I64 i = 0; i < sw->range; i++)
        if (sw->table[i]) sw->table[i] = goal(p, sw->table[i]);
    }
}

/* s is reached: *_todo, a list by way of then, has it until it is seen to
 * where that leads. */
static void reach(Step **_todo, Step *s) {
  if (!s || s->live) return;
  s->live = TRUE;
  s->then = *_todo;
  *_todo = s;
}

/* Which steps does something get to?  asm stays anyway.  What is not HolyC
 * may jump to its labels, and it to those of the function. */
static void reach_all(Prs *p) {
  Step *todo = NULL;
  reach(&todo, p->steps);
  if (p->has_asm) {
    for (Step *s = p->steps; s; s = s->next)
      if (s->kind == S_ASM) reach(&todo, s);
    for (GotoLbl *g = p->gotos; g; g = g->next) reach(&todo, g->l->at);
  }
  while (todo) {
    Step *s = todo;
    todo = s->then;
    switch (s->kind) {
      case S_LEAVE: case S_RET: continue;
      case S_JMP: reach(&todo, s->l->at); continue;
      case S_COND: case S_CALL_LABEL: case S_PUSH_LABEL: reach(&todo, s->l->at); break;
      case S_SWITCH:
        reach(&todo, s->sw->dft->at);
        for (I64 i = 0; i < s->sw->range; i++)
          if (s->sw->table[i]) reach(&todo, s->sw->table[i]->at);
        continue;
    }
    reach(&todo, s->next);
  }
}

/* After regs_choose(), before the code is made. */
void flow(Prs *p) {
  I64 n = 0;
  Step *s, *last = NULL;
  if (!p->steps || !p->steps->next) return;
  conditions(p);
  goals(p);
  reach_all(p);
  for (Step **at = &p->steps; (s = *at);) {
    if (!s->live) {
      *at = s->next;
      continue;
    }
    if (s->kind != S_LABEL) n++;
    s->no = n;
    s->then = NULL;
    last = s;
    at = &s->next;
  }
  p->last_step = last;
  p->step_cnt = n;
}
