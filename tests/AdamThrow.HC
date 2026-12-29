//test: Adam goes on whatever a job, or the message he is sent, throws at him
//expect: nothing spawned 1
//expect: Adam says 5
U0 Bad(I64) {throw('Call');}
I64 Good(I64 i) {return i+1;}
I64 res;
CJob *j;
TaskExe(adam_task,NULL,"throw('Mine');",1<<JOBf_FREE_ON_COMPLETE);
Sleep(200);
"nothing spawned %d\n",!SpawnQue(&Bad,NULL,"Huge",0,NULL,0x7FFFFFFFFFFF);
JobQue(&Bad,NULL,0,1<<JOBf_FREE_ON_COMPLETE);
Sleep(200);
j=JobQue(&Good,4,0,0);
"Adam says %d\n",JobResGet(j);
