#include "::/Dif/Orc"
ODefs("MemberFind MemberMetaFind MemberMetaData MemberClassBaseFind OptClassFwd PrsKeyWord LexD2I32 LexD3I32 HashEntrySize HashEntrySize2 HashTableSize2 HashLstAdd HashDefineLstAdd HashPublic CFileNameTo");
OFile("::/Dif/ClassPart.HC");
I64 (*o_find)(U8 *s,CHashClass *c)=OFun("O_MemberFind"),(*o_meta)(U8 *s,CMemberLst *m)=OFun("O_MemberMetaFind"),(*o_data)(U8 *s,CMemberLst *m)=OFun("O_MemberMetaData"),(*o_base)(CHashClass *n,CHashClass *c)=OFun("O_MemberClassBaseFind");
I64 (*o_fwd)(CHashClass *c)=OFun("O_OptClassFwd"),(*o_key)(CCmpCtrl *cc)=OFun("O_PrsKeyWord"),(*o_d2)(CCmpCtrl *cc,CD2I32 *p)=OFun("O_LexD2I32"),(*o_d3)(CCmpCtrl *cc,CD3I32 *p)=OFun("O_LexD3I32");
I64 (*o_size)(CHash *h)=OFun("O_HashEntrySize"),(*o_size2)(CHash *h)=OFun("O_HashEntrySize2"),(*o_table)(CHashTable *t)=OFun("O_HashTableSize2");
I64 (*o_lst)(U8 *l,I64 ty,CHashTable *t)=OFun("O_HashLstAdd"),(*o_def)(U8 *d,I64 ty,CHashTable *t)=OFun("O_HashDefineLstAdd"),(*o_pub)(U8 *s,I64 m,Bool v)=OFun("O_HashPublic"),(*o_name)(U8 *d,U8 *s)=OFun("O_CFileNameTo");
extern Bool CFileNameTo(U8 *dst,U8 *src);
U0 Two(U8 *what,U8 *a,I64 x,I64 y) {all_num++; if (x!=y && Bad(what)) {Esc(a); ": %X instead of %X\n",x,y;}}
class CDifA {I64 zeta my 1 other "text",alpha; U8 mid[8] my 3;};
class CDifB:CDifA {CDifA *in; CTask *t; I64 alpha2 my -1; CDate d;};
U0 TClass()
{
  CHashTable *t; CHashClass *c,*last=NULL; CMemberLst *m; I64 i; U8 st[64];
  Part("classes");
  for (t=Fs->hash_table;t;t=t->next)
    for (i=0;i<=t->mask;i++)
      for (c=t->body[i];c;c=c->next) {
	if (!(c->type&(HTT_CLASS|HTT_INTERNAL_TYPE|HTT_FUN))) goto next;
	if (!(c->type&HTT_FUN)) Two("OptClassFwd",c->str,OptClassFwd(c),(*o_fwd)(c));
	if (last) Two("MemberClassBaseFind",c->str,MemberClassBaseFind(last,c),(*o_base)(last,c));
	for (m=c->member_lst_and_root;m;m=m->next) {
	  Two("MemberFind",m->str,MemberFind(m->str,c),(*o_find)(m->str,c));
	  StrCpy(st,m->str); st[RN(StrLen(st)+1)]=RN(26)+'a'; st[StrLen(m->str)]=0;
	  Two("MemberFind changed",st,MemberFind(st,c),(*o_find)(st,c));
	  Two("MemberClassBaseFind member",m->str,MemberClassBaseFind(m->member_class_base,c),(*o_base)(m->member_class_base,c));
	  Two("MemberMetaFind",m->str,MemberMetaFind("my",m),(*o_meta)("my",m));
	  Two("MemberMetaFind other",m->str,MemberMetaFind("other",m),(*o_meta)("other",m));
	  Two("MemberMetaData",m->str,MemberMetaData("my",m),(*o_data)("my",m));
	  Two("MemberMetaData format",m->str,MemberMetaData("format",m),(*o_data)("format",m));
	}
	if (!RN(4)) last=c;
next:
      }
}
U0 TSize()
{
  CHashTable *t; CHashSrcSym *h; I64 i;
  Part("sizes");
  for (t=Fs->hash_table;t;t=t->next) {
    Two("HashTableSize2","table",HashTableSize2(t),(*o_table)(t));
    for (i=0;i<=t->mask;i++)
      for (h=t->body[i];h;h=h->next) {
	if (!(h->type&HTT_MODULE)) Two("HashEntrySize",h->str,HashEntrySize(h),(*o_size)(h));
	Two("HashEntrySize2",h->str,HashEntrySize2(h),(*o_size2)(h));
      }
  }
}
I64 Lx(U8 *st,I64 k,CD3I32 *p)
{//what comes out, or the exception
  CCmpCtrl *cc=CmpCtrlNew(StrNew(st)); I64 r=0;
  p->x=p->y=p->z=0;
  QueIns(cc,Fs->last_cc);
  try {
    Lex(cc);
    switch (k) {
      case 0: r=LexD2I32(cc,p)==p; break;
      case 1: r=(*o_d2)(cc,p)==p; break;
      case 2: r=LexD3I32(cc,p)==p; break;
      case 3: r=(*o_d3)(cc,p)==p; break;
      case 4: do r=r*31+PrsKeyWord(cc); while (Lex(cc)); break;
      case 5: do r=r*31+(*o_key)(cc); while (Lex(cc)); break;
    }
    r=r<<16+cc->token;
  } catch {r=Fs->except_ch; Fs->catch_except=TRUE;}
  QueRem(cc);
  CmpCtrlDel(cc);
  return r;
}
U0 TLex()
{
  I64 k,i,j; U8 st[512],*p; CD3I32 a,b;
  Part("lexing");
  for (k=0;k<3000;k++) {
    p=st; *p=0; j=RN(2)*2; i=RN(3)+1; if (RN(4)) i=2+j/2;
    CatPrint(st,"(%d",RAny>>33); while (--i) CatPrint(st,"%s%d+%d*2",",",RN(1000),RN(50)-25);
    CatPrint(st,")"); if (!RN(12)) st[RN(StrLen(st))]=LstSub(RN(5),"(\0)\0,\0;\0x\0")(U8 *)[0]; CatPrint(st," rest");
    DocBottom; Silent; i=Lx(st,j,&a); j=Lx(st,j+1,&b); Silent(OFF);
    Two("LexD",st,i,j); Two("LexD x",st,a.x,b.x); Two("LexD y",st,a.y,b.y); Two("LexD z",st,a.z,b.z);
  }
  for (k=0;k<3000;k++) {
    *st=0; for (i=RN(8)+1;i;i--) CatPrint(st,"%s ",LstSub(RN(20),"if\0else\0for\0while\0class\0union\0lock\0try\0catch\0return\0foo\0U8\0;\012\0sizeof\0offset\0reg\0noreg\0start\0no_warn\0"));
    Two("PrsKeyWord",st,Lx(st,4,&a),Lx(st,5,&b));
  }
}
I64 TabSum(CHashTable *t)
{
  I64 i,r=0; CHashGeneric *h;
  for (i=0;i<=t->mask;i++) for (h=t->body[i];h;h=h->next) r=r*31+HashStr(h->str)+h->type*7+h->user_data0*1001;
  return r;
}
U0 TLst()
{
  I64 k,ty; U8 l[1024],d[256],e[256],*n; CHashTable *a,*b; CHashGeneric *h;
  Part("lists");
  for (k=0;k<4000;k++) {
    a=HashTableNew(16); b=HashTableNew(16); ty=HTT_KEYWORD; if (RN(2)) ty=HTT_ASM_KEYWORD; MemSet(l,0,1024); RLst(l,"abC_1",6,RN(12));
    Two("HashLstAdd",l,HashLstAdd(l,ty,a),(*o_lst)(l,ty,b)); Two("HashLstAdd table",l,TabSum(a),TabSum(b));
    n=LstSub(RN(4),"ST_DAYS_OF_WEEK\0ST_MONTHS\0ST_NO_SUCH\0ST_COLORS\0");
    Two("HashDefineLstAdd",n,HashDefineLstAdd(n,ty,a),(*o_def)(n,ty,b)); Two("HashDefineLstAdd table",n,TabSum(a),TabSum(b));
    n=LstSub(RN(4),"CDifA\0Two\0CNoSuch\0TLst\0"); ty=RN(2);
    HashPublic(n,HTG_ALL,!ty); h=HashPublic(n,HTG_ALL,ty); if (h) l[0]=Bt(&h->type,HTf_PUBLIC);
    Two("HashPublic",n,h,(*o_pub)(n,HTG_ALL,ty)); if (h) Two("HashPublic flag",n,l[0],Bt(&h->type,HTf_PUBLIC));
    MemSet(d,'x',256); MemSet(e,'x',256); RStr(l,"abcZ.019_ */:~-",RN(50)+1);
    Two("CFileNameTo",l,CFileNameTo(d,l),(*o_name)(e,l)); Two("CFileNameTo text",l,MemCmp(d,e,256),0);
    HashTableDel(a); HashTableDel(b);
  }
}
TClass; TSize; TLex; TLst;
Sum;
