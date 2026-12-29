//test: Fstsw() sees what HolyC's F64 arithmetic did, and Fclex() forgets it
//expect: start 00
//expect: exact 00
//expect: o/z 04
//expect: o/3 20
//expect: big*big 28
//expect: z/z 01
//expect: exact 00
//expect: others' flags don't show: 0
//expect: after Yields 04 20
//expect: after Sleep and Refresh 00
U0 Flags(U8 *st)
{
  I64 sw=Fstsw&0x3F;
  "%s %02X\n",st,sw;
  Fclex;
}
U0 Other(I64) {F64 d=1; while (TRUE) {d=Exp(Ln(d)/3+0.1); Yield;}}
U0 Main()
{//The compiler, between two statements, has flags of its own.
  F64 z=0,o=1,three=3,big=1e300,r;
  CTask *t;
  I64 sw,sw2,i,n=0;
  Fclex;
  Flags("start");
  r=o+1.0; Flags("exact");
  r=o/z; Flags("o/z");
  r=o/three; Flags("o/3");
  r=big*big; Flags("big*big");
  r=z/z; Flags("z/z");
  r=o+1.0; Flags("exact");
  t=Spawn(&Other,NULL,"Other",,Fs);
  for (i=0;i<100;i++) {
    Fclex;
    Yield;
    if (Fstsw&0x3F) n++;
  }
  "others' flags don't show: %d\n",n;
  Fclex;
  r=o/z; Yield; Yield;
  sw=Fstsw&0x3F;
  Fclex;
  r=Exp(three); Yield; Yield;
  sw2=Fstsw&0x3F;
  "after Yields %02X %02X\n",sw,sw2;
  Fclex;
  Sleep(40);
  Refresh;
  sw=Fstsw&0x3F;
  "after Sleep and Refresh %02X\n",sw;
  Kill(t);
}
Main;
