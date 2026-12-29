//test: how many bits x&y tests in a condition, and typecasts of typecasts, as in TempleOS's own compiler
//rc: 0
//expect: as in TempleOS: 44 of 44
//if (x&y) tests as many bits as the smaller of the two types has.  A small
//type is one of a variable, or of what a function returns.  A typecast after a
//) makes an I64: (w)(I16)&big has all bits of the sign, w(I16)&big and w&big
//don't.  So does an assignment, and ToI64().
//(x)(U8) is a value then, which (x)(U8)(I16) doesn't change: x is read as a U8.
//x(U8)(I16) reads an I16.
//The values are from TempleOS's compiler.
class CB {I8 n,m,o;};
I64 zero=0,all=0,right=0;
I64 Id(I64 x) {return x;}
I8 IdI8(I64 x) {return x;}
U16 IdU16(I64 x) {return x;}
U0 P(U8 *st,I64 val,I64 want)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %d, but %d in TempleOS\n",st,val,want;
}
U0 Conditions(I64 noreg big,I64 noreg k)
{//big is 0x80000000, k is 0x100
  I64 noreg r=0; I16 noreg w=-109; I64 reg v=0x1FF; I8 reg s=-109;
  I16 a[3]; I16 *p=&a[1]; CB c; CB *q=&c;
  a[0]=-1; a[1]=-109; a[2]=0; c.n=-1; c.m=-109; c.o=0;
  r=0; if (w&big) r=1; P("w&big",r,0);
  r=0; if (w(I16)&big) r=1; P("w(I16)&big",r,0);
  r=0; if ((w)(I16)&big) r=1; P("(w)(I16)&big",r,1);
  r=0; if ((w)(U16)&big) r=1; P("(w)(U16)&big",r,0);
  r=0; if ((*p)(I16)&big) r=1; P("(*p)(I16)&big",r,1);
  r=0; if (big&(a[1])(I8)) r=1; P("big&(a[1])(I8)",r,1);
  r=0; if (big&(q->m)(I8)) r=1; P("big&(q->m)(I8)",r,1);
  r=0; if (big&q->m(I8)) r=1; P("big&q->m(I8)",r,0);
  r=0; if (!((w)(I16)&big)) r=1; P("!((w)(I16)&big)",r,0);
  r=0; while ((w)(I16)&big) {r=1; break;} P("while ((w)(I16)&big)",r,1);
  r=0; if ((w)(I16)&big && k) r=1; P("(w)(I16)&big && k",r,1);
  //A typecast of a register variable, or of a value, changes nothing.
  r=0; if ((v)(U8)&k) r=1; P("(v)(U8)&k",r,1);
  r=0; if (v(U8)&k) r=1; P("v(U8)&k",r,0);
  r=0; if ((v+zero)(U8)&k) r=1; P("(v+zero)(U8)&k",r,1);
  r=0; if ((Id(v))(U8)&k) r=1; P("(Id(v))(U8)&k",r,1);
  r=0; if (Id(v)(U8)&k) r=1; P("Id(v)(U8)&k",r,0);
  r=0; if ((IdU16(v))(U8)&k) r=1; P("(IdU16(v))(U8)&k",r,1);
  r=0; if (IdI8(w)&big) r=1; P("IdI8(w)&big",r,0);
  r=0; if ((IdI8(w))(I8)&big) r=1; P("(IdI8(w))(I8)&big",r,1);
  P("(v)(U8)&k as a value",(v)(U8)&k,0x100);
  //Typecasts of typecasts
  r=0; if ((w)(I16)(I64)&big) r=1; P("(w)(I16)(I64)&big",r,1);
  r=0; if ((w)(I8)(I16)&big) r=1; P("(w)(I8)(I16)&big",r,1);
  r=0; if (w(I16)(I8)&big) r=1; P("w(I16)(I8)&big",r,0);
  //What has 64 bits, and what doesn't
  r=0; if (s&big) r=1; P("s&big",r,0);
  r=0; if (ToI64(s)&big) r=1; P("ToI64(s)&big",r,1);
  r=0; if (big&(s=-5)) r=1; P("big&(s=-5)",r,1); s=-109;
  r=0; if (big&(s+=1)) r=1; P("big&(s+=1)",r,1); s=-109;
  r=0; if (big&++s) r=1; P("big&++s",r,0); s=-109;
  r=0; if (big&s++) r=1; P("big&s++",r,0); s=-109;
  r=0; if (big&-w) r=1; P("big&-w",r,0);
  r=0; if (big&~k) r=1; P("big&~k",r,1);
  r=0; if (big&(w+0)) r=1; P("big&(w+0)",r,0);
  r=0; if (big&(w|zero)) r=1; P("big&(w|zero)",r,1);
  r=0; if ((w)(I8)&(a[1])(I8)&big) r=1; P("(w)(I8)&(a[1])(I8)&big",r,1);
}
Conditions(0x80000000,0x100);
U0 Values()
{
  I16 noreg w=0x1234; I64 reg v=0x1FF; I64 noreg m[2]; I16 *p=m; U8 *b=m;
  m[0]=0x8182838485868788; m[1]=0;
  P("((w)(U8))(I16)",((w)(U8))(I16),0x34);
  P("(w)(U8)(I16)",(w)(U8)(I16),0x34);
  P("w(U8)(I16)",w(U8)(I16),0x1234);
  P("(w)(U8)(U16)+1",(w)(U8)(U16)+1,0x35);
  P("(p[1])(U8)(I64)",(p[1])(U8)(I64),0x86);
  P("((*p)(I8))(I32)",((*p)(I8))(I32),0xFFFFFFFFFFFFFF88);
  P("*p(U8 *)(I32 *)",*p(U8 *)(I32 *),0xFFFFFFFF85868788);
  P("(b)(I16 *)(I32 *)[1]",(b)(I16 *)(I32 *)[1],0xFFFFFFFF81828384);
  P("(v)(U8)",(v)(U8),0x1FF);
  P("(v)(U8)(I16)",(v)(U8)(I16),0x1FF);
}
Values;
"as in TempleOS: %d of %d\n",right,all;
