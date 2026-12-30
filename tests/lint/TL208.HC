// tos lint: TL208 macro-recursion
#define TL208A TL208B
#define TL208B TL208A
U0 Case_TL208()
{
  I64 v=TL208A; // expect: TL208
  Print("%d\n",v);
}
#define TL208C ; TL208C
TL208C          // expect: TL208
