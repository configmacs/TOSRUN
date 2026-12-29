/* job.c --- jobs and messages between tasks (Kernel/Job.HC,
 * Kernel/SerialDev/Message.HC, JobQue from Kernel/MultiProc.HC).
 *
 * A task's srv_ctrl holds jobs waiting for it (text to compile, messages,
 * calls) and jobs it finished for others.  Messages are jobs too. */
#include "../tosrun.h"
#include "kernel.h"
#include "../host/host.h"
#include "../hc/hc.h"
#ifdef TOSRUN_RT
RT_WEAK(ExePutS);                  /* a program without jobs of text has no compiler */
RT_WEAK(RawPutChar);
#define HAS_RAW (RawPutChar != NULL)
Bool rt_key_wanted(void) __attribute__((weak));     /* rt/term.c: a task looks for keys; TRUE: there is one now */
Bool rt_key_end(void) __attribute__((weak));
#else
#define HAS_RAW TRUE
#endif

void JobDel(CJob *tmpc) {
  Free(tmpc->aux_str);
  Free(tmpc);
}

void JobQueDel(CJob *head) {
  CJob *tmpc = head->next, *tmpc1;
  while (tmpc != head) {
    tmpc1 = tmpc->next;
    QueRem(tmpc);
    JobDel(tmpc);
    tmpc = tmpc1;
  }
}

void JobCtrlInit(CJobCtrl *ctrl) {
  QueInit((CJob *)&ctrl->next_waiting);
  QueInit((CJob *)&ctrl->next_done);
  ctrl->flags = 0;
}

void core_wake(CCPU *c);

void TaskRstAwaitingMsg(CTask *task) {
  if (!task) task = Fs;
  do {
    if (TaskValidate(task)) {
      LBtr(&task->task_flags, TASKf_AWAITING_MSG);
      core_wake(task->gs);
    } else
      break;
  } while ((task = task->popup_task));
}

#define LOCK(c) task_lock(&(c)->flags, JOBCf_LOCKED)
#define UNLOCK(c) spin_unlock_bit(&(c)->flags, JOBCf_LOCKED)

#define WAITING(c) ((CJob *)&(c)->next_waiting)
#define DONE(c) ((CJob *)&(c)->next_done)

CJob *TaskExe(CTask *srv, CTask *master, U8 *data, I64 flags) {
  RT_NEED(ExePutS);
  if (!data || !TaskValidate(srv) || (master && !TaskValidate(master)) ||
      (srv->popup_task && !Bt(&srv->task_flags, TASKf_FILTER_INPUT)))
    return NULL;
  CJob *res = ACAlloc(sizeof(CJob));
  res->master_task = master;
  res->job_code = JOBT_EXE_STR;
  res->flags = flags;
  res->aux_str = AStrNew(data);
  res->ctrl = &srv->srv_ctrl;
  LOCK(&srv->srv_ctrl);
  if (!TaskValidate(srv)) {
    UNLOCK(&srv->srv_ctrl);
    JobDel(res);
    return NULL;
  }
  LBtr(&srv->task_flags, TASKf_IDLE);
  /* Suspended before the job is queued, so that the job's end, which
   * wakes the master (JobRunOne()), comes after.  TempleOS suspends it
   * after: when the job ends first, on another CPU, the master sleeps
   * for good. */
  if (Bt(&flags, JOBf_WAKE_MASTER)) Suspend(master, TRUE);
  QueIns(res, srv->srv_ctrl.last_waiting);
  UNLOCK(&srv->srv_ctrl);
  TaskRstAwaitingMsg(srv);
  if (Bt(&flags, JOBf_WAKE_MASTER)) Yield();
  return res;
}

void InputFilterTask(void);

CJob *TaskText(CTask *srv, CTask *master, U8 *data, I64 flags) {
  if (!data || !TaskValidate(srv) || (master && !TaskValidate(master)) ||
      (srv->popup_task && !Bt(&srv->task_flags, TASKf_FILTER_INPUT)))
    return NULL;
  CJob *res = ACAlloc(sizeof(CJob));
  res->master_task = master;
  res->job_code = JOBT_TEXT_INPUT;
  res->flags = flags;
  res->aux_str = AStrNew(data);
  CTask *task = srv->last_input_filter_task;
  if (Bt(&flags, JOBf_HIGHEST_PRIORITY) || task == srv) {
    if (task != srv) TaskWait(srv, FALSE);
    task = Spawn(C2HC(InputFilterTask, "", 'v'), NULL, (U8 *)"Input Filter", -1, srv, 0,
                 1 << JOBf_ADD_TO_QUE);
    task->next_input_filter_task = srv->next_input_filter_task;
    task->last_input_filter_task = srv;
    srv->next_input_filter_task = task;
    task->next_input_filter_task->last_input_filter_task = task;
  } else
    task = srv->next_input_filter_task;
  res->ctrl = &task->srv_ctrl;
  LOCK(&task->srv_ctrl);
  if (!TaskValidate(task)) {
    UNLOCK(&task->srv_ctrl);
    JobDel(res);
    res = NULL;
  } else {
    LBtr(&task->task_flags, TASKf_IDLE);
    QueIns(res, task->srv_ctrl.last_waiting);
    UNLOCK(&task->srv_ctrl);
    TaskRstAwaitingMsg(task);
  }
  return res;
}


CJob *TaskMsg(CTask *_srv, CTask *master, I64 msg_code, I64 arg1, I64 arg2, I64 flags) {
  CTask *srv = _srv;
  if (!TaskValidate(srv) || (master && !TaskValidate(master)) ||
      (srv->popup_task && !Bt(&srv->task_flags, TASKf_FILTER_INPUT)))
    return NULL;
  CJob *tmpc = ACAlloc(sizeof(CJob));
  tmpc->master_task = master;
  tmpc->job_code = JOBT_MSG;
  tmpc->msg_code = msg_code < 0 ? -msg_code : msg_code;   /* negative: down and up */
  tmpc->aux1 = arg1;
  tmpc->aux2 = arg2;
  tmpc->flags = flags;
  if (Bt(&sys_semas[SEMA_RECORD_MACRO], 0) && srv != sys_macro_task && msg_code == MSG_KEY_DOWN) {
    CJob *tmpc1 = AMAllocIdent(tmpc);
    QueIns(tmpc1, sys_macro_head.last);
  }
  while (Bt(&srv->task_flags, TASKf_FILTER_INPUT) && !Bt(&flags, JOBf_DONT_FILTER))
    srv = srv->next_input_filter_task;
  tmpc->ctrl = &srv->srv_ctrl;
  LOCK(&srv->srv_ctrl);
  if (!TaskValidate(srv)) {
    UNLOCK(&srv->srv_ctrl);
    JobDel(tmpc);
    tmpc = NULL;
  } else {
    LBtr(&srv->task_flags, TASKf_IDLE);
    QueIns(tmpc, srv->srv_ctrl.last_waiting);
    UNLOCK(&srv->srv_ctrl);
    TaskRstAwaitingMsg(srv);
  }
  if (msg_code < 0) TaskMsg(_srv, master, -msg_code + 1, arg1, arg2, flags);
  return tmpc;
}

Bool JobResScan(CJob *rqst, I64 *_res) {
  CJobCtrl *ctrl;
  if (!rqst || Bt(&rqst->flags, JOBf_DONE)) {
    if (!rqst || rqst->master_task)
      ctrl = &Fs->srv_ctrl;
    else
      ctrl = rqst->ctrl;
    LOCK(ctrl);
    CJob *tmpc1 = DONE(ctrl), *tmpc = tmpc1->next;
    while (tmpc != tmpc1) {
      if (!rqst || rqst == tmpc) {
        QueRem(tmpc);
        UNLOCK(ctrl);
        if (_res) *_res = tmpc->res;
        JobDel(tmpc);
        return TRUE;
      }
      tmpc = tmpc->next;
    }
    UNLOCK(ctrl);
  }
  if (_res) *_res = 0;
  return FALSE;
}

I64 JobResGet(CJob *rqst) {
  I64 res;
  if (!rqst) {
    CJob *tmpc1 = DONE(&Fs->srv_ctrl);
    while (tmpc1 == tmpc1->next) {
      LBts(&Fs->task_flags, TASKf_IDLE);
      Yield();
    }
  } else {
    while (!Bt(&rqst->flags, JOBf_DONE)) {
      LBts(&Fs->task_flags, TASKf_IDLE);
      Yield();
    }
  }
  LBtr(&Fs->task_flags, TASKf_IDLE);
  JobResScan(rqst, &res);
  return res;
}

void TaskWait(CTask *task, Bool cmd_line_pmt) {
  if (!task) task = Fs;
  if (TaskValidate(task)) {
    for (;;) {
      CTask *task1 = task->last_input_filter_task;
      CJob *tmpc1 = WAITING(&task1->srv_ctrl);
      if (task1 == Fs || !TaskValidate(task1) ||
          (tmpc1 == tmpc1->next && Bt(&task1->task_flags, TASKf_IDLE) &&
           (!cmd_line_pmt || Bt(&task1->task_flags, TASKf_CMD_LINE_PMT))))
        break;
      Yield();
    }
  }
}

void PostMsg(CTask *task, I64 msg_code, I64 arg1, I64 arg2, I64 flags) {
  if (TaskValidate(task)) {
    if (Bt(&task->task_flags, TASKf_INPUT_FILTER_TASK))
      TaskMsg(task->last_input_filter_task, NULL, msg_code, arg1, arg2, flags | 1 << JOBf_DONT_FILTER);
    else
      TaskMsg(task, NULL, msg_code, arg1, arg2, flags);
  }
}

void PostMsgWait(CTask *task, I64 msg_code, I64 arg1, I64 arg2, I64 flags) {
  PostMsg(task, msg_code, arg1, arg2, flags);
  TaskWait(task, FALSE);
}

void Msg(I64 msg_code, I64 arg1, I64 arg2, I64 flags) { PostMsg(Fs, msg_code, arg1, arg2, flags); }

#define JOB_DONE 0
#define JOB_CONT 1
#define JOB_EXIT 2

static void *running_job[MP_PROCESSORS_NUM];     /* the function a CPU's Seth task has been sent */

/* Is f true of a function that the CPU runs for somebody, or will? */
Bool job_leads(I64 cpu, Bool (*f)(void *arg, U64 a), void *arg) {
  CJobCtrl *ctrl = &cpu_structs[cpu].seth_task->srv_ctrl;
  LOCK(ctrl);
  Bool res = f(arg, (U64)__atomic_load_n(&running_job[cpu], __ATOMIC_RELAXED));
  for (CJob *j = ctrl->next_waiting; j != WAITING(ctrl) && !res; j = j->next)
    res = (j->job_code == JOBT_CALL || j->job_code == JOBT_SPAWN_TASK) && f(arg, (U64)j->addr);
  UNLOCK(ctrl);
  return res;
}

/* Called with ctrl locked; unlocks it. */
I64 JobRunOne(CJobCtrl *ctrl) {
  CJob *volatile tmpc = ctrl->next_waiting;
  CTask *master;
  I64 flags = tmpc->flags;
  volatile I64 res = Bt(&flags, JOBf_EXIT_ON_COMPLETE) ? JOB_EXIT : JOB_CONT;
  switch (tmpc->job_code) {
    case JOBT_SPAWN_TASK:
      QueRem(tmpc);
      LBts(&tmpc->flags, JOBf_DISPATCHED);
      UNLOCK(ctrl);
      tmpc->spawned_task = NULL;
      KTRY {
        tmpc->spawned_task = Spawn(tmpc->addr, tmpc->fun_arg, tmpc->aux_str ? tmpc->aux_str : (U8 *)"Unnamed", -1,
                                   (CTask *)tmpc->aux1, tmpc->aux2, tmpc->flags);
      } KCATCH {                    /* no memory for its stack: SpawnQue() gives NULL */
        PutExcept(TRUE);
      } KEND
      break;
    case JOBT_CALL: {
      const Bool seth = ctrl == &Gs->seth_task->srv_ctrl;
      void *volatile old = running_job[CPU_NUM];
      if (seth) running_job[CPU_NUM] = tmpc->addr;
      QueRem(tmpc);
      LBts(&tmpc->flags, JOBf_DISPATCHED);
      UNLOCK(ctrl);
      LBtr(&Fs->task_flags, TASKf_IDLE);
      KTRY {
        tmpc->res = hc_call1(tmpc->addr, (I64)tmpc->fun_arg);
      } KCATCH {
        Fs->catch_except = TRUE;
      } KEND
      if (ctrl == &Gs->seth_task->srv_ctrl) running_job[CPU_NUM] = old;
      break;
    }
    case JOBT_EXE_STR:
      QueRem(tmpc);
      LBts(&tmpc->flags, JOBf_DISPATCHED);
      UNLOCK(ctrl);
      LBtr(&Fs->task_flags, TASKf_IDLE);
      KTRY {
        tmpc->res = ExePutS(tmpc->aux_str, NULL, 0, NULL);
      } KCATCH {
        Fs->catch_except = TRUE;
      } KEND
      break;
    default:
      /* Messages, and text, stay for those that read them.  But the Seth
       * tasks of the other CPUs read none, and nobody knows other codes:
       * in TempleOS such a job stays first for ever, and no other one has
       * its turn. */
      if ((tmpc->job_code == JOBT_MSG || tmpc->job_code == JOBT_TEXT_INPUT) && (!CPU_NUM || ctrl != &Gs->seth_task->srv_ctrl)) {
        UNLOCK(ctrl);
        res = JOB_DONE;
        break;
      }
      QueRem(tmpc);
      LBts(&tmpc->flags, JOBf_DISPATCHED);
      UNLOCK(ctrl);
      tmpc->res = 0;
  }
  if (res) {
    if ((master = tmpc->master_task) && !TaskValidate(master)) {      /* it has ended: nobody wants the result */
      JobDel(tmpc);
      return res;
    }
    if (master) {
      if (!Bt(&flags, JOBf_FREE_ON_COMPLETE)) {
        LOCK(&master->srv_ctrl);
        QueIns(tmpc, master->srv_ctrl.last_done);
        LBts(&tmpc->flags, JOBf_DONE);
        UNLOCK(&master->srv_ctrl);
      }
      if (Bt(&flags, JOBf_FOCUS_MASTER) && !Bt(&master->win_inhibit, WIf_SELF_FOCUS)) sys_focus_task = master;
      if (Bt(&flags, JOBf_WAKE_MASTER)) Suspend(master, FALSE);
    }
    if (Bt(&flags, JOBf_FREE_ON_COMPLETE))
      JobDel(tmpc);
    else if (!master) {
      LOCK(ctrl);
      QueIns(tmpc, ctrl->last_done);
      LBts(&tmpc->flags, JOBf_DONE);
      UNLOCK(ctrl);
    }
    if (master) core_wake(master->gs);
  }
  return res;
}

I64 JobsHndlr(I64 run_flags, CTask *task) {
  I64 cnt = 0;
  if (!task) task = Fs;
  for (;;) {
    LOCK(&task->srv_ctrl);
    if (task->srv_ctrl.next_waiting != WAITING(&task->srv_ctrl)) {
      switch (JobRunOne(&task->srv_ctrl)) {
        case JOB_CONT: cnt++; break;
        case JOB_EXIT: Exit(); break;
        case JOB_DONE: return cnt;
      }
    } else {
      UNLOCK(&task->srv_ctrl);
      return cnt;
    }
  }
}

I64 PopUp(U8 *buf, CTask *parent, CTask **_pu_task) {
  I64 res;
  CTask *task = Spawn(C2HC(SrvCmdLine, "i", 'v'), NULL, (U8 *)"Servant", -1, parent, 0, 1 << JOBf_ADD_TO_QUE);
  if (!parent) {
    TaskExe(task, parent, buf, 1 << JOBf_EXIT_ON_COMPLETE | 1 << JOBf_FREE_ON_COMPLETE);
    if (_pu_task) *_pu_task = task;
    return 0;
  }
  Fs->popup_task = task;
  CJob *tmpc = TaskExe(task, parent, buf, 1 << JOBf_WAKE_MASTER | 1 << JOBf_FOCUS_MASTER);
  if (_pu_task) *_pu_task = task;
  JobResScan(tmpc, &res);
  Fs->popup_task = NULL;
  Kill(task, TRUE, FALSE);
  if (_pu_task) *_pu_task = NULL;
  return res;
}

I64 PopUpPrint_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  I64 res = PopUp(buf, Fs, NULL);
  Free(buf);
  return res;
}

I64 Adam_c(U8 *buf) {
  I64 res;
  CJob *tmpc;
  if (Fs == adam_task) {
    tmpc = TaskExe(adam_task, Fs, buf, 0);
    JobsHndlr(RFLAGG_NORMAL, NULL);
  } else {
    TaskWait(adam_task, FALSE);
    tmpc = TaskExe(adam_task, Fs, buf, 1 << JOBf_WAKE_MASTER);
  }
  JobResScan(tmpc, &res);
  return res;
}

I64 Adam_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  I64 res = Adam_c(buf);
  Free(buf);
  return res;
}

static void adam_print(U8 *st) {
#ifdef TOSRUN_RT                   /* Adam has no window */
  out_text(&out_err, st, (I64)strlen((char *)st));
#else
  if (Fs == adam_task)
    PutS(st);
  else if (!IsSingleUser()) {
    U8 *cmd = MStrPrint((U8 *)"PutS(%d);", (I64)st);      /* no text in it: that would stay */
    Adam_c(cmd);
    Free(cmd);
  }
#endif
}

void AdamLog_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  adam_print(buf);
  Free(buf);
}

void AdamErr_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  U8 *st = MStrPrint((U8 *)ST_ERR_ST "%s", (I64)buf);
  adam_print(st);
  Free(st);
  Free(buf);
}

/* Text for another task: it prints the string *_st, a copy of s, then frees
 * it.  In TempleOS that is '"%s",...;', but code with a string constant in it
 * is never freed. */
static U8 *xtalk_code(const char *s, U8 *volatile *_st) {
  *_st = AStrNew((const U8 *)s);
  return MStrPrint(HC_TEXT("PutS(%d);Free(%d);"), (I64)*_st, (I64)*_st);
}

void XTalk_c(CTask *task, const char *s) {
  U8 *volatile st = NULL, *volatile st2 = NULL;
  KTRY {
    st2 = xtalk_code(s, &st);
    if (TaskText(task, NULL, st2, 0)) st = NULL;       /* that task has it now */
  } KCATCH {
    Free(st);
    Free(st2);
    rethrow();
  } KEND
  Free(st);
  Free(st2);
}

void XTalk_hc(CTask *task, U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  XTalk_c(task, (char *)buf);
  Free(buf);
}

void XTalkWait_hc(CTask *task, U8 *fmt, I64 argc, I64 *argv) {
  XTalk_hc(task, fmt, argc, argv);
  TaskWait(task, FALSE);
}

void InStr_c(U8 *buf) {
  if (Bt(&Fs->task_flags, TASKf_INPUT_FILTER_TASK))
    ExePutS(buf, NULL, 0, NULL);
  else
    TaskText(Fs, NULL, buf, 1 << JOBf_HIGHEST_PRIORITY);
}

void InStr_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  InStr_c(buf);
  Free(buf);
}

void InFile(U8 *filename) {
  U8 *name = ExtDft(filename, (U8 *)"IN.Z");
  U8 *buf = MStrPrint(HC_TEXT("Cd(\"%C:%s\");;#include \"%s\""), Drv2Let(Fs->cur_dv), (I64)Fs->cur_dir, (I64)name);
  InStr_c(buf);
  Free(buf);
  Free(name);
}

void In_hc(U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv), *volatile st;
  U8 *st2 = xtalk_code((char *)buf, &st);
  InStr_c(st2);
  Free(st2);
  Free(buf);
}

void XTalkStr_hc(CTask *task, U8 *fmt, I64 argc, I64 *argv) {
  U8 *buf = StrPrintJoin(NULL, fmt, argc, argv);
  TaskText(task, NULL, buf, 0);
  Free(buf);
}

void XTalkStrWait_hc(CTask *task, U8 *fmt, I64 argc, I64 *argv) {
  XTalkStr_hc(task, fmt, argc, argv);
  TaskWait(task, FALSE);
}

CJob *JobQue(void *fp_addr, U8 *data, I64 target_cpu, I64 flags, I64 job_code, U8 *aux_str, I64 aux1, I64 aux2) {
  if (!(0 <= target_cpu && target_cpu < mp_cnt)) throw_(CH8("MultCore"));
  CJob *tmpc = ACAlloc(sizeof(CJob));
  if (aux_str) tmpc->aux_str = AStrNew(aux_str);
  tmpc->job_code = job_code;
  tmpc->addr = fp_addr;
  tmpc->fun_arg = data;
  tmpc->flags = flags;
  tmpc->aux1 = aux1;
  tmpc->aux2 = aux2;
  CTask *seth = cpu_structs[target_cpu].seth_task;
  CJobCtrl *ctrl = &seth->srv_ctrl;
  tmpc->ctrl = ctrl;
  LOCK(ctrl);
  QueIns(tmpc, ctrl->last_waiting);
  UNLOCK(ctrl);
  LBtr(&seth->task_flags, TASKf_AWAITING_MSG);
  core_wake(seth->gs);
  return tmpc;
}

/* ------------------------------------------------------------ messages */

HC_THUNK(InputFilterTask, 0, v);
void InputFilterTask(void) {
  RT_NEED(ExePutS);
  Fs->win_inhibit = WIG_USER_TASK_DFT;
  LBts(&Fs->task_flags, TASKf_INPUT_FILTER_TASK);
  Bool old_filter = LBts(&Fs->last_input_filter_task->task_flags, TASKf_FILTER_INPUT);
  LBEqu(&Fs->task_flags, TASKf_FILTER_INPUT, old_filter);
  for (;;) {
    JobsHndlr(RFLAGG_NORMAL, NULL);
    LOCK(&Fs->srv_ctrl);
    CJob *tmpc1 = WAITING(&Fs->srv_ctrl), *volatile tmpc = tmpc1->next;
    if (tmpc == tmpc1 || tmpc->job_code != JOBT_TEXT_INPUT) {
      UNLOCK(&Fs->srv_ctrl);
      break;
    }
    QueRem(tmpc);
    UNLOCK(&Fs->srv_ctrl);
    KTRY {
      ExePutS(tmpc->aux_str, NULL, 0, NULL);
    } KCATCH {
      Fs->catch_except = TRUE;
    } KEND
    JobDel(tmpc);
  }
  Fs->next_input_filter_task->last_input_filter_task = Fs->last_input_filter_task;
  Fs->last_input_filter_task->next_input_filter_task = Fs->next_input_filter_task;
  if (!old_filter) LBtr(&Fs->last_input_filter_task->task_flags, TASKf_FILTER_INPUT);
}

I64 ScanMsg(I64 *_arg1, I64 *_arg2, I64 mask, CTask *task) {
  I64 res;
  if (!task) task = Fs;
  CJob *tmpc1 = WAITING(&task->srv_ctrl), *tmpc;
  for (;;) {
    if (task == Fs) JobsHndlr(RFLAGG_NORMAL, NULL);
    LOCK(&task->srv_ctrl);
    tmpc = tmpc1->next;
    if (tmpc == tmpc1) {
      UNLOCK(&task->srv_ctrl);
#ifdef TOSRUN_RT                   /* ~1: FlushMsgs() */
      if (Bt(&mask, MSG_KEY_DOWN) && mask != ~1LL && task == Fs && rt_key_wanted && rt_key_wanted()) continue;
#endif
      break;
    }
    if (tmpc->job_code == JOBT_MSG) {
      QueRem(tmpc);
      UNLOCK(&task->srv_ctrl);
      res = tmpc->msg_code;
      I64 a2 = tmpc->aux2;
      if (_arg1) *_arg1 = tmpc->aux1;
      if (_arg2) *_arg2 = a2;
      JobDel(tmpc);
      if ((res != MSG_KEY_DOWN || !(a2 & SCF_KEY_DESC) || !Bt(&task->win_inhibit, WIf_SELF_KEY_DESC)) &&
          (U64)res < 64 && Bt(&mask, res))           /* a program can send any code */
        return res;
    } else {
      UNLOCK(&task->srv_ctrl);
      break;    /* text input and the like: leave it for JobsHndlr */
    }
  }
  res = MSG_NULL;
  if (_arg1) *_arg1 = 0;
  if (_arg2) *_arg2 = 0;
  if (task->parent_task && task->parent_task->popup_task == task)
    return ScanMsg(_arg1, _arg2, mask, task->parent_task);
  return res;
}

I64 FlushMsgs(CTask *task) {
  I64 res = 0, arg1, arg2;
  while (ScanMsg(&arg1, &arg2, ~1LL, task)) res++;
  return res;
}

I64 GetMsg(I64 *_arg1, I64 *_arg2, I64 mask, CTask *task) {
  I64 res;
  if (!task) task = Fs;
  LBtr(&task->task_flags, TASKf_IDLE);
  while (!(res = ScanMsg(_arg1, _arg2, mask, task))) {
    LBts(&task->task_flags, TASKf_IDLE);
#ifdef TOSRUN_RT
    if (!(mask & ~(1LL << MSG_KEY_DOWN | 1LL << MSG_KEY_UP)) && rt_key_end && rt_key_end()) throw_(CH8("EOF"));
#endif
    /* TempleOS looks again and again, and a game that waits for a key keeps
     * the CPU busy.  A message wakes the task, as in GetKey(). */
    if (task == Fs) LBts(&Fs->task_flags, TASKf_AWAITING_MSG);
    Yield();
    if (task == Fs) LBtr(&Fs->task_flags, TASKf_AWAITING_MSG);
  }
  LBtr(&task->task_flags, TASKf_IDLE);
  return res;
}

I64 ScanChar(void) {
  I64 arg1a, arg2a, arg1b, arg2b;
  if (!ScanMsg(&arg1a, &arg2a, 1 << MSG_KEY_DOWN, NULL) || !arg1a) return 0;
  do GetMsg(&arg1b, &arg2b, 1 << MSG_KEY_UP, NULL);
  while (!arg1b);
  return arg1a;
}

void PutKey(I64 ch, I64 sc);

Bool ScanKey(I64 *_ch, I64 *_scan_code, Bool echo) {
  I64 ch = 0, sc = 0;
  if (ScanMsg(&ch, &sc, 1 << MSG_KEY_DOWN, NULL)) {
    if (_ch) *_ch = ch;
    if (_scan_code) *_scan_code = sc;
    if (echo) PutKey(ch, sc);
    return TRUE;
  }
  if (_ch) *_ch = 0;
  if (_scan_code) *_scan_code = 0;
  return FALSE;
}

void KbdMsHndlr(Bool poll_kbd, Bool poll_ms);
I64 KbdMsgsQue(void);
Bool IsDbgMode(void), IsSingleUser(void);
Bool IsRaw(void);
extern int tosrun_raw_echo;

static void raw_cursor_put(I64 ch) {     /* not copied to stdout */
  int save = tosrun_raw_echo;
  tosrun_raw_echo = 0;
  RawPutChar(ch);
  tosrun_raw_echo = save;
}

I64 GetKey(I64 *_scan_code, Bool echo, Bool raw_cursor) {
  I64 ch, sc;
  Bool cursor_on = FALSE;
#ifndef TOSRUN_RT
  F64 since = 0;
#endif
  while (!ScanKey(&ch, &sc, FALSE)) {
    if (HAS_RAW && IsRaw() && raw_cursor) {        /* a blinking block in raw text */
      Bool on = (I64)((U64)GetTSC() * 5 / cnts.time_stamp_freq) & 1;
      if (!cursor_on && on) {
        raw_cursor_put(0xDB);
        cursor_on = TRUE;
      } else if (cursor_on && !on) {
        raw_cursor_put(CH_BACKSPACE);
        cursor_on = FALSE;
      }
    }
    LBts(&Fs->task_flags, TASKf_IDLE);
#ifndef TOSRUN_RT
    if (IsDbgMode() && IsSingleUser()) {
      /* The debugger runs with the other tasks stopped, the window
       * manager too: read the keyboard here.  (After a DbgMode(ON) alone
       * the others go on: a terminal must not keep the CPU.) */
      KbdMsHndlr(TRUE, FALSE);
      KbdMsgsQue();
      host_sleep(0.001);
      if (dbg_waits(&since)) {
        ch = CH_SHIFT_ESC;
        sc = SC_ESC | SCF_SHIFT;
        LBtr(&Fs->task_flags, TASKf_IDLE);
        break;
      }
    } else
#endif
    {
#ifdef TOSRUN_RT
      if (rt_key_end && rt_key_end()) throw_(CH8("EOF"));
#endif
      LBts(&Fs->task_flags, TASKf_AWAITING_MSG);
      Yield();
    }
    LBtr(&Fs->task_flags, TASKf_IDLE);
  }
  if (HAS_RAW && cursor_on) raw_cursor_put(CH_BACKSPACE);
  if (echo) PutKey(ch, sc);
  if (_scan_code) *_scan_code = sc;
  return ch;
}

I64 GetChar(I64 *_scan_code, Bool echo, Bool raw_cursor) {
  I64 ch1;
  do ch1 = GetKey(_scan_code, FALSE, raw_cursor);
  while (!ch1);
  if (echo) Print((U8 *)(ch1 == '$' ? "$PT$$$$FG$" : "$PT$%c$FG$"), ch1);     /* one '$' would begin a command */
  return ch1;
}


U8 *GetStr(U8 *msg, U8 *dft, I64 flags) {
  if (msg) Print(msg, (I64)dft);
  U8 *st = (U8 *)hc_call1((void *)fp_getstr2, flags);
  if (!*st) {
    Free(st);
    return StrNew(dft ? dft : (U8 *)"", NULL);
  }
  return st;
}

I64 GetS(U8 *buf, I64 size, Bool allow_ext) {
  I64 ch, i = 0;
  if (!size || !buf) return 0;
  if (allow_ext) {
    U8 *st = GetStr(NULL, NULL, 0);
    if ((I64)strlen((char *)st) > size - 1) {
      memcpy(buf, st, size - 1);
      buf[size - 1] = 0;
    } else
      strcpy((char *)buf, (char *)st);
    i = strlen((char *)buf);
    Free(st);
  } else {
    for (;;) {
      ch = GetChar(NULL, FALSE, IsDbgMode());
      if (ch == '\n') {
        PutChars(ch);
        break;
      } else if (ch == CH_BACKSPACE) {
        if (i > 0) {
          i--;
          PutChars(ch);
        }
      } else if (i < size - 1) {
        buf[i++] = ch;
        PutChars(ch == '$' ? '$' | '$' << 8 : ch);
      }
    }
    buf[i] = 0;
  }
  return i;
}
