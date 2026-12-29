//test: reports that walk every task and drive: MemRep (idle tasks are whole tasks), DskChk (reads every file), DrvView, Who
//args: --cpus 2
//expect: Idle Task
//expect: CPU1
//expect: Idle Task
//expect: Scanning...
//expect: DskChk errors: 0
//expect: C: is a host folder: there is no allocation map to view.
//expect-re: ^MemRep\s+[0-9A-F]+
MemRep;
"DskChk errors: %d\n",DskChk;
DrvView;
Who;
