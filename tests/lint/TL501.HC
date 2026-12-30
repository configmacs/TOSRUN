// tos lint: TL501 missing-expression
U0 Case_TL501()
{
  I64 a=; // expect: TL501
  Print("%d\n",a);
}
