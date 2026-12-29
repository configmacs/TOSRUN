//test: asm operands that are a label or a variable and something added or taken away, also in stand-alone programs
//expect: own block before: 11 behind: 13
//expect: other block before: 11 middle: 12
//expect: variable before: 21 behind: 23
//expect: data: 12 22
//expect: size: 24
//expect: calls: 7 9
//expect: value: 1234
//rc: 0
asm {
ONE::	DU64	11;
TWO::	DU64	12,13;
END1::
_OWN1::
	MOV	RDX,ONE-0x1000
	MOV	RAX,U64 0x1000[RDX]
	RET
_OWN2::
	MOV	RDX,ONE+0x10000
	MOV	RAX,U64 -0x10000+16[RDX]
	RET
}
I64 arr[3]={21,22,23};
I64 val=0x1233;
I64 Seven() {return 7;}
asm {
_OTHER1::
	MOV	RDX,ONE-0x2000
	MOV	RAX,U64 0x2000[RDX]
	RET
_OTHER2::
	MOV	RAX,U64 [TWO]
	RET
_VAR1::
	MOV	RDX,&arr-0x600
	MOV	RAX,U64 0x3000[RDX]
	RET
_VAR2::
	MOV	RDX,&arr+0x4000
	MOV	RAX,U64 -0x20000+16[RDX]
	RET
PTRS::	DU64	TWO-0x4000,&arr+1;
_SIZE::
	MOV	RAX,END1-ONE
	RET
_VAL::
	MOV	AX,val+1	//the value it has now
	MOVZX	RAX,AX
	RET
_CALL1::
	CALL	&Seven
	RET
_NINE::
	MOV	RAX,9
	RET
_CALL2::
	CALL	_NINE
	RET
}
_extern _OWN1 I64 Own1();
_extern _OWN2 I64 Own2();
_extern _OTHER1 I64 Other1();
_extern _OTHER2 I64 Other2();
_extern _VAR1 I64 Var1();
_extern _VAR2 I64 Var2();
_extern _SIZE I64 Size1();
_extern _VAL I64 Val();
_extern _CALL1 I64 Call1();
_extern _CALL2 I64 Call2();
_extern PTRS I64 ptrs[2];
"own block before: %d behind: %d\n",Own1,Own2;
"other block before: %d middle: %d\n",Other1,Other2;
"variable before: %d behind: %d\n",Var1,Var2;
"data: %d %d\n",*(ptrs[0]+0x4000)(I64 *),*ptrs[1](I64 *);
"size: %d\n",Size1;
"calls: %d %d\n",Call1,Call2;
"value: %X\n",Val;
