//test: a server that marks itself waiting after a job came in still runs it (the wakeup another CPU can lose)
//expect: res=123
//secs: 15
CTask *srv=Spawn(&SrvCmdLine,NULL,"Srv",,Fs);
while (!Bt(&srv->task_flags,TASKf_AWAITING_MSG))
  Yield;
CJob *job=TaskExe(srv,Fs,"123;",0);
//As if srv's SrvTaskCont() had found its queue empty just before the
//job came, and set its flag just after.
LBts(&srv->task_flags,TASKf_AWAITING_MSG);
"res=%d\n",JobResGet(job);
Kill(srv);
