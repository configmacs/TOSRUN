//test: a document keeps its margins and headers when another task gets the memory of an entry that DocRecalc() deletes (patch deleted-entry)
//expect: 0A 3 0 0 0
//expect: 00 3 0 3 0
//expect: 01 3 0 6 0
//expect: 0C 3 2 3 1
//expect: 00 3 2 3 2
//expect: 01 3 2 6 2
//expect: 05 3 2 3 3
//expect: 00 3 2 3 3
//expect: 01 3 2 8 3
//expect: done
//secs: 10

CHeapCtrl *hc=Fs->data_heap;
U0 Taken(U8 *a)
{//HeapLog's hook for each Free(): the block is another task's now, and it writes there.
  if (a && MHeapCtrl(a)==hc) MemSet(a,0x55,MSize(a));
}
U0 Recalc(CDoc *doc)
{//It adds an entry for the cursor, and deletes it.
  ext[EXT_HEAPLOG_FREE]=&Taken;
  LBts(&sys_semas[SEMA_HEAPLOG_ACTIVE],0);
  DocRecalc(doc,RECALCt_NORMAL|RECALCF_ADD_CURSOR);
  LBtr(&sys_semas[SEMA_HEAPLOG_ACTIVE],0);
  ext[EXT_HEAPLOG_FREE]=NULL;
}
U0 Main()
{
  CDoc *doc=DocNew;
  CDocEntry *e;
  DocPrint(doc,"$$LM,3$$one\n$$HD,2$$two\n");
  Recalc(doc);
  DocPrint(doc,"three\n");
  Recalc(doc);
  for (e=doc->head.next;e!=doc;e=e->next)
    "%02X %d %d %d %d\n",e->type_u8,e->settings.left_margin,e->settings.header,e->x,e->y;
  DocDel(doc);
}
Main;
"done\n";
