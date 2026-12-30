// tos lint: TL315 unused-extern
extern I64 TL315F(I64 x);
extern I64 TL315G(I64 x);
I64 TL315F(I64 x)       // expect: TL315
{
  if (x>9)
    return TL315G(x);
  return x;
}
I64 TL315G(I64 x)
{
  return TL315F(x/2);
}
