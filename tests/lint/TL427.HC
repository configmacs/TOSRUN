// tos lint: TL427 unneeded-paren
// run: --enable TL427
I64 TL427F(I64 a,I64 b)
{
  I64 c=(a*b)+1;        // expect: TL427
  return c*(a+b);
}
