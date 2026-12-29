//test: the carry flag, as TempleOS's own compiler has it
//rc: 0
//expect: right: 174 of 174
//What Carry finds: the carry flag of the last sum, difference or shift.
//++, --, +=1 and -=1 of a variable leave it alone: they are INC and DEC.
//The values are from TempleOS's compiler, but for sums with a constant.
Option(OPTf_WARN_UNUSED_VAR,OFF);
I64 all=0,right=0;
U0 P(U8 *st,I64 val,I64 want)
{
  all++;
  if (val==want)
    right++;
  else
    "%s is %d, not %d\n",st,val,want;
}
I64 g;
I64 Five(I64 (*fp)(U64 a,U64 b))
{//One bit for each of five pairs of numbers.
  I64 r=(*fp)(0xFFFFFFFFFFFFFFFF,1)&1;
  r=r<<1|(*fp)(0x8000000000000000,0x8000000000000000)&1;
  r=r<<1|(*fp)(5,3)&1;
  r=r<<1|(*fp)(0,0)&1;
  return r<<1|(*fp)(3,5)&1;
}
I64 C0(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j=Carry;
  return j;
}
P("U64: a+=b; j=Carry",Five(&C0),24);
I64 C1(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; if (Carry) j=1; else j=0;
  return j;
}
P("U64: a+=b; if (Carry) j=1; else j=0",Five(&C1),24);
I64 C2(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j+=Carry;
  return j;
}
P("U64: a+=b; j+=Carry",Five(&C2),24);
I64 C3(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j=k+Carry;
  return j;
}
P("U64: a+=b; j=k+Carry",Five(&C3),24);
I64 C4(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; if (!Carry) j=1; else j=0;
  return j;
}
P("U64: a+=b; if (!Carry) j=1; else j=0",Five(&C4),7);
I64 C5(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a-=b; j=Carry;
  return j;
}
P("U64: a-=b; j=Carry",Five(&C5),1);
I64 C6(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a-=b; if (Carry) j=1; else j=0;
  return j;
}
P("U64: a-=b; if (Carry) j=1; else j=0",Five(&C6),1);
I64 C7(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a-=b; j+=Carry;
  return j;
}
P("U64: a-=b; j+=Carry",Five(&C7),1);
I64 C8(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a-=b; j=k+Carry;
  return j;
}
P("U64: a-=b; j=k+Carry",Five(&C8),1);
I64 C9(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a-=b; if (!Carry) j=1; else j=0;
  return j;
}
P("U64: a-=b; if (!Carry) j=1; else j=0",Five(&C9),30);
I64 C10(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j++; j=Carry;
  return j;
}
P("U64: a+=b; j++; j=Carry",Five(&C10),24);
I64 C11(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j++; if (Carry) j=1; else j=0;
  return j;
}
P("U64: a+=b; j++; if (Carry) j=1; else j=0",Five(&C11),24);
I64 C12(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j++; j+=Carry;
  return j;
}
P("U64: a+=b; j++; j+=Carry",Five(&C12),7);
I64 C13(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j++; j=k+Carry;
  return j;
}
P("U64: a+=b; j++; j=k+Carry",Five(&C13),24);
I64 C14(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j++; if (!Carry) j=1; else j=0;
  return j;
}
P("U64: a+=b; j++; if (!Carry) j=1; else j=0",Five(&C14),7);
I64 C15(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j--; j=Carry;
  return j;
}
P("U64: a+=b; j--; j=Carry",Five(&C15),24);
I64 C16(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j--; if (Carry) j=1; else j=0;
  return j;
}
P("U64: a+=b; j--; if (Carry) j=1; else j=0",Five(&C16),24);
I64 C17(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j--; j+=Carry;
  return j;
}
P("U64: a+=b; j--; j+=Carry",Five(&C17),7);
I64 C18(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j--; j=k+Carry;
  return j;
}
P("U64: a+=b; j--; j=k+Carry",Five(&C18),24);
I64 C19(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j--; if (!Carry) j=1; else j=0;
  return j;
}
P("U64: a+=b; j--; if (!Carry) j=1; else j=0",Five(&C19),7);
I64 C20(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j+=1; j=Carry;
  return j;
}
P("U64: a+=b; j+=1; j=Carry",Five(&C20),24);
I64 C21(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j+=2; j=Carry;
  return j;
}
P("U64: a+=b; j+=2; j=Carry",Five(&C21),0);
I64 C22(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a=a+b; j=Carry;
  return j;
}
P("U64: a=a+b; j=Carry",Five(&C22),24);
I64 C23(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=a+b; j=Carry;
  return j;
}
P("U64: c=a+b; j=Carry",Five(&C23),24);
I64 C24(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=a-b; j=Carry;
  return j;
}
P("U64: c=a-b; j=Carry",Five(&C24),1);
I64 C25(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=b-a; j=Carry;
  return j;
}
P("U64: c=b-a; j=Carry",Five(&C25),20);
I64 C26(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=5; j=Carry;
  return j;
}
P("U64: a+=5; j=Carry",Five(&C26),16);
I64 C27(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a<<=1; j=Carry;
  return j;
}
P("U64: a<<=1; j=Carry",Five(&C27),24);
I64 C28(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a>>=1; j=Carry;
  return j;
}
P("U64: a>>=1; j=Carry",Five(&C28),21);
I64 C29(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a<<=1; j++; j=Carry;
  return j;
}
P("U64: a<<=1; j++; j=Carry",Five(&C29),24);
I64 C30(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=1<<58; j=Carry;
  return j;
}
P("U64: a+=1<<58; j=Carry",Five(&C30),16);
I64 C31(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a&=b; a+=b; j=Carry;
  return j;
}
P("U64: a&=b; a+=b; j=Carry",Five(&C31),8);
I64 C32(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; k=b; j=Carry;
  return j;
}
P("U64: a+=b; k=b; j=Carry",Five(&C32),24);
I64 C33(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; k=j; j=Carry;
  return j;
}
P("U64: a+=b; k=j; j=Carry",Five(&C33),24);
I64 C34(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=-a; j=Carry;
  return j;
}
P("U64: c=-a; j=Carry",Five(&C34),29);
I64 C35(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a^=b; j=Carry;
  return j;
}
P("U64: a^=b; j=Carry",Five(&C35),0);
I64 C36(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a|=b; j=Carry;
  return j;
}
P("U64: a|=b; j=Carry",Five(&C36),0);
I64 C37(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=a<b; j=Carry;
  return j;
}
P("U64: c=a<b; j=Carry",Five(&C37),1);
I64 C38(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=a<<1; j=Carry;
  return j;
}
P("U64: c=a<<1; j=Carry",Five(&C38),24);
I64 C39(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=a+b; m=k*2; j=Carry;
  return j;
}
P("U64: c=a+b; m=k*2; j=Carry",Five(&C39),0);
I64 C40(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=a+b; m=k&3; j=Carry;
  return j;
}
P("U64: c=a+b; m=k&3; j=Carry",Five(&C40),0);
I64 C41(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; *p=5; j=Carry;
  return j;
}
P("U64: a+=b; *p=5; j=Carry",Five(&C41),24);
I64 C42(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  g+=b; j=Carry;
  return j;
}
P("U64: g+=b; j=Carry",Five(&C42),24);
I64 C43(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  *p+=b; j=Carry;
  return j;
}
P("U64: *p+=b; j=Carry",Five(&C43),24);
I64 C44(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  *p-=b; j=Carry;
  return j;
}
P("U64: *p-=b; j=Carry",Five(&C44),1);
I64 C45(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  *p+=1; j=Carry;
  return j;
}
P("U64: *p+=1; j=Carry",Five(&C45),16);
I64 C46(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  *p<<=1; j=Carry;
  return j;
}
P("U64: *p<<=1; j=Carry",Five(&C46),24);
I64 C47(U64 a,U64 b)
{
  U64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; *p+=1; j=Carry;
  return j;
}
P("U64: a+=b; *p+=1; j=Carry",Five(&C47),16);
I64 C48(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j=Carry;
  return j;
}
P("I64: a+=b; j=Carry",Five(&C48),24);
I64 C49(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a-=b; j=Carry;
  return j;
}
P("I64: a-=b; j=Carry",Five(&C49),1);
I64 C50(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j++; j=Carry;
  return j;
}
P("I64: a+=b; j++; j=Carry",Five(&C50),24);
I64 C51(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j--; j=Carry;
  return j;
}
P("I64: a+=b; j--; j=Carry",Five(&C51),24);
I64 C52(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j+=1; j=Carry;
  return j;
}
P("I64: a+=b; j+=1; j=Carry",Five(&C52),24);
I64 C53(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j+=2; j=Carry;
  return j;
}
P("I64: a+=b; j+=2; j=Carry",Five(&C53),0);
I64 C54(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=a-b; j=Carry;
  return j;
}
P("I64: c=a-b; j=Carry",Five(&C54),1);
I64 C55(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=b-a; j=Carry;
  return j;
}
P("I64: c=b-a; j=Carry",Five(&C55),20);
I64 C56(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=5; j=Carry;
  return j;
}
P("I64: a+=5; j=Carry",Five(&C56),16);
I64 C57(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a<<=1; j=Carry;
  return j;
}
P("I64: a<<=1; j=Carry",Five(&C57),24);
I64 C58(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a>>=1; j=Carry;
  return j;
}
P("I64: a>>=1; j=Carry",Five(&C58),21);
I64 C59(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a<<=1; j++; j=Carry;
  return j;
}
P("I64: a<<=1; j++; j=Carry",Five(&C59),24);
I64 C60(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=1<<58; j=Carry;
  return j;
}
P("I64: a+=1<<58; j=Carry",Five(&C60),16);
I64 C61(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a&=b; a+=b; j=Carry;
  return j;
}
P("I64: a&=b; a+=b; j=Carry",Five(&C61),8);
I64 C62(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; k=b; j=Carry;
  return j;
}
P("I64: a+=b; k=b; j=Carry",Five(&C62),24);
I64 C63(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; k=j; j=Carry;
  return j;
}
P("I64: a+=b; k=j; j=Carry",Five(&C63),24);
I64 C64(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=-a; j=Carry;
  return j;
}
P("I64: c=-a; j=Carry",Five(&C64),29);
I64 C65(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a^=b; j=Carry;
  return j;
}
P("I64: a^=b; j=Carry",Five(&C65),0);
I64 C66(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a|=b; j=Carry;
  return j;
}
P("I64: a|=b; j=Carry",Five(&C66),0);
I64 C67(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=a<b; j=Carry;
  return j;
}
P("I64: c=a<b; j=Carry",Five(&C67),1);
I64 C68(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  c=a<<1; j=Carry;
  return j;
}
P("I64: c=a<<1; j=Carry",Five(&C68),24);
I64 C69(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; *p=5; j=Carry;
  return j;
}
P("I64: a+=b; *p=5; j=Carry",Five(&C69),24);
I64 C70(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  g+=b; j=Carry;
  return j;
}
P("I64: g+=b; j=Carry",Five(&C70),24);
I64 C71(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  *p+=b; j=Carry;
  return j;
}
P("I64: *p+=b; j=Carry",Five(&C71),24);
I64 C72(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  *p-=b; j=Carry;
  return j;
}
P("I64: *p-=b; j=Carry",Five(&C72),1);
I64 C73(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  *p+=1; j=Carry;
  return j;
}
P("I64: *p+=1; j=Carry",Five(&C73),16);
I64 C74(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  *p<<=1; j=Carry;
  return j;
}
P("I64: *p<<=1; j=Carry",Five(&C74),24);
I64 C75(I64 a,I64 b)
{
  I64 j=0,k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; *p+=1; j=Carry;
  return j;
}
P("I64: a+=b; *p+=1; j=Carry",Five(&C75),16);
I64 C76(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j=Carry;
  return j;
}
P("I64 noreg: a+=b; j=Carry",Five(&C76),24);
I64 C77(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a-=b; j=Carry;
  return j;
}
P("I64 noreg: a-=b; j=Carry",Five(&C77),1);
I64 C78(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j++; j=Carry;
  return j;
}
P("I64 noreg: a+=b; j++; j=Carry",Five(&C78),24);
I64 C79(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j--; j=Carry;
  return j;
}
P("I64 noreg: a+=b; j--; j=Carry",Five(&C79),24);
I64 C80(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j+=1; j=Carry;
  return j;
}
P("I64 noreg: a+=b; j+=1; j=Carry",Five(&C80),24);
I64 C81(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; j+=2; j=Carry;
  return j;
}
P("I64 noreg: a+=b; j+=2; j=Carry",Five(&C81),0);
I64 C82(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a=a+b; j=Carry;
  return j;
}
P("I64 noreg: a=a+b; j=Carry",Five(&C82),24);
I64 C83(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  c=a+b; j=Carry;
  return j;
}
P("I64 noreg: c=a+b; j=Carry",Five(&C83),24);
I64 C84(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  c=a-b; j=Carry;
  return j;
}
P("I64 noreg: c=a-b; j=Carry",Five(&C84),1);
I64 C85(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  c=b-a; j=Carry;
  return j;
}
P("I64 noreg: c=b-a; j=Carry",Five(&C85),20);
I64 C86(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=5; j=Carry;
  return j;
}
P("I64 noreg: a+=5; j=Carry",Five(&C86),16);
I64 C87(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a<<=1; j=Carry;
  return j;
}
P("I64 noreg: a<<=1; j=Carry",Five(&C87),24);
I64 C88(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a>>=1; j=Carry;
  return j;
}
P("I64 noreg: a>>=1; j=Carry",Five(&C88),21);
I64 C89(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a<<=1; j++; j=Carry;
  return j;
}
P("I64 noreg: a<<=1; j++; j=Carry",Five(&C89),24);
I64 C90(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=1<<58; j=Carry;
  return j;
}
P("I64 noreg: a+=1<<58; j=Carry",Five(&C90),16);
I64 C91(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a&=b; a+=b; j=Carry;
  return j;
}
P("I64 noreg: a&=b; a+=b; j=Carry",Five(&C91),8);
I64 C92(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; k=b; j=Carry;
  return j;
}
P("I64 noreg: a+=b; k=b; j=Carry",Five(&C92),24);
I64 C93(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; k=j; j=Carry;
  return j;
}
P("I64 noreg: a+=b; k=j; j=Carry",Five(&C93),24);
I64 C94(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  c=-a; j=Carry;
  return j;
}
P("I64 noreg: c=-a; j=Carry",Five(&C94),29);
I64 C95(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a^=b; j=Carry;
  return j;
}
P("I64 noreg: a^=b; j=Carry",Five(&C95),0);
I64 C96(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a|=b; j=Carry;
  return j;
}
P("I64 noreg: a|=b; j=Carry",Five(&C96),0);
I64 C97(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  c=a<b; j=Carry;
  return j;
}
P("I64 noreg: c=a<b; j=Carry",Five(&C97),1);
I64 C98(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  c=a<<1; j=Carry;
  return j;
}
P("I64 noreg: c=a<<1; j=Carry",Five(&C98),24);
I64 C99(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  c=a+b; m=k*2; j=Carry;
  return j;
}
P("I64 noreg: c=a+b; m=k*2; j=Carry",Five(&C99),0);
I64 C100(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  c=a+b; m=k&3; j=Carry;
  return j;
}
P("I64 noreg: c=a+b; m=k&3; j=Carry",Five(&C100),0);
I64 C101(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; *p=5; j=Carry;
  return j;
}
P("I64 noreg: a+=b; *p=5; j=Carry",Five(&C101),24);
I64 C102(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  g+=b; j=Carry;
  return j;
}
P("I64 noreg: g+=b; j=Carry",Five(&C102),24);
I64 C103(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  *p+=b; j=Carry;
  return j;
}
P("I64 noreg: *p+=b; j=Carry",Five(&C103),24);
I64 C104(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  *p-=b; j=Carry;
  return j;
}
P("I64 noreg: *p-=b; j=Carry",Five(&C104),1);
I64 C105(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  *p+=1; j=Carry;
  return j;
}
P("I64 noreg: *p+=1; j=Carry",Five(&C105),16);
I64 C106(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  *p<<=1; j=Carry;
  return j;
}
P("I64 noreg: *p<<=1; j=Carry",Five(&C106),24);
I64 C107(I64 noreg a,I64 noreg b)
{
  I64 noreg j=0,noreg k=2; I64 c,m=a,*p=&m; g=a;
  a+=b; *p+=1; j=Carry;
  return j;
}
P("I64 noreg: a+=b; *p+=1; j=Carry",Five(&C107),16);
//With a constant: the carry of the sum, or the borrow of the difference.
//(TempleOS adds -5 for a-=5, and looks at the carry of that; it is its fault.)
U0 Ten(U8 *st,I64 (*fp)(I64 a),I64 want)
{//One digit for each of ten numbers.
  I64 i,r=0,v[10];
  v[0]=0; v[1]=1; v[2]=-1; v[3]=4; v[4]=5; v[5]=-5;
  v[6]=127; v[7]=128; v[8]=-128; v[9]=I64_MIN;
  for (i=0;i<10;i++) r=r*10+(*fp)(v[i]);
  P(st,r,want);
}
I64 K0(I64 reg a) {a+=5; return Carry;}
Ten("a+=5; Carry",&K0,10010000);
I64 K1(I64 reg a) {g=a; g+=5; return Carry;}
Ten("g=a; g+=5; Carry",&K1,10010000);
I64 K2(I64 reg a) {g=a+5; return Carry;}
Ten("g=a+5; Carry",&K2,10010000);
I64 K3(I64 reg a) {a-=5; return Carry;}
Ten("a-=5; Carry",&K3,1101000000);
I64 K4(I64 reg a) {g=a; g-=5; return Carry;}
Ten("g=a; g-=5; Carry",&K4,1101000000);
I64 K5(I64 reg a) {g=a-5; return Carry;}
Ten("g=a-5; Carry",&K5,1101000000);
I64 K6(I64 reg a) {a+=-5; return Carry;}
Ten("a+=-5; Carry",&K6,10111111);
I64 K7(I64 reg a) {g=a; g+=-5; return Carry;}
Ten("g=a; g+=-5; Carry",&K7,10111111);
I64 K8(I64 reg a) {g=a+ -5; return Carry;}
Ten("g=a+ -5; Carry",&K8,10111111);
I64 K9(I64 reg a) {a-=-5; return Carry;}
Ten("a-=-5; Carry",&K9,1101101111);
I64 K10(I64 reg a) {g=a; g-=-5; return Carry;}
Ten("g=a; g-=-5; Carry",&K10,1101101111);
I64 K11(I64 reg a) {g=a- -5; return Carry;}
Ten("g=a- -5; Carry",&K11,1101101111);
I64 K12(I64 reg a) {a+=127; return Carry;}
Ten("a+=127; Carry",&K12,10010000);
I64 K13(I64 reg a) {g=a; g+=127; return Carry;}
Ten("g=a; g+=127; Carry",&K13,10010000);
I64 K14(I64 reg a) {g=a+127; return Carry;}
Ten("g=a+127; Carry",&K14,10010000);
I64 K15(I64 reg a) {a-=127; return Carry;}
Ten("a-=127; Carry",&K15,1101100000);
I64 K16(I64 reg a) {g=a; g-=127; return Carry;}
Ten("g=a; g-=127; Carry",&K16,1101100000);
I64 K17(I64 reg a) {g=a-127; return Carry;}
Ten("g=a-127; Carry",&K17,1101100000);
I64 K18(I64 reg a) {a+=-127; return Carry;}
Ten("a+=-127; Carry",&K18,10011111);
I64 K19(I64 reg a) {g=a; g+=-127; return Carry;}
Ten("g=a; g+=-127; Carry",&K19,10011111);
I64 K20(I64 reg a) {g=a+ -127; return Carry;}
Ten("g=a+ -127; Carry",&K20,10011111);
I64 K21(I64 reg a) {a-=-127; return Carry;}
Ten("a-=-127; Carry",&K21,1101101111);
I64 K22(I64 reg a) {g=a; g-=-127; return Carry;}
Ten("g=a; g-=-127; Carry",&K22,1101101111);
I64 K23(I64 reg a) {g=a- -127; return Carry;}
Ten("g=a- -127; Carry",&K23,1101101111);
I64 K24(I64 reg a) {a+=128; return Carry;}
Ten("a+=128; Carry",&K24,10010010);
I64 K25(I64 reg a) {g=a; g+=128; return Carry;}
Ten("g=a; g+=128; Carry",&K25,10010010);
I64 K26(I64 reg a) {g=a+128; return Carry;}
Ten("g=a+128; Carry",&K26,10010010);
I64 K27(I64 reg a) {a-=128; return Carry;}
Ten("a-=128; Carry",&K27,1101101000);
I64 K28(I64 reg a) {g=a; g-=128; return Carry;}
Ten("g=a; g-=128; Carry",&K28,1101101000);
I64 K29(I64 reg a) {g=a-128; return Carry;}
Ten("g=a-128; Carry",&K29,1101101000);
I64 K30(I64 reg a) {a+=-128; return Carry;}
Ten("a+=-128; Carry",&K30,10010111);
I64 K31(I64 reg a) {g=a; g+=-128; return Carry;}
Ten("g=a; g+=-128; Carry",&K31,10010111);
I64 K32(I64 reg a) {g=a+ -128; return Carry;}
Ten("g=a+ -128; Carry",&K32,10010111);
I64 K33(I64 reg a) {a-=-128; return Carry;}
Ten("a-=-128; Carry",&K33,1101101101);
I64 K34(I64 reg a) {g=a; g-=-128; return Carry;}
Ten("g=a; g-=-128; Carry",&K34,1101101101);
I64 K35(I64 reg a) {g=a- -128; return Carry;}
Ten("g=a- -128; Carry",&K35,1101101101);
I64 K36(I64 reg a) {a+=1000; return Carry;}
Ten("a+=1000; Carry",&K36,10010010);
I64 K37(I64 reg a) {g=a; g+=1000; return Carry;}
Ten("g=a; g+=1000; Carry",&K37,10010010);
I64 K38(I64 reg a) {g=a+1000; return Carry;}
Ten("g=a+1000; Carry",&K38,10010010);
I64 K39(I64 reg a) {a-=1000; return Carry;}
Ten("a-=1000; Carry",&K39,1101101100);
I64 K40(I64 reg a) {g=a; g-=1000; return Carry;}
Ten("g=a; g-=1000; Carry",&K40,1101101100);
I64 K41(I64 reg a) {g=a-1000; return Carry;}
Ten("g=a-1000; Carry",&K41,1101101100);
I64 K42(I64 reg a) {a+=-1000; return Carry;}
Ten("a+=-1000; Carry",&K42,10010011);
I64 K43(I64 reg a) {g=a; g+=-1000; return Carry;}
Ten("g=a; g+=-1000; Carry",&K43,10010011);
I64 K44(I64 reg a) {g=a+ -1000; return Carry;}
Ten("g=a+ -1000; Carry",&K44,10010011);
I64 K45(I64 reg a) {a-=-1000; return Carry;}
Ten("a-=-1000; Carry",&K45,1101101101);
I64 K46(I64 reg a) {g=a; g-=-1000; return Carry;}
Ten("g=a; g-=-1000; Carry",&K46,1101101101);
I64 K47(I64 reg a) {g=a- -1000; return Carry;}
Ten("g=a- -1000; Carry",&K47,1101101101);
I64 K48(I64 reg a) {a+=2147483648; return Carry;}
Ten("a+=2147483648; Carry",&K48,10010010);
I64 K49(I64 reg a) {g=a; g+=2147483648; return Carry;}
Ten("g=a; g+=2147483648; Carry",&K49,10010010);
I64 K50(I64 reg a) {g=a+2147483648; return Carry;}
Ten("g=a+2147483648; Carry",&K50,10010010);
I64 K51(I64 reg a) {a-=2147483648; return Carry;}
Ten("a-=2147483648; Carry",&K51,1101101100);
I64 K52(I64 reg a) {g=a; g-=2147483648; return Carry;}
Ten("g=a; g-=2147483648; Carry",&K52,1101101100);
I64 K53(I64 reg a) {g=a-2147483648; return Carry;}
Ten("g=a-2147483648; Carry",&K53,1101101100);
I64 K54(I64 reg a) {a+=-2147483648; return Carry;}
Ten("a+=-2147483648; Carry",&K54,10010011);
I64 K55(I64 reg a) {g=a; g+=-2147483648; return Carry;}
Ten("g=a; g+=-2147483648; Carry",&K55,10010011);
I64 K56(I64 reg a) {g=a+ -2147483648; return Carry;}
Ten("g=a+ -2147483648; Carry",&K56,10010011);
I64 K57(I64 reg a) {a-=-2147483648; return Carry;}
Ten("a-=-2147483648; Carry",&K57,1101101101);
I64 K58(I64 reg a) {g=a; g-=-2147483648; return Carry;}
Ten("g=a; g-=-2147483648; Carry",&K58,1101101101);
I64 K59(I64 reg a) {g=a- -2147483648; return Carry;}
Ten("g=a- -2147483648; Carry",&K59,1101101101);
I64 K60(I64 reg a) {a+=0; return Carry;}
Ten("a+=0; Carry",&K60,0);
I64 K61(I64 reg a) {g=a; g+=0; return Carry;}
Ten("g=a; g+=0; Carry",&K61,0);
I64 K62(I64 reg a) {a-=0; return Carry;}
Ten("a-=0; Carry",&K62,0);
I64 K63(I64 reg a) {g=a; g-=0; return Carry;}
Ten("g=a; g-=0; Carry",&K63,0);
I64 K64(I64 reg a) {g=a+1; return Carry;}
Ten("g=a+1; Carry",&K64,10000000);
I64 K65(I64 reg a) {g=a-1; return Carry;}
Ten("g=a-1; Carry",&K65,1000000000);
"right: %d of %d\n",right,all;
