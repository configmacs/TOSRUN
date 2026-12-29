U0 OMask()
{//TOSRUN's own functions don't say that they change R8 and R9.
  CHashTable *t=Fs->hash_table; I64 i; CHashFun *f;
  while (t) {
    for (i=0;i<=t->mask;i++) {
      f=t->body[i];
      while (f) {
	if (f->type&HTT_FUN) f->clobbered_reg_mask|=REGG_CLOBBERED|REGG_STK_TMP;
	f=f->next;
      }
    }
    t=t->next;
  }
}
OMask;
//The original's compiler with an environment of its own: OPut(st), OFile(name).
CHashTable *o_hash=HashTableNew(1024),*o_old=Fs->hash_table;
o_hash->next=cmp.asm_hash;
cmp.asm_hash->next=o_old;
I64 OPut(U8 *st)
{
  I64 res;
  CHashTable *old=Fs->hash_table;
  Fs->hash_table=o_hash;
  res=ExePutS(st);
  Fs->hash_table=old;
  return res;
}
I64 OFile(U8 *name)
{
  I64 res;
  U8 *st=MStrPrint("#include \"%s\";",name);
  res=OPut(st);
  Free(st);
  return res;
}
