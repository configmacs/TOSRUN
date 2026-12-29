//test: the stdout copy stays exact after throws out of PutS (a key device that throws, more times than PutS has slots)
//expect: caught 70
//expect: a link and text
//expect-re: ^end$
Bool BoomPutS(U8 *st)
{
  if (StrMatch("boom",st))
    throw('Boom');
  return FALSE;
}

U0 PrintDeep()
{//Deeper than the PutS() frames the throws skipped, so none of them is
//in this chain by chance.
  U8 pad[4096];
  pad[0]=0;
  "$$LK,\"a link\",A=\"MN:Print\"$$ and text\n";
  "end\n";
}

U0 Main()
{
  I64 i,caught=0;
  CKeyDevEntry *kde=KeyDevAdd(NULL,&BoomPutS,0x100);
  for (i=0;i<70;i++) {
    try
      "boom\n";
    catch
      if (Fs->except_ch=='Boom') {
	caught++;
	Fs->catch_except=TRUE;
      }
  }
  KeyDevRem(kde);
  "caught %d\n",caught;
  PrintDeep;
}

Main;
