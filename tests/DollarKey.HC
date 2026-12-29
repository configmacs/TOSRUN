//test: a '$' typed at GetChar() and GetS() stands for itself, and the text after it is still seen
//type: {WAIT:1000}$x$y{ENTER}
//expect: c=36
//expect: n=3 'x$y'
//expect: 0 errors in the document
//rc: 0
I64 c=GetChar,n,err=0;
"\nc=%d\n",c;
U8 b[32];
n=GetS(b,32,FALSE);
"n=%d '%Q'\n",n,b;
CDocEntry *e;
for (e=Fs->put_doc->head.next;e!=Fs->put_doc;e=e->next)
  if (e->type_u8==DOCT_ERROR) err++;
"%d errors in the document\n",err;
