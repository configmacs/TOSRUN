// tos lint: TL329 brace-initializer-local
U0 Case_TL329()
{
  I64 a[2]={1,2}; // expect: TL329
  Print("%d\n",a[0]);
}
