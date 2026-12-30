// tos lint: TL207 unknown-condition
I64 tl207=GetI64("",1);
#if tl207 // expect: TL207
U0 Case_TL207()
{
}
#endif
