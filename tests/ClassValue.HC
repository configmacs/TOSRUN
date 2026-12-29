//test: a class as a value, as TempleOS's own compiler has it
//rc: 0
//expect: WARNING: Dereference U0 in fun 'A9'.
//expect: ERROR: Invalid lval at "g1"
//expect: as in TempleOS: 290 of 290
//expect: refused: 12 of 12
//A class or union, where a value is wanted, is its first 8 bytes as an I64,
//whatever its size.  One with a base type (U8 union ..) is as wide as that type.
//&c is an address, c.x a member, and an array of classes is an address, too.
//The values are from TempleOS's compiler.
Option(OPTf_WARN_UNUSED_VAR,OFF);
I64 all=0,right=0;
U0 V(U8 *st,I64 val,I64 want)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %X, but %X in TempleOS\n",st,val,want;
}
class C16 {I64 a; U8 *b;};
class C1 {U8 a;};
class C3 {U8 a[3];};
class C4 {I32 a;};
class C0 {};
class CD:C16 {I64 c;};
class CF {F64 a,b;};
union UN {I64 a; U8 b[16];};
U8 union B1 {U8 a; U32 b;};
I16 union B2 {I16 a; U8 b[8];};
U32 class B4 {U8 a,b;};
I64 union B8 {U8 a;};
class O {U8 x[3]; C16 m[2],n;};
U8 mem[256];
C16 g1,g2; C16 ga[4]; C3 g3[8];
U0 Fill()
{//Bytes that tell where a value is from, and how wide it is.
  I64 i;
  for (i=0;i<256;i++) mem[i]=i*37+11;
  MemCpy(&g1,mem+32,sizeof(C16)); MemCpy(&g2,mem+48,sizeof(C16));
  MemCpy(ga,mem,sizeof(C16)*4); MemCpy(g3,mem,sizeof(C3)*8);
}
Fill;
U0 Places()
{//Wherever it is, and whatever its size.
  Fill;
  C16 *p=mem,l[3],*q; C1 *p1=mem; C3 *p3=mem,l3[4]; C4 *p4=mem; CD *pd=mem; CF *pf=mem; UN *pu=mem;
  O o,*po=&o; I64 i=1; C16 **pp=&p; static C16 s;
  MemCpy(l,mem,sizeof(C16)*3); MemCpy(l3,mem,sizeof(C3)*4); MemCpy(&o,mem,sizeof(O)); MemCpy(&s,mem+8,sizeof(C16));
  V("*p",*p,0xEE9C49F7A55300B);
  V("p[1]",p[1],0x5E3914EFCAA5805B);
  V("p[i+1]",p[i+1],0xAE89643F1AF5D0AB);
  V("l[1]",l[1],0x5E3914EFCAA5805B);
  V("l[i]",l[i],0x5E3914EFCAA5805B);
  V("g1",g1,0xAE89643F1AF5D0AB);
  V("ga[2]",ga[2],0xAE89643F1AF5D0AB);
  V("ga[i]",ga[i],0x5E3914EFCAA5805B);
  V("s",s,0x3611ECC7A27D5833);
  V("po->n",po->n,0x1DF8D3AE89643F1A);
  V("po->m[1]",po->m[1],0xCDA8835E3914EFCA);
  V("po->m[i]",po->m[i],0xCDA8835E3914EFCA);
  V("o.n",o.n,0x1DF8D3AE89643F1A);
  V("o.m[1]",o.m[1],0xCDA8835E3914EFCA);
  V("*po->m",*po->m,0x7D58330EE9C49F7A);
  V("(*pp)[1]",(*pp)[1],0x5E3914EFCAA5805B);
  V("**pp",**pp,0xEE9C49F7A55300B);
  V("*(p+2)",*(p+2),0xAE89643F1AF5D0AB);
  V("*&l[1]",*&l[1],0x5E3914EFCAA5805B);
  V("(&l[1])[0]",(&l[1])[0],0x5E3914EFCAA5805B);
  V("(&l[1])[1]",(&l[1])[1],0xAE89643F1AF5D0AB);
  V("*p1",*p1,0xEE9C49F7A55300B);
  V("p1[1]",p1[1],0x330EE9C49F7A5530);
  V("p1[i+6]",p1[i+6],0x11ECC7A27D58330E);
  V("*p3",*p3,0xEE9C49F7A55300B);
  V("p3[1]",p3[1],0x7D58330EE9C49F7A);
  V("p3[i]",p3[i],0x7D58330EE9C49F7A);
  V("l3[1]",l3[1],0x7D58330EE9C49F7A);
  V("g3[2]",g3[2],0xECC7A27D58330EE9);
  V("*p4",*p4,0xEE9C49F7A55300B);
  V("p4[1]",p4[1],0xA27D58330EE9C49F);
  V("p4[i]",p4[i],0xA27D58330EE9C49F);
  V("*pd",*pd,0xEE9C49F7A55300B);
  V("pd[1]",pd[1],0x86613C17F2CDA883);
  V("*pf",*pf,0xEE9C49F7A55300B);
  V("pf[1]",pf[1],0x5E3914EFCAA5805B);
  V("*pu",*pu,0xEE9C49F7A55300B);
  V("pu[1]",pu[1],0x5E3914EFCAA5805B);
  V("pu->b(C16)",pu->b(C16),0xEE9C49F7A55300B);
  V("mem(C16)",mem(C16),0xEE9C49F7A55300B);
  V("mem[5](C16)",mem[5](C16),0xC7A27D58330EE9C4);
  V("mem[5](C3)",mem[5](C3),0xC7A27D58330EE9C4);
}
Places;
U0 Sums()
{//Calculated with: it is signed.
  Fill;
  C16 *p=mem; C3 *p3=mem; I64 i=2; U8 *c=mem; mem[0]=3; MemSet(mem+1,0,7);
  V("*p+1",*p+1,4);
  V("1+*p",1+*p,4);
  V("*p-p[1]",*p-p[1],0xA1C6EB10355A7FA8);
  V("1-p[1]",1-p[1],0xA1C6EB10355A7FA6);
  V("p[1]*3",p[1]*3,0x1AAB3ECF5FF08111);
  V("p[1]*8",p[1]*8,0xF1C8A77E552C02D8);
  V("p[1]*p[2]",p[1]*p[2],0xC4C6B2A4E9EDACC9);
  V("p[1]/3",p[1]/3,0x1F685C4FEE372AC9);
  V("p[1]/8",p[1]/8,0xBC7229DF954B00B);
  V("p[1]%10",p[1]%10,1);
  V("p[2]/p[1]",p[2]/p[1],0);
  V("p[1]&0xFFF",p[1]&0xFFF,91);
  V("p[1]|1",p[1]|1,0x5E3914EFCAA5805B);
  V("p[1]^p[2]",p[1]^p[2],0xF0B070D0D05050F0);
  V("~p[1]",~p[1],0xA1C6EB10355A7FA4);
  V("-p[1]",-p[1],0xA1C6EB10355A7FA5);
  V("p[1]<<3",p[1]<<3,0xF1C8A77E552C02D8);
  V("p[1]>>3",p[1]>>3,0xBC7229DF954B00B);
  V("1<<*p",1<<*p,8);
  V("(p[1]+i)>>1",(p[1]+i)>>1,0x2F1C8A77E552C02E);
  V("p3[1]+p3[2]",p3[1]+p3[2],0x6A1FD57D58330000);
  V("p3[i]*2",p3[i]*2,0xD98F44FAB0660000);
  V("c+*p==c+3",c+*p==c+3,1);
  V("c[*p]",c[*p],0);
  V("(p+*p)(U8 *)-c",(p+*p)(U8 *)-c,48);
  V("p[1]+0",p[1]+0,0x5E3914EFCAA5805B);
  V("p[1]*1",p[1]*1,0x5E3914EFCAA5805B);
  V("p[1](U64)>>1",p[1](U64)>>1,0x2F1C8A77E552C02D);
  V("MinI64(p[1],p[2])",MinI64(p[1],p[2]),0xAE89643F1AF5D0AB);
  V("MaxI64(p[1],3)",MaxI64(p[1],3),0x5E3914EFCAA5805B);
  V("AbsI64(p[4])",AbsI64(p[4]),0x4E2904DFBA95704B);
  V("ToBool(p[1])",ToBool(p[1]),1);
  V("ToI64(p[1])",ToI64(p[1]),0x5E3914EFCAA5805B);
  V("SignI64(p[4])",SignI64(p[4]),1);
  V("Bsf(p[1])",Bsf(p[1]),0);
  V("ToF64(p[1])(I64)",ToF64(p[1])(I64),0x43D78E453BF2A960);
  V("(p[1]+0.5)(I64)",(p[1]+0.5)(I64),0x43D78E453BF2A960);
  V("(p[1]*1.5)(I64)",(p[1]*1.5)(I64),0x43E1AAB3ECF5FF08);
  V("(-p[2])(U8)",(-p[2])(U8),0x51769BC0E50A2F55);
  V("(p[2])(U8)",(p[2])(U8),171);
  V("(p[2])(I16)",(p[2])(I16),-12117);
}
Sums;
U0 Compare()
{//Compared, and as a condition.
  Fill;
  C16 *p=mem; C3 *p3=mem; I64 i=1; MemSet(mem,0,8); MemSet(mem+16,0xFF,8);
  V("*p<0",*p<0,0);
  V("*p>0",*p>0,0);
  V("*p==0",*p==0,1);
  V("p[1]<0",p[1]<0,1);
  V("p[1]>0",p[1]>0,0);
  V("p[1]==-1",p[1]==-1,1);
  V("p[1]!=-1",p[1]!=-1,0);
  V("p[2]<p[1]",p[2]<p[1],1);
  V("p[2]>p[1]",p[2]>p[1],0);
  V("p[2]==p[2]",p[2]==p[2],1);
  V("p[1]<=-1",p[1]<=-1,1);
  V("0<=*p",0<=*p,1);
  V("!*p",!*p,1);
  V("!p[1]",!p[1],0);
  V("!!p[1]",!!p[1],1);
  V("p[1]&&*p",p[1]&&*p,0);
  V("p[1]||*p",p[1]||*p,1);
  V("p[1]^^*p",p[1]^^*p,1);
  V("-2<p[1]<*p",-2<p[1]<*p,1);
  V("p[1]<0<1",p[1]<0<1,1);
  V("*p<1.5",*p<1.5,1);
  V("p[1]<-0.5",p[1]<-0.5,1);
  V("p3[5]<0",p3[5]<0,1);
  V("p3[i+4]<0",p3[i+4]<0,1);
}
Compare;
U0 Casts()
{//A typecast to a class, and from one.
  Fill;
  I64 noreg y=0x1122334455667788; I64 x=0x8877665544332211; U8 *c=mem; C16 *p=mem; I64 a=(&mem[0])(I64);
  V("y(C16)",y(C16),0x1122334455667788);
  V("y(C16)+1",y(C16)+1,0x1122334455667789);
  V("y(C3)",y(C3),0x1122334455667788);
  V("x(C16)",x(C16),0x8877665544332211);
  V("(x+1)(C16)",(x+1)(C16),0x8877665544332212);
  V("(x+1)(C16)*2",(x+1)(C16)*2,0x10EECCAA88664424);
  V("5(C16)",5(C16),5);
  V("*a(C16 *)",*a(C16 *),0xEE9C49F7A55300B);
  V("a(C16 *)[1]",a(C16 *)[1],0x5E3914EFCAA5805B);
  V("*c(C3 *)",*c(C3 *),0xEE9C49F7A55300B);
  V("p[1](I64)",p[1](I64),0x5E3914EFCAA5805B);
  V("p[1](U8)",p[1](U8),91);
  V("p[1](I16)",p[1](I16),-32677);
  V("p[1](U32)",p[1](U32),0xCAA5805B);
  V("p[1](F64)(I64)",p[1](F64)(I64),0x5E3914EFCAA5805B);
  V("(p[1])(I64)",(p[1])(I64),0x5E3914EFCAA5805B);
  V("p[1](C3)",p[1](C3),0x5E3914EFCAA5805B);
  V("p[1](CD)",p[1](CD),0x5E3914EFCAA5805B);
}
Casts;
U0 Bases()
{//A union or class with a base type is as wide as that.
  Fill;
  B1 *p1=mem; B2 *p2=mem; B4 *p4=mem; B8 *p8=mem; I64 i=1; I64 noreg y=0x11223344556687F8;
  V("*p1",*p1,11);
  V("p1[1]",p1[1],159);
  V("p1[i]",p1[i],159);
  V("p1[1]+1",p1[1]+1,160);
  V("p1[1]<0",p1[1]<0,0);
  V("*p2",*p2,12299);
  V("p2[1]",p2[1],22579);
  V("p2[i]",p2[i],22579);
  V("p2[4]<0",p2[4]<0,1);
  V("*p4",*p4,0x7A55300B);
  V("p4[1]",p4[1],0xC49F7A55);
  V("p4[i]",p4[i],0xC49F7A55);
  V("p4[1]>>4",p4[1]>>4,0xC49F7A5);
  V("*p8",*p8,0xEE9C49F7A55300B);
  V("p8[1]",p8[1],0x330EE9C49F7A5530);
  V("p8[i]",p8[i],0x330EE9C49F7A5530);
  V("p8[7]<0",p8[7]<0,0);
  V("y(B1)",y(B1),248);
  V("y(B2)",y(B2),-30728);
  V("y(B4)",y(B4),0x556687F8);
  V("y(B8)",y(B8),0x11223344556687F8);
  V("mem[3](B2)",mem[3](B2),-24710);
}
Bases;
U0 Addresses()
{//What is an address all the same.
  Fill;
  C16 *p=mem,l[3],k; O o,*po=&o; MemCpy(&k,mem+16,sizeof(C16));
  V("&p[1]==p+1",&p[1]==p+1,1);
  V("(&p[1])(U8 *)-(&mem[0])",(&p[1])(U8 *)-(&mem[0]),16);
  V("l==&l[0]",l==&l[0],1);
  V("l+1==&l[1]",l+1==&l[1],1);
  V("ga==&ga[0]",ga==&ga[0],1);
  V("ga+1==&ga[1]",ga+1==&ga[1],1);
  V("o.m==&o.m[0]",o.m==&o.m[0],1);
  V("po->m==o.m",po->m==o.m,1);
  V("&po->n==&o.n",&po->n==&o.n,1);
  V("k.a",k.a,0x5E3914EFCAA5805B);
  V("k.b",k.b,0x86613C17F2CDA883);
  V("(&k)->a",(&k)->a,0x5E3914EFCAA5805B);
  V("*(&k)(I64 *)",*(&k)(I64 *),0x5E3914EFCAA5805B);
  V("p[1].a",p[1].a,0x5E3914EFCAA5805B);
  V("p->b",p->b,0x3611ECC7A27D5833);
  V("sizeof(k)",sizeof(k),16);
  V("sizeof(C3)*4",sizeof(C3)*4,12);
  V("&k==&k",&k==&k,1);
  V("&*p==p",&*p==p,1);
}
Addresses;
I64 A1(C16 k) {return k;}
I64 A2(C16 noreg k) {return k+1;}
I64 A3(C16 reg k) {return k*2;}
I64 A4(C16 reg R12 k) {return k>>4;}
I64 A5(C1 k,U8 u,C3 l) {return k*3-l+u;}
I64 A6(C16 k) {I64 *p=&k; return *p+k;}
I64 A7(C16 k) {return k.a-k;}
I64 A8(C16 k=5) {return k*3;}
I64 A9(C0 k) {return k-1;}
I64 AA(C16 k) {k++; k++; k--; ++k; return k;}
I64 AB(C3 noreg k) {I64 r=k++; r=r*3+k--; r=r*3+(--k); return r*3+(++k);}
I64 AC(B1 noreg k) {return k;}
I64 AD(B8 noreg k) {return k;}
I64 AE(I64 n,...) {I64 i,r=0; for (i=0;i<argc;i++) r=r*7+argv[i]; return r;}
I64 AG(I64 noreg n) {C1 reg RAX k; asm {MOV RAX,-1} return n;}
I64 AH(I64 noreg n) {C16 reg RDI k; k++; asm {MOV RAX,-1} return n;}
I64 AI(C16 reg RBX k) {k++; asm {INC RBX} return k;}
I64 AF(C16 k1,I64 n,C3 k2,U8 u,C16 k3)
{//More variables than registers.
  I64 i,x=0; U8 a=n,b=a+1; I16 c=n*3; I32 d=c+b; U16 e=n*9,f=n-7;
  for (i=0;i<n;i++) {a+=5; b-=7; c*=3; d+=c-a*b; e-=f; f*=3; u+=k1; x+=k1*i+k2-k3+a+b+c+d+e+f+u;}
  return x;
}
I64 R1(C16 *p) {return p[1];}
U8 R2(C16 *p) {return p[1];}
F64 R3(C16 *p) {return p[1];}
C16 R4(C16 *p) {return p[1];}
C16 *R5(C16 *p) {return p+1;}
C16 R6() {return 5;}
U0 Calls()
{//Given to a function, and returned by one.
  C16 *p=mem; C3 *p3=mem; F64 f; U8 st[100]; I64 (*fp)(C16 k);
  fp=&A1;
  V("A1(0x1122334455667788)",A1(0x1122334455667788),0x1122334455667788);
  V("A1(-5)",A1(-5),-5);
  V("A1(p[1])",A1(p[1]),0x5E3914EFCAA5805B);
  V("A1(p3[1])",A1(p3[1]),0x7D58330EE9C49F7A);
  V("A2(-5)",A2(-5),-4);
  V("A3(-5)",A3(-5),-10);
  V("A4(0x1122334455667788)",A4(0x1122334455667788),0x112233445566778);
  V("A5(5,300,6)",A5(5,300,6),53);
  V("A5(p[1],p[1],p[2])",A5(p[1],p[1],p[2]),0x6C21DA9044FAB0C1);
  V("A6(7)",A6(7),14);
  V("A7(7)",A7(7),0);
  V("A8",A8,15);
  V("A8()",A8(),15);
  V("A8(p[1])",A8(p[1]),0x1AAB3ECF5FF08111);
  V("A9(-5)",A9(-5),-6);
  V("AA(0xFF)",AA(0xFF),257);
  V("AA(-1)",AA(-1),1);
  V("AB(0xFF)",AB(0xFF),10206);
  V("AB(-1)",AB(-1),-34);
  V("AB(0x123456789)",AB(0x123456789),0x2D82D82D6E);
  V("AC(0x1FF)",AC(0x1FF),255);
  V("AD(0x1FF)",AD(0x1FF),511);
  V("AE(1,p[1],*p,p3[2])",AE(1,p[1],*p,p3[2]),0x5E1904BF7A34F0A1);
  V("AF(5,40,6,7,8)",AF(5,40,6,7,8),0xE488675DC4626508);
  V("AF(-300,300,0x1234567890,9,-1)",AF(-300,300,0x1234567890,9,-1),0xBA914E4420C09704);
  V("(*fp)(p[1])",(*fp)(p[1]),0x5E3914EFCAA5805B);
  V("(*fp)(7)",(*fp)(7),7);
  V("AG(77)",AG(77),77);
  V("AH(77)",AH(77),77);
  V("AI(77)",AI(77),79);
  V("R1(mem)",R1(mem),0x5E3914EFCAA5805B);
  V("R2(mem)",R2(mem),0x5E3914EFCAA5805B);
  V("R3(mem)(I64)",R3(mem)(I64),0x43D78E453BF2A960);
  V("R4(mem)",R4(mem),0x5E3914EFCAA5805B);
  V("R4(mem)+1",R4(mem)+1,0x5E3914EFCAA5805C);
  V("R4(mem)>>1",R4(mem)>>1,0x2F1C8A77E552C02D);
  V("R4(mem)<0",R4(mem)<0,0);
  V("*R5(mem)",*R5(mem),0x5E3914EFCAA5805B);
  V("R5(mem)[1]",R5(mem)[1],0xAE89643F1AF5D0AB);
  V("R6",R6,5);
  V("R6()*2",R6()*2,10);
  StrPrint(st,"%d %u %X",p[1],p3[2],*p);
  V("StrLen(st)",StrLen(st),56);
  V("st[0]",st[0],54);
  V("st[9]",st[9],51);
  V("st[19]",st[19],32);
  V("st[29]",st[29],55);
  V("st[39]",st[39],51);
}
Calls;
I64 Cnt(C16 k)
{
  switch (k) {
    case 0: return 10;
    case 1...5: return 20;
    case 9: return 30;
    default: return 40;
  }
}
I64 Nob(C16 k) {switch [k] {case 0: return 1; case 1: return 2; case 2: return 3;} return 4;}
U0 Stmts()
{//Assigned from, counted up, and in if, while, for and switch.
  C16 *p=mem; C3 *p3=mem; I64 i,x,r; U8 noreg u; I32 noreg n; F64 f; U8 *c; B1 *b1=mem+128; B8 *b8=mem+128; B2 *b2=mem+128;
  x=p[1]; V("x",x,0x5E3914EFCAA5805B);
  u=p[1]; V("u",u,91);
  n=p[1]; V("n",n,0xFFFFFFFFCAA5805B);
  f=p[1]; V("f(I64)",f(I64),0x43D78E453BF2A960);
  c=p[1]; V("c",c,0x5E3914EFCAA5805B);
  x=5; x+=p[1]; V("x",x,0x5E3914EFCAA58060);
  x=-5; x>>=p3[1]&3; V("x",x,-2);
  u=5; u-=p[2]; V("u",u,90);
  f=2.5; f*=p[1]; V("f(I64)",f(I64),0x43ED71D68AEF53B8);
  x=p[1]++; V("x",x,0x5E3914EFCAA5805B);
  V("p[1]",p[1],0x5E3914EFCAA5805C);
  V("mem[17]",mem[17],128);
  x=++p[1]; V("x",x,0x5E3914EFCAA5805D);
  V("p[1]",p[1],0x5E3914EFCAA5805D);
  x=p3[8]--; V("x",x,0x86613C17F2CDA883);
  V("p3[8]",p3[8],0x86613C17F2CDA882);
  x=--p3[8]; V("x",x,0x86613C17F2CDA881);
  V("p3[8]",p3[8],0x86613C17F2CDA881);
  MemSet(mem+64,0xFF,9); p[4]++; V("mem[64]",mem[64],0);
  V("mem[71]",mem[71],0);
  V("mem[72]",mem[72],255);
  lock {p[2]++; x=p[2]++; --p[2];} V("x",x,0xAE89643F1AF5D0AC);
  V("p[2]",p[2],0xAE89643F1AF5D0AC);
  x=*p++; V("x",x,0xEE9C49F7A55300B);
  V("p(U8 *)-(&mem[0])",p(U8 *)-(&mem[0]),16);
  x=*++p; V("x",x,0xAE89643F1AF5D0AC);
  x=*--p; V("x",x,0x5E3914EFCAA5805D);
  p=mem; r=0; for (i=0;p[i]&1 && i<9;i++) r+=i; V("i",i,2);
  V("r",r,1);
  r=0; i=0; while (p[i]&0x10 && i<9) i++; V("i",i,0);
  r=0; for (i=0;i<9;i++) {if (p[i]) r+=1; if (!p[i]) r+=10; if (p[i]<0) r+=100; if (p[i]&0x80) r+=1000; if (p[i]>p[i+1]) r+=10000; if (0<p[i]<p[i+2]) r+=100000;} V("r",r,35518);
  V("Cnt(0)",Cnt(0),10);
  V("Cnt(3)",Cnt(3),20);
  V("Cnt(9)",Cnt(9),30);
  V("Cnt(-1)",Cnt(-1),40);
  V("Cnt(p[1])",Cnt(p[1]),40);
  V("Nob(0)",Nob(0),1);
  V("Nob(1)",Nob(1),2);
  V("Nob(2)",Nob(2),3);
  MemSet(mem+128,0,16); *b1=0x1234567; b1[1]=300; b1[1]+=0x1FF; V("mem[128]",mem[128],103);
  V("mem[129]",mem[129],0);
  V("mem[132]",mem[132],43);
  V("mem[133]",mem[133],0);
  MemSet(mem+128,0,16); *b8=0x1122334455667788; b8[8]+=0x1122334455; V("mem[128]",mem[128],136);
  V("mem[135]",mem[135],17);
  V("mem[136]",mem[136],85);
  V("mem[140]",mem[140],17);
  MemSet(mem+128,0,16); *b2=0x12345678; b2[1]--; V("mem[129]",mem[129],86);
  V("mem[130]",mem[130],0);
  V("mem[136]",mem[136],255);
  V("mem[137]",mem[137],255);
  V("mem[138]",mem[138],0);
}
Stmts;
class Q {Q *next,*last; I64 id;} qh;
U0 Queue()
{//*qh is what its first 8 bytes point to, as in ::/Apps/ToTheFront.
  I64 i,r=0; Q q[3],*t; QueInit(&qh);
  for (i=0;i<3;i++) {q[i].id=i+1; QueIns(&q[i],qh.last);}
  for (t=qh.next;t!=*qh;t=t->next) r=r*10+t->id;
  V("r",r,1);
  V("qh==qh.next",qh==qh.next,1);
  V("*qh==qh.next->next",*qh==qh.next->next,1);
  V("(*qh)(Q *)->id",(*qh)(Q *)->id,2);
  V("**qh==&q[2]",**qh==&q[2],1);
  V("(*qh+16)(I64 *)==&q[1].id",(*qh+16)(I64 *)==&q[1].id,1);
}
Queue;
U0 NoType()
{//Of a U0 in memory 8 bytes are read, and 4 are set.
  U0 *p=mem; I64 x; Fill;
  x=*p; V("x",x,0xEE9C49F7A55300B);
  V("*p<0",*p<0,0);
  V("p[3]",p[3],0xEE9C49F7A55300B);
  V("*p>>4",*p>>4,0xEE9C49F7A55300);
  *p=5; V("mem[0]",mem[0],5);
  V("mem[1]",mem[1],0);
  V("mem[3]",mem[3],0);
  V("mem[4]",mem[4],159);
  V("mem[7]",mem[7],14);
  Fill; *p+=0x1FFFFFFFFF; V("mem[0]",mem[0],10);
  V("mem[3]",mem[3],122);
  V("mem[4]",mem[4],159);
  Fill; (*p)++; V("mem[0]",mem[0],12);
  V("*p",*p,0xEE9C49F7A55300C);
}
NoType;
C16 tg; MemCpy(&tg,mem+16,sizeof(C16));
I64 i1=ga[1]+1,i2[2]={ga[2],g3[1]}; U8 i3[ga[0]&7];
U0 Whole()
{//Global data, and dimensions, from such values.
  V("i1",i1,0x5E3914EFCAA5805C);
  V("i2[0]",i2[0],0xAE89643F1AF5D0AB);
  V("i2[1]",i2[1],0x7D58330EE9C49F7A);
  V("sizeof(i3)",sizeof(i3),3);
  V("tg",tg,0x5E3914EFCAA5805B);
}
Whole;
C16 *gp=mem; I64 bad=0,refused=0;
U0 Bad(U8 *st)
{//What TempleOS's compiler refuses.
  bad++;
  if (ExePutS(st))
    "Not refused: %s\n",st;
  else
    refused++;
}
Bad("U0 B1() {C16 k=g1;} 1;");
Bad("U0 B2() {C16 k=5;} 1;");
Bad("U0 B3() {C16 *p=mem,k=*p;} 1;");
Bad("U0 B4() {C1 k={5};} 1;");
Bad("U0 B5() {C16 l[2]=5;} 1;");
Bad("U0 B6() {C16 k; k=g1;} 1;");
Bad("U0 B7() {C16 l[2]; l[0]=l[1];} 1;");
Bad("U0 B8(C16 k) {k=5;} 1;");
Bad("g1=g2; 1;");
Bad("g1+=1; 1;");
Bad("*gp=5; 1;");
Bad("C16 g3=5; 1;");
"as in TempleOS: %d of %d\n",right,all;
"refused: %d of %d\n",refused,bad;
