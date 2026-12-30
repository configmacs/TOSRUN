// tos lint: TL324 reg-var
I64 TL324F()
{
  U8 ch=0;      // expect: TL324
  I64 i,sum=0;
  for (i=0;i<1000;i++) {
    ch+=100;    // in a register it goes on above 255
    sum+=ch;
  }
  return sum;
}
I64 TL324G()
{
  U8 noreg ch=0;
  I64 i,sum=0;
  for (i=0;i<1000;i++) {
    ch+=100;
    sum+=ch;
  }
  return sum;
}
