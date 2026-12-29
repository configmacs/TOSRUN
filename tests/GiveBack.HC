//test: a program that fills the memory with small blocks: all of it is there again when it has ended
//expect-re: ^it had [4-9]\d\d MB$
//expect: given back: 1
//expect-re: ^it had [12]\d\d MB$
//expect: given back: 1
//expect-re: ^it had 3\d\d MB$
//expect: given back: 1
//rc: 0
//mem: 1500
I64 had;
I64 Mb() {return (sys_code_bp->used_u8s+sys_data_bp->used_u8s)/1000000;}
U0 Prog(U8 *st) {ExePutS(st);}
U0 Run(U8 *src)
{
  I64 i,before=Mb;
  CTask *t=Spawn(&Prog,src,"Prog",,Fs);
  had=0;
  while (TaskValidate(t)) Sleep(5);
  "it had %d MB\n",had/1000000;
  for (i=0;i<300 && Mb>before+5;i++) Sleep(10);
  "given back: %d\n",Mb<=before+5;
}
U0 Main()
{
  Run("U0 Fill() {try while (TRUE) MAlloc(48); catch Fs->catch_except=TRUE;}\n"
	"Fill; had=Fs->data_heap->used_u8s;\n");
  Run("U0 Fill() {I64 i; for (i=0;i<4000000;i++) MAlloc(RandU16&63);}\n"
	"Fill; had=Fs->data_heap->used_u8s;\n");
  Run("U0 Fill() {I64 i; for (i=0;i<300;i++) MAlloc(1000000);}\n"
	"Fill; had=Fs->data_heap->used_u8s;\n");
}
Main;
