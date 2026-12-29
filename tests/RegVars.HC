//test: variables in registers are 64 bits, as TempleOS's own compiler has it
//rc: 0
//expect: as in TempleOS: 178 of 178
//A variable in a register has all of its 64 bits, whatever its class: what
//is stored is not cut, and the class only says how it is compared, divided
//and shifted.  Arguments are cut when they are loaded.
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
U0 Parts()
{//Parts of a variable in a register.
  I64 x,y,r;
  x=-2; r=x.u8[0]; P("x.u8[0]",r,254);
  x=-2; r=x.i8[0]; P("x.i8[0]",r,-2);
  x=-2; r=x.u16[0]; P("x.u16[0]",r,65534);
  x=-2; r=x.u32[0]; P("x.u32[0]",r,0xFFFFFFFE);
  x=-2; r=x.i32[0]; P("x.i32[0]",r,-2);
  x=-2; r=x(U8); P("x(U8)",r,254);
  x=-2; r=x(I8); P("x(I8)",r,-2);
  x=-2; r=x(U32); P("x(U32)",r,0xFFFFFFFE);
  x=-2; r=x(U8)+1; P("x(U8)+1",r,255);
  x=0x1FE; y=x; r=y.u8[0]; P("y.u8[0]",r,254);
}
Parts;
U0 PartsSet()
{//Storing to a part sets all of the register.
  I64 x;
  x=-2; x.u8[0]=5; P("x.u8[0]=5",x,-251);
  x=-2; x.i8[0]=-5; P("x.i8[0]=-5",x,-5);
  x=-2; x.u16[0]=5; P("x.u16[0]=5",x,-65531);
  x=-2; x.u32[0]=5; P("x.u32[0]=5",x,0xFFFFFFFF00000005);
  x=-2; x.i32[0]=-5; P("x.i32[0]=-5",x,-5);
  x=-2; x.u8[0]+=5; P("x.u8[0]+=5",x,-253);
  x=-2; x.u32[0]+=5; P("x.u32[0]+=5",x,0xFFFFFFFF00000003);
  x=-2; x.u8[0]++; P("x.u8[0]++",x,-1);
  x=-2; x.u16[0]--; P("x.u16[0]--",x,-3);
  x=-2; x(U8)=7; P("x(U8)=7",x,-249);
  x=-2; x(U32)=7; P("x(U32)=7",x,0xFFFFFFFF00000007);
  x=-2; x(U8)+=7; P("x(U8)+=7",x,-251);
  x=-2; x(U8)++; P("x(U8)++",x,-1);
  x=0x123456789A; x.u8[0]=0x1FF; P("x.u8[0]=0x1FF",x,0x12345678FF);
}
PartsSet;
U0 Small()
{//Small variables in registers are not cut to their size.
  U8 u8; I8 i8; U16 u16; I32 i32; I64 r;
  u8=300; r=u8; P("u8=300",r,300);
  i8=200; r=i8; P("i8=200",r,200);
  i8=200; r=i8(U8); P("i8=200 i8(U8)",r,200);
  i8=200; r=i8(I8); P("i8=200 i8(I8)",r,200);
  u8=300; r=u8(U8); P("u8=300 u8(U8)",r,300);
  u8=300; r=u8(I64); P("u8=300 u8(I64)",r,300);
  u8=300; r=u8(U16); P("u8=300 u8(U16)",r,300);
  u16=70000; r=u16>>1; P("u16=70000 u16>>1",r,35000);
  i32=5000000000; r=i32; P("i32=5000000000",r,0x12A05F200);
  u8=300; r=0; if (u8==300) r=1; P("if (u8==300)",r,1);
  u8=300; r=0; if (u8==44) r=1; P("if (u8==44)",r,0);
  u8=300; r=0; if (u8<100) r=1; P("if (u8<100)",r,0);
  u8=0x100; r=0; if (u8) r=1; P("u8=0x100 if (u8)",r,1);
  u8=0x100; r=!u8; P("u8=0x100 !u8",r,0);
  u8=5; r=(u8=300); P("(u8=300)",r,300);
  u8=5; r=(u8+=300); P("(u8+=300)",r,305);
  i8=5; r=(i8-=300); P("(i8-=300)",r,-295);
  u8=255; r=++u8; P("++u8",r,256);
  u8=255; r=u8++; r=u8; P("u8++",r,256);
  i8=127; i8++; r=i8; P("i8++",r,128);
  u8=1; u8<<=9; r=u8; P("u8<<=9",r,512);
  u8=2; u8*=300; r=u8; P("u8*=300",r,600);
  u8=300; u8/=3; r=u8; P("u8/=3",r,100);
  u8=300; u8>>=1; r=u8; P("u8>>=1",r,150);
  i8=-300; i8/=7; r=i8; P("i8/=7",r,-42);
}
Small;
U0 Casts()
{//Not even a typecast cuts them.
  U8 u8; I8 i8; U16 u16; I16 i16; U32 u32; I32 i32; I64 i,r; U64 u; Bool b; F64 f;
  i8=-5; r=i8(U8); P("i8=-5 i8(U8)",r,-5);
  i8=200; r=i8(U8); P("i8=200 i8(U8)",r,200);
  i8=200; r=i8(I8); P("i8=200 i8(I8)",r,200);
  i8=300; r=i8(U8); P("i8=300 i8(U8)",r,300);
  i8=300; r=i8(U16); P("i8=300 i8(U16)",r,300);
  i8=-5; r=i8(U16); P("i8=-5 i8(U16)",r,-5);
  i8=-5; r=i8(U64); P("i8=-5 i8(U64)",r,-5);
  u8=300; r=u8(I8); P("u8=300 u8(I8)",r,300);
  u8=200; r=u8(I8); P("u8=200 u8(I8)",r,200);
  u16=70000; r=u16(U8); P("u16=70000 u16(U8)",r,70000);
  u16=70200; r=u16(I8); P("u16=70200 u16(I8)",r,70200);
  u16=70000; r=u16(I16); P("u16=70000 u16(I16)",r,70000);
  u32=5000000000; r=u32(I32); P("u32=5000000000 u32(I32)",r,0x12A05F200);
  u32=5000000000; r=u32(U8); P("u32=5000000000 u32(U8)",r,0x12A05F200);
  i32=-5; r=i32(U32); P("i32=-5 i32(U32)",r,-5);
  i32=-5; r=i32(U64)>>1; P("i32=-5 i32(U64)>>1",r,0x7FFFFFFFFFFFFFFD);
  u8=300; r=(u8+1)(U8); P("(u8+1)(U8)",r,301);
  u8=300; r=u8+1; P("u8+1",r,301);
  u8=300; r=u8*u8; P("u8*u8",r,90000);
  u8=300; r=-u8; P("-u8",r,-300);
  u8=300; r=~u8; P("~u8",r,-301);
  u8=300; r=u8/7; P("u8/7",r,42);
  u8=300; r=u8%7; P("u8%7",r,6);
  u8=300; r=u8/4; P("u8/4",r,75);
  i8=300; r=i8/4; P("i8/4",r,75);
  u8=300; r=u8<<1; P("u8<<1",r,600);
  u8=300; r=u8&0xFFF; P("u8&0xFFF",r,300);
  u8=300; r=0; if (u8&0x100) r=1; P("if (u8&0x100)",r,1);
  u8=300; r=0; if (u8&0x130) r=1; P("if (u8&0x130)",r,1);
  u8=0x100; i=0x300; r=0; if (u8&i) r=1; P("if (u8&i)",r,0);
  u8=0x100; r=0; if (!u8) r=1; P("if (!u8)",r,0);
  u8=0x100; r=0; if (u8&&TRUE) r=1; P("if (u8&&TRUE)",r,1);
  u8=0x100; r=u8&&i; P("u8&&i",r,1);
  u8=0x100; r=u8||0; P("u8||0",r,1);
  u8=0x100; r=0; if (u8==0) r=1; P("if (u8==0)",r,0);
  u8=0x100; r=0; if (u8>0xFF) r=1; P("if (u8>0xFF)",r,1);
  u8=0x100; r=u8>0xFF; P("u8>0xFF",r,1);
  u8=300; i=300; r=u8==i; P("u8==i",r,1);
  u8=300; i=300; r=0; if (u8==i) r=1; P("if (u8==i)",r,1);
  u8=300; f=u8; r=f; P("f=u8",r,300);
  u8=300; f=u8*1.5; r=f; P("f=u8*1.5",r,450);
  f=300.7; u8=f; r=u8; P("u8=f",r,300);
  f=-300.7; i8=f; r=i8; P("i8=f",r,-300);
  u8=300; u8+=1.5; r=u8; P("u8+=1.5",r,301);
  i=300; u8=i; r=u8; P("u8=i",r,300);
  i=-1; u8=i; r=u8; P("u8=-1",r,-1);
  i=-1; u32=i; r=u32; P("u32=-1",r,-1);
  i=-1; u32=i; u=u32; r=u>>4; P("u=u32 (-1)",r,0xFFFFFFFFFFFFFFF);
  i=5; b=i&4; r=b; P("b=i&4",r,4);
  i=0x100; b=i&0x100; r=0; if (b) r=1; P("if (b)",r,1);
  i=0x100; b=i&0x100; r=b==TRUE; P("b==TRUE",r,0);
  u8=255; u8++; r=0; switch (u8) {case 0: r=1; break; case 256: r=2; break;} P("switch (u8)",r,2);
  u8=5; u8-=10; r=0; if (u8<0) r=1; P("if (u8<0)",r,0);
  u8=5; u8-=10; r=u8<0; P("u8<0",r,0);
  u8=5; u8-=10; r=u8>>1; P("u8>>1",r,0x7FFFFFFFFFFFFFFD);
  u8=5; u8-=10; r=u8/3; P("u8/3",r,-1);
  u8=300; u16=u8; r=u16; P("u16=u8",r,300);
  u8=300; i=u8; P("i=u8",i,300);
}
Casts;
class C {U8 a,b; U16 c; I64 d;} gc;
U8 gu8;
U0 Stores()
{//Into memory from small register variables.
  U8 u8; I8 i8; I64 i; I64 r; U8 arr[4]; U8 *p=arr;
  u8=300; gu8=u8; P("gu8=u8",gu8,44);
  u8=300; r=(gu8=u8); P("(gu8=u8)",r&0xFFF,44);
  u8=300; gc.c=u8; P("gc.c=u8",gc.c,300);
  u8=300; gc.d=u8; P("gc.d=u8",gc.d,300);
  u8=300; p[1]=u8; P("p[1]=u8",p[1],44);
  i8=-3; gc.d=i8; P("gc.d=i8",gc.d,-3);
  u8=1; u8=u8<<8|u8; P("u8=u8<<8|u8",u8,257);
}
Stores;
I64 A1(U8 a,I8 b,U16 c,I32 d) {return a+b*1000+c*1000000+d*1000000000;}
P("args 300,200,70000,5",A1(300,200,70000,5),0x23418536C);
I64 A2(U8 a,I8 b) {a+=10; b-=10; return a*1000+b;}
P("args 250,-125 changed",A2(250,-125),259865);
I64 A3(U8 noreg a,I8 noreg b) {a+=10; b-=10; return a*1000+b;}
P("noreg args 250,-125 ch.",A3(250,-125),4121);
I64 A4(Bool a) {if (a) return 1; return 0;}
P("Bool arg 0x100",A4(0x100),0);
I64 A5(Bool a) {return a;}
P("Bool arg 0x1FF",A5(0x1FF),-1);
U0 Loops()
{//A counter beyond its size.
  I64 r;
  U8 u8; I8 i8; U16 u16;
  r=0; for (u8=0;u8<256;u8++) r++; P("for (u8=0;u8<256;u8++)",r,256);
  r=0; for (i8=0;i8<200;i8++) r++; P("for (i8=0;i8<200;i8++)",r,200);
  r=0; for (u16=0;u16<70000;u16+=1000) r++; P("for (u16=0;u16<70000;u16+=1000)",r,70);
  r=0; for (u8=3;u8>=0;u8--) if (++r>9) break; P("for (u8=3;u8>=0;u8--)",r,10);
  r=0; for (i8=3;i8>=0;i8--) if (++r>9) break; P("for (i8=3;i8>=0;i8--)",r,4);
}
Loops;
U0 Documented()
{//Doc/HolyC and the like.
  I64 r,x=0x1FF; I32 i4=0x80000000; I32 noreg n4=0x80000000; Bool b=x&0x100; Bool noreg nb=x&0x100;
  r=i4>>1; P("i4>>1",r,0x40000000);
  r=n4>>1; P("noreg i4>>1",r,0xFFFFFFFFC0000000);
  r=0; if (b) r=1; P("b=x&0x100; if (b)",r,1);
  r=0; if (nb) r=1; P("noreg b=x&0x100; if (b)",r,0);
}
Documented;
I64 Many(I64 a,I64 b,I64 c,I64 d,I64 e,I64 f,I64 g,I64 h)
{//More variables than registers, and more values at once than are free.
  I64 i,j,s=0;
  for (i=0;i<3;i++)
    for (j=0;j<3;j++) {
      a+=b*i-(c^(d+(e*(f-(g|(h&(i+(j*(a-(b+(c*(d-(e^(f+(g*(h-j))))))))))))))));
      s+=(a>b)^^(c>d)^^((e+f)>(g-h))^^((a^b)<(c|d));
      b=((a+b)*(c-d))/(((e|f)+(g&h))|1)+((a-b)*(c+d))%(((e&f)+(g|h))|1);
      c+=(((a<<(b&3))+(c>>(d&3)))^((e<<(f&3))-(g>>(h&3))))-(((a+c)*(b+d))^((e-g)*(f-h)));
      d^=a+(b+(c+(d+(e+(f+(g+(h+(i+(j+s)))))))));
      e+=-2147483648; f-=-2147483648; g=g+-2147483648-h; h=h-(-2147483648)+a;
    }
  return a^b*3^c*5^d*7^e*11^f*13^g*17^h*19^s;
}
P("Many(1,2,3,4,5,6,7,8)",Many(1,2,3,4,5,6,7,8),0x5B2B85F3BAC26F01);
P("Many(-1,20,-300,4000,...)",Many(-1,20,-300,4000,-50000,600000,-7000000,80000000),0xA872A97F55F0EEEA);
class CL {I64 a; U8 b; I32 c; U64 d; I64 h[3];} gl[4];
I64 ga[8],ge=0xE23456789ABCDEF7;
U0 LoadsInit()
{
  I64 i;
  for (i=0;i<4;i++) {
    gl[i].a=0x123456789ABCDEF0+i; gl[i].b=200+i; gl[i].c=-5-i; gl[i].d=0xF23456789ABCDEF1+i;
    gl[i].h[0]=0x33333333444444F0+i; gl[i].h[1]=0x33333333444455F0+i; gl[i].h[2]=0x33333333444466F0+i;
  }
  for (i=0;i<8;i++) ga[i]=0xFEDCBA9876543210+i;
}
LoadsInit;
U0 Loads(CL reg *p,I64 reg i)
{//u=MEM; reads all of the bytes if the instruction can have MEM as it is, or
//a constant is added to an address last.  Else only as many as u has.
  U8 reg u;
  u=p->a; P("u=p->a",u,0x123456789ABCDEF0);
  u=p[1].a; P("u=p[1].a",u,0x123456789ABCDEF1);
  u=p[i].a; P("u=p[i].a",u,241);
  u=p[i].b; P("u=p[i].b",u,201);
  u=p[i].c; P("u=p[i].c",u,-6);
  u=p[i].d; P("u=p[i].d",u,0xF23456789ABCDEF2);
  u=p[i+1].a; P("u=p[i+1].a",u,242);
  u=p[i].a+1; P("u=p[i].a+1",u,0x123456789ABCDEF2);
  u=-p[i].a; P("u=-p[i].a",u,0xEDCBA9876543210F);
  u=(p[i].a); P("u=(p[i].a)",u,241);
  u=p[i].a(U8); P("u=p[i].a(U8)",u,241);
  u=p[i].a(I32); P("u=p[i].a(I32)",u,241);
  u=p[i].c(I64); P("u=p[i].c(I64)",u,0x9ABCDEF2FFFFFFFA);
  u=p->h[i]; P("u=p->h[i]",u,0x33333333444455F0);
  u=p->h[1]; P("u=p->h[1]",u,0x33333333444455F0);
  u=gl[i].a; P("u=gl[i].a",u,0x123456789ABCDEF1);
  u=gl[1].a; P("u=gl[1].a",u,0x123456789ABCDEF1);
  u=ga[i]; P("u=ga[i]",u,0xFEDCBA9876543211);
  u=ge; P("u=ge",u,0xE23456789ABCDEF7);
  u=1; u+=p[i].a; P("u+=p[i].a",u,0x123456789ABCDEF2);
}
Loads(gl,1);
U0 Loads2(I64 reg *q,I64 reg i)
{//Pointers to numbers, and other classes for u.
  I64 *z,**y=&z; I64 a[8]; I32 reg t; U32 reg v; I16 reg s; I8 reg b; U8 reg u;
  MemCpy(a,ga,sizeof(a)); z=ga;
  u=*q; P("u=*q",u,0xFEDCBA9876543210);
  u=q[1]; P("u=q[1]",u,0xFEDCBA9876543211);
  u=q[i]; P("u=q[i]",u,0xFEDCBA9876543211);
  u=*(q+i); P("u=*(q+i)",u,0xFEDCBA9876543211);
  u=q[i*2]; P("u=q[i*2]",u,18);
  u=*(&q[1]); P("u=*(&q[1])",u,17);
  u=*(&q[i]); P("u=*(&q[i])",u,17);
  u=*&q[i+1]; P("u=*&q[i+1]",u,18);
  u=a[i]; P("u=a[i]",u,0xFEDCBA9876543211);
  u=a[2]; P("u=a[2]",u,0xFEDCBA9876543212);
  u=**y; P("u=**y",u,16);
  t=**y; P("t=**y (I32)",t,0x76543210);
  v=**y; P("v=**y (U32)",v,0x76543210);
  s=**y; P("s=**y (I16)",s,12816);
  b=**y; P("b=**y (I8)",b,16);
  t=gl[i].a; P("t=gl[i].a (I32)",t,0xFFFFFFFF9ABCDEF1);
  v=gl[i].a; P("v=gl[i].a (U32)",v,0x123456789ABCDEF1);
  s=gl[i].c; P("s=gl[i].c (I16)",s,-6);
  b=gl[i].b; P("b=gl[i].b (I8)",b,201);
  u=*q++; P("u=*q++",u,16);
}
Loads2(ga,1);
I64 Whole(I64 a,I64 b,I64 c,I64 d,I64 e)
{//A digit for each that has all of 0x123456789.
  I64 w=0x123456789;
  return (a==w)*10000+(b==w)*1000+(c==w)*100+(d==w)*10+(e==w);
}
I64 E1(I64 reg *q,I64 reg i)
{
  I32 reg t; U32 reg v; I16 reg s; I8 reg b; U8 reg u;
  t=*q; v=*q; s=*q; b=*q; u=*q; i++; *q=0x123456789;
  return Whole(t,v,s,b,u);
}
I64 E2(I64 reg *q,I64 reg i)
{
  I64 a[8]; I32 reg t; U32 reg v; I16 reg s; I8 reg b; U8 reg u;
  t=*q; v=*q; s=*q; b=*q; u=*q; i++; *q=0x123456789; a[0]=1;
  return Whole(t,v,s,b,u);
}
I64 E3(I64 reg *q,I64 reg i)
{
  I32 reg t; U32 reg v; I16 reg s; I8 reg b; U8 reg u; I64 a[8];
  t=*q; v=*q; s=*q; b=*q; u=*q; i++; *q=0x123456789; a[0]=1;
  return Whole(t,v,s,b,u);
}
I64 E4(I64 reg *q,I64 reg i)
{
  I32 t; U32 v; I16 s; I8 b; U8 u; I64 a[8];
  t=*q; v=*q; s=*q; b=*q; u=*q; i++; *q=0x123456789; a[0]=1;
  return Whole(t,v,s,b,u);
}
I64 E5(I64 reg *q,I64 reg i)
{
#if TRUE
  I32 reg t; U32 reg v; I16 reg s; I8 reg b; U8 reg u;
#endif
  t=*q; v=*q; s=*q; b=*q; u=*q; i++; *q=0x123456789;
  return Whole(t,v,s,b,u);
}
I64 E6(I64 reg *q,I64 reg i)
{
  switch (i) {
    case 1:
      I32 reg t; U32 reg v; I16 reg s; I8 reg b; U8 reg u;
      t=*q; v=*q; s=*q; b=*q; u=*q; i++; *q=0x123456789;
  }
  return Whole(t,v,s,b,u);
}
I64 E7(I64 reg *q,I64 reg i)
{
  static I64 st=5;
  I32 reg t; U32 reg v; I16 reg s; I8 reg b; U8 reg u;
  t=*q; v=*q; s=*q; b=*q; u=*q; i++; *q=0x123456789;
  return Whole(t,v,s,b,u)*10+st;
}
I64 E8(U8 reg x,U8 noreg y)
{
  I64 a[2]; U8 reg z;
  a[0]=0x123456789; x=a[0]; y=a[0]; z=a[0];
  return Whole(x,y,z,0,0);
}
U0 Early()
{//TempleOS compiles the 8 of a[8], of case 8:, #if 8 and static x=8 at once,
//and then gives registers to the variables with reg that there are so far.
  I64 x;
  x=0x123456789; P("reg: t,v,s,b,u",E1(&x,1),11111);
  x=0x123456789; P("a[8] and then reg",E2(&x,1),10111);
  x=0x123456789; P("reg and then a[8]",E3(&x,1),11111);
  x=0x123456789; P("a[8], no reg",E4(&x,1),10111);
  x=0x123456789; P("#if and then reg",E5(&x,1),10111);
  x=0x123456789; P("case 1: and then reg",E6(&x,1),10111);
  x=0x123456789; P("static st=5; and then reg",E7(&x,1),101115);
  P("U8 reg, U8 noreg, U8 reg",E8(1,2),10100);
}
Early;
"as in TempleOS: %d of %d\n",right,all;
