//test: a function's debug info: an address for each line with code
//expect: min=6 max=13
//expect-re: ^8: [0-9A-F]+$
//expect-re: ^11: [0-9A-F]+$
//expect: line of start=6
U0 Sample(I64 a, I64 *p)
{
  I64 i,j=a;
  for (i=0;i<a;i++)
    j+=p[i]*3;
  *p=j;
}
CHashFun *f=HashFind("Sample",Fs->hash_table,HTT_FUN);
CDbgInfo *d=f->dbg_info;
I64 i;
if (d) {
  "min=%d max=%d\n",d->min_line,d->max_line;
  for (i=0;i<=d->max_line-d->min_line+1;i++)
    "%d: %X\n",i+d->min_line,d->body[i];
}
"line of start=%d\n",SrcLineNum(&Sample,1);
