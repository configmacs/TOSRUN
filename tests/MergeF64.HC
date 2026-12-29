//test: the constants in a sum or a product of F64s become one, as in TempleOS
//rc: 0
//expect: right: 40 of 40
//(x+0.5)+0.25 is x+0.75 in TempleOS, as with integers, and nothing is left
//of x+0.0.  A sum shows it with large constants, which x would get lost in:
//(x+1.0e30)-1.0e30 is x.  The values are from TempleOS's compiler.
I64 all=0,right=0;
U0 P(U8 *st,F64 val,F64 want)
{//The bits: there is a -0.0, too.
  all++;
  if (val(I64)==want(I64))
    right++;
  else
    "%s is %g, not %g\n",st,val,want;
}
U0 Sums(F64 x,I64 i)
{
  F64 z,y,big=1.0e30;
  z=(x+1.0e30)-1.0e30; P("(x+c)-c",z,3.0);
  z=(x-1.0e30)+1.0e30; P("(x-c)+c",z,3.0);
  z=(1.0e30+x)-1.0e30; P("(c+x)-c",z,3.0);
  z=(1.0e30-x)-1.0e30; P("(c-x)-c",z,-3.0);
  z=-1.0e30+(1.0e30+x); P("-c+(c+x)",z,3.0);
  z=-1.0e30+(x+1.0e30); P("-c+(x+c)",z,3.0);
  z=1.0e30+(x-1.0e30); P("c+(x-c)",z,3.0);
  z=1.0e30+(-1.0e30-x); P("c+(-c-x)",z,-3.0);
  z=x+1.0e30+(-1.0e30); P("x+c+(-c)",z,3.0);
  z=i+1.0e30-1.0e30; P("i+c-c",z,3.0);
  z=((x+1.0e30)+0.0)-1.0e30; P("((x+c)+0.0)-c",z,3.0);
  z=((x+1.0e30)*1.0)-1.0e30; P("((x+c)*1.0)-c",z,3.0);
  z=ToF64(x+1.0e30)-1.0e30; P("ToF64(x+c)-c",z,3.0);
  z=(x+16)-16+1.0e30-1.0e30; P("(x+16)-16+c-c",z,3.0);
  z=i*(x+1.0e30-1.0e30); P("i*(x+c-c)",z,9.0);
//Not these.
  z=(x+big)-1.0e30; P("(x+y)-c",z,0.0);
  z=1.0e30-(1.0e30-x); P("c-(c-x)",z,0.0);
  z=(-(x+1.0e30))+1.0e30; P("-(x+c)+c",z,0.0);
  z=((x+1.0e30)(F64))-1.0e30; P("(x+c)(F64)-c",z,0.0);
  z=(y=x+1.0e30)-1.0e30; P("(y=x+c)-c",z,0.0);
  z=x; z+=1.0e30; z-=1.0e30; P("z+=c; z-=c",z,0.0);
}
Sums(3.0,3);
U0 Zeros(F64 x)
{//Of 0.0; -x is -0.0, and -0.0+0.0 would be 0.0.
  F64 z,neg=-x;
  z=neg+0.0; P("-0.0+0.0",z,neg);
  z=0.0+neg; P("0.0+-0.0",z,neg);
  z=neg-0.0; P("-0.0-0.0",z,neg);
  z=neg+0; P("-0.0+0",z,neg);
  z=neg*1.0; P("-0.0*1.0",z,neg);
  z=neg; z+=0.0; P("z+=0.0",z,0.0);
  z=neg+x; P("-0.0+x",z,0.0);
}
Zeros(0.0);
U0 Products(F64 x)
{
  F64 z;
  z=(x*4.0)*0.5; P("(x*4.0)*0.5",z,x+x);
  z=(4.0*x)*0.5; P("(4.0*x)*0.5",z,x+x);
  z=x*2.0*3.0*5.0; P("x*2.0*3.0*5.0",z,30.0*x);
  z=x*2*3*5; P("x*2*3*5",z,30.0*x);
  z=(x*1.0e200)*1.0e-200*8.0; P("(x*c)*d*8.0",ToI64(z*1.0e-300*1.0e300+0.5),24.0);
}
Products(3.0);
U0 Late(F64 f)
{//Nothing is left, so that f is read when it is needed.
  F64 g,h=f;
  f=h; g=f-0.0+(f=5.0); P("f-0.0+(f=5.0)",g,10.0);
  f=h; g=f+0.0+(f=5.0); P("f+0.0+(f=5.0)",g,10.0);
  f=h; g=0.0+f+(f=5.0); P("0.0+f+(f=5.0)",g,10.0);
  f=h; g=f*1.0+(f=5.0); P("f*1.0+(f=5.0)",g,10.0);
  f=h; g=1.0*f+(f=5.0); P("1.0*f+(f=5.0)",g,8.0);
  f=h; g=f/1.0+(f=5.0); P("f/1.0+(f=5.0)",g,8.0);
  f=h; g=(f+1.0-1.0)+(f=5.0); P("(f+1.0-1.0)+(f=5.0)",g,8.0);
}
Late(3.0);
"right: %d of %d\n",right,all;
