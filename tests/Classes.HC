//test: classes and values of expressions, as TempleOS's own compiler has them
//rc: 0
//expect: as in TempleOS: 258 of 258
//The values are from TempleOS's compiler.  noreg: a small variable
//in a register is another matter there.
Option(OPTf_WARN_UNUSED_VAR,OFF);
I64 all=0,right=0;
U0 V(U8 *st,I64 val,I64 want)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %d, but %d in TempleOS\n",st,val,want;
}
class C {U8 a; I16 b; U32 c; I64 d; U64 e;};
class S3 {U8 x[3];};
U8 gu8=250; I8 gi8=-5; U16 gu16=65000; I16 gi16=-300; U32 gu32=4000000000; I32 gi32=-70000; I64 gi=-7; U64 gu=5;
U8 gar[4]={1,2,250,4}; C gc; Bool gb;
Bool BigBool(I64 x) {return x&0x100;}
U8 BigU8(I64 x) {return x;}
I8 SmallI8(I64 noreg x) {return x;}
U0 F1()
{//Signed or not: the higher raw type of both sides.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=u-6<0; V("u-6<0",r,0);
  r=i<u; V("i<u",r,0);
  r=i>u; V("i>u",r,1);
  r=i32<u32; V("i32<u32",r,0);
  r=u8-251<0; V("u8-251<0",r,1);
  r=u32-4000000001<0; V("u32-4000000001<0",r,1);
  r=i8>>1; V("i8>>1",r,-3);
  r=u>>1; V("u>>1",r,2);
  r=(i+u)>>1; V("(i+u)>>1",r,9223372036854775807);
  r=(u32-u32-1)>>1; V("(u32-u32-1)>>1",r,-1);
  r=i/2; V("i/2",r,-4);
  r=i%4; V("i%4",r,-3);
  r=i/u; V("i/u",r,3689348814741910321);
  r=i%u; V("i%u",r,4);
  r=(i*u)/2; V("(i*u)/2",r,9223372036854775790);
  r=i<5<u; V("i<5<u",r,0);
  r=0<i<u; V("0<i<u",r,0);
  r=u-6<0<1; V("u-6<0<1",r,0);
  r=i8<u8; V("i8<u8",r,0);
  r=-u<0; V("-u<0",r,1);
  r=~u<0; V("~u<0",r,0);
  r=!u<0; V("!u<0",r,0);
  r=-u32; V("-u32",r,-4000000000);
  r=-gu32/3; V("-gu32/3",r,-1333333333);
  r=(-u)/2; V("(-u)/2",r,-3);
  r=i32/u32; V("i32/u32",r,4611686018);
  r=I64_MIN/-3; V("i64min/-3",r,3074457345618258602);
  r=(u8-u16)/3; V("(u8-u16)/3",r,-21583);
  r=(i8*u8)>>2; V("(i8*u8)>>2",r,4611686018427387591);
  r=i8/u8; V("i8/u8",r,73786976294838206);
  r=i8%u8; V("i8%u8",r,111);
  r=i16/3; V("i16/3",r,-100);
  r=i32%7; V("i32%7",r,0);
}
U0 F2()
{//Divisions and shifts by constants.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=i/4; V("i/4",r,-2);
  r=-7/2; V("-7/2",r,-3);
  r=(-9+2)/2; V("(-9+2)/2",r,-4);
  r=-9/2; V("-9/2",r,-4);
  r=i*4/8; V("i*4/8",r,-4);
  r=i/8*8; V("i/8*8",r,-8);
  r=i%8; V("i%8",r,-7);
  r=i&-8; V("i&-8",r,-8);
  r=i>>1; V("i>>1",r,-4);
  r=1<<65; V("1<<65",r,2);
  r=i<<3>>3; V("i<<3>>3",r,-7);
  r=i>>70; V("i>>70",r,-1);
  r=n<<60>>60; V("n<<60>>60",r,-7);
  r=-1>>1; V("-1>>1",r,-1);
  r=-1/2; V("-1/2",r,0);
  r=-9%4; V("-9%4",r,-1);
  r=9%-4; V("9%-4",r,1);
  r=0xFFFFFFFFFFFFFFFF/2; V("0xFFFFFFFFFFFFFFFF/2",r,9223372036854775807);
  r=0xFFFFFFFFFFFFFFFF>>1; V("0xFFFFFFFFFFFFFFFF>>1",r,9223372036854775807);
  r=0x7FFFFFFFFFFFFFFF+1<0; V("0x7FFFFFFFFFFFFFFF+1<0",r,1);
  r=i/1; V("i/1",r,-7);
  r=i*0; V("i*0",r,0);
  r=n/3*3+n%3; V("n/3*3+n%3",r,9);
  r=100000*100000; V("100000*100000",r,10000000000);
}
U0 F3()
{//X+0, x*1, x/1 have the class of x.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=i+0<0; V("i+0<0",r,1);
  r=u-6+0<0; V("u-6+0<0",r,0);
  r=(u-6)*1<0; V("(u-6)*1<0",r,0);
  r=(u-6)/1<0; V("(u-6)/1<0",r,0);
  r=0+u-6<0; V("0+u-6<0",r,0);
  r=u*1>>1; V("u*1>>1",r,0);
}
U0 F4()
{//And, or, xor, not.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=i&&u; V("i&&u",r,1);
  r=i||0; V("i||0",r,1);
  r=!i; V("!i",r,0);
  r=!!i; V("!!i",r,1);
  r=!i-1<0; V("!i-1<0",r,1);
  r=i^^u; V("i^^u",r,0);
  r=i^^0; V("i^^0",r,1);
  r=0^^0; V("0^^0",r,0);
  r=(u^^i)-2<0; V("(u^^i)-2<0",r,1);
  r=(i^^u)-2<0; V("(i^^u)-2<0",r,1);
  r=i8&0xFF; V("i8&0xFF",r,251);
  r=u8^-1; V("u8^-1",r,-251);
  r=~u8; V("~u8",r,-251);
  r=~i8; V("~i8",r,4);
  r=~0; V("~0",r,-1);
  r=(i&u)<0; V("(i&u)<0",r,0);
  r=(i|u)<0; V("(i|u)<0",r,0);
  r=i8|u8; V("i8|u8",r,-5);
}
U0 F5()
{//Pointers.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=s1-s0; V("s1-s0",r,3);
  r=s0-s1; V("s0-s1",r,-3);
  r=&s0[2](I64); V("&s0[2](I64)",r,4102);
  r=(s0+1)(I64); V("(s0+1)(I64)",r,4099);
  r=(1+s0)(I64); V("(1+s0)(I64)",r,4099);
  r=&q->d-&q->a; V("&q->d-&q->a",r,0);
  r=s1>s0; V("s1>s0",r,1);
  r=p[2]; V("p[2]",r,250);
  r=p[2]-251; V("p[2]-251",r,-1);
  r=*(p+1); V("*(p+1)",r,2);
  r=&p[-1]-p; V("&p[-1]-p",r,-1);
}
U0 F6()
{//Sizes and offsets.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=sizeof(C); V("sizeof(C)",r,23);
  r=sizeof(S3)*3; V("sizeof(S3)*3",r,9);
  r=sizeof(S3)-4; V("sizeof(S3)-4",r,-1);
  r=sizeof(S3)-4<0; V("sizeof(S3)-4<0",r,1);
  r=offset(C.d); V("offset(C.d)",r,7);
  r=offset(C.d)-offset(C.e); V("offset(C.d)-offset(C.e)",r,-8);
  r=sizeof(U8)*-1; V("sizeof(U8)*-1",r,-1);
  r=sizeof(I16)-4>>1; V("sizeof(I16)-4>>1",r,0);
}
U0 F7()
{//ToBool and typecasts.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=ToBool(7); V("ToBool(7)",r,1);
  r=ToBool(7)-2<0; V("ToBool(7)-2<0",r,1);
  r=ToBool(i); V("ToBool(i)",r,1);
  r=ToBool(0.5); V("ToBool(0.5)",r,1);
  r=300(U8); V("300(U8)",r,300);
  r=(-1)(U8); V("(-1)(U8)",r,-1);
  r=i(U64)<0; V("i(U64)<0",r,0);
  r=u(I64)-6<0; V("u(I64)-6<0",r,1);
  r=3.7(I64); V("3.7(I64)",r,4615514078110652826);
  r=2(F64)(I64); V("2(F64)(I64)",r,2);
  r=ToI64(f); V("ToI64(f)",r,2);
  r=ToF64(i)(I64); V("ToF64(i)(I64)",r,-4603804719079489536);
  r=ToI64(-2.5); V("ToI64(-2.5)",r,-2);
}
U0 F8()
{//Returned values are not cut to the class of the function.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=BigBool(0x100); V("BigBool(0x100)",r,256);
  r=BigBool(0x100)&1; V("BigBool(0x100)&1",r,0);
  r=BigU8(300); V("BigU8(300)",r,300);
  r=SmallI8(-300); V("SmallI8(-300)",r,-300);
  r=BigU8(300)(U8); V("BigU8(300)(U8)",r,300);
}
U0 F9()
{//Small members and elements.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=q->a-251; V("q->a-251",r,-1);
  r=q->b/7; V("q->b/7",r,-42);
  r=q->c-4000000001; V("q->c-4000000001",r,-1);
  r=q->c-4000000001<0; V("q->c-4000000001<0",r,1);
  r=q->d/2; V("q->d/2",r,-4);
  r=q->e-6; V("q->e-6",r,-1);
  r=q->e-6<0; V("q->e-6<0",r,0);
  r=gar[2]+gar[3]; V("gar[2]+gar[3]",r,254);
  r=gu8+10; V("gu8+10",r,260);
  r=gi8-300; V("gi8-300",r,-305);
  r=gu16*gu16; V("gu16*gu16",r,4225000000);
  r=gu32*2; V("gu32*2",r,8000000000);
  r=gi32*gu32; V("gi32*gu32",r,-280000000000000);
}
U0 Again()
{//The globals, as they were.
  gu8=250; gi8=-5; gu16=65000; gi16=-300; gu32=4000000000; gi32=-70000;
  gar[0]=1; gar[1]=2; gc.a=250;
}
U0 F10()
{//What an assignment gives.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  Again; r=(q->a=300); V("q->a=300",r,300);
  Again; p=gar; r=(*p=300); V("*p=300",r,300);
  Again; p=gar; r=(p[1]=-1); V("p[1]=-1",r,-1);
  Again; r=(gi8=200); V("gi8=200",r,-56);
  Again; u8=250; r=(u8+=10); V("u8+=10",r,4);
  Again; u8=250; r=(u8+=n); V("u8+=n",r,259);
  Again; r=(gu8+=10); V("gu8+=10",r,4);
  Again; r=(gu8+=n); V("gu8+=n",r,259);
  Again; p=gar; r=(*p-=10); V("*p-=10",r,-9);
  Again; p=gar; r=(*p-=n); V("*p-=n",r,-8);
  Again; i8=-5; r=(i8-=n); V("i8-=n",r,-14);
  Again; i8=-5; r=(i8-=200); V("i8-=200",r,51);
  Again; r=(gi8-=200); V("gi8-=200",r,51);
  Again; u16=65000; r=(u16+=1000); V("u16+=1000",r,464);
  Again; u16=65000; r=(u16+=n*200); V("u16+=n*200",r,66800);
  Again; u32=4000000000; r=(u32+=n*100000000); V("u32+=n*100000000",r,4900000000);
  Again; u32=4000000000; r=(u32*=2); V("u32*=2",r,8000000000);
  Again; u8=250; r=(u8*=2); V("u8*=2",r,500);
  Again; u8=250; r=(u8<<=1); V("u8<<=1",r,500);
  Again; i8=-5; r=(i8<<=5); V("i8<<=5",r,-160);
  Again; u8=250; r=(u8>>=1); V("u8>>=1",r,125);
  Again; i8=-5; r=(i8>>=1); V("i8>>=1",r,-3);
  Again; i8=-5; r=(i8/=2); V("i8/=2",r,-3);
  Again; i8=-5; r=(i8/=n); V("i8/=n",r,0);
  Again; u8=250; r=(u8/=n); V("u8/=n",r,27);
  Again; i=-7; r=(i/=2); V("i/=2",r,-4);
  Again; i=-7; u=5; r=(i/=u); V("i/=u",r,-1);
  Again; u=5; i=-7; r=(u/=i); V("u/=i",r,0);
  Again; i=-7; r=(i%=4); V("i%=4",r,1);
  Again; i=-7; u=5; r=(i%=u); V("i%=u",r,-2);
  Again; i=-7; r=(i>>=1); V("i>>=1",r,-4);
  Again; u=5; r=(u>>=1); V("u>>=1",r,2);
  Again; i=-7; r=(i*=8); V("i*=8",r,-56);
  Again; i32=-70000; r=(i32*=100000); V("i32*=100000",r,-7000000000);
  Again; u8=250; r=(u8&=0xF0); V("u8&=0xF0",r,240);
  Again; u8=250; r=(u8|=0x100); V("u8|=0x100",r,250);
  Again; i8=-5; r=(i8^=0x7F); V("i8^=0x7F",r,-124);
  Again; u8=250; r=(++u8); V("++u8",r,251);
  Again; u8=250; r=(--u8); V("--u8",r,249);
  Again; i8=-5; r=(++i8); V("++i8",r,-4);
  Again; r=(gu8++); V("gu8++",r,250);
  Again; r=(++gu8); V("++gu8",r,251);
  Again; r=(gi8--); V("gi8--",r,-5);
  Again; u8=250; r=(u8++); V("u8++",r,250);
  Again; p=gar; r=(*p++=7); V("*p++=7",r,7);
  Again; f=2.5; r=(f+=1); V("f+=1",r,3);
  Again; i=-7; f=2.5; r=(i+=f); V("i+=f",r,-4);
  Again; i=-7; f=2.5; r=(i*=f); V("i*=f",r,-17);
  Again; i8=-5; f=2.5; r=(i8+=f); V("i8+=f",r,-2);
  Again; u8=250; f=2.5; r=(u8-=f); V("u8-=f",r,247);
}
U0 F11()
{//A minus sign before what is assigned to a U64 or U32: signed, as of a variable.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  Again; u=5; r=(-u/2); V("-u/2",r,-3);
  Again; u=5; r=(-u--/2); V("-u--/2",r,-3);
  Again; u=5; r=(-u++%4); V("-u++%4",r,-1);
  Again; u=5; r=(-(++u)/2); V("-(++u)/2",r,-3);
  Again; u=5; r=(-(u=9)>>1); V("-(u=9)>>1",r,-5);
  Again; u=5; r=(-(u+=1)/2); V("-(u+=1)/2",r,-3);
  Again; u=5; r=(-(u&=3)/2); V("-(u&=3)/2",r,-1);
  Again; u=5; r=(-(u=9)<0); V("-(u=9)<0",r,1);
  Again; u32=4000000000; r=(-u32/2); V("-u32/2",r,-2000000000);
  Again; u32=4000000000; r=(-u32--/2); V("-u32--/2",r,-2000000000);
  Again; u32=4000000000; r=(-(u32=9)>>1); V("-(u32=9)>>1",r,-5);
  Again; u32=4000000000; r=(-(--u32)<0); V("-(--u32)<0",r,1);
  Again; r=(-q->e/2); V("-q->e/2",r,-3);
  Again; u=5; r=(-u(U64)/2); V("-u(U64)/2",r,-3);
  Again; u=5; r=(-(u(U64)--)/2); V("-(u(U64)--)/2",r,-3);
  Again; u=5; r=(-(u+0)/2); V("-(u+0)/2",r,-3);
  Again; u=5; r=(-(u*1)/2); V("-(u*1)/2",r,-3);
  Again; u=5; r=(-(u&7)/2); V("-(u&7)/2",r,-3);
  Again; u=5; r=(-(u%3+0)/2); V("-(u%3+0)/2",r,-1);
}
U0 F12()
{//Conditions: small numbers in memory.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=FALSE; if (gu8==-6) r=TRUE; V("if (gu8==-6)",r,1);
  r=FALSE; if (gu8==250) r=TRUE; V("if (gu8==250)",r,1);
  r=FALSE; if (gu8<300) r=TRUE; V("if (gu8<300)",r,0);
  r=FALSE; if (gu8<44) r=TRUE; V("if (gu8<44)",r,0);
  r=FALSE; if (gi8==251) r=TRUE; V("if (gi8==251)",r,1);
  r=FALSE; if (gi8<0) r=TRUE; V("if (gi8<0)",r,1);
  r=FALSE; if (gu16==-536) r=TRUE; V("if (gu16==-536)",r,1);
  r=FALSE; if (gi16==0x12FED4) r=TRUE; V("if (gi16==0x12FED4)",r,1);
  r=FALSE; if (gi16==65236) r=TRUE; V("if (gi16==65236)",r,1);
  r=FALSE; if (u8==-6) r=TRUE; V("if (u8==-6)",r,1);
  r=FALSE; if (i8==251) r=TRUE; V("if (i8==251)",r,1);
  r=FALSE; if (u8-0==-6) r=TRUE; V("if (u8-0==-6)",r,1);
  r=FALSE; if (u8-6==-12) r=TRUE; V("if (u8-6==-12)",r,0);
  r=FALSE; if (q->a==-6) r=TRUE; V("if (q->a==-6)",r,0);
  r=FALSE; if (q->b==65236) r=TRUE; V("if (q->b==65236)",r,0);
  r=FALSE; if (q->c==-294967296) r=TRUE; V("if (q->c==-294967296)",r,0);
  r=FALSE; if (p[2]==-6) r=TRUE; V("if (p[2]==-6)",r,0);
  r=FALSE; if (*p==257) r=TRUE; V("if (*p==257)",r,0);
  r=FALSE; if (gar[2]==-6) r=TRUE; V("if (gar[2]==-6)",r,1);
  r=FALSE; if (gu32==-294967296) r=TRUE; V("if (gu32==-294967296)",r,1);
  r=FALSE; if (gi32==4294897296) r=TRUE; V("if (gi32==4294897296)",r,0);
  r=FALSE; if (u8==i8) r=TRUE; V("if (u8==i8)",r,0);
  r=FALSE; if (u8>i8) r=TRUE; V("if (u8>i8)",r,0);
}
U0 F13()
{//Conditions: signed or not.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=FALSE; if (u-6<0) r=TRUE; V("if (u-6<0)",r,1);
  r=FALSE; if (u32-4000000001<0) r=TRUE; V("if (u32-4000000001<0)",r,1);
  r=FALSE; if (i<u) r=TRUE; V("if (i<u)",r,0);
  r=FALSE; if (i>u) r=TRUE; V("if (i>u)",r,1);
  r=FALSE; if (-u<0) r=TRUE; V("if (-u<0)",r,1);
  r=FALSE; if (i<5<u) r=TRUE; V("if (i<5<u)",r,0);
  r=FALSE; if (0<i<u) r=TRUE; V("if (0<i<u)",r,0);
  r=FALSE; if (u-6<0&&i) r=TRUE; V("if (u-6<0&&i)",r,1);
  r=FALSE; if (u-6<0||0) r=TRUE; V("if (u-6<0||0)",r,1);
  r=FALSE; if (!(u-6<0)) r=TRUE; V("if (!(u-6<0))",r,0);
  r=FALSE; if (i-u<0) r=TRUE; V("if (i-u<0)",r,0);
  r=FALSE; if (u-i>0) r=TRUE; V("if (u-i>0)",r,1);
  r=FALSE; if (u<i) r=TRUE; V("if (u<i)",r,1);
  r=FALSE; if (n>u>i) r=TRUE; V("if (n>u>i)",r,0);
}
U0 F14()
{//Conditions: and, or, not.
  I64 noreg r;
  U8 noreg u8=250; I8 noreg i8=-5; U16 noreg u16=65000; I16 noreg i16=-300; U32 noreg u32=4000000000; I32 noreg i32=-70000; I64 noreg i=-7,noreg n=9; U64 noreg u=5; F64 noreg f=2.5;
  C noreg *q=&gc; U8 noreg *p=gar; S3 noreg *s0=0x1000,noreg *s1=0x1009;
  gc.a=250; gc.b=-300; gc.c=4000000000; gc.d=-7; gc.e=5;
  r=FALSE; if (u8&i8) r=TRUE; V("if (u8&i8)",r,1);
  r=FALSE; if (i8&-256) r=TRUE; V("if (i8&-256)",r,0);
  r=FALSE; if (u8&0x100) r=TRUE; V("if (u8&0x100)",r,0);
  r=FALSE; if (i&u) r=TRUE; V("if (i&u)",r,1);
  r=FALSE; if (i8&u32) r=TRUE; V("if (i8&u32)",r,0);
  r=FALSE; if (i^^u) r=TRUE; V("if (i^^u)",r,0);
  r=FALSE; if (i&&!u) r=TRUE; V("if (i&&!u)",r,0);
  r=FALSE; if (!i||u) r=TRUE; V("if (!i||u)",r,1);
  r=FALSE; if (!(i&&u)) r=TRUE; V("if (!(i&&u))",r,0);
  r=FALSE; if (!i) r=TRUE; V("if (!i)",r,0);
  r=FALSE; if (u8&&i8&&!0) r=TRUE; V("if (u8&&i8&&!0)",r,1);
  r=FALSE; if (gu16&gi16) r=TRUE; V("if (gu16&gi16)",r,1);
  r=FALSE; if (f) r=TRUE; V("if (f)",r,1);
  r=FALSE; if (f>2) r=TRUE; V("if (f>2)",r,1);
  r=FALSE; if (f<i) r=TRUE; V("if (f<i)",r,0);
  r=FALSE; if (f-2.5) r=TRUE; V("if (f-2.5)",r,0);
  r=FALSE; if (!f) r=TRUE; V("if (!f)",r,0);
  r=FALSE; if (ToBool(f)) r=TRUE; V("if (ToBool(f))",r,1);
  r=FALSE; if (ToBool(i)) r=TRUE; V("if (ToBool(i))",r,1);
  r=FALSE; if (BigBool(0x100)) r=TRUE; V("if (BigBool(0x100))",r,1);
  r=FALSE; if (BigBool(0x10)) r=TRUE; V("if (BigBool(0x10))",r,0);
}
F1;
F2;
F3;
F4;
F5;
F6;
F7;
F8;
F9;
F10;
F11;
F12;
F13;
F14;
"as in TempleOS: %d of %d\n",right,all;
