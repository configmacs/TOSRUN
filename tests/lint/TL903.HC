// tos lint: TL903 asm-size
asm {
TL903_LABEL::
	INC	[RBX]           // expect: TL903
	INC	U64 [RBX]
	JMP	I32 @@05        // expect: TL903
@@05:	RET
}
