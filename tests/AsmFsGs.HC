//test: FS: and GS: in asm: they are the task and the CPU, as in TempleOS
//rc: 0
//expect: Fs: 1 1 1, Gs: 1
//expect: stored: 123456789ABCDEF, and as before: 0
//expect: locked: 42, a bit: 1
//expect: in AH: 1
//expect: in a function: 1
//expect: without a register: 1
//In TempleOS, FS:0 is where the CTask is, and GS:0 the CCPU, and so says the
//code that its compiler makes for Fs and Gs.  In a Linux process FS has other
//work, so TOSRUN's assembler makes these addresses in another way.  All
//registers and the flags must stay as they were.
//
//FS:[x] without a register is relative to RIP in TempleOS, so it is not Fs
//there, but anything.  In TOSRUN it is Fs.
asm {
_FS_T1::
	XOR	RAX,RAX
	MOV	RAX,FS:CTask.addr[RAX]
	RET
_FS_T2::	//by a base and a scaled register
	PUSH	RBP
	MOV	RBP,RSP
	PUSH	RSI
	PUSH	RDI
	MOV	RSI,2
	MOV	RDI,CTask.addr-16
	XOR	RBX,RBX
	MOV	RAX,FS:[RDI+RSI*8]
	CMP	RSI,2
	JNE	@@05
	CMP	RDI,CTask.addr-16
	JNE	@@05
	JMP	@@10
@@05:	XOR	RAX,RAX
@@10:	POP	RDI
	POP	RSI
	POP	RBP
	RET
_FS_T3::
	XOR	RBX,RBX
	MOV	RAX,GS:CCPU.addr[RBX]
	RET
_FS_T4::
	XOR	RAX,RAX
	PUSH	U64 FS:CTask.addr[RAX]
	POP	RAX
	RET
_FS_T5::	//store, and get it back; the flags stay
	PUSH	RBP
	MOV	RBP,RSP
	MOV	RAX,SF_ARG1[RBP]
	XOR	RCX,RCX
	PUSH	U64 FS:CTask.user_data[RCX]
	STC
	MOV	U64 FS:CTask.user_data[RCX],RAX
	SBB	RDX,RDX
	CMP	RDX,-1
	JNE	@@05
	MOV	RAX,U64 FS:CTask.user_data[RCX]
	JMP	@@10
@@05:	MOV	RAX,-1
@@10:	XOR	RCX,RCX
	POP	U64 FS:CTask.user_data[RCX]
	POP	RBP
	RET1	8
_FS_T6::
	XOR	RCX,RCX
	PUSH	U64 FS:CTask.user_data[RCX]
	MOV	U64 FS:CTask.user_data[RCX],40
	LOCK
	INC	U64 FS:CTask.user_data[RCX]
	ADD	U64 FS:CTask.user_data[RCX],1
	MOV	EAX,U32 FS:CTask.user_data[RCX]
	POP	U64 FS:CTask.user_data[RCX]
	RET
_FS_T7::
	XOR	RCX,RCX
	BTS	U32 FS:CTask.task_flags[RCX],30
	XOR	RAX,RAX
	BTR	U32 FS:CTask.task_flags[RCX],30
	ADC	RAX,RAX
	RET
_FS_T8::
	MOV	RAX,FS:[CTask.addr]
	RET
_FS_T9::
	XOR	RAX,RAX
	MOV	AH,U8 FS:CTask.task_signature[RAX]
	SHR	RAX,8
	RET
}
_extern _FS_T1 CTask *T1();
_extern _FS_T2 CTask *T2();
_extern _FS_T3 CCPU *T3();
_extern _FS_T4 CTask *T4();
_extern _FS_T5 I64 T5(I64 x);
_extern _FS_T6 I64 T6();
_extern _FS_T7 I64 T7();
_extern _FS_T8 CTask *T8();
_extern _FS_T9 I64 T9();
"Fs: %d %d %d, Gs: %d\n",T1==Fs,T2==Fs,T4==Fs,T3==Gs;
"stored: %X, and as before: %d\n",T5(0x123456789ABCDEF),Fs->user_data;
"locked: %d, a bit: %d\n",T6,T7;
"in AH: %d\n",T9==Fs->task_signature.u8[0];
I64 Last() {I64 noreg r; asm {XOR RAX,RAX; MOV RAX,FS:CTask.last_fun[RAX]; MOV &r[RBP],RAX;} return r;}
"in a function: %d\n",Last==Fs->last_fun;
"without a register: %d\n",T8==Fs;
