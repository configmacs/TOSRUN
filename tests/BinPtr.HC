//test: a sprite in the source that is in another file: BP="FILE,NUM" and BP="FILE,TAG"
//expect: num: the same
//expect: tag: the same
//expect: size: the same
//expect: none: 0
U8 *by_num=$IB,"<1>",BI=1,BP="::/Demo/Graphics/SpritePut.HC,2"$,
	*by_tag=$IB,"<2>",BI=2,BP="::/Demo/Graphics/SpritePut.HC,<2>"$;
I64 size=$IS,"<1>",BI=1,BP="::/Demo/Graphics/SpritePut.HC,2"$,
	none=$IS,"<3>",BI=3,BP="::/Demo/Graphics/SpritePut.HC,99"$;

CDoc *doc=DocRead("::/Demo/Graphics/SpritePut.HC");
CDocBin *b=DocBinFindNum(doc,2);

U0 Say(U8 *what,Bool same)
{
  if (same)
    "%s: the same\n",what;
  else
    "%s: BAD\n",what;
}
Say("num",by_num && !MemCmp(by_num,b->data,b->size));
Say("tag",by_tag && !MemCmp(by_tag,b->data,b->size));
Say("size",size==b->size);
"none: %d\n",none;
