//test: a program that ends and leaves its font to the system: the system has its own again
//expect: font: its own
//expect: font: the system's
//expect: other font: the system's
//rc: 0
Bool looked=FALSE;
U0 Fonts(I64)
{
  text.font=MAlloc(2048);
  MemCpy(text.font,sys_font_std,2048);
  text.aux_font=MAlloc(2048);
  while (!looked) Sleep(1);
}
U0 Say(U8 *what,Bool sys)
{
  if (sys) "%s: the system's\n",what;
  else "%s: its own\n",what;
}
U0 Main()
{
  F64 end;
  CTask *t=Spawn(&Fonts,NULL,"Fonts",,Fs);
  while (text.aux_font==sys_font_cyrillic) Sleep(1);
  Sleep(200);
  Say("font",text.font==sys_font_std);
  looked=TRUE;
  end=tS+3;
  while ((text.font!=sys_font_std || text.aux_font!=sys_font_cyrillic) && tS<end) Sleep(10);
  Say("font",text.font==sys_font_std);
  Say("other font",text.aux_font==sys_font_cyrillic);
}
Main;
