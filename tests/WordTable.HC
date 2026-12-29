//test: AutoComplete's words: each one is found with a few steps, also after a second ACInit()
//folder: D
//rc: 0
//expect: MAlloc 1 DocPutS 1 Zebrafinch 0
//expect: words 1 dictionary 1
//expect: short lists 1
//expect: anew: MAlloc 1 Zebrafinch 1
//expect: short lists 1
U0 Lists()
{//The mean number of entries that a search looks at, if all are looked for once.
  I64 i,n=0,steps=0,k;
  CHash *h;
  for (i=0;i<=ac.hash_table->mask;i++) {
    k=0;
    for (h=ac.hash_table->body[i];h;h=h->next) steps+= ++k;
    n+=k;
  }
  "short lists %d\n",n>50000 && steps<n*8;
}
I64 Has(U8 *st)
{
  return HashFind(st,ac.hash_table,HTT_WORD)!=NULL;
}
"MAlloc %d DocPutS %d Zebrafinch %d\n",Has("MAlloc"),Has("DocPutS"),Has("Zebrafinch");
"words %d dictionary %d\n",ac.num_words>20000,acd.num_words==95293;
Lists;
FileWrite("D:/Finch.TXT","A Zebrafinch and MAlloc()\n",26);
Silent;
Cd("::/");	//The dictionary has no drive in its name.
ACInit("D:/*");
Silent(OFF);
"anew: MAlloc %d Zebrafinch %d\n",Has("MAlloc"),Has("Zebrafinch");
Lists;
