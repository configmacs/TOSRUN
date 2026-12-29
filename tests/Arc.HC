//test: CompressBuf() and ExpandBuf() make and read what the functions for one piece after the other do, also of damaged streams
//rc: 0
//expect: compressed: 0 of 1500 differ
//expect: expanded: 0 of 1500 differ
//expect: damaged: 0 of 6000 differ
//expect: cut off or too long: 0 of 3000 differ
//expect: noise: 0 of 3000 differ
//expect: all in one code: 1
extern I64 ArcDetermineCompressionType(U8 *src,I64 size);
CArcCompress *Make(U8 *src,I64 size)
{//CompressBuf(), as in TempleOS
  I64 type=ArcDetermineCompressionType(src,size),n;
  CArcCompress *arc;
  CArcCtrl *c=ArcCtrlNew(FALSE,type);
  c->src_size=size;
  c->src_buf=src;
  c->dst_size=(size+sizeof(CArcCompress))<<3;
  c->dst_buf=CAlloc(c->dst_size>>3+8);
  c->dst_pos=sizeof(CArcCompress)<<3;
  if (size) ArcCompressBuf(c);
  if (size && ArcFinishCompression(c) && c->src_pos==c->src_size) {
    n=(c->dst_pos+7)>>3;
    arc=MAlloc(n);
    MemCpy(arc,c->dst_buf,n);
  } else {
    n=size+sizeof(CArcCompress);
    arc=MAlloc(n);
    MemCpy(arc(U8 *)+sizeof(CArcCompress),src,size);
    type=CT_NONE;
  }
  arc->compression_type=type;
  arc->compressed_size=n;
  arc->expanded_size=size;
  Free(c->dst_buf);
  ArcCtrlDel(c);
  return arc;
}
U8 *ReadArc(CArcCompress *arc)
{//ExpandBuf(), as in TempleOS
  U8 *res=CAlloc(arc->expanded_size+1);
  CArcCtrl *c=ArcCtrlNew(TRUE,arc->compression_type);
  c->src_size=arc->compressed_size<<3;
  c->src_pos=sizeof(CArcCompress)<<3;
  c->src_buf=arc;
  c->dst_size=arc->expanded_size;
  c->dst_buf=res;
  c->dst_pos=0;
  ArcExpandBuf(c);
  ArcCtrlDel(c);
  return res;
}
Bool Same(CArcCompress *arc)
{
  U8 *a,*b;
  Bool res;
  if (arc->expanded_size>>12>arc->compressed_size) return TRUE;  //ExpandBuf() throws
  a=ExpandBuf(arc);
  b=ReadArc(arc);
  res=!MemCmp(a,b,arc->expanded_size+1);
  Free(a); Free(b);
  return res;
}
I64 bad[6];
U0 One()
{
  I64 j,k,n,size=RandU32%(1<<(RandU32%16)),chars=1+RandU32%(1<<(1+RandU32%8)),same=RandU32%20,first=RandU32%256;
  U8 *src=MAlloc(size+1),*out;
  CArcCompress *arc,*ref,*arc2;
  if (RandU32%3) first=RandU32%128;
  for (j=0;j<size;j++) {
    if (j && RandU32%20<same)
      src[j]=src[j-1-RandU32%MinI64(j,1+same)];
    else
      src[j]=first+RandU32%chars;
    if (first<128) src[j]&=127;
  }
  arc=CompressBuf(src,size);
  ref=Make(src,size);
  if (arc->compressed_size!=ref->compressed_size || MemCmp(arc,ref,arc->compressed_size)) bad[0]++;
  out=ExpandBuf(arc);
  if (MemCmp(out,src,size) || out[size]) bad[1]++;
  Free(out); Free(ref);
  n=arc->compressed_size;
  if (arc->compression_type!=CT_NONE) {
    for (k=0;k<4;k++) {
      arc2=MAllocIdent(arc);
      j=1+RandU32%4;
      while (j--)
        if (n>sizeof(CArcCompress))
          (arc2(U8 *))[sizeof(CArcCompress)+RandU32%(n-sizeof(CArcCompress))]^=1<<(RandU32%8);
      if (!Same(arc2)) bad[2]++;
      Free(arc2);
    }
    arc2=MAllocIdent(arc);
    if (n>sizeof(CArcCompress)+2)
      arc2->compressed_size-=RandU32%(n-sizeof(CArcCompress)-1);
    if (!Same(arc2)) bad[3]++;
    arc2->compressed_size=n;
    arc2->expanded_size=RandU32%(size*2+2);
    if (!Same(arc2)) bad[3]++;
    Free(arc2);
  }
  n=1+RandU32%(1<<(RandU32%14));
  arc2=MAlloc(sizeof(CArcCompress)+n+8);
  for (k=0;k<2;k++) {
    for (j=0;j<n+8;j++) (arc2(U8 *))[sizeof(CArcCompress)+j]=RandU32>>(RandU32&1*8);
    arc2->compression_type=CT_7_BIT+k;
    arc2->compressed_size=sizeof(CArcCompress)+n;
    arc2->expanded_size=RandU32%(n*8);
    if (!Same(arc2)) bad[4]++;
  }
  Free(arc2); Free(arc); Free(src);
}
U0 Main()
{
  I64 i,n=1500;
  U8 *b=CAlloc(5000000),*r;
  CArcCompress *a;
  Seed(4711);
  for (i=0;i<n;i++) One;
  "compressed: %d of %d differ\n",bad[0],n;
  "expanded: %d of %d differ\n",bad[1],n;
  "damaged: %d of %d differ\n",bad[2],n*4;
  "cut off or too long: %d of %d differ\n",bad[3],n*2;
  "noise: %d of %d differ\n",bad[4],n*2;
  a=CompressBuf(b,5000000); r=ExpandBuf(a);
  "all in one code: %d\n",a->compressed_size<40000 && !MemCmp(b,r,5000000);
}
Main;
