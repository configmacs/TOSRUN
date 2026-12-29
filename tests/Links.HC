//test: what a CTask leads to is written over: the task goes on
//expect: last_cc: yes
//expect: next_cc: yes
//expect: cur_dir: yes
//expect: cur_dv: yes
//expect: next_settings: yes
//expect: cur_menu: yes
//expect: draw_it: yes
//expect: next_ode: yes
//expect: dbg_task: yes
//expect: next_ctrl: yes
//expect: it is still that task: yes
//rc: 0
//secs: 60
I64 bad[3]={0x1234567890ABCDEF,-1,8};
I64 num;
CTask *t;

U0 Say(U8 *what,Bool ok)
{
  if (ok) "%s: yes\n",what;
  else "%s: no\n",what;
}

U0 Break(U8 *what,I64 *member)
{//Twice: the first line may be lost in the fault.
  I64 i;
  Bool ok=TRUE;
  for (i=0;i<3;i++) {
    *member=bad[i];
    XTalkWait(t,"Cd(\"/Demo\");Dir(\"*.TXT\");\n");
    t->user_data=0;
    XTalkWait(t,"I64 *null=0;*null=0;\n");
    XTalkWait(t,"Cd(\"::/Demo\");Fs->user_data=FileFind(\"Lectures/Ring3.HC.Z\");\n");
    if (t->user_data!=1) ok=FALSE;
  }
  Say(what,ok);
}

U0 Main()
{
  t=User;
  num=t->task_num;
  Sleep(300);
  Break("last_cc",&t->last_cc);
  Break("next_cc",&t->next_cc);
  Break("cur_dir",&t->cur_dir);
  Break("cur_dv",&t->cur_dv);
  Break("next_settings",&t->next_settings);
  Break("cur_menu",&t->cur_menu);
  Break("draw_it",&t->draw_it);
  Break("next_ode",&t->next_ode);
  Break("dbg_task",&t->dbg_task);
  Break("next_ctrl",&t->next_ctrl);
  Say("it is still that task",TaskValidate(t) && t->task_num==num);
  Kill(t);
}
Main;
