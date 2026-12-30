// tos lint: TL311 u0-pointer
U0 Case_TL311()
{
  U0 *p=NULL; // expect: TL311
  Print("%X\n",p);
}
