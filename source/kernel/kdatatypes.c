/* kdatatypes.c --- Kernel/KDataTypes.HC: linked lists, queues, queue
 * vectors and FIFOs.
 *
 * TempleOS guards a FIFO with CLI: its producer is an interrupt on the
 * same CPU.  In TOSRUN interrupts are delivered between tasks on CPU 0 (see
 * kbd.c), so a FIFO has one producer and one consumer at a time and
 * needs no lock; the pointers are still read and written atomically so
 * a FIFO shared across CPUs stays consistent. */
#include "../tosrun.h"
#include "kernel.h"

void LinkedLstDel(U8 **_lst) {
  U8 **tmpl;
  while (_lst) {
    tmpl = (U8 **)*_lst;
    Free(_lst);
    _lst = tmpl;
  }
}

U8 *LinkedLstCopy(U8 **_lst, CTask *mem_task) {
  U8 *res = NULL, **tmpl = &res;
  while (_lst) {
    tmpl = (U8 **)(*tmpl = MAllocIdent(_lst, mem_task));
    _lst = (U8 **)*_lst;
  }
  return res;
}

I64 LinkedLstCnt(U8 **_lst) {
  I64 res = 0;
  while (_lst) {
    res++;
    _lst = (U8 **)*_lst;
  }
  return res;
}

I64 LinkedLstSize(U8 **_lst) {
  I64 res = 0;
  while (_lst) {
    res += MSize2(_lst);
    _lst = (U8 **)*_lst;
  }
  return res;
}

void QueDel(CQue *head, Bool querem) {
  CQue *tmpq = head->next, *tmpq1;
  while (tmpq != head) {
    tmpq1 = tmpq->next;
    if (querem) QueRem(tmpq);
    Free(tmpq);
    tmpq = tmpq1;
  }
}

CQue *QueCopy(CQue *head, CTask *mem_task) {
  CQue *res = MAllocIdent(head, mem_task), *tmpq = head->next, *tmpq1;
  QueInit(res);
  while (tmpq != head) {
    tmpq1 = MAllocIdent(tmpq, mem_task);
    QueIns(tmpq1, res->last);
    tmpq = tmpq->next;
  }
  return res;
}

I64 QueCnt(CQue *head) {
  CQue *tmpq = head->next;
  I64 res = 0;
  while (tmpq != head) {
    res++;
    tmpq = tmpq->next;
  }
  return res;
}

I64 QueSize(CQue *head) {
  CQue *tmpq = head->next;
  I64 res = 0;
  while (tmpq != head) {
    res += MSize2(tmpq);
    tmpq = tmpq->next;
  }
  return res;
}

CQueVectU8 *QueVectU8New(I64 min_idx) {
  CQueVectU8 *res = MAlloc(sizeof(CQueVectU8), NULL);
  QueInit(res);
  res->total_cnt = res->node_cnt = 0;
  res->min_idx = min_idx;
  return res;
}

void QueVectU8Put(CQueVectU8 *v, I64 idx, U8 ch) {
  CQueVectU8 *tmpv;
  idx -= v->min_idx;
  if (idx < 0) return;
  if (idx < v->total_cnt) {
    tmpv = v;
    do {
      idx -= tmpv->node_cnt;
      if (idx < 0) {
        tmpv->body[idx + tmpv->node_cnt] = ch;
        return;
      }
      tmpv = tmpv->next;
    } while (tmpv != v);
  } else
    idx -= v->total_cnt;
  for (;;) {
    tmpv = v->last;
    if (tmpv->node_cnt >= QUE_VECT_U8_CNT) {
      tmpv = MAlloc(sizeof(CQueVectU8), NULL);
      tmpv->node_cnt = 0;
      QueIns(tmpv, v->last);
    }
    if (idx--) {
      tmpv->body[tmpv->node_cnt++] = 0;
      v->total_cnt++;
    } else {
      tmpv->body[tmpv->node_cnt++] = ch;
      v->total_cnt++;
      break;
    }
  }
}

void QueVectU8Del(CQueVectU8 *v) {
  if (v) {
    QueDel((CQue *)v, FALSE);
    Free(v);
  }
}

I64 QueVectU8Get(CQueVectU8 *v, I64 idx) {
  CQueVectU8 *tmpv;
  idx -= v->min_idx;
  if (!(0 <= idx && idx < v->total_cnt)) return 0;
  tmpv = v;
  do {
    idx -= tmpv->node_cnt;
    if (idx < 0) return tmpv->body[idx + tmpv->node_cnt];
    tmpv = tmpv->next;
  } while (tmpv != v);
  return 0;
}

/* ------------------------------------------------------------ FIFOs */

#define LD(p) __atomic_load_n(&(p), __ATOMIC_ACQUIRE)
#define ST(p, v) __atomic_store_n(&(p), (v), __ATOMIC_RELEASE)

CFifoU8 *FifoU8New(I64 size, CTask *mem_task) {
  if (!mem_task) mem_task = Fs;
  CFifoU8 *f = MAlloc(sizeof(CFifoU8), mem_task);
  f->buf = MAlloc(size, mem_task);
  f->mask = size - 1;
  f->in_ptr = 0;
  f->out_ptr = 0;
  return f;
}

void FifoU8Del(CFifoU8 *f) {
  Free(f->buf);
  Free(f);
}

Bool FifoU8Ins(CFifoU8 *f, U8 b) {
  I64 in = LD(f->in_ptr), new_in_ptr = (in + 1) & f->mask;
  if (new_in_ptr == LD(f->out_ptr)) return FALSE;
  f->buf[in] = b;
  ST(f->in_ptr, new_in_ptr);
  return TRUE;
}

Bool FifoU8Rem(CFifoU8 *f, U8 *_b) {
  I64 out = LD(f->out_ptr);
  if (LD(f->in_ptr) == out) return FALSE;
  *_b = f->buf[out];
  ST(f->out_ptr, (out + 1) & f->mask);
  return TRUE;
}

Bool FifoU8Peek(CFifoU8 *f, U8 *_b) {
  I64 out = LD(f->out_ptr);
  if (LD(f->in_ptr) == out) return FALSE;
  *_b = f->buf[out];
  return TRUE;
}

void FifoU8Flush(CFifoU8 *f) { ST(f->out_ptr, LD(f->in_ptr)); }

I64 FifoU8Cnt(CFifoU8 *f) {
  I64 in = LD(f->in_ptr), out = LD(f->out_ptr);
  if (out > in) return f->mask + 1 - (out - in);
  return in - out;
}

CFifoI64 *FifoI64New(I64 size, CTask *mem_task) {
  if (!mem_task) mem_task = Fs;
  CFifoI64 *f = MAlloc(sizeof(CFifoI64), mem_task);
  f->buf = MAlloc(size * sizeof(I64), mem_task);
  f->mask = size - 1;
  f->in_ptr = 0;
  f->out_ptr = 0;
  return f;
}

void FifoI64Del(CFifoI64 *f) {
  Free(f->buf);
  Free(f);
}

Bool FifoI64Ins(CFifoI64 *f, I64 q) {
  I64 in = LD(f->in_ptr), new_in_ptr = (in + 1) & f->mask;
  if (new_in_ptr == LD(f->out_ptr)) return FALSE;
  f->buf[in] = q;
  ST(f->in_ptr, new_in_ptr);
  return TRUE;
}

Bool FifoI64Rem(CFifoI64 *f, I64 *_q) {
  I64 out = LD(f->out_ptr);
  if (LD(f->in_ptr) == out) return FALSE;
  *_q = f->buf[out];
  ST(f->out_ptr, (out + 1) & f->mask);
  return TRUE;
}

Bool FifoI64Peek(CFifoI64 *f, I64 *_q) {
  I64 out = LD(f->out_ptr);
  if (LD(f->in_ptr) == out) return FALSE;
  *_q = f->buf[out];
  return TRUE;
}

void FifoI64Flush(CFifoI64 *f) { ST(f->out_ptr, LD(f->in_ptr)); }

I64 FifoI64Cnt(CFifoI64 *f) {
  I64 in = LD(f->in_ptr), out = LD(f->out_ptr);
  if (out > in) return f->mask + 1 - (out - in);
  return in - out;
}
