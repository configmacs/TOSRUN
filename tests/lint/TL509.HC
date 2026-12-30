// tos lint: TL509 deref-u0
U0 Case_TL509()
{
  U0 *p=NULL; // expect: TL311
  I64 x=*p; // expect: TL509
  Print("%d\n",x);
}
class CCase509 {};
I64 Case_TL509B(CCase509 none) // expect: TL509
{
  return none;
}
