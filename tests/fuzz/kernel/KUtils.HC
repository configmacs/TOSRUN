#include "::/Dif/Orc"
ODefs("_MEMSET _MEMSET_U16 _MEMSET_U32 _MEMSET_I64 _MEMCPY _MEMCMP _BEQU _LBEQU _CLAMP_I64 _CLAMP_U64 _CALL _BIT_FIELD_OR_U32 _BIT_FIELD_EXT_U32 _XCHG_I64 _XCHG_U32 _XCHG_U16 _XCHG_U8 _LXCHG_I64 _LXCHG_U32 _LXCHG_U16 _LXCHG_U8 _REP_IN_U32 _REP_IN_U16 _REP_IN_U8 _REP_OUT_U32 _REP_OUT_U16 _REP_OUT_U8 _CPUID _CALL_IND _CALLEXTNUM _CALLEXTSTR SET_GS_BASE SET_FS_BASE _RET _SET_MSR _SYS_HLT");
ODefs("LinkedLstDel LinkedLstCopy LinkedLstCnt LinkedLstSize QueDel QueCopy QueCnt QueSize QueVectU8New QueVectU8Put QueVectU8Del QueVectU8Get FifoU8New FifoU8Del FifoU8Ins FifoU8Rem FifoU8Peek FifoU8Flush FifoU8Cnt FifoI64New FifoI64Del FifoI64Ins FifoI64Rem FifoI64Peek FifoI64Flush FifoI64Cnt");
OFile("::/Kernel/KUtils"); OFile("::/Kernel/KDataTypes");
U8 *OLab(U8 *name) {CHashExport *e=HashFind(name,o_hash,HTT_EXPORT_SYS_SYM); if (!e || !e->val) {"no label %s\n",name; throw('OLab');} return e->val;}
U8 am[4400],bm[4400];
U0 Fill() {I64 i,*a=am,*b=bm; for (i=0;i<550;i++) a[i]=b[i]=R64;}
U0 Same(U8 *what,I64 r1,I64 r2,I64 x,I64 y,I64 z) {//Returned addresses are compared as offsets
  all_num++;
  if (r1!=r2 && Bad(what)) "%d,%d,%d returns %X instead of %X\n",x,y,z,r1,r2;
  if (MemCmp(am,bm,4400) && Bad(what)) "%d,%d,%d leaves other bytes\n",x,y,z;
}
U0 TMem() {
  I64 k,d,s,n,v,w; U8 what[64];
  I64 (*o_set8)(U8 *d,I64 v,I64 n)=OLab("_O_MEMSET"),(*o_set16)(U8 *d,I64 v,I64 n)=OLab("_O_MEMSET_U16"),(*o_set32)(U8 *d,I64 v,I64 n)=OLab("_O_MEMSET_U32"),(*o_set64)(U8 *d,I64 v,I64 n)=OLab("_O_MEMSET_I64");
  I64 (*o_cpy)(U8 *d,U8 *s,I64 n)=OLab("_O_MEMCPY"),(*o_cmp)(U8 *d,U8 *s,I64 n)=OLab("_O_MEMCMP");
  Part("memory"); Fill;
  for (k=0;k<60000;k++) {
    if (!RN(100)) Fill;
    n=RN(80); if (!RN(6)) n=RN(1000); if (!RN(6)) n=RN(16)*8;
    d=RN(300)+20; s=RN(300)+20; if (RN(2)) s=d+RN(70)-35; if (s<0) s=0; v=RAny;
    switch (RN(6)) {
      case 0: Same("MemSet",MemSet(am+d,v,n)-am,(*o_set8)(bm+d,v,n)-bm,d,v,n); break;
      case 1: n&=0xFF; Same("MemSetU16",MemSetU16(am+d,v,n)(U8 *)-am,(*o_set16)(bm+d,v,n)-bm,d,v,n); break;
      case 2: n&=0xFF; Same("MemSetU32",MemSetU32(am+d,v,n)(U8 *)-am,(*o_set32)(bm+d,v,n)-bm,d,v,n); break;
      case 3: n&=0xFF; Same("MemSetI64",MemSetI64(am+d,v,n)(U8 *)-am,(*o_set64)(bm+d,v,n)-bm,d,v,n); break;
      case 4: if (!RN(9)) n*=2; Same("MemCpy",MemCpy(am+d,am+s,n)-am,(*o_cpy)(bm+d,bm+s,n)-bm,d,s,n); break;
      case 5:
	if (RN(3)) {MemCpy(am+d,am+s,n); MemCpy(bm+d,bm+s,n); if (n && RN(3)) {w=d+RN(n); am[w]=v; bm[w]=v;}}
	Same("MemCmp",MemCmp(am+d,am+s,n),(*o_cmp)(bm+d,bm+s,n),d,s,n); break;
    }
  }
}
U0 TBits() {
  I64 k,b,x,y,z,v,w;
  I64 (*o_bequ)(U8 *p,I64 b,I64 v)=OLab("_O_BEQU"),(*o_lbequ)(U8 *p,I64 b,I64 v)=OLab("_O_LBEQU"),(*o_ci)(I64 a,I64 b,I64 c)=OLab("_O_CLAMP_I64"),(*o_cu)(I64 a,I64 b,I64 c)=OLab("_O_CLAMP_U64");
  I64 (*o_bfo)(U8 *p,I64 b,I64 v)=OLab("_O_BIT_FIELD_OR_U32"),(*o_bfe)(U8 *p,I64 b,I64 v)=OLab("_O_BIT_FIELD_EXT_U32");
  I64 (*o_x64)(U8 *p,I64 v)=OLab("_O_XCHG_I64"),(*o_x32)(U8 *p,I64 v)=OLab("_O_XCHG_U32"),(*o_x16)(U8 *p,I64 v)=OLab("_O_XCHG_U16"),(*o_x8)(U8 *p,I64 v)=OLab("_O_XCHG_U8");
  I64 (*o_lx64)(U8 *p,I64 v)=OLab("_O_LXCHG_I64"),(*o_lx32)(U8 *p,I64 v)=OLab("_O_LXCHG_U32"),(*o_lx16)(U8 *p,I64 v)=OLab("_O_LXCHG_U16"),(*o_lx8)(U8 *p,I64 v)=OLab("_O_LXCHG_U8");
  Part("bits"); Fill;
  for (k=0;k<100000;k++) {
    if (!RN(100)) Fill;
    x=RAny; y=RAny; z=RAny; b=RN(4000); v=RN(3)-1;
    switch (RN(17)) {
      case 0: Same("BEqu",BEqu(am+2000,b-2000,v),(*o_bequ)(bm+2000,b-2000,v),b,v,0); break;
      case 1: Same("LBEqu",LBEqu(am+2000,b-2000,v),(*o_lbequ)(bm+2000,b-2000,v),b,v,0); break;
      case 2: Same("ClampI64",ClampI64(x,y,z),(*o_ci)(x,y,z),x,y,z); break;
      case 3: Same("ClampU64",ClampU64(x,y,z),(*o_cu)(x,y,z),x,y,z); break;
      case 4: BFieldOrU32(am,b,x); (*o_bfo)(bm,b,x); Same("BitFieldOrU32",0,0,b,x,0); break;
      case 5: v=RN(33); Same("BitFieldExtU32",BFieldExtU32(am,b,v),(*o_bfe)(bm,b,v),b,v,0); break;
      case 6: v=RN(70); Same("BitFieldExtU32 wide",BFieldExtU32(am,b,v),(*o_bfe)(bm,b,v),b,v,0); break;
      case 7: Same("XchgI64",XchgI64(am+b,x),(*o_x64)(bm+b,x),b,x,0); break;
      case 8: Same("XchgU32",XchgU32(am+b,x),(*o_x32)(bm+b,x),b,x,0); break;
      case 9: Same("XchgU16",XchgU16(am+b,x),(*o_x16)(bm+b,x),b,x,0); break;
      case 10: Same("XchgU8",XchgU8(am+b,x),(*o_x8)(bm+b,x),b,x,0); break;
      case 11: Same("LXchgI64",LXchgI64(am+b,x),(*o_lx64)(bm+b,x),b,x,0); break;
      case 12: Same("LXchgU32",LXchgU32(am+b,x),(*o_lx32)(bm+b,x),b,x,0); break;
      case 13: Same("LXchgU16",LXchgU16(am+b,x),(*o_lx16)(bm+b,x),b,x,0); break;
      case 14: Same("LXchgU8",LXchgU8(am+b,x),(*o_lx8)(bm+b,x),b,x,0); break;
      case 15: if (y>z) SwapI64(&y,&z); Same("ClampI64",ClampI64(x,y,z),(*o_ci)(x,y,z),x,y,z); break;
      case 16: if (y(U64)>z(U64)) SwapI64(&y,&z); Same("ClampU64",ClampU64(x,y,z),(*o_cu)(x,y,z),x,y,z); break;
    }
  }
}
OPut("U16 O_EndianU16(U16 d) {I64 res=0;res.u8[1]=d.u8[0];res.u8[0]=d.u8[1];return res;}
U32 O_EndianU32(U32 d) {I64 res=0;res.u8[3]=d.u8[0];res.u8[2]=d.u8[1];res.u8[1]=d.u8[2];res.u8[0]=d.u8[3];return res;}
I64 O_EndianI64(I64 d) {U64 res;res.u8[7]=d.u8[0];res.u8[6]=d.u8[1];res.u8[5]=d.u8[2];res.u8[4]=d.u8[3];res.u8[3]=d.u8[4];res.u8[2]=d.u8[5];res.u8[1]=d.u8[6];res.u8[0]=d.u8[7];return res;}
I64 O_BCnt(I64 d) {I64 res=0,i;for (i=0;i<8;i++) res+=set_bits_table[d.u8[i]];return res;}");
U0 TEnd() {
  I64 k,x; I64 (*e16)(I64 v)=OFun("O_EndianU16"),(*e32)(I64 v)=OFun("O_EndianU32"),(*e64)(I64 v)=OFun("O_EndianI64"),(*bc)(I64 v)=OFun("O_BCnt");
  Part("endian");
  for (k=0;k<20000;k++) {
    x=RAny;
    Same("EndianU16",EndianU16(x),(*e16)(x),x,0,0); Same("EndianU32",EndianU32(x),(*e32)(x),x,0,0); Same("EndianI64",EndianI64(x),(*e64)(x),x,0,0); Same("BCnt",BCnt(x),(*bc)(x),x,0,0);
  }
}
U0 TFifo() {
  I64 k,i,n,a,b,x,y; CFifoU8 *f1,*f2; CFifoI64 *g1,*g2; U8 c1,c2;
  CFifoU8 *(*n8)(I64 n,CTask *t)=OFun("O_FifoU8New"); I64 (*i8)(CFifoU8 *f,I64 b)=OFun("O_FifoU8Ins"),(*r8)(CFifoU8 *f,U8 *b)=OFun("O_FifoU8Rem"),(*p8)(CFifoU8 *f,U8 *b)=OFun("O_FifoU8Peek"),(*fl8)(CFifoU8 *f)=OFun("O_FifoU8Flush"),(*c8)(CFifoU8 *f)=OFun("O_FifoU8Cnt"),(*d8)(CFifoU8 *f)=OFun("O_FifoU8Del");
  CFifoI64 *(*n64)(I64 n,CTask *t)=OFun("O_FifoI64New"); I64 (*i64)(CFifoI64 *f,I64 b)=OFun("O_FifoI64Ins"),(*r64)(CFifoI64 *f,I64 *b)=OFun("O_FifoI64Rem"),(*p64)(CFifoI64 *f,I64 *b)=OFun("O_FifoI64Peek"),(*fl64)(CFifoI64 *f)=OFun("O_FifoI64Flush"),(*c64)(CFifoI64 *f)=OFun("O_FifoI64Cnt"),(*d64)(CFifoI64 *f)=OFun("O_FifoI64Del");
  Part("fifo");
  for (k=0;k<400;k++) {
    n=1<<RN(7); f1=FifoU8New(n); f2=(*n8)(n,NULL); g1=FifoI64New(n); g2=(*n64)(n,NULL);
    for (i=0;i<200;i++) {
      a=RAny; c1=c2=77; x=y=78;
      switch (RN(8)) {
	case 0...3: Same("FifoU8Ins",FifoU8Ins(f1,a),(*i8)(f2,a),n,i,a); Same("FifoI64Ins",FifoI64Ins(g1,a),(*i64)(g2,a),n,i,a); break;
	case 4: case 5: Same("FifoU8Rem",FifoU8Rem(f1,&c1),(*r8)(f2,&c2),n,i,0); Same("FifoU8Rem ch",c1,c2,n,i,0); Same("FifoI64Rem",FifoI64Rem(g1,&x),(*r64)(g2,&y),n,i,0); Same("FifoI64Rem val",x,y,n,i,0); break;
	case 6: Same("FifoU8Peek",FifoU8Peek(f1,&c1),(*p8)(f2,&c2),n,i,0); Same("FifoU8Peek ch",c1,c2,n,i,0); Same("FifoI64Peek",FifoI64Peek(g1,&x),(*p64)(g2,&y),n,i,0); Same("FifoI64Peek val",x,y,n,i,0); break;
	case 7: if (!RN(6)) {FifoU8Flush(f1); (*fl8)(f2); FifoI64Flush(g1); (*fl64)(g2);} break;
      }
      Same("FifoU8Cnt",FifoU8Cnt(f1),(*c8)(f2),n,i,0); Same("FifoI64Cnt",FifoI64Cnt(g1),(*c64)(g2),n,i,0);
      Same("fifo ptrs",f1->in_ptr<<32+f1->out_ptr,f2->in_ptr<<32+f2->out_ptr,n,i,0); Same("mask",f1->mask,f2->mask,n,i,0);
    }
    if (k&1) {FifoU8Del(f2); (*d8)(f1); FifoI64Del(g2); (*d64)(g1);} else {FifoU8Del(f1); (*d8)(f2); FifoI64Del(g1); (*d64)(g2);}
  }
}
class CQ:CQue {I64 v;};
U0 TQue() {
  I64 k,i,j,n,m; CQ h1,h2,*q,*r1,*r2,*l=NULL,*l1,*l2; CQueVectU8 *v1,*v2;
  I64 (*cnt)(CQue *h)=OFun("O_QueCnt"),(*size)(CQue *h)=OFun("O_QueSize"),(*del)(CQue *h,I64 rem)=OFun("O_QueDel"); CQ *(*copy)(CQue *h,CTask *t)=OFun("O_QueCopy");
  I64 (*lcnt)(U8 *l)=OFun("O_LinkedLstCnt"),(*lsize)(U8 *l)=OFun("O_LinkedLstSize"),(*ldel)(U8 *l)=OFun("O_LinkedLstDel"); CQ *(*lcopy)(U8 *l,CTask *t)=OFun("O_LinkedLstCopy");
  CQueVectU8 *(*vnew)(I64 m)=OFun("O_QueVectU8New"); U0 (*vput)(CQueVectU8 *v,I64 i,I64 c)=OFun("O_QueVectU8Put"); I64 (*vget)(CQueVectU8 *v,I64 i)=OFun("O_QueVectU8Get"); U0 (*vdel)(CQueVectU8 *v)=OFun("O_QueVectU8Del");
  Part("queues");
  for (k=0;k<2000;k++) {
    QueInit(&h1); h1.v=5; n=RN(12); l=NULL;
    q=MAlloc(sizeof(CQ)); q->v=99; QueInit(q); //a head of its own, on the heap
    for (i=0;i<n;i++) {r1=MAlloc(sizeof(CQ)+RN(100)); r1->v=i; QueIns(r1,q->last); r1=MAlloc(sizeof(CQ)+RN(100)); r1->v=i; r1->next=l; l=r1;}
    Same("QueCnt",QueCnt(q),(*cnt)(q),n,0,0); Same("QueSize",QueSize(q),(*size)(q),n,0,0);
    Same("LinkedLstCnt",LinkedLstCnt(l),(*lcnt)(l),n,0,0); Same("LinkedLstSize",LinkedLstSize(l),(*lsize)(l),n,0,0);
    r1=QueCopy(q); r2=(*copy)(q,NULL); Same("QueCopy",r1->v,r2->v,n,0,0); Same("QueCopy size",QueSize(r1),QueSize(r2),n,0,0); Same("QueCopy cnt",QueCnt(r1),n,n,0,0);
    l1=LinkedLstCopy(l); l2=(*lcopy)(l,NULL); Same("LinkedLstCopy size",LinkedLstSize(l1),LinkedLstSize(l2),n,0,0); Same("LinkedLstCopy cnt",LinkedLstCnt(l1),n,n,0,0);
    h1.next=r1->next; h2.next=r2->next;
    for (i=0;i<n;i++) {Same("QueCopy v",h1.next(CQ *)->v,h2.next(CQ *)->v,n,i,0); h1.next=h1.next->next; h2.next=h2.next->next;}
    QueDel(r1,TRUE); (*del)(r2,TRUE); Same("QueDel",QueCnt(r1),QueCnt(r2),n,0,0); Free(r1); Free(r2); QueDel(q); Free(q);
    LinkedLstDel(l1); (*ldel)(l2); LinkedLstDel(l); LinkedLstDel(NULL); (*ldel)(NULL);
  }
  for (k=0;k<60;k++) {
    m=RN(20000)-10000; if (RN(2)) m=0; v1=QueVectU8New(m); v2=(*vnew)(m);
    for (i=0;i<200;i++) {
      j=m+RN(6000)-20; n=RN(256);
      if (RN(3)) {if (RN(4)) j=m+v1->total_cnt; QueVectU8Put(v1,j,n); (*vput)(v2,j,n);}
      j=m+RN(6000)-20; Same("QueVectU8Get",QueVectU8Get(v1,j),(*vget)(v2,j),m,j,0);
      Same("QueVectU8 cnt",v1->total_cnt,v2->total_cnt,m,j,0);
    }
    for (j=0;j<v1->total_cnt;j++) Same("QueVectU8Get all",QueVectU8Get(v1,j+m),(*vget)(v2,j+m),m,j,0);
    Same("QueVectU8 nodes",QueCnt(v1),QueCnt(v2),m,0,0);
    if (k&1) {QueVectU8Del(v2); (*vdel)(v1);} else {QueVectU8Del(v1); (*vdel)(v2);}
  }
  QueVectU8Del(NULL); (*vdel)(NULL);
}
RSeed(6); TMem; TBits; TEnd; TFifo; TQue; Sum;
