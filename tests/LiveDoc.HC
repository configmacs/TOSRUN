//test: a CDoc lexed entry by entry (LexAttachDoc): ExeDoc, DolDoc inside a string, Code2Sprite, the editor's Reindent
//expect: ExeDoc: x=42
//expect: in quotes: red
//expect: Code2Sprite: same sprite
//expect-re: ^\{$
//expect-re: ^  I64 i;$
//expect-re: ^  for \(i=0;i<3;i\+\+\) \{$
//expect-re: ^    "%d\\n",i;$
//expect-re: ^    if \(i\)$
//expect-re: ^      "odd\\n";$
//expect-re: ^  \}$
//expect: inner reindent: ok
CDoc *doc=DocNew;
DocPrint(doc,"I64 x=6*7;\n\"ExeDoc: x=%%d\\n\",x;\n");
ExeDoc(doc);
DocDel(doc);

//A color command inside a string literal stays in the string.
doc=DocNew;
DocPrint(doc,"\"in quotes: $$RED$$red$$FG$$\\n\";\n");
ExeDoc(doc);
DocDel(doc);

//Sprite -> code -> sprite.
U8 *SpriteOf(U8 *filename,I64 *_size)
{
  CDoc *d=DocRead(filename);
  CDocEntry *e=d->head.next;
  U8 *res=NULL;
  while (e!=d) {
    if (e->type_u8==DOCT_SPRITE && e->bin_data) {
      *_size=e->bin_data->size;
      res=MAllocIdent(e->bin_data->data);
      break;
    }
    e=e->next;
  }
  DocDel(d);
  return res;
}
I64 size1,size2;
U8 *elems1=SpriteOf("::/Demo/Graphics/SpritePut.HC",&size1),*elems2;
doc=DocNew;
Sprite2Code(doc,elems1);
elems2=Code2Sprite(doc,&size2);
if (elems1 && size1==size2 && !MemCmp(elems1,elems2,size1))
  "Code2Sprite: same sprite\n";
else
  "Code2Sprite: BAD %d %d\n",size1,size2;
DocDel(doc);

//Reindent (editor: Ctrl-Shift-L) from inside a function's body.
U0 Show(CDoc *d)
{
  U8 *st=DocSave(d,NULL);
  "%s",st;
  Free(st);
}
doc=DocNew;
DocPrint(doc,"U0 Foo()\n{\nI64 i;\nfor (i=0;i<3;i++) {\n\"%%d\\n\",i;\nif (i)\n\"odd\\n\";\n}\n}\n");
DocGoToLine(doc,3);
EdCodeTools2(doc,EF_REINDENT,FALSE);
Show(doc);
DocDel(doc);

//From a nested block's body: still the whole function.
doc=DocNew;
DocPrint(doc,"U0 Foo()\n{\nI64 i;\nfor (i=0;i<3;i++) {\n\"%%d\\n\",i;\n}\n}\n");
DocGoToLine(doc,5);
EdCodeTools2(doc,EF_REINDENT,FALSE);
doc->flags|=DOCF_NO_CURSOR;
U8 *st=DocSave(doc,NULL);
if (StrMatch("{\n  I64 i;\n  for (i=0;i<3;i++) {\n    \"%d\\n\",i;\n  }\n}",st))
  "inner reindent: ok\n";
else
  "inner reindent: BAD\n%s",st;
