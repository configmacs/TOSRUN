//test: how wide a condition compares a small number in memory; x/ToI64(8.0) is a shift
//rc: 0
//expect: right: 62 of 62
//TempleOS's compiler compares x itself in its own size, and with that
//200<=x is true for an I8 of 5.  But what it comes to by way of an address,
//as (&g)->m, and what has an address that is calculated, it reads first, and
//compares all 64 bits.  The values are from TempleOS's compiler.
Option(OPTf_WARN_UNUSED_VAR,OFF);
I64 all=0,right=0;
U0 P(U8 *st,I64 val,I64 want)
{
  all++;
  if (val==want) right++;
  else "%s is %d, not %d\n",st,val,want;
}
class CIn {I64 q; I8 a,b[4];};
class CW {I64 pad; I8 m,n[4]; U16 w,x[4]; CIn in;};
CW g,ga[3];
I8 c=5,ca[4]={5,5,5,5},cz[2][4]={{5,5,5,5},{5,5,5,5}};
U16 wa[4]={65531,65531,65531,65531},wz[2][4]={{65531,65531,65531,65531},{65531,65531,65531,65531}};
U0 Width()
{
  I64 i=1,r;
  CW l,noreg *p=&ga[1];
  I8 noreg v=5,la[4],noreg *q=ca;
  g.m=l.m=p->m=5; g.in.a=5; l.in.a=5; la[1]=5; p->n[1]=5; g.n[1]=5; g.in.b[1]=5;
  g.w=p->w=65531; p->x[1]=65531; g.x[1]=65531;
  //in its own size
  r=0; if (200<=c) r=1; P("c",r,1);
  r=0; if (200<=g.m) r=1; P("g.m",r,1);
  r=0; if (200<=l.m) r=1; P("l.m",r,1);
  r=0; if (200<=v) r=1; P("v",r,1);
  r=0; if (200<=ca[1]) r=1; P("ca[1]",r,1);
  r=0; if (200<=la[i]) r=1; P("la[i]",r,1);
  r=0; if (200<=g.in.a) r=1; P("g.in.a",r,1);
  r=0; if (g.w==-5) r=1; P("g.w",r,1);
  r=0; if (wa[i]==-5) r=1; P("wa[i]",r,1);
  r=0; if (wz[1][i]==-5) r=1; P("wz[1][i]",r,1);
  r=0; if (g.x[i]==-5) r=1; P("g.x[i]",r,1);
  r=0; if (200<=ca[i]) r=1; P("ca[i]",r,1);
  r=0; if (200<=cz[1][i]) r=1; P("cz[1][i]",r,1);
  r=0; if (200<=g.n[i]) r=1; P("g.n[i]",r,1);
  //all 64 bits
  r=0; if (200<=*&c) r=1; P("*&c",r,0);
  r=0; if (200<=(&c)[0]) r=1; P("(&c)[0]",r,0);
  r=0; if (200<=*&v) r=1; P("*&v",r,0);
  r=0; if (200<=(&g)->m) r=1; P("(&g)->m",r,0);
  r=0; if (200<=(&g)->n[1]) r=1; P("(&g)->n[1]",r,0);
  r=0; if (200<=*&g.m) r=1; P("*&g.m",r,0);
  r=0; if (200<=(&l)->m) r=1; P("(&l)->m",r,0);
  r=0; if (200<=(&l.in)->a) r=1; P("(&l.in)->a",r,0);
  r=0; if (200<=(&g)->in.a) r=1; P("(&g)->in.a",r,0);
  r=0; if (200<=(&(&g)->in)->a) r=1; P("(&(&g)->in)->a",r,0);
  r=0; if (200<=(&g.in)->b[1]) r=1; P("(&g.in)->b[1]",r,0);
  r=0; if (200<=(&*p)->m) r=1; P("(&*p)->m",r,0);
  r=0; if (200<=*&p->m) r=1; P("*&p->m",r,0);
  r=0; if (200<=*&q[1]) r=1; P("*&q[1]",r,0);
  r=0; if (200<=cz[i][i]) r=1; P("cz[i][i]",r,0);
  r=0; if (p->x[i]==-5) r=1; P("p->x[i]",r,0);
  r=0; if (wz[i][i]==-5) r=1; P("wz[i][i]",r,0);
  r=0; if ((&g)->w==-5) r=1; P("(&g)->w",r,0);
  r=0; while ((&g)->w!=-5 && !r) r=1; P("while (&g)->w",r,1);
}
U0 Bytes()
{//i is in R12 or R13 here, which can't be the base of an address
  I64 r,i=1,a=1,b=1,c=1,d=1,e=1;
  a+=a*a; b+=b*b; c+=c*c; d+=d*d; e+=e*e;
  a+=a*a; b+=b*b; c+=c*c; d+=d*d; e+=e*e;
  i=i*i+i-i; i=i*i+i-i;
  r=0; if (200<=ca[i]) r=1; P("ca[i], i in R12",r,0);
  r=0; if (200<=g.n[i]) r=1; P("g.n[i], i in R12",r,0);
  r=0; if (wa[i]==-5) r=1; P("wa[i], i in R12",r,1);
}
U0 Shifts()
{
  I64 i=-100;
  I16 noreg s=-100;
  P("i/ToI64(8.0)",i/ToI64(8.0),-13);
  P("i/ToI64(9.5)-1",i/(ToI64(9.5)-1),-13);
  P("i/(ToI64(-1.5)&7+1)",i/(ToI64(-1.5)&7+1),-13);
  P("i/ToI64(7.9)",i/ToI64(7.9),-14);
  s/=ToI64(8.0); P("s/=ToI64(8.0)",s,-13);
  s=-2; s%=ToI64(3.0)+1; P("s%=ToI64(3.0)+1",s,2);
  s=-1; s/=ToI64(1.0)+1; P("s/=ToI64(1.0)+1",s,-1);
  P("i/AbsI64(-8)",i/AbsI64(-8),-12);
  P("ToI64(-1.5)",ToI64(-1.5),-1);
}
//A single bit is tested where it is, also above the number's own size: the sign
//sets it.  (TempleOS looks at bit n%32 there, which is its fault.)  Of other
//constants over 32 bits only as many bits count as the number has.
I8 b1=-1;
I16 b2=-1,b2a[2]={-1,-1};
I32 b4=-1;
U16 b2u=0xFFFF;
Bool T(I64 noreg dummy=0) {if (b2&1<<32) return TRUE; return FALSE;}
U0 HighBits()
{
  I64 noreg i=1;
  I16 noreg l=-1,*p=b2a;
  I64 r;
  P("b2&1<<32",T,1);
  r=0; if (b2&1<<40) r=1; P("b2&1<<40",r,1);
  r=0; if (1<<40&b2) r=1; P("1<<40&b2",r,1);
  r=0; if (b4&1<<32) r=1; P("b4&1<<32",r,1);
  r=0; if (b4&1<<63) r=1; P("b4&1<<63",r,1);
  r=0; if (b1&1<<32) r=1; P("b1&1<<32",r,1);
  r=0; if (l&1<<33) r=1; P("l&1<<33",r,1);
  r=0; if (b2a[i]&2<<31) r=1; P("b2a[i]&2<<31",r,1);
  r=0; if (*p&1<<63) r=1; P("*p&1<<63",r,1);
  r=0; while (l&1<<33) {r=1; break;} P("while l&1<<33",r,1);
  r=0; if (!(l&1<<33)) r=1; P("!(l&1<<33)",r,0);
  r=0; if (b2u&1<<32) r=1; P("b2u&1<<32",r,0);
  r=0; if (b2&3<<32) r=1; P("b2&3<<32",r,0);
  P("value of b2&1<<32",b2&1<<32,0x100000000);
  b4=-70000; r=0; if (b4&0x100000000) r=1; P("-70000&0x100000000",r,1);
  b2=256; r=0; if (b2&1<<40) r=1; P("256&1<<40",r,0);
  b2=-32768; r=0; if (b2&1<<40) r=1; P("-32768&1<<40",r,1);
}
Width;
Bytes;
HighBits;
Shifts;
"right: %d of %d\n",right,all;
