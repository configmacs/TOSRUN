// tos lint: TL704 format-type
U0 Case_TL704(I64 i,F64 f,CTask *task)
{
  "%d\n",f;             // expect: TL704
  "%f\n",i;             // expect: TL704
  "%5.2f\n",i+1;        // expect: TL704
  "%f %d %x\n",f,i,f;
  "%f\n",task->answer;  // an I64 in memory can hold the bits of an F64
  "%f %f\n",f(I64),i(F64);
}
