// tos lint: TL509 deref-u0
U0 Case_TL509()
{
  U0 *p=NULL; // expect: TL311
  I64 x=*p; // expect: TL509
  Print("%d\n",x);
}
