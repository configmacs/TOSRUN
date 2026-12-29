//test: AbsI64, SignI64, MinI64, ToUpper and friends
//expect: 200 200 0 8000000000000000 7
//expect: -1 0 -200 200
//expect: 200 -200
//expect: 41 5A 7B 60 51 0
//expect: 161 141 FFFFFFFFFFFFFFFF FFFFFFFFFFFFFF61 123456789ABCDE7A
//expect: no A 43
I64 a=-200,b=200,c=0,d=I64_MIN;
I32 e=-7;
"%d %d %d %X %d\n",AbsI64(a),AbsI64(b),AbsI64(c),AbsI64(d),AbsI64(e);
"%d %d %d %d\n",SignI64(a),SignI64(c),MinI64(a,b),MaxI64(a,b);
"%d %d\n",MinU64(a,b),MaxU64(a,b);
//ToUpper() looks at all 64 bits, and gives them.
I64 u[11]={'a','z','{','`','Q',0,0x161,0x141,-1,0xFFFFFFFFFFFFFF61,0x123456789ABCDE7A};
U8 uc='c';
"%X %X %X %X %X %X\n",ToUpper(u[0]),ToUpper(u[1]),ToUpper(u[2]),ToUpper(u[3]),ToUpper(u[4]),ToUpper(u[5]);
"%X %X %X %X %X\n",ToUpper(u[6]),ToUpper(u[7]),ToUpper(u[8]),ToUpper(u[9]),ToUpper(u[10]);
if (ToUpper(u[6])=='A') "an A "; else "no A "; "%X\n",ToUpper(uc);
