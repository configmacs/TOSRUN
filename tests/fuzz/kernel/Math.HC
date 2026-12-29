#include "::/Dif/Orc"
ODefs("_D3_NORM _D3_NORM_SQR _D3_DIST _D3_DIST_SQR _D3_CROSS _D3_DOT _D3_ADD _D3_SUB _D3_MUL _D3_DIV _D3_ZERO _D3_COPY _D3_EQU _D3_ADD_EQU _D3_SUB_EQU _D3_MUL_EQU _D3_DIV_EQU _D3_UNIT");
ODefs("_SQR _SIGN _ARG _ROUND _TRUNC _FLOOR _CEIL _POW _POW10 _EXP _LOG10 _LOG2 _LN _FLDCW _FSTCW _FSTSW _FCLEX");
ODefs("Clamp Min Max Pow10I64 FloorU64 CeilU64 RoundI64 FloorI64 CeilI64 LIN_CONGRUE_A LIN_CONGRUE_C RandI16 RandU16 RandI32 RandU32 RandI64 RandU64 Rand Seed");
OFile("::/Kernel/KMathA");
OPut("_extern _O_ARG F64 O_Arg(F64 x,F64 y); _extern _O_CEIL F64 O_Ceil(F64 d); _extern _O_EXP F64 O_Exp(F64 d); _extern _O_FLOOR F64 O_Floor(F64 d); _extern _O_LN F64 O_Ln(F64 d); _extern _O_LOG10 F64 O_Log10(F64 d); _extern _O_LOG2 F64 O_Log2(F64 d); _extern _O_POW F64 O_Pow(F64 base,F64 power); _extern _O_POW10 F64 O_Pow10(F64 d); _extern _O_ROUND F64 O_Round(F64 d); _extern _O_SIGN F64 O_Sign(F64 d); _extern _O_TRUNC F64 O_Trunc(F64 d); _extern _O_D3_ADD CD3 * O_D3Add(CD3 *sum,CD3 *d1,CD3 *d2); _extern _O_D3_ADD_EQU CD3 * O_D3AddEqu(CD3 *sum,CD3 *d); _extern _O_D3_COPY CD3 * O_D3Copy(CD3 *dst,CD3 *src); _extern _O_D3_CROSS CD3 * O_D3Cross(CD3 *prod,CD3 *d1,CD3 *d2); _extern _O_D3_DIST F64 O_D3Dist(CD3 *d1,CD3 *d2); _extern _O_D3_DIST_SQR F64 O_D3DistSqr(CD3 *d1,CD3 *d2); _extern _O_D3_DIV CD3 * O_D3Div(CD3 *quot,CD3 *d,F64 s); _extern _O_D3_DIV_EQU CD3 * O_D3DivEqu(CD3 *quot,F64 s); _extern _O_D3_DOT F64 O_D3Dot(CD3 *d1,CD3 *d2); _extern _O_D3_EQU CD3 * O_D3Equ( CD3 *dst,F64 x=0,F64 y=0,F64 z=0); _extern _O_D3_MUL CD3 * O_D3Mul(CD3 *prod,F64 s,CD3 *d); _extern _O_D3_MUL_EQU CD3 * O_D3MulEqu(CD3 *prod,F64 s); _extern _O_D3_NORM F64 O_D3Norm(CD3 *d); _extern _O_D3_NORM_SQR F64 O_D3NormSqr(CD3 *d); _extern _O_D3_SUB CD3 * O_D3Sub(CD3 *diff,CD3 *d1,CD3 *d2); _extern _O_D3_SUB_EQU CD3 * O_D3SubEqu(CD3 *diff,CD3 *d); _extern _O_D3_UNIT CD3 * O_D3Unit(CD3 *d); _extern _O_D3_ZERO CD3 * O_D3Zero(CD3 *dst); ");
OPut("F64 pow10_I64[309+308+1]; U0 PowInit() {I64 i; for (i=-309;i<309;i++) pow10_I64[i+309]=O_Pow10(i);} PowInit;");
OFile("::/Kernel/KMathB");
OPut("F64 O_Sqr(F64 x) {return Sqr(x);} F64 X_Sin(F64 x) {return Sin(x);} F64 X_Cos(F64 x) {return Cos(x);} F64 X_Tan(F64 x) {return Tan(x);} F64 X_ATan(F64 x) {return ATan(x);} F64 X_Sqrt(F64 x) {return Sqrt(x);} F64 X_Abs(F64 x) {return Abs(x);}");
OPut("I64 X_ToI64(F64 x) {return ToI64(x);} Bool X_ToBool(F64 x) {return ToBool(x);} F64 X_ToF64(I64 x) {return ToF64(x);} F64 X_Mod(F64 x,F64 y) {return x%y;} F64 X_PowOp(F64 x,F64 y) {return x`y;}");
OPut("F64 X_Ona2Freq(I8 ona) {if (!ona) return 0; else return 440.0/32*2.0`(ona/12.0);} I8 X_Freq2Ona(F64 freq) {if (freq>0) return ClampI64(12*Log2(32.0/440.0*freq),1,I8_MAX); else return 0;}");
OPut("extern I64 Dummy();");
F64 RF() {
  F64 d; I64 v;
  switch (RN(12)) {
    case 0: return RN(20)-10;
    case 1: return (RN(2000)-1000)/8.0;
    case 2: return (RN(2000000)-1000000)/1000.0;
    case 3: v=R64; return v(F64);
    case 4: return Pow10I64(RN(40)-20);
    case 5: return (RN(200)-100)*Pow10I64(RN(40)-20);
    case 6: return RAny;
    case 7: return RAny/ToF64(1<<RN(62));
    case 8: return (RN(20)-10)*Pow10I64(RN(600)-300);
    case 9: d=Pow10I64(RN(20)); if (RN(2)) return d-0.5; else return d-1.0/(1<<RN(30));
    case 10: if (RN(4)) return 0.0; v=0x8000000000000000; if (RN(2)) return v(F64); if (RN(2)) return inf; return -inf;
  }
  return R/ToF64(0x80000000);
}
Bool small=FALSE;
U0 F1(U8 *name,U8 *t,U8 *o,I64 n) {
  I64 k,a,b; F64 x; U8 what[64]; I64 (*tf)(F64 x)=t,(*of)(F64 x)=o;
  StrPrint(what,"%s",name); lim_left=4;
  for (k=0;k<n;k++) {
    x=RF; if (small && !(-9.2e18<x<9.2e18)) x=1.25; a=(*tf)(x); b=(*of)(x); all_num++;
    if (a!=b && Bad(what)) "%X (%15.8e): %X instead of %X (%15.8e %15.8e)\n",x,x,a,b,a,b;
  }
}
U0 F2(U8 *name,U8 *t,U8 *o,I64 n) {
  I64 k,a,b; F64 x,y; U8 what[64]; I64 (*tf)(F64 x,F64 y)=t,(*of)(F64 x,F64 y)=o;
  StrPrint(what,"%s",name); lim_left=4;
  for (k=0;k<n;k++) {
    x=RF; y=RF; a=(*tf)(x,y); b=(*of)(x,y); all_num++;
    if (a!=b && Bad(what)) "%X,%X (%15.8e %15.8e): %X instead of %X (%15.8e %15.8e)\n",x,y,x,y,a,b,a,b;
  }
}
U0 I2(U8 *name,U8 *t,U8 *o,I64 n) {
  I64 k,a,b,x,y; U8 what[64]; I64 (*tf)(I64 x,I64 y)=t,(*of)(I64 x,I64 y)=o;
  StrPrint(what,"%s",name); lim_left=4;
  for (k=0;k<n;k++) {
    x=RAny; y=RAny; if (!RN(3)) y=RN(100)-50; if (!y) y=1; if (y==-1 && x==I64_MIN) x=5;
    a=(*tf)(x,y); b=(*of)(x,y); all_num++;
    if (a!=b && Bad(what)) "%d,%d: %d instead of %d\n",x,y,a,b;
  }
}
U0 F3(U8 *name,U8 *t,U8 *o,I64 n) {
  I64 k,a,b; F64 x,y,z; U8 what[64]; I64 (*tf)(F64 x,F64 y,F64 z)=t,(*of)(F64 x,F64 y,F64 z)=o;
  StrPrint(what,"%s",name); lim_left=4;
  for (k=0;k<n;k++) {
    x=RF; y=RF; z=RF; a=(*tf)(x,y,z); b=(*of)(x,y,z); all_num++;
    if (a!=b && Bad(what)) "%X,%X,%X: %X instead of %X\n",x,y,z,a,b;
  }
}
U0 RandT(U8 *name,U8 *t,U8 *o,I64 n) {
  I64 k,a,b,s; U8 what[64]; I64 (*tf)()=t,(*of)()=o;
  StrPrint(what,"%s",name); lim_left=4;
  for (k=0;k<n;k++) {
    s=R64|1; Seed(s); a=(*tf)(); Seed(s); b=(*of)(); all_num++;
    if (a!=b && Bad(what)) "%X: %X instead of %X\n",s,a,b;
  }
  Seed(0);
}
#define T1(n) F1(#n,&n,OFun("O_" #n),40000)
F64 T_Sqr(F64 x) {return Sqr(x);} F64 T_Sin(F64 x) {return Sin(x);} F64 T_Cos(F64 x) {return Cos(x);} F64 T_Tan(F64 x) {return Tan(x);} F64 T_ATan(F64 x) {return ATan(x);} F64 T_Sqrt(F64 x) {return Sqrt(x);} F64 T_Abs(F64 x) {return Abs(x);}
I64 T_ToI64(F64 x) {return ToI64(x);} Bool T_ToBool(F64 x) {return ToBool(x);} F64 T_ToF64(I64 x) {return ToF64(x);} F64 T_Mod(F64 x,F64 y) {return x%y;} F64 T_PowOp(F64 x,F64 y) {return x`y;}
#define N 60000
RSeed(1);
F1("Sqr",&T_Sqr,OFun("O_Sqr"),N); F1("Sign",&Sign,OFun("O_Sign"),N); F2("Arg",&Arg,OFun("O_Arg"),N);
F1("Round",&Round,OFun("O_Round"),N); F1("Trunc",&Trunc,OFun("O_Trunc"),N); F1("Floor",&Floor,OFun("O_Floor"),N); F1("Ceil",&Ceil,OFun("O_Ceil"),N);
F2("Pow",&Pow,OFun("O_Pow"),N); F1("Pow10",&Pow10,OFun("O_Pow10"),N); F1("Exp",&Exp,OFun("O_Exp"),N);
F1("Log10",&Log10,OFun("O_Log10"),N); F1("Log2",&Log2,OFun("O_Log2"),N); F1("Ln",&Ln,OFun("O_Ln"),N);
small=TRUE; F1("Sin",&T_Sin,OFun("X_Sin"),N); F1("Cos",&T_Cos,OFun("X_Cos"),N); F1("Tan",&T_Tan,OFun("X_Tan"),N); small=FALSE; F1("ATan",&T_ATan,OFun("X_ATan"),N);
F1("Sqrt",&T_Sqrt,OFun("X_Sqrt"),N); F1("Abs",&T_Abs,OFun("X_Abs"),N);
F1("ToI64",&T_ToI64,OFun("X_ToI64"),N); F1("ToBool",&T_ToBool,OFun("X_ToBool"),N); F1("ToF64",&T_ToF64,OFun("X_ToF64"),N);
F2("x%y",&T_Mod,OFun("X_Mod"),N); F2("x`y",&T_PowOp,OFun("X_PowOp"),N);
F2("Min",&Min,OFun("O_Min"),N); F2("Max",&Max,OFun("O_Max"),N); F3("Clamp",&Clamp,OFun("O_Clamp"),N);
I2("FloorU64",&FloorU64,OFun("O_FloorU64"),N); I2("CeilU64",&CeilU64,OFun("O_CeilU64"),N); I2("RoundI64",&RoundI64,OFun("O_RoundI64"),N);
I2("FloorI64",&FloorI64,OFun("O_FloorI64"),N); I2("CeilI64",&CeilI64,OFun("O_CeilI64"),N);
RandT("RandI16",&RandI16,OFun("O_RandI16"),N); RandT("RandU16",&RandU16,OFun("O_RandU16"),N); RandT("RandI32",&RandI32,OFun("O_RandI32"),N);
RandT("RandU32",&RandU32,OFun("O_RandU32"),N); RandT("RandI64",&RandI64,OFun("O_RandI64"),N); RandT("RandU64",&RandU64,OFun("O_RandU64"),N); RandT("Rand",&Rand,OFun("O_Rand"),N);
U0 Tables() {
  I64 i,a,b,(*of)(I64 x)=OFun("O_Pow10I64"),(*p10)(F64 x)=OFun("O_Pow10"),(*of2)(I64 x)=OFun("X_Ona2Freq"),(*of3)(F64 x)=OFun("X_Freq2Ona");
  F64 f;
  lim_left=4;
  for (i=-320;i<=320;i++) {
    a=Pow10I64(i)(I64); b=(*of)(i); all_num++;
    if (a!=b && Bad("Pow10I64")) "%d: %X instead of %X\n",i,a,b;
    if (i>=-308 && i<=308) {b=(*p10)(i); if (a!=b && Bad("Pow10I64 table")) "%d: %X instead of %X\n",i,a,b;}
  }
  lim_left=4;
  for (i=-300;i<=300;i++) {a=Ona2Freq(i)(I64); b=(*of2)(i); all_num++; if (a!=b && Bad("Ona2Freq")) "%d: %X instead of %X\n",i,a,b;}
  lim_left=4;
  for (i=0;i<N;i++) {f=RF; if (i&1) f=R/10000.0; a=Freq2Ona(f); b=(*of3)(f); all_num++; if (a!=b && Bad("Freq2Ona")) "%X (%15.8e): %d instead of %d\n",f,f,a,b;}
}
Tables;
U0 D3s() {
  I64 i,k; CD3 a1,a2,b1,b2,c; F64 s; I64 r1,r2;
  I64 (*norm)(CD3 *a)=OFun("O_D3Norm"),(*normsqr)(CD3 *a)=OFun("O_D3NormSqr"),(*dist)(CD3 *a,CD3 *b)=OFun("O_D3Dist"),(*distsqr)(CD3 *a,CD3 *b)=OFun("O_D3DistSqr"),(*dot)(CD3 *a,CD3 *b)=OFun("O_D3Dot");
  U0 (*cross)(CD3 *d,CD3 *a,CD3 *b)=OFun("O_D3Cross"),(*add)(CD3 *d,CD3 *a,CD3 *b)=OFun("O_D3Add"),(*sub)(CD3 *d,CD3 *a,CD3 *b)=OFun("O_D3Sub"),(*mul)(CD3 *d,F64 s,CD3 *b)=OFun("O_D3Mul"),(*div)(CD3 *d,CD3 *a,F64 s)=OFun("O_D3Div"),
     (*addequ)(CD3 *d,CD3 *a)=OFun("O_D3AddEqu"),(*subequ)(CD3 *d,CD3 *a)=OFun("O_D3SubEqu"),(*mulequ)(CD3 *d,F64 s)=OFun("O_D3MulEqu"),(*divequ)(CD3 *d,F64 s)=OFun("O_D3DivEqu"),(*unit)(CD3 *d)=OFun("O_D3Unit");
  for (k=0;k<N;k++) {
    b1.x=RF; b1.y=RF; b1.z=RF; c.x=RF; c.y=RF; c.z=RF; s=RF; all_num++;
    if (!RN(6)) MemCpy(&c,&b1,sizeof(CD3));
    MemCpy(&a1,&c,sizeof(CD3)); MemCpy(&a2,&c,sizeof(CD3)); MemCpy(&b2,&b1,sizeof(CD3));
    switch [RN(15)] {
      case 0: r1=D3Norm(&b1)(I64); r2=(*norm)(&b1); if (r1!=r2 && Bad("D3Norm")) "%X instead of %X\n",r1,r2; break;
      case 1: r1=D3NormSqr(&b1)(I64); r2=(*normsqr)(&b1); if (r1!=r2 && Bad("D3NormSqr")) "%X instead of %X\n",r1,r2; break;
      case 2: r1=D3Dist(&b1,&c)(I64); r2=(*dist)(&b1,&c); if (r1!=r2 && Bad("D3Dist")) "%X instead of %X\n",r1,r2; break;
      case 3: r1=D3DistSqr(&b1,&c)(I64); r2=(*distsqr)(&b1,&c); if (r1!=r2 && Bad("D3DistSqr")) "%X instead of %X\n",r1,r2; break;
      case 4: r1=D3Dot(&b1,&c)(I64); r2=(*dot)(&b1,&c); if (r1!=r2 && Bad("D3Dot")) "%X instead of %X\n",r1,r2; break;
      case 5: D3Cross(&a1,&b1,&c); (*cross)(&a2,&b1,&c); break;
      case 6: D3Add(&a1,&b1,&c); (*add)(&a2,&b1,&c); break;
      case 7: D3Sub(&a1,&b1,&c); (*sub)(&a2,&b1,&c); break;
      case 8: D3Mul(&a1,s,&b1); (*mul)(&a2,s,&b1); break;
      case 9: D3Div(&a1,&b1,s); (*div)(&a2,&b1,s); break;
      case 10: D3AddEqu(&a1,&b1); (*addequ)(&a2,&b1); break;
      case 11: D3SubEqu(&a1,&b1); (*subequ)(&a2,&b1); break;
      case 12: D3MulEqu(&a1,s); (*mulequ)(&a2,s); break;
      case 13: D3DivEqu(&a1,s); (*divequ)(&a2,s); break;
      case 14: D3Unit(&a1); (*unit)(&a2); break;
    }
    if (MemCmp(&a1,&a2,sizeof(CD3)) && Bad("D3")) "%X %X %X instead of %X %X %X\n",a1.x,a1.y,a1.z,a2.x,a2.y,a2.z;
  }
}
lim_left=5; D3s;
Sum;
