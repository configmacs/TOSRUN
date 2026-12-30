// tos lint: TL902 asm-syntax
asm {
TL902_LABEL::
	MOV	RAX,1
	MOV	RAX,RBX,RCX     // expect: TL902
	MOVE	RAX,2           // expect: TL902
	MOV	U8 RAX,AL       // expect: TL902
	RET
}
