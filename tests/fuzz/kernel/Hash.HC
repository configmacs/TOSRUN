#include "::/Dif/Orc"
ODefs("SYS_HASH_BUCKET_FIND SYS_HASH_FIND SYS_HASH_FIND1 SYS_HASH_SINGLE_TABLE_FIND SYS_HASH_SINGLE_TABLE_FIND1 SYS_HASH_STR _HASH_ADD _HASH_ADD_AFTER _HASH_BUCKET_FIND _HASH_FIND _HASH_REM_DEL _HASH_SINGLE_TABLE_FIND _HASH_STR");
ODefs("HashStr HashFind HashSingleTableFind HashBucketFind HashAdd HashAddAfter HashRemDel HashTypeNum HashVal HashTableNew HashDel HashTableDel HashTablePurge HashGenericAdd");
OFile("::/Dif/HashPart.HC");

I64 (*o_str)(U8 *s)=OFun("O_HashStr"); CHash *(*o_find)(U8 *s,CHashTable *t,I64 m,I64 i)=OFun("O_HashFind"),*(*o_single)(U8 *s,CHashTable *t,I64 m,I64 i)=OFun("O_HashSingleTableFind"),**(*o_bucket)(U8 *s,CHashTable *t)=OFun("O_HashBucketFind");
U0 (*o_add)(CHash *h,CHashTable *t)=OFun("O_HashAdd"); I64 (*o_rem)(CHash *h,CHashTable *t,I64 i)=OFun("O_HashRemDel"),(*o_purge)(CHashTable *t)=OFun("O_HashTablePurge"),(*o_val)(CHash *h)=OFun("O_HashVal"),(*o_num)(CHash *h)=OFun("O_HashTypeNum");
U0 Two(U8 *what,U8 *a,I64 x,I64 y,I64 fl=0) {all_num++; if (x!=y && Bad(what)) {Esc(a); " %d: %X instead of %X\n",fl,x,y;}}
#define ID_AT (sizeof(CHashSrcSym)+64)
I64 Id(U8 *h) {h+=ID_AT; if (h!=ID_AT) return *h(I64 *); return 0;}
U0 Same(CHashTable *a,CHashTable *b) {
  I64 i; CHashGeneric *x,*y;
  for (i=0;i<=a->mask;i++) {
    x=a->body[i]; y=b->body[i];
    while (x && y) {Two("entry",x->str,Id(x),Id(y),i); Two("use_cnt",x->str,x->use_cnt,y->use_cnt,i); Two("type",x->str,x->type,y->type,i); x=x->next; y=y->next;}
    Two("length",NULL,x!=NULL,y!=NULL,i);
  }
}
U0 THash() {
  I64 k,r,i,j,m,id=0,ty; U8 st[64]; CHashTable *a[2],*b[2]; CHashGeneric *x,*y;
  Part("strings");
  for (k=0;k<100000;k++) {RStr(st,"abcxyzABC_@019",40); Two("HashStr",st,HashStr(st),(*o_str)(st));}
  Part("tables");
  for (r=0;r<60;r++) {
    for (i=0;i<2;i++) {j=1<<RN(5); a[i]=HashTableNew(j); b[i]=HashTableNew(j);}
    a[0]->next=a[1]; b[0]->next=b[1];
    for (k=0;k<1500;k++) {
      RStr(st,"abC",3); i=RN(2); m=LstSub(0,"")(I64)&0; if (RN(2)) m=1<<RN(23); else m=RAny; j=RN(4); if (RN(3)) j=1;
      switch (RN(8)) {
        case 0:
          ty=1<<LstMatch("x","x\0")+(1<<RN(22)); ty=1<<RN(22); if (!RN(3)) ty|=HTF_PUBLIC; if (!RN(6)) ty|=HTF_PRIVATE;
          if (ty&(HTG_SRC_SYM|HTT_FILE|HTT_DICT_WORD)) ty=HTT_WORD;
          if (!RN(4)) ty=HTT_EXPORT_SYS_SYM;
          x=CAlloc(sizeof(CHashSrcSym)+256); x->str=StrNew(st); x->type=ty; *(x(U8 *)+ID_AT)(I64 *)=++id; if (ty&HTG_SRC_SYM) x(CHashExport *)->val=RN(100); else x->user_data0=RN(100);
          y=MAllocIdent(x); y->str=StrNew(st);
          HashAdd(x,a[i]); (*o_add)(y,b[i]); break;
        case 1: x=HashSingleTableFind(st,a[i],m,j); y=(*o_single)(st,b[i],m,j); Two("HashSingleTableFind",st,Id(x),Id(y),j);
          if (x && y) {j=RN(3); Two("HashRemDel",st,HashRemDel(x,a[i],j),(*o_rem)(y,b[i],j),j);} break;
        case 2: Two("bucket",st,HashBucketFind(st,a[i])-a[i]->body,(*o_bucket)(st,b[i])-b[i]->body); break;
        case 3: Two("HashSingleTableFind",st,Id(HashSingleTableFind(st,a[i],m,j)),Id((*o_single)(st,b[i],m,j)),j); break;
        default: x=HashFind(st,a[i],m,j); y=(*o_find)(st,b[i],m,j); Two("HashFind",st,Id(x),Id(y),j); Two("HashTypeNum",st,HashTypeNum(x),(*o_num)(y),j);
          if (x && y && !(x->type&(HTG_SRC_SYM))) {if (HashVal(x)==x) Two("HashVal",st,(*o_val)(y)==y,TRUE); else Two("HashVal",st,HashVal(x),(*o_val)(y));}
      }
    }
    for (i=0;i<2;i++) {Same(a[i],b[i]); Two("purge",NULL,HashTablePurge(a[i]),(*o_purge)(b[i])); Same(a[i],b[i]); a[i]->next=b[i]->next=NULL; HashTableDel(a[i]); HashTableDel(b[i]);}
  }
}
RSeed(5); THash; Sum;
