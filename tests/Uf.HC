//test: Uf on a HolyC function and on a kernel (C) function, which keeps its TempleOS source link
//expect-re: &Twice\+0x0000
//expect: Code Size:
//expect: FL:C:/Kernel/KMathB.HC
//expect: dbg_info 0
//expect-re: &Clamp\+0x0000
//expect: done
I64 Twice(I64 n)
{
  return n*2;
}
Uf("Twice");
CHashFun *f=HashFind("Clamp",Fs->hash_table,HTT_FUN);
"%s\n",f->src_link;
"dbg_info %X\n",f->dbg_info;
Uf("Clamp");
"done\n";
