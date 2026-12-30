// tos lint: nothing to find here
// An asm block: its body is not checked, and its @@ labels are local to it.
U0 GoodAsm()
{
  asm {
    MOV	RAX,1
@@05:	INC	RAX
	CMP	RAX,10
	JNE	@@05
  }
  Print("asm done\n");
}
