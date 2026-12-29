//test: software interrupts, CLI and PUSHFD on other stacks, and where there is no stack
//expect: INT on a heap block: fine
//expect: CLI on a heap block: fine
//expect: PUSHFD on a heap block: fine
//expect: loop on a heap block: fine
//expect: INT, RSP 0: Fault
//expect: INT, RSP 8: Fault
//expect: INT, RSP -8: Fault
//expect: INT, RSP non-canonical: Fault
//expect: INT, RSP odd: Fault
//expect: INT, RSP in the VGA: Fault
//expect: CLI, RSP 0: Fault
//expect: CLI, RSP 8: Fault
//expect: CLI, RSP non-canonical: Fault
//expect: CLI, RSP in the VGA: Fault
//expect: 2 interrupts
//expect: still here
U0 Try(U8 *what,U8 *st) {try {ExePutS(st); "%s: fine\n",what;} catch {"%s: %c\n",what,Fs->except_ch; Fs->catch_except=TRUE;}}
asm {
_ON::
	PUSH	RBP
	MOV	RBP,RSP
	PUSH	RSI
	MOV	RSI,RSP
	MOV	RAX,U64 SF_ARG2[RBP]
	MOV	RSP,U64 SF_ARG1[RBP]
	CALL	RAX
	MOV	RSP,RSI
	POP	RSI
	POP	RBP
	RET1	16
_AINT::
	INT	0x48
	RET
_ACLI::
	CLI
	STI
	RET
_APUSHF::
	PUSHFD
	CLI
	POPFD
	RET
_ALOOP::
	MOV	RCX,50000000
@@1:	DEC	RCX
	JNZ	@@1
	RET
_ABAD::
	MOV	RSP,U64 SF_ARG1-8[RSP]
	INT	0x48
_ABADCLI::
	MOV	RSP,U64 SF_ARG1-8[RSP]
	CLI
	STI
	CLI
	JMP	_ALOOP
}
_extern _ON U0 On(U8 *stk,U8 *f);
_extern _ABAD U0 ABad(U8 *stk);
_extern _ABADCLI U0 ABadCli(U8 *stk);
I64 ints=0;
interrupt U0 H() {ints++;}
IntEntrySet(0x48,&H);
U8 *room=MAlloc(65536)+65536-64;
Try("INT on a heap block","On(room,_AINT);");
Try("CLI on a heap block","On(room,_ACLI);");
Try("PUSHFD on a heap block","On(room,_APUSHF);");
Try("loop on a heap block","On(room,_ALOOP);");
Try("INT, RSP 0","ABad(0);");
Try("INT, RSP 8","ABad(8);");
Try("INT, RSP -8","ABad(-8);");
Try("INT, RSP non-canonical","ABad(0x1234567890123456);");
Try("INT, RSP odd","ABad(room-3);");
Try("INT, RSP in the VGA","ABad(text.vga_alias+0x100);");
Try("CLI, RSP 0","ABadCli(0);");
Try("CLI, RSP 8","ABadCli(8);");
Try("CLI, RSP non-canonical","ABadCli(0x1234567890123456);");
Try("CLI, RSP in the VGA","ABadCli(text.vga_alias+0x100);");
"%d interrupts\n",ints;
"still here\n";
