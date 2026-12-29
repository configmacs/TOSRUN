//test: tasks on 8 CPUs compile and run HolyC at the same time (classes, functions, strings)
//args: --cpus 8
//expect: compilers ok: 8 of 8
I64 oks=0,dones=0;

U0 Compiler(I64 id)
{
  I64 i,r,good=0;
  U8 *s;
  for (i=0;i<400;i++) {
    r=ExePrint("class C%d_%d {I64 a,b; U8 name[16];};"
	  "I64 F%d_%d(I64 a) {C%d_%d c; c.a=a; c.b=%d; "
	  "StrPrint(c.name,\"%%d\",a); return c.a*%d+c.b+StrLen(c.name)*0;}"
	  "F%d_%d(%d);",id,i,id,i,id,i,i,id,id,i,i);
    if (r==i*id+i)
      good++;
    s=MStrPrint("%d %s",i,"x");
    Free(s);
  }
  if (good==400)
    lock {oks++;}
  lock {dones++;}
}

I64 i;
for (i=0;i<8;i++)
  Spawn(&Compiler,i,"Compiler",i);
while (dones<8)
  Sleep(10);
"compilers ok: %d of 8\n",oks;
