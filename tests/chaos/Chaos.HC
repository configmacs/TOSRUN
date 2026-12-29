//For tests/chaos.py: calls functions of the kernel and of Adam with nonsense, each in a task of its own.
//SEED, FROM and CNT are #defined by the file that includes this one.  Never run it but through chaos.py:
//it may delete files wherever TOSRUN can write.
Option(OPTf_WARN_UNUSED_VAR,OFF);
#define ARGS_MAX 24
#define STRS 23
I64 rs=1;
U0 RSeed(I64 s) {rs=s*7919+1; I64 i; for (i=0;i<5;i++) rs=rs*6364136223846793005+1442695040888963407;}
I64 R() {rs=rs*6364136223846793005+1442695040888963407; return rs>>17&0x7FFFFFFF;}
I64 RN(I64 n) {return R%n;}
U8 *strs[STRS]={"","a","C:/Chaos/T/x.TXT","::/Doc/Start.DD","B:/T","*","%s%d%n%z",
"$$BG,3$$x$$LK,\"a\"$$","1+2;","I64 q=5;q*2;","../../..","A:","A:/x.TXT","Z:/no/such","x\ny\tz\x7F\xFF",
"CTask","Print","*.HC;*.HH","\"","$$","#include \"::/Doc/Start\"","{","LONG"};
U8 *ints[4]={"0 1 2 3 -1 -2 7 8 9 10 16 32 63 64 65 100 127 128 255 256 1000 4095 4096",
"-128 -1000 65535 65536 0x7FFFFFFF 0x80000000 0xFFFFFFFF -0x80000000 0x100000000",
"0x7FFFFFFFFFFFFFFF -0x8000000000000000 -0x7FFFFFFFFFFFFFFF 0x4000000000000000 0x123456789ABCDEF",
"65 66 67 90 58 97 48 13 10 32 27 36"};
F64 f64s[14]={0.0,-0.0,1.0,-1.0,0.5,1e300,-1e300,1e-300,3.25,-1234.5,9.3e18,1e10,640.0,-8.0};
#define LONGS 60
I64 long_lens[6]={150,260,300,1000,5000,70000};
U8 *LongStr(I64 v)
{//Long texts of ten kinds.
  I64 k=v%10,len=long_lens[v/10],i;
  U8 *b=CAlloc(len+64),*d=b;
  switch (k) {
    case 1: case 7: StrCpy(d,"C:/"); d+=3; break;
    case 6: StrCpy(d,"$$TX,\"T\",HTML=\""); d+=StrLen(d); break;
    case 8: StrCpy(d,"FI:C:/"); d+=6; break;
    case 9: *d++='"'; break;
  }
  for (i=d-b;i<len;i++)
    switch (k) {
      case 0: case 6: case 9: *d++='L'; break;
      case 1: case 8: if (i%31==30) *d++='/'; else *d++='L'; break;
      case 2: if (i%7==6) *d++=' '; else *d++='w'; break;
      case 3: if (i%5==4) *d++=','; else *d++='c'; break;
      case 4: *d++='1'+i%9; break;
      case 5: *d++='"'; break;
      case 7: *d++='P'; break;
    }
  if (k==6) StrCpy(d,"\"$$");
  if (k==1 || k==8) StrCpy(d,"/F.DD");
  if (k==9) *d++='"';
  return b;
}
class CArg {I64 kind,v;};
class CCall
{
  CHashFun *f;
  I64 n,vars,state;
  CArg a[ARGS_MAX];
};
U8 *kinds=DefineLstLoad("ST_CHAOS","num\0str\0rnd\0zero\0obj\0Fs\0victim\0dead\0gone\0f64\0");
CTask *victim=NULL,*dead=NULL;

//Never: they end TOSRUN or the test by what they are for, or write as far as they are told.
U8 *deny="DocHighlight RepInU8 RepInU16 RepInU32 RepInU64 Unmount HomeSet EdLite EdLiteFileLine Reboot SysHlt Dbg Panic Fault2 SysDbg G G2 S BptS B2 PutExcept _TASK_END_NOW _YIELD "
"HiMemCpy MemSet MemSetU16 MemSetU32 MemSetU64 MemCpy HostDrvMount HostScrnShot HostDrvUnused "
"BlkDevsRelease DrvsRelease DrvBlkDevDel DrvDel BlkDevDel DrvEnable DrvMap DrvMakeFreeSlot "
"_TASK_CONTEXT_RESTORE _TASK_CONTEXT_SAVE RESTORE_REGS SrvTaskCont UserTaskCont SysUntry SysTry throw Break "
"SwitchTask CallStkGrow Call Chaos ChaosCall CoreAPSethTask Core0StartMP MPHalt "
"SetRSP SetRBP SetFS SetGS SetFSBase SetGSBase SetMSR Ring3 ";

asm {
_CHAOS_CALL::
	PUSH	RBP
	MOV	RBP,RSP
	PUSH	RSI
	PUSH	RDI
	PUSH	R10
	PUSH	R11
	PUSH	R12
	PUSH	R13
	PUSH	R14
	PUSH	R15
	MOV	RCX,U64 SF_ARG2[RBP]
	MOV	RDX,U64 SF_ARG3[RBP]
@@05:	TEST	RCX,RCX
	JZ	@@10
	DEC	RCX
	PUSH	U64 [RDX+RCX*8]
	JMP	@@05
@@10:	MOV	RAX,U64 SF_ARG1[RBP]
	CALL	RAX
	LEA	RSP,U64 -64[RBP]
	POP	R15
	POP	R14
	POP	R13
	POP	R12
	POP	R11
	POP	R10
	POP	RDI
	POP	RSI
	POP	RBP
	RET1	24
}
_extern _CHAOS_CALL I64 ChaosCall(U8 *fun,I64 n,I64 *args);

Bool Denied(U8 *name)
{
  U8 *p=deny;
  I64 l=StrLen(name);
  while (p=StrFind(name,p)) {
    if ((p==deny || p[-1]==' ') && p[l]==' ') return TRUE;
    p+=l;
  }
  return FALSE;
}

//------------------------------------------------ choose a call
Bool Wanted(CHashFun *f)
{
#ifdef LONG_TEXT
  CMemberLst *m=f->member_lst_and_root;
  I64 i;
  for (i=0;i<f->arg_cnt && m;i++) {
    if (m->member_class->ptr_stars_cnt==1 && !StrCmp((m->member_class-1)->str,"U8")) return TRUE;
    m=m->next;
  }
  return FALSE;
#else
  return TRUE;
#endif
}
CHashFun **funs;
I64 funs_num=0;
I64 FunCmp(CHashFun **a,CHashFun **b) {return StrCmp((*a)->str,(*b)->str);}
U0 FunsGet()
{
  CHashTable *h=adam_task->hash_table;
  CHashFun *f;
  I64 i,pass;
  for (pass=0;pass<2;pass++) {
    funs_num=0;
    for (i=0;i<=h->mask;i++)
      for (f=h->body[i];f;f=f->next)
	if (f->type&HTT_FUN && !Bt(&f->flags,Cf_EXTERN) && f->exe_addr && !Bt(&f->flags,Ff_INTERNAL) &&
	      !Bt(&f->flags,Ff_INTERRUPT) && HashFind(f->str,h,HTT_FUN)==f && !Denied(f->str) && Wanted(f)) {
	  if (pass) funs[funs_num]=f;
	  funs_num++;
	}
    if (!pass) funs=MAlloc(funs_num*sizeof(CHashFun *));
  }
  QSort(funs,funs_num,sizeof(CHashFun *),&FunCmp);
}
I64 RInt()
{
  U8 *st;
  I64 i,n,k;
  i=RN(20);
  if (i<12) i=0; else if (i<16) i=3; else if (i<19) i=1; else i=2;
  st=ints[i];
  n=0;
  for (k=0;st[k];k++) if (st[k]==' ') n++;
  n=RN(n+1);
  while (n--) st=StrFirstOcc(st," ")+1;
  return Str2I64(st);
}
I64 Fn0() {return 0;}
I64 Fn1(I64) {return 0;}
I64 Fn2(I64,I64) {return 0;}
I64 Fn3(I64,I64,I64) {return 0;}
I64 Fn4(I64,I64,I64,I64) {return 0;}
U0 ArgPick(CArg *a,CHashClass *c,CHashFun *fun_ptr=NULL)
{
  I64 r=RN(100);
  if (fun_ptr) {//a pointer to a function
    a->kind=0;
    if (r<20) a->v=0;
    else if (r<30) a->v=0x5A5A5A5A5A5A5A5A;
    else if (r<40) a->v=0x123456789000;
    else switch (fun_ptr->arg_cnt) {
      case 0: a->v=&Fn0; break;
      case 1: a->v=&Fn1; break;
      case 2: a->v=&Fn2; break;
      case 3: a->v=&Fn3; break;
      case 4: a->v=&Fn4; break;
      default: a->v=0;
    }
    return;
  }
  if (!c->ptr_stars_cnt) {
    if (c->raw_type==RT_F64) {a->kind=9; a->v=RN(14);}
    else {a->kind=0; a->v=RInt;}
    return;
  }
#ifdef LONG_TEXT
  if (r>=15) r=r*2/5+60; //right objects, mostly
#endif
  if (r<15) {a->kind=0; a->v=0;}
  else if (r<20) {a->kind=0; a->v=RN(100)+1;}
  else if (r<24) {a->kind=0; a->v=0x5A5A5A5A5A5A5A5A;}
  else if (r<28) {a->kind=0; a->v=0x123456789000;}
  else if (r<34) {a->kind=2; a->v=R;}
  else if (r<40) {a->kind=3; a->v=0;}
  else if (!StrCmp((c-c->ptr_stars_cnt)->str,"CTask") && c->ptr_stars_cnt==1) {
    a->kind=5+RN(3); a->v=0;
  } else if (!StrCmp((c-c->ptr_stars_cnt)->str,"U8") && c->ptr_stars_cnt==1) {
    a->kind=1; a->v=RN(STRS);
#ifdef LONG_TEXT
    if (RN(4)) a->v=STRS+RN(LONGS);
#endif
  } else {a->kind=4; a->v=0;}
}
U0 CallPick(CCall *c)
{
  CMemberLst *m;
  I64 i;
  MemSet(c,0,sizeof(CCall));
  c->f=funs[RN(funs_num)];
  m=c->f->member_lst_and_root;
  for (i=0;i<c->f->arg_cnt && m && i<8;i++) {
    ArgPick(&c->a[c->n++],m->member_class,m->fun_ptr);
    m=m->next;
  }
  if (Bt(&c->f->flags,Ff_DOT_DOT_DOT)) {
    c->vars=RN(4);
    c->a[c->n].kind=0;
    c->a[c->n++].v=c->vars;
    for (i=0;i<c->vars;i++) {
      if (RN(2)) {c->a[c->n].kind=1; c->a[c->n].v=RN(STRS);}
      else {c->a[c->n].kind=0; c->a[c->n].v=RInt;}
      c->n++;
    }
  }
}
U0 CallPrint(CCall *c,U8 *buf)
{
  I64 i;
  CArg *a;
  CatPrint(buf,"%s(",c->f->str);
  for (i=0;i<c->n;i++) {
    a=&c->a[i];
    if (i) CatPrint(buf,",");
    if (a->kind==0) {
      if (-100000<=a->v<=100000) CatPrint(buf,"%d",a->v); else CatPrint(buf,"0x%X",a->v);
    } else if (a->kind==1) CatPrint(buf,"str%d",a->v);
    else if (a->kind==9) CatPrint(buf,"%9.3e",f64s[a->v]);
    else CatPrint(buf,"%z",a->kind,"ST_CHAOS");
  }
  CatPrint(buf,")");
}

//------------------------------------------------ do it
I64 ObjNew(CHashClass *c)
{//Something of the class that is right.
  U8 *n=(c-c->ptr_stars_cnt)->str,*b;
  I64 res=0,*p;
  if (c->ptr_stars_cnt>1) {p=CAlloc(4096); p[0]=StrNew("abc"); return p;}
  if (!StrCmp(n,"CDoc")) res=DocNew;
  else if (!StrCmp(n,"CDocEntry")) {res=DocNew; DocPrint(res,"$$LK,\"a\",A=\"FI:x\"$$text\n"); res=res(CDoc *)->head.next;}
  else if (!StrCmp(n,"CDC")) res=DCNew(64,64);
  else if (!StrCmp(n,"CHashTable")) res=HashTableNew(16);
  else if (!StrCmp(n,"CHash") || !StrCmp(n,"CHashClass") || !StrCmp(n,"CHashSrcSym")) res=HashFind("CTask",adam_task->hash_table,HTT_CLASS);
  else if (!StrCmp(n,"CHashFun")) res=HashFind("Print",adam_task->hash_table,HTT_FUN);
  else if (!StrCmp(n,"CCmpCtrl")) res=CmpCtrlNew(StrNew("1+2*x;"));
  else if (!StrCmp(n,"CFifoU8")) res=FifoU8New(16);
  else if (!StrCmp(n,"CFifoI64")) res=FifoI64New(16);
  else if (!StrCmp(n,"CHeapCtrl")) res=HeapCtrlInit(,Fs,sys_data_bp);
  else if (!StrCmp(n,"CDrv")) res=Let2Drv('B');
  else if (!StrCmp(n,"CBlkDev")) res=Let2BlkDev('B');
  else if (!StrCmp(n,"CDirEntry")) res=FilesFind("::/Doc/C*");
  else if (!StrCmp(n,"CCPU")) res=Gs;
  else if (!StrCmp(n,"CCtrl")) res=CtrlFindUnique(Fs,CTRLT_WIN_HSCROLL);
  else if (!StrCmp(n,"CJobCtrl")) res=&Fs->srv_ctrl;
  else if (!StrCmp(n,"CMenu")) res=MenuNew("File {Abort(,CH_SHIFT_ESC);Exit(,CH_ESC);}");
  else if (!StrCmp(n,"CQue")) {res=CAlloc(4096); QueInit(res);}
  else if (!StrCmp(n,"CSprite")) res=CAlloc(4096);
  else if (!StrCmp(n,"CPolyPt")) res=CAlloc(4096);
  else if (!StrCmp(n,"CMathODE")) res=ODENew(3);
  else {
    b=CAlloc(65536);
    b[0]=1;
    res=b;
  }
  return res;
}
I64 Make(CArg *a,CHashClass *c)
{
  U8 *b;
  I64 i,s;
  switch (a->kind) {
    case 0: return a->v;
    case 1:
      if (a->v>=STRS) return LongStr(a->v-STRS);
      b=CAlloc(65536);
      if (a->v==STRS-1) MemSet(b,'L',5000); else StrCpy(b,strs[a->v]);
      return b;
    case 2:
      b=MAlloc(65536);
      s=a->v;
      for (i=0;i<8192;i++) {s=s*6364136223846793005+1442695040888963407; b(I64 *)[i]=s;}
      return b;
    case 3: return CAlloc(65536);
    case 4: if (c) return ObjNew(c); return CAlloc(65536);
    case 5: return Fs;
    case 6: return victim;
    case 7: return dead;
    case 9: return f64s[a->v](I64);
  }
  return 0;
}
U0 CallTask(CCall *c)
{
  I64 args[ARGS_MAX],i;
  CMemberLst *m=c->f->member_lst_and_root;
  Fs->win_inhibit=WIG_USER_TASK_DFT;
  try {
    for (i=0;i<c->n;i++) {
      if (i<c->f->arg_cnt && m) {
	args[i]=Make(&c->a[i],m->member_class);
	m=m->next;
      } else args[i]=Make(&c->a[i],NULL);
    }
    c->state=1;
#ifdef FAILS
    Fs->user_data=0xFA11FA11<<32+1+RN(FAILS); //see HOOK in tests/nomem.py
#endif
    ChaosCall(c->f->exe_addr,c->n,args);
    Fs->user_data=0;
    c->state=2;
  } catch {
    Fs->catch_except=TRUE;
    Fs->user_data=0;
    c->state=3;
  }
}

U0 Dead(I64) {}
U0 Victim(I64) {while (TRUE) Sleep(100);}
U0 VictimChk()
{
  if (!TaskValidate(victim)) victim=Spawn(&Victim,NULL,"Victim");
}
I64 well;
U0 Healthy(I64)
{
  U8 *b=MAlloc(300),*st;
  MemSet(b,7,300);
  st=MStrPrint("%d-%s",42,"xy");
  if (!StrCmp(st,"42-xy") && ExePutS("40+2;\n")==42 && b[299]==7) {
    Free(b);
    Free(st);
    //its own file: DelTree("../../..") may have deleted all others.  A BlkWrite() can break the disk, but not for Fmt().
    Fmt('B',,FALSE,FSt_REDSEA);
    FileWrite("B:/h.TXT",st=StrNew("h"),2);
    Free(st);
    if (FileFind("B:/h.TXT")) well=1; else well=2;
  } else well=3;
}
Bool Health(U8 *what)
{
  F64 t0=tS;
  Bool res=TRUE;
  well=0;
  if (IsRaw) {"\nTROUBLE raw mode left on after %s\n",what; Raw(OFF); res=FALSE;}
  if (IsDbgMode) {"\nTROUBLE debug mode left on after %s\n",what; DbgMode(OFF); res=FALSE;}
  if (IsSingleUser) {"\nTROUBLE single user mode left on after %s\n",what; SingleUser(OFF); res=FALSE;}
  if (IsSilent) {Silent(OFF); "\nTROUBLE silent after %s\n",what; res=FALSE;}
  Spawn(&Healthy,NULL,"Healthy");
  while (!well && tS<t0+5) Sleep(1);
  if (well!=1) {"\nTROUBLE health %d after %s\n",well,what; res=FALSE;}
  if (!HostHeapOk(adam_task->data_heap)) {"\nTROUBLE Adam's data heap after %s\n",what; res=FALSE;}
  if (!HostHeapOk(adam_task->code_heap)) {"\nTROUBLE Adam's code heap after %s\n",what; res=FALSE;}
  return res;
}

//A task on CPU 2 ends a call that doesn't end: with Kill(), then as the user does, with <CTRL-ALT-x> and <CTRL-ALT-c>.
CTask *call_task=NULL;
I64 call_num,call_step,stuck=0;
F64 call_t0;
Bool CallOn()
{
  CTask *t=call_task;
  return t && TaskValidate(t) && t->task_num==call_num;
}
U0 WatchDog(I64)
{
  F64 dt;
  CTask *old;
  while (TRUE) {
    Sleep(20);
    if (!CallOn) goto wd_next;
    dt=tS-call_t0;
    if (dt>0.15 && call_step<1) {call_step=1; Kill(call_task,FALSE);}
    if (dt>0.8 && call_step<2) {
      call_step=2;
      old=sys_focus_task;
      sys_focus_task=call_task;
      LBts(sys_ctrl_alt_flags,CTRL_ALT_X);
    }
    if (dt>2.5 && call_step<3) {
      call_step=3;
      sys_focus_task=call_task;
      LBts(sys_ctrl_alt_flags,CTRL_ALT_C);
    }
    if (dt>4.5 && call_step<4) {
      call_step=4;
      sys_focus_task=call_task;
      LBts(sys_ctrl_alt_flags,CTRL_ALT_X);
    }
    if (dt>8 && call_step<5) {
      call_step=5;
      stuck=1;
    }
wd_next:
  }
}
CTask *dog=NULL;
I64 dog_num;
U0 DogChk()
{//a call can have written over it
  if (dog && TaskValidate(dog) && dog->task_num==dog_num) return;
  dog=Spawn(&WatchDog,NULL,"WatchDog",2,Fs);
  dog_num=dog->task_num;
}
U0 ChaosRun(I64 seed,I64 from,I64 cnt)
{
  CCall *c=CAlloc(sizeof(CCall));
  I64 i,cpu,steps[6],old_focus=sys_focus_task;
  U8 buf[1024],name[64];
  MemSet(steps,0,sizeof(steps));
  In("a\n0x4000\n\n");
  Mount;
  BreakLock;
  FunsGet;
  DirMk("::/Chaos/T");
  dead=Spawn(&Dead,NULL,"Dead");
  DogChk;
  "%d functions\n",funs_num;
  for (i=from;i<from+cnt;i++) {
    RSeed(seed*1000003+i);
    VictimChk;
    CallPick(c);
#ifdef CPU
    cpu=CPU;
#else
    cpu=RN(2);
#endif
    StrPrint(buf,"#%d@%d ",i,cpu);
    CallPrint(c,buf);
    FileWrite("::/Chaos/T/last.LOG",buf,StrLen(buf));
#ifdef SHOW
    "%s\n",buf;
#endif
    StrPrint(name,"C%d",i);
    call_step=0;
    call_t0=tS;
    call_task=NULL;
    call_task=Spawn(&CallTask,c,name,cpu);
    call_num=call_task->task_num;
    while (CallOn && !stuck) {DogChk; Sleep(1);}
    steps[call_step]++;
    if (stuck) {
      "\nTROUBLE can't be ended: %s\n",buf;
      break;
    }
    if (call_step>1 && !TaskValidate(Fs->next_task)) "\nTROUBLE queue\n";
    sys_focus_task=old_focus;
#ifdef SHOW
    "  used: data %dK code %dK, Adam's %dK %dK\n",sys_data_bp->used_u8s/1024,sys_code_bp->used_u8s/1024,
      adam_task->data_heap->used_u8s/1024,adam_task->code_heap->used_u8s/1024;
#endif
    if (!Health(buf)) break;
  }
  "\nEND %d calls, killed %d, by keys %d %d %d\n",i-from,steps[1],steps[2],steps[3],steps[4];
}
ChaosRun(SEED,FROM,CNT);
