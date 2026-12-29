//test: the debugger for a task whose stack pointer leads nowhere
//type: {WAIT:1500}6*7;{ENTER}{WAIT:800}I64 *q=8;*q=1;{ENTER}{WAIT:1500}G;{ENTER}{WAIT:800}G;{ENTER}
//expect: RSP:12345678
//expect: ans=0x0000002A=42
//expect: Fault Addr:00000008
//expect-re: Except:Fault:&BadRsp
//expect: alive
asm {
_BAD_RSP::
	MOV	RSP,0x12345678
	PUSH	RAX
	RET
}
_extern _BAD_RSP U0 BadRsp();
try BadRsp;
catch PutExcept;
"alive\n";
