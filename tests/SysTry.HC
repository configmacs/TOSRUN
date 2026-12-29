//test: SysTry() and SysUntry() by name, as the code of TempleOS's own compiler calls them
//expect: it came to its catch: mine
//expect: 77
//expect: nothing thrown: 77
//expect: the try around it is still there: outer
U0 MyCaught()
{
  "it came to its catch: %c\n",Fs->except_ch;
  Fs->catch_except=TRUE;
}
I64 my_ch='mine';
U0 MyThrow() {if (my_ch) throw(my_ch,TRUE);}
asm {
_MY_TRY::
	PUSH	RBP
	MOV	RBP,RSP
	PUSH	@@10
	PUSH	@@20
	CALL	&SysTry
	CALL	&MyThrow
@@10:	CALL	&SysUntry
	JMP	@@30
@@20:	CALL	&MyCaught
	RET
@@30:	MOV	RAX,77
	LEAVE
	RET
}
_extern _MY_TRY I64 MyTry();
U0 Main()
{
  try {
    "%d\n",MyTry;
    my_ch=0;
    "nothing thrown: %d\n",MyTry;
    throw('outer',TRUE);
  } catch {
    "the try around it is still there: %c\n",Fs->except_ch;
    Fs->catch_except=TRUE;
  }
}
Main;
