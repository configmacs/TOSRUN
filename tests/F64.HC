//test: F64 as TempleOS computes it (--no-patch): x87 math, its literals, bitwise ==, -0.0
//args: --no-patch
//expect: pow10 4058FFFFFFFFFFFE 1e2 4058FFFFFFFFFFFE 1e+5 4018000000000000
//expect: pow 3FF6A09E667F3BCC 3FF6A09E667F3BCC 0 3FF0000000000000 C020000000000000
//expect: trig 4415AF1D78B58C0C 4415AF1D78B58C0C 3FEAED548F090CEE 3FE921FB54442D18
//expect: d3 400DEEEA11683F49
//expect: cmp 0 1 1 0
//expect: truth T F 0 1 0
//expect: fold 1 0 0
//expect: hex 8000000000000000 -0.0000e5807
F64 a=2.0,b=0.5,m2=-2.0,z=0.0,nz=-0.0,big=1e20,nan;
CD3 v;
nan(I64)=0x7FF8000000000001;
"pow10 %X 1e2 %X 1e+5 %X\n",Pow10(2),1e2,1e+5;
"pow %X %X %X %X %X\n",Pow(m2,b),m2`b,z`-1,a`z,m2`3;
"trig %X %X %X %X\n",Sin(big),Cos(big),Sin(a/2),ATan(a/2);
D3Equ(&v,1,2,3);
"d3 %X\n",D3Norm(&v);
"cmp %d %d %d %d\n",z==nz,z!=nz,nan==nan,nz==0;
"truth ";
if (nz) "T "; else "F ";
if (!nz) "T "; else "F ";
"%X %X %d\n",(!nz)(I64),(!z)(I64),ToI64(!z);
"fold %X %X %d\n",(!0.0)(I64),(!-0.0)(I64),0.0==-0.0;
"hex %X %h3d\n",0x8000000000000000,0x8000000000000000;
