//test: KeyDevAdd() of a function that is none is a fault there, not in the next one that prints; one spoilt later is put out at once
//expect: right: added
//expect: no address: Fault
//expect: no memory: Fault
//expect: no address 2: Fault
//expect: no memory 2: Fault
//expect: a KeyDevAdd() function threw
//expect: spoilt address, puts, once
//expect: in the chain: 0
//expect: a KeyDevAdd() function threw
//expect: spoilt memory, puts, once
//expect: in the chain: 0
//expect: a KeyDevAdd() function threw
//expect: spoilt address, put_key, once
//expect: in the chain: 0
//expect: a KeyDevAdd() function threw
//expect: spoilt memory, put_key, once
//expect: in the chain: 0
//expect: end
//rc: 0
Bool Key(I64,I64) {return FALSE;}
Bool Str(U8 *) {return FALSE;}
U0 Try(U8 *what,U8 *f,U8 *g)
{
  CKeyDevEntry *e;
  try e=KeyDevAdd(f,g,0x20000000,TRUE);
  catch {
    Fs->catch_except=TRUE;
    "%s: %c\n",what,Fs->except_ch;
    return;
  }
  "%s: added\n",what;
  KeyDevRem(e);
}
U0 Spoil(U8 *what,I64 f,Bool puts)
{//what is in the chain already is written over
  CKeyDevEntry *e=KeyDevAdd(&Key,&Str,0x20000000,TRUE),*l;
  I64 n=0;
  if (puts) e->put_s=f; else e->put_key=f;
  try "%s: ",what;
  catch Fs->catch_except=TRUE;
  if (puts) "%s, once\n",what;
  else {
    try PutKey('x',0);
    catch Fs->catch_except=TRUE;
    "\n%s, once\n",what;
  }
  for (l=keydev.put_key_head.next;l!=&keydev.put_key_head;l=l->next) n+=l==e;
  "in the chain: %d\n",n;
}
U0 Main()
{
  Try("right",&Key,&Str);
  Try("no address",0x5A5A5A5A5A5A5A5A,&Str);
  Try("no memory",0x123456789000,&Str);
  Try("no address 2",&Key,0x5A5A5A5A5A5A5A5A);
  Try("no memory 2",&Key,0x123456789000);
  Spoil("spoilt address, puts",0x5A5A5A5A5A5A5A5A,TRUE);
  Spoil("spoilt memory, puts",0x123456789000,TRUE);
  Spoil("spoilt address, put_key",0x5A5A5A5A5A5A5A5A,FALSE);
  Spoil("spoilt memory, put_key",0x123456789000,FALSE);
}
Main;
"end\n";
