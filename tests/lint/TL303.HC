// tos lint: TL303 too-many-pointers
U0 Case_TL303()
{
  I64 *****p; // expect: TL303
  Print("%X\n",p);
}
