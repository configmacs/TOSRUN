//test: TempleOS's kernel and compiler symbols are named, with source links; a program can still use their names
//expect-re: ^KMain FL:C:/Kernel/KMain\.HC\.Z,[0-9]+$
//expect-re: ^PrsStmt FL:C:/Compiler/PrsStmt\.HC\.Z,[0-9]+$
//expect: own 5
//expect: none
CHashSrcSym *h;
h=HashFind("KMain",Fs->hash_table,HTG_SRC_SYM);
"%s %s\n",h->str,h->src_link;
h=HashFind("PrsStmt",Fs->hash_table,HTG_SRC_SYM);
"%s %s\n",h->str,h->src_link;
I64 TaskDel(I64 a) {return a+2;}
"own %d\n",TaskDel(3);
if (!HashFind("JOB_DONE",Fs->hash_table,HTG_ALL)) "none\n"; //a kernel-private #define
