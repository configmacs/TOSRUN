//test: x/7 and x%7 by a constant are what a division by a variable gives, for all kinds of numbers
//rc: 0
//expect: 115 divisors, 0 wrong
//expect: busy: 5 of 5
//TOSRUN's compiler divides by a constant with a multiplication.
I64 bad=0,divs=0;
I64 vals[64],vals_num=0;
I64 (*q1)(I64 x);
I64 (*r1)(I64 x);
I64 (*q2)(U64 x);
I64 (*r2)(U64 x);
I64 (*q3)(I64 x);
I64 (*r3)(U64 x);
I64 (*q4)(I32 x);
I64 (*r4)(I64 *x);
U0 Vals(I64 d)
{//0, 1, -1, the ends, and what is next to multiples of d
  static I64 far[7]={0,0x7FFFFFFFFFFFFFFF,0x8000000000000000,0x123456789ABCDEF,-0x123456789ABCDEF,0xFFFFFFFF,0x80000000};
  I64 i,j,k;
  vals_num=0;
  for (i=0;i<7;i++)
    for (j=-1;j<=1;j++)
      vals[vals_num++]=far[i]+j;
  for (i=0;i<8;i++) {
    k=d;
    if (i&1) k*=12345;
    if (i&2) k*=1000003;
    if (i&4) k=-k;
    for (j=-1;j<=1;j++)
      vals[vals_num++]=k+j;
  }
  for (i=0;i<8;i++)
    vals[vals_num++]=RandI64;
}
U0 Is(U8 *what,I64 x,I64 d,I64 val,I64 want)
{
  if (val!=want && bad++<20)
    "%s %d,%d: %d, not %d\n",what,x,d,val,want;
}
U0 Try(I64 d)
{
  I64 i,x,y;
  U64 ux,ud=d;
  U8 *st=MStrPrint(
	"I64 Q1(I64 x) {return x/(%d);} I64 R1(I64 x) {return x%%(%d);} "
	"I64 Q2(U64 x) {return x/(%d);} I64 R2(U64 x) {return x%%(%d);} "
	"I64 Q3(I64 x) {x/=%d; return x;} I64 R3(U64 x) {U64 reg y=x; y%%=%d; return y;} "
	"I64 Q4(I32 x) {return x/(%d);} I64 R4(I64 *x) {return *x%%(%d);} "
	"q1=&Q1; r1=&R1; q2=&Q2; r2=&R2; q3=&Q3; r3=&R3; q4=&Q4; r4=&R4;",d,d,d,d,d,d,d,d);
  ExePutS(st);
  Free(st);
  divs++;
  Vals(d);
  for (i=0;i<vals_num;i++) {
    ux=x=vals[i];
    if (d!=-1) {
      Is("x/",x,d,(*q1)(x),x/d);
      Is("x%",x,d,(*r1)(x),x%d);
      Is("x/=",x,d,(*q3)(x),x/d);
      Is("*x%",x,d,(*r4)(&x),x%d);
      y=x(I32);
      Is("I32/",y,d,(*q4)(y),y/d);
    }
    Is("U64/",x,d,(*q2)(x),ux/ud);
    Is("U64%",x,d,(*r2)(x),ux%ud);
    Is("U64%=",x,d,(*r3)(x),ux%ud);
  }
}
U0 All()
{
  I64 i;
  Option(OPTf_WARN_UNUSED_VAR,OFF);
  for (i=3;i<=40;i++)
    if (i&(i-1)) Try(i); //x/4 rounds down in HolyC: it is x>>2
  for (i=3;i<=20;i++) Try(-i);
  for (i=6;i<32;i++) {Try(1<<i-1); Try(1<<i+1);}
  Try(1000); Try(10000); Try(60000); Try(1000000); Try(1000000007); Try(-1000); Try(-641); Try(I32_MAX);
  Try(49710); Try(86400); Try(6700417);
}
All;
"%d divisors, %d wrong\n",divs,bad;

//With a value in RAX, and with all registers in use:
I64 busy_ok=0;
I64 B1(I64 a,I64 b,I64 x) {return a*b+x/7;}
I64 B2(I64 a,I64 b,I64 x) {return a*b-(x*b+x%10);}
I64 B3(I64 a,I64 b,I64 x) {return a*b+(a^b)*(a+x)*((b-x)*(a|x)*((x*3+a)*(x/11+(x%13)*(a*x+x/17))));}
I64 B4(I64 noreg a,I64 noreg b,I64 noreg x) {return a*b+(a^b)*(a+x)*((b-x)*(a|x)*((x*3+a)*(x/11+(x%13)*(a*x+x/17))));}
I64 B5(U64 a,I64 x) {return (a/10)%6+(x/-9)%-4-(x/100)*(a/1000);}
if (B1(3,5,100)==29) busy_ok++;
if (B2(3,5,99)==-489) busy_ok++;
if (B3(3,5,1000)==-663459009308435325) busy_ok++;
if (B4(3,5,1000)==B3(3,5,1000)) busy_ok++;
if (B5(12345,500)==-59) busy_ok++;
"busy: %d of 5\n",busy_ok;
if (busy_ok!=5) "%d %d %d %d %d\n",B1(3,5,100),B2(3,5,99),B3(3,5,1000),B4(3,5,1000),B5(12345,500);
