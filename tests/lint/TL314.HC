// tos lint: TL314 duplicate-type
// run: --enable TL314
I64 TL314F()
{
  I64 i=1;
  I64 j=2;      // expect: TL314
  return i+j;
}
