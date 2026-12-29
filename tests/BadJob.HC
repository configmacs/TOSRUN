//test: a job with a code that does not exist, and messages for a CPU's own task, don't keep the CPU from its other jobs
//args: --cpus 3
//expect: job 97 on CPU 0: 0, then 42
//expect: job 97 on CPU 1: 0, then 42
//expect: job 97 on CPU 2: 0, then 42
//expect: job 1 on CPU 1: 0, then 42
//expect: job 0 on CPU 2: 0, then 42
//expect: job -1 on CPU 1: 0, then 42
//expect: after messages: 42 42
//expect: a task there: 1
//expect: for a task: 0 42
//expect: end
//rc: 0
I64 Answer(U8 *data) {return data;}
I64 Get(CJob *j)
{//JobResGet() that gives up
  F64 t0=tS;
  while (!Bt(&j->flags,JOBf_DONE)) {
    if (tS>t0+3) return -1;
    Yield;
  }
  return JobResGet(j);
}
U0 Try(I64 code,I64 cpu)
{
  CJob *j=JobQue(&Answer,41,cpu,0,code),*j2=JobQue(&Answer,42,cpu,0);
  "job %d on CPU %d: %d,",code,cpu,Get(j);
  " then %d\n",Get(j2);
}
Bool there=FALSE;
U0 T(I64) {there=TRUE;}
U0 Main()
{
  CJob *j,*j2;
  CTask *t;
  Try(97,0);
  Try(97,1);
  Try(97,2);
  Try(1,1);
  Try(0,2);
  Try(-1,1);
  PostMsg(cpu_structs[1].seth_task,MSG_KEY_DOWN,'x',0);
  PostMsg(cpu_structs[2].seth_task,MSG_CMD,1,2);
  TaskText(cpu_structs[2].seth_task,NULL,"text",0);
  j=JobQue(&Answer,42,1,0);
  j2=JobQue(&Answer,42,2,0);
  "after messages: %d",Get(j);
  " %d\n",Get(j2);
  Spawn(&T,NULL,"T",1);
  Sleep(50);
  "a task there: %d\n",there;
  //one that waits for commands
  t=User;
  j=TaskExe(t,NULL,"41;",0);
  j->job_code=JOBT_EXE_STR;
  Get(j);
  j=CAlloc(sizeof(CJob),adam_task);
  j->job_code=1000;
  j->ctrl=&t->srv_ctrl;
  while (LBts(&t->srv_ctrl.flags,JOBCf_LOCKED)) Yield;
  QueIns(j,t->srv_ctrl.last_waiting);
  LBtr(&t->srv_ctrl.flags,JOBCf_LOCKED);
  j2=TaskExe(t,NULL,"42;",0);
  "for a task: %d",Get(j);
  " %d\n",Get(j2);
  Kill(t);
}
Main;
"end\n";
