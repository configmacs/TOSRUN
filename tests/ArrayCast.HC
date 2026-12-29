//test: typecasts of arrays, as TempleOS's own compiler has them
//rc: 0
//expect: as in TempleOS: 54 of 54
//A typecast of a whole array is the memory at its start in that class, to
//read or to store to.  One of a part of an array, or of an array in
//parentheses, is of its address.
//The values are from TempleOS's compiler.
Option(OPTf_WARN_UNUSED_VAR,OFF);
I64 all=0,right=0;
U0 P(U8 *st,I64 val,I64 want)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %d, but %d in TempleOS\n",st,val,want;
}
class C {I64 a,b; U8 c[8]; I32 d[4]; I64 e[2][3]; F64 f[2];};
C gc; I64 ga[4]; U8 gb[8]; I32 gd[4];
U0 Read()
{
  I64 a[4],i=1,z[2][3],*p; U8 b[8]; I32 d[4]; C c,*q=&c; U16 w[2][4];
  MemSet(&c,0,sizeof(C)); MemSet(z,0,sizeof(I64)*6);
  a[0]=0x1122334455667788; a[1]=0x99; a[2]=0xAA; a[3]=0xBB;
  MemCpy(b,a,8); MemCpy(d,a,16); MemCpy(z,a,32);
  MemCpy(c.c,a,8); MemCpy(c.d,a,16); MemCpy(c.e,a,32); MemCpy(&gc,&c,sizeof(C));
  MemCpy(ga,a,32); MemCpy(gb,a,8); MemCpy(gd,a,16);
  P("a(I64)",a(I64),0x1122334455667788);
  P("a(U8)",a(U8),136);
  P("a(I8)",a(I8),-120);
  P("a(I64)+1",a(I64)+1,0x1122334455667789);
  P("a(I64)<<1",a(I64)<<1,0x22446688AACCEF10);
  P("b(I64)",b(I64),0x1122334455667788);
  P("b(U32)",b(U32),0x55667788);
  P("b(U16)",b(U16),30600);
  P("b(U8)",b(U8),136);
  P("b(I8)+1",b(I8)+1,-119);
  P("d(I64)",d(I64),0x1122334455667788);
  P("d(I32)",d(I32),0x55667788);
  P("ga(I64)",ga(I64),0x1122334455667788);
  P("gb(I64)",gb(I64),0x1122334455667788);
  P("gb(U32)",gb(U32),0x55667788);
  P("gd(U16)",gd(U16),30600);
  P("z(I64)",z(I64),0x1122334455667788);
  P("c.c(I64)",c.c(I64),0x1122334455667788);
  P("c.c(U32)",c.c(U32),0x55667788);
  P("q->c(I64)",q->c(I64),0x1122334455667788);
  P("q->d(I64)",q->d(I64),0x1122334455667788);
  P("gc.c(I64)",gc.c(I64),0x1122334455667788);
  P("q->e(I64)",q->e(I64),0x1122334455667788);
  P("c(I64)",c(I64),0);
  P("a(F64)==0.0",a(F64)==0.0,0);
  P("(a)(I64)==a",(a)(I64)==a,1);
  P("(b+1)(I64)==b+1",(b+1)(I64)==b+1,1);
  P("&b(I64)==b",&b(I64)==b,1);
  P("*&b(U32)",*&b(U32),0x55667788);
  P("*(&b)(U32 *)",*(&b)(U32 *),0x55667788);
  P("(&a)(I64)==a",(&a)(I64)==a,1);
  P("(&a[1])(I64)==&a[1]",(&a[1])(I64)==&a[1],1);
  P("(&c)(U8 *)==&c",(&c)(U8 *)==&c,1);
  P("z[1](I64)==&z[1]",z[1](I64)==&z[1],1);
  P("z[i](U8 *)==&z[1]",z[i](U8 *)==&z[1],1);
  P("q->e[1](I64)==q->e[1]",q->e[1](I64)==q->e[1],1);
  P("a[1](U8)",a[1](U8),153);
  p=a;
  P("p(I64)==a",p(I64)==a,1);
  P("p[0](U8)",p[0](U8),136);
}
Read;
U0 Store()
{
  I64 a[4],r; U8 b[8],*s; C c,*q=&c;
  a[0]=-1; a(I64)=5; P("a(I64)=5",a[0],5);
  a[0]=-1; a(U8)=5; P("a(U8)=5",a[0],-251);
  a[0]=-1; a(U32)=5; P("a(U32)=5",a[0],0xFFFFFFFF00000005);
  a[0]=-1; a(U32)++; P("a(U32)++",a[0],0xFFFFFFFF00000000);
  a[0]=0xFF; a(I64)++; P("a(I64)++",a[0],256);
  a[0]=0xFF; a(U8)++; P("a(U8)++",a[0],0);
  a[0]=1; a(U16)+=0x1FE; P("a(U16)+=0x1FE",a[0],511);
  a[0]=-1; ga(U16)=0x1234; ga[0]=0; ga(U16)=0x1234; P("ga(U16)=0x1234",ga[0],4660);
  MemCpy(b,"ABCDEFGH",8);
  r=0; if (b(U32)=='ABCD') r=1; P("if (b(U32)=='ABCD')",r,1);
  r=0; if (b(U16)==0x4241) r=1; P("if (b(U16)==0x4241)",r,1);
  switch (b(U8)) {case 'A': r=5; break; default: r=6;} P("switch (b(U8))",r,5);
  b(U32)=7; P("b(U32)=7",b[0]|b[1]<<8|b[4]<<32,0x4500000007);
  q->c(I64)=0x4142434445464748; P("q->c(I64)=",q->c[1],71);
  s=b; b(U8 *)=s; P("b(U8 *)=s",b(U8 *)==s,1);
  P("*b(U8 *)==b[0]",*b(U8 *)==b[0],1);
}
Store;
"as in TempleOS: %d of %d\n",right,all;
