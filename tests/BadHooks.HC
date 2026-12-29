//test: a key device or a wall paper that throws is put out, once; its exception's own report would call it again, for ever
//args: --cpus 2
//expect: a KeyDevAdd() function threw
//expect: gr.fp_wall_paper threw
//expect: gr.fp_draw_ms threw
//expect: fp_update_ctrls threw
//expect: frames go on: 1
//expect: alive
//rc: 0
Bool KDKey(I64,I64)
{
  throw('KeyDev');
  return FALSE;
}
Bool KDStr(U8 *)
{
  U8 *p=8;
  *p=1;
  return FALSE;
}
U0 Wall(CTask *)
{
  U8 *p=8;
  *p=1;
}
U0 DrawMs(CDC *,I64,I64)
{
  throw('Ms');
}
U0 Ctrls(CTask *)
{
  throw('Ctrls');
}
U0 Nothing(I64)
{
}
U0 Try(U8 *st)
{
  try ExePutS(st);
  catch {
    PutExcept;
    Fs->catch_except=TRUE;
  }
}
U0 Main()
{
  I64 i,n;
  KeyDevAdd(&KDKey,&KDStr,0x20000000,TRUE);
  Try("\"one\\n\";");
  "two\n";
  gr.fp_wall_paper=&Wall;
  for (i=0;i<800 && gr.fp_wall_paper==&Wall;i++) Sleep(10);
  gr.fp_draw_ms=&DrawMs;
  for (i=0;i<800 && gr.fp_draw_ms==&DrawMs;i++) Sleep(10);
  fp_update_ctrls=&Ctrls;
  Try("Spawn(&Nothing,NULL,\"Nothing\");");
  n=winmgr.updates;
  for (i=0;i<800 && winmgr.updates<n+5;i++) Sleep(10);
  "frames go on: %d\n",winmgr.updates>=n+5;
}
Main;
"alive\n";
