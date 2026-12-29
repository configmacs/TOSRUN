//test: debugging aids: HeapLog, sys_heap_init_flag, sys_var_init_flag; a bad Free stops in the debugger
//type: {WAIT:2500}G;{ENTER}
//expect-re: ^00000068\*00000001=00000068 &Alloc2\+0x00
//expect: heap A5 A5 0
//expect: var 5A5A5A5A5A5A5A5A 5A5A5A5A5A5A5A5A 5A5A5A5A5A5A5A5A
//expect: off 0 0
//expect: !!! Bad Free:
//expect: freed twice
U8 *a,*b;
U0 Alloc2()
{
  a=MAlloc(100);
  b=MAlloc(100);
}
HeapLog(ON);
Alloc2;
HeapLogSizeRep;
Free(a);
Free(b);

sys_heap_init_flag=1;
sys_heap_init_val=0xA5;
a=MAlloc(16);
b=CAlloc(16);
"heap %X %X %X\n",a[0],a[15],b[7];
sys_heap_init_flag=0;
Free(a);
Free(b);

sys_var_init_flag=1;
sys_var_init_val=0x5A;
I64 g1;
U0 VarInit()
{
  I64 l;
  static I64 s;
  "var %X %X %X\n",l,s,g1;
}
VarInit;
sys_var_init_flag=0;
I64 g2;
U0 VarInit2()
{
  static I64 s;
  "off %X %X\n",s,g2;
}
VarInit2;

U0 FreeTwice()
{
  U8 *p=MAlloc(10);
  Free(p);
  Free(p);
}
FreeTwice;
"freed twice\n";
