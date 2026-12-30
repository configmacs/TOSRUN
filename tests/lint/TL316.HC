// tos lint: TL316 header-mismatch
extern I64 TL316F(I64 x);
"%d\n",TL316F(1);
U0 TL316F(I64 x) // expect: TL316
{
  Print("%d\n",x);
}
