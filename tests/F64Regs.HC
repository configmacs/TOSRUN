//test: F64 variables in registers: calls, addresses, exceptions and other tasks can't tell
//rc: 0
//expect: right: 56 of 56
//expect: short: 4 of 4
//TempleOS has every F64 in memory.  TOSRUN has the busiest ones of a function
//in XMM8 to XMM15, which no function keeps for its caller.
I64 all=0,right=0,sizes=0,shorter=0;
U0 T(F64 val,F64 want,U8 *st)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %.6f, not %.6f\n",st,val,want;
}
F64 Id(F64 x) {return x;}
F64 Wild(F64 x)
{//Uses all the registers there are.
  F64 a=x,b=x+1.0,c=x+2.0,d=x+3.0,e=x+4.0,f=x+5.0,g=x+6.0,h=x+7.0,i=x+8.0,j=x+9.0;
  I64 k;
  for (k=0;k<3;k++) {
    a+=b; b+=c; c+=d; d+=e; e+=f; f+=g; g+=h; h+=i; i+=j; j+=a;
  }
  return a+b+c+d+e+f+g+h+i+j;
}
T(Wild(1.0),470.0,"Wild");
F64 Fac(F64 x) {if (x<=1.0) return 1.0; return x*Fac(x-1.0);}
F64 Fib(F64 x) {if (x<2.0) return x; return Fib(x-1.0)+Fib(x-2.0);}
T(Fac(10.0),3628800.0,"Fac"); T(Fib(15.0),610.0,"Fib");
F64 Calls(F64 a,F64 b,I64 n)
{//These are needed after each call.
  F64 x=0.0,y=1.0,z=a;
  I64 i;
  for (i=0;i<n;i++) {
    x+=a*b; y=y*0.5+x; z+=Wild(1.0)-470.0+b;
    a+=1.0; b=b*0.5;
  }
  return x*1000.0+y*100.0+z+a+b;
}
T(Calls(2.0,4.0,6),27132.0,"Calls");
F64 Order(F64 x,F64 y)
{
  F64 r,s;
  r=x+Id(x+=1.0)+x; T(r,6.0,"x+Id(x+=1.0)+x");
  s=Id(y=5.0)*y; T(s,25.0,"Id(y=5.0)*y");
  s=y*Id(y=7.0); T(s,49.0,"y*Id(y=7.0)");
  r=x; x=y; y=r; T(x*10.0+y,72.0,"swapped");
  x=y=x+y; T(x+y,18.0,"x=y=x+y");
  x=(y=2.0)+y*(x=3.0)+x; T(x,11.0,"x=(y=2.0)+y*(x=3.0)+x");
  x=x-(x=1.0); T(x,0.0,"x=x-(x=1.0)");
  x=4.0; x=10.0-x; T(x,6.0,"x=10.0-x");
  x=4.0; x=2.0/x; T(x,0.5,"x=2.0/x");
  x=4.0; x=x*x+x; T(x,20.0,"x=x*x+x");
  x=4.0; x=(y=x)*x-y; T(x,12.0,"x=(y=x)*x-y");
  x=4.0; x+=x*x; x-=x; T(x,0.0,"x-=x");
  x=4.0; x*=x+=1.0; T(x,25.0,"x*=x+=1.0");
  x=4.0; x++; ++x; x--; T(x,5.0,"x++");
  x=4.0; y=++x*2.0; T(x+y,15.0,"++x*2.0");
  x=7.5; x%=4.0; T(x,3.5,"x%=4.0");
  x=7.0; y=2.0; x/=y; T(x,3.5,"x/=y");
  x=3.0; y=x<4.0; T(y,1.0,"y=x<4.0");
  x=3.0; y=2.0<x<4.0; T(y,1.0,"2.0<x<4.0");
  x=3.0; y=-x; T(y+Abs(y),0.0,"-x+Abs(-x)");
  x=9.0; y=Sqrt(x)+Sqr(x)+x; T(y,93.0,"Sqrt(x)+Sqr(x)+x");
  x=2.0; y=x`3.0+x; T(y,10.0,"x`3.0+x");
  x=2.0; y=x`x+Id(x)`x; T(y+x,10.0,"x`x+Id(x)`x");
  return x;
}
T(Order(1.0,2.0),2.0,"Order");
F64 Ints(F64 x,I64 i)
{
  F64 y=i,z=0.0;
  I64 j=x;
  U8 b=x+250.0;
  T(y,-3.0,"y=i"); T(j,2.0,"j=x"); T(b,252.0,"b=x+250.0");
  z+=i; z-=j; z*=j; T(z,-10.0,"z*=j");
  i+=x; T(i,0.0,"i+=x");
  i=x*4.0; T(i,10.0,"i=x*4.0");
  z=ToI64(x)+ToF64(i); T(z,12.0,"ToI64(x)+ToF64(i)");
  if (x) z=1.0; if (!x) z=2.0; T(z,1.0,"if (x)");
  x=0.0; if (x) z=3.0; if (!x) z+=4.0; T(z,5.0,"if (!x)");
  j=x; x=2.5; T(x(I64)==0x4004000000000000,1.0,"x(I64)");
  return y+z+x+j;
}
T(Ints(2.5,-3),4.5,"Ints");
F64 Addr(F64 a,F64 b)
{//Their neighbours are found by the address of one.
  F64 x=1.0,y=2.0,z=3.0,*p=&y;
  I64 i;
  for (i=0;i<4;i++) {
    x+=y; y+=z; *p=*p*2.0; z=y-x;
  }
  T(p[1],x,"p[1]"); T(p[-1],z,"p[-1]");
  p=&a; p[1]=9.0; a+=b; b+=a;
  return x+y*10.0+z*100.0+a+b;
}
F64 AddrArg(F64 a,F64 b,F64 c)
{//The locals can have registers here, and the arguments not.
  F64 x=0.0,*p=&b;
  I64 i;
  for (i=0;i<5;i++) {x+=a+b*c; p[-1]+=1.0; p[1]-=1.0; *p*=0.5;}
  return x*100.0+a*10.0+b+c;
}
T(Addr(1.0,2.0),22546.0,"Addr"); T(AddrArg(1.0,8.0,3.0)*4.0,19633.0,"AddrArg");
F64 Set(F64 *p) {*p+=1.0; return *p;}
F64 ByRef(F64 a)
{
  F64 x=a,s=0.0;
  I64 i;
  for (i=0;i<5;i++) {s+=x; Set(&x); s+=x;}
  return s;
}
T(ByRef(1.0),35.0,"ByRef");
F64 Some(F64 a,I64 n)
{//One that is set only here and there.
  F64 x,y=0.0;
  I64 i;
  for (i=0;i<n;i++) {
    if (i&1) {x=a; a+=1.0;}
    else if (i) y+=x*2.0;
    switch (i&3) {
      case 1: y+=x; break;
      case 2: y-=0.5; if (y>30.0) goto out;
      case 3: a+=0.5;
    }
  }
out:
  return y*10.0+a;
}
T(Some(1.0,9),307.0,"Some");
F64 Throws(F64 x)
{
  F64 y=x*2.0;
  Wild(x);
  if (y>4.0) throw('Big');
  return y+Wild(x)*0.0;
}
F64 Catches(F64 a)
{//They stay in memory with a try.
  F64 x=a,y=1.0;
  I64 i;
  for (i=0;i<5;i++) {
    y+=x;
    try {
      x+=1.0;
      y+=Throws(x);
      x+=1.0;
    } catch {
      Fs->catch_except=TRUE;
      y+=100.0; x+=0.5;
    }
  }
  return y*10.0+x;
}
F64 Around(F64 a)
{
  F64 x=a,s=0.0;
  I64 i;
  for (i=0;i<3;i++) {s+=x*Catches(x); x+=1.0; s-=x;}
  return s+x;
}
T(Catches(0.0),4208.0,"Catches"); T(Around(1.0),30774.5,"Around");
F64 Var(F64 a,...)
{
  I64 i;
  F64 s=a,*p=argv;
  for (i=0;i<argc;i++) s=s*2.0+p[i];
  return s;
}
F64 Ptr(F64 (*f)(F64 x),F64 a) {F64 x=a,y=0.0; I64 i; for (i=0;i<4;i++) {y+=(*f)(x)+x; x+=y;} return y+x;}
T(Var(1.0,2.0,3.0,4.0),26.0,"Var"); T(Ptr(&Id,1.0),265.0,"Ptr");
class Pt {F64 x,y;};
F64 Stat(F64 a,Pt *p)
{
  static F64 total=0.0;
  F64 v=a;
  Pt q;
  I64 i;
  q.x=a; q.y=2.0;
  for (i=0;i<3;i++) {v=v*q.y+p->x; p->x=v-q.x; total+=v; q.x+=1.0;}
  return total+p->x*0.5+q.x;
}
Pt pt; pt.x=1.0; pt.y=0.0;
T(Stat(1.0,&pt),46.5,"Stat"); T(Stat(1.0,&pt),394.5,"Stat again");
F64 Far(I64 n)
{//Eight, a long way from RBP, and the angles for which C calculates.
  F64 arr[40],a=1.0,b=2.0,c=3.0,d=4.0,e=1.0,f=2.0,g=3.0,h=4.0;
  I64 i;
  arr[0]=0.0;
  for (i=0;i<n;i++) {
    a+=b*c-d; b+=e*f; c+=g*h; d+=a*e; e+=f; f+=g; g+=h; h+=a*0.5;
    a=a*0.5+b*0.5; b=b*0.5; c*=0.5; d*=0.5; e*=0.5; f*=0.5; g*=0.5; h*=0.5;
    a=a-Cos(arr[0])*c+d; a=a-Sin(arr[0])*c+d;
  }
  if (h==1.0) a+=Sin(d*1.0e30)+Cos(d*1.0e30)+Tan(d*1.0e30);
  return a+b+c+d+e+f+g+h;
}
T(ToI64(Far(5)*1024.0),2214398.0,"Far");
F64 sums[4];
U0 Work(I64 k)
{//Several tasks calculate, and others run in between.
  F64 x=k+1,s=0.0,t=1.0;
  I64 i;
  for (i=0;i<200;i++) {
    s+=x*t; t=t*0.5+1.0; x+=0.5;
    if (!(i&7)) Yield;
  }
  sums[k]=s;
}
I64 k;
for (k=0;k<4;k++) sums[k]=0.0;
for (k=1;k<4;k++) Spawn(&Work,k,"Work");
Work(0);
for (k=0;k<200;k++) Yield;
for (k=0;k<4;k++) T(ToI64(sums[k]*16.0),324752+k*6368,"Work");
"right: %d of %d\n",right,all;

//And they are in registers: with noreg the code is longer.
I64 Size(U8 *name) {CHashFun *f=HashFind(name,Fs->hash_table,HTT_FUN); return MSize(f->exe_addr);}
U0 Short(U8 *a,U8 *b)
{
  sizes++;
  if (Size(a)<Size(b))
    shorter++;
  else
    "%s has %d bytes, and %s %d\n",a,Size(a),b,Size(b);
}
F64 A0(F64 a,F64 b,I64 n) {F64 x=a,y=b,z=0.0; I64 i; for (i=0;i<n;i++) {z=x*x-y*y+a; y=x*y+x*y+b; x=z; z=z*x+y*a-b*x; x=x+z*y-a*b;} return x+y+z;}
F64 A1(F64 a,F64 b,I64 n) {F64 noreg x=a,noreg y=b,noreg z=0.0; I64 i; for (i=0;i<n;i++) {z=x*x-y*y+a; y=x*y+x*y+b; x=z; z=z*x+y*a-b*x; x=x+z*y-a*b;} return x+y+z;}
F64 B0(F64 *p,I64 n) {F64 s=0.0; I64 i; for (i=0;i<n;i++) {s+=p[i]; s+=p[i+1]; s+=p[i+2]; s+=p[i+3]; s+=p[i+4]; s+=p[i+5]; s+=p[i+6]; s+=p[i+7];} return s;}
F64 B1(F64 *p,I64 n) {F64 noreg s=0.0; I64 i; for (i=0;i<n;i++) {s+=p[i]; s+=p[i+1]; s+=p[i+2]; s+=p[i+3]; s+=p[i+4]; s+=p[i+5]; s+=p[i+6]; s+=p[i+7];} return s;}
F64 C0(F64 x) {F64 y=x; while (y>1.0) {y=y*0.5; y=y+0.1; y=y*0.5; x=x+y; x=x*y; x=x-y;} return x+y;}
F64 C1(F64 x) {F64 noreg y=x; while (y>1.0) {y=y*0.5; y=y+0.1; y=y*0.5; x=x+y; x=x*y; x=x-y;} return x+y;}
F64 D0(F64 *p,F64 k) {F64 s=0.0,t; I64 i,j; for (i=0;i<9;i++) for (j=0;j<9;j++) {t=p[i]-k; s+=t*t; s+=t*k; t=s-t; s+=t*k;} return s;}
F64 D1(F64 *p,F64 k) {F64 noreg s=0.0,noreg t; I64 i,j; for (i=0;i<9;i++) for (j=0;j<9;j++) {t=p[i]-k; s+=t*t; s+=t*k; t=s-t; s+=t*k;} return s;}
Short("A0","A1"); Short("B0","B1"); Short("C0","C1"); Short("D0","D1");
"short: %d of %d\n",shorter,sizes;
