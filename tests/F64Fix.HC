//test: F64 with TempleOS's bugs patched: nearest literals, comparisons by value, large angles, Pow, Decembers
//expect: lit 4059000000000000 40091EB851EB851F 40F86A0000000000 3EE4F8B588E368F1 4059000000000000
//expect: str 40091EB851EB851F 40F86A0000000000 [,x] 7FF0000000000000 0
//expect: near 3.0 1 2.0 23
//expect: print 15400000000.000000 100.00 3.14
//expect: trig BFE4A5E605FD6450 3FE872720FC60D3D BFEB06FBBE995394 3FEA2C16B010E385
//expect: trig 3FEAED548F090CEE 3FE14A280FB5068C 3FF8EB245CBEE3A6
//expect: pow NaN NaN -8.0 4.0 inf 0.0 1.0 -inf 1024.0
//expect: cmp 1 0 0 1 1 0
//expect: less 0 0 0 0
//expect: chain 1 0
//expect: truth FTTT 1 1 1.0 0 0
//expect: fold 1 1 1 1 0
//expect: logic 0 1 0 1
//expect: month 12/31/27 12/31/27 02/29/28 01/31/28
//expect: done
F64 a=2.0,z=0.0,nz=-0.0,big=1e20,nan,s1,s2;
U8 *end;
nan(I64)=0x7FF8000000000001;
"lit %X %X %X %X %X\n",1e2,3.14,1e+5,1e-5,Pow10(2);
s1=Str2F64("3.14"); s2=Str2F64("1e+5,x",&end);
"str %X %X [%s] %X %X\n",s1,s2,end,Str2F64("1e999"),Str2F64("1e-999");
"near %.1f %d %.1f %X\n",1e+a,1,1.0*2,0x1e+5;
"print %.6f %.2f %n\n",15400000000.0,1e2,3.14;
"trig %X %X %X %X\n",Sin(big),Cos(big),Tan(big),Sin(-1e300);
"trig %X %X %X\n",Sin(1.0),Cos(1.0),Tan(1.0);

U0 Num(F64 d)
{
  if (d!=d) " NaN";
  else if (d==1/z) " inf";
  else if (d==-1/z) " -inf";
  else " %.1f",d;
}
"pow";
Num(Pow(-8.0,1.0/3)); Num((-2.0)`0.5); Num((-a)`3); Num((-a)`2); Num(z`-1);
Num(z`2); Num(nan`0); Num(nz`-1); Num(a`10); "\n";
"cmp %d %d %d %d %d %d\n",z==nz,z!=nz,nan==nan,nan!=nan,nz==0,nan==1.0;
"less %d %d %d %d\n",nan<1.0,nan>1.0,nan<=nan,1.0>=nan;
"chain %d %d\n",z==nz==0,nan==nan==1;
"truth ";
if (nz) "T"; else "F";
if (!nz) "T"; else "F";
if (nan) "T"; else "F";
if (4.9e-324) "T"; else "F";
I64 i=!z,j=!nz;
F64 d=!z;
" %d %d %.1f %d %d\n",i,j,d,!nan,ToBool(nz);
"fold %d %d %d %d %d\n",!0.0,!-0.0,0.0==-0.0,0.0!=1.0,1.0==2.0;
"logic %d %d %d %d\n",nz&&a,nz||a,nz^^z,nz^^a;
CDate t;
"month";
t=Str2Date("12/5/2027"); " %D",LastDayOfMon(t.date)<<32;
" %D",Str2Date("EM(12/5/2027)");
t=Str2Date("2/1/2028"); " %D",LastDayOfMon(t.date)<<32;
t=Str2Date("1/1/2028"); " %D\n",LastDayOfMon(t.date)<<32;
while (nz) "never\n";
"done\n";
