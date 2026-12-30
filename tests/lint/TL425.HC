// tos lint: TL425 unbalanced-brace
I64 TL425F(I64 x)
{       // expect: TL425
  if (x) {
    return 1;
  return 0;
}

I64 TL425G(I64 x)
{
  return x;
}
}       // expect: TL425
