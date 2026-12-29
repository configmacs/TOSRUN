//test: string and memory functions give what the loops of StrA.HC and StrB.HC give, for random strings, overlaps and counts
//expect: 60000 rounds, 0 differences
U8 *RFirstOcc(U8 *src,U8 *marker)
{
  I64 ch;
  while ((ch=*src++) && !StrOcc(marker,ch));
  if (ch)
    return src-1;
  else
    return NULL;
}
U8 *RLastOcc(U8 *src,U8 *marker)
{
  I64 ch;
  U8 *res=NULL;
  while (ch=*src++)
    if (StrOcc(marker,ch))
      res=src-1;
  return res;
}
U8 *RFirstRem(U8 *src,U8 *marker,U8 *dst=NULL)
{
  I64 ch;
  U8 *ptr=src,*res=dst;
  if (dst) {
    while ((ch=*ptr++) && !StrOcc(marker,ch))
      *dst++=ch;
    *dst=0;
  } else
    while ((ch=*ptr++) && !StrOcc(marker,ch));
  if (ch)
    StrCpy(src,ptr);
  else
    *src=0;
  return res;
}
I64 RCmp(U8 *a,U8 *b,I64 n,Bool str)
{//Of memory, or of strings
  while (n--) {
    if (*a!=*b) {
      if (*a>*b)
	return 1;
      else
	return -1;
    }
    if (str && !*a) return 0;
    a++; b++;
  }
  return 0;
}
U8 *RMatch(U8 *needle,U8 *st)
{
  I64 i;
  while (TRUE) {
    for (i=0;needle[i] && needle[i]==st[i];i++);
    if (!needle[i]) return st;
    if (!*st++) return NULL;
  }
}
U0 RCpy(U8 *dst,U8 *src,I64 cnt)
{//Only goes forward
  while (cnt-->0)
    *dst++=*src++;
}

I64 bad=0;
U0 Same(U8 *what,I64 a,I64 b)
{
  if (a!=b && bad++<9) "%s: %X, not %X\n",what,a,b;
}

U8 letters[5]={'a','b',0xE1,'c',0};
U0 Fill(U8 *st,I64 len)
{
  while (len-->0)
    *st++=letters[RandU16&3];
  *st=0;
}

U0 Main()
{
  I64 r,i,j,n;
  U8 a[256],b[256],c[256],d[256],m[8],*dst1,*dst2;
  for (r=0;r<60000;r++) {
    n=RandU16%60;
    Fill(a,n);
    StrCpy(b,a);
    if (n && RandU16&1) b[RandU16%n]=letters[RandU16%5];
    Fill(m,RandU16&3);
    Same("StrCmp",StrCmp(a,b),RCmp(a,b,-1,TRUE));
    i=RandU16%64;
    Same("StrNCmp",StrNCmp(a,b,i),RCmp(a,b,i,TRUE));
    Same("StrNCmp -1",StrNCmp(a,b,-1),RCmp(a,b,-1,TRUE));
    Same("MemCmp",MemCmp(a,b,n+1),RCmp(a,b,n+1,FALSE));
    Same("StrMatch",StrMatch(m,a),RMatch(m,a));
    Same("StrFirstOcc",StrFirstOcc(a,m),RFirstOcc(a,m));
    Same("StrLastOcc",StrLastOcc(a,m),RLastOcc(a,m));

    //dst apart from src, or somewhat below it
    MemSet(c,'#',256); MemSet(d,'#',256);
    StrCpy(c+80,a); StrCpy(d+80,a);
    dst1=dst2=NULL;
    if (RandU16&3) {
      i=RandU16%81;
      if (i==80) i=150;
      dst1=c+i; dst2=d+i;
    }
    if (StrFirstRem(c+80,m,dst1)!=dst1 || RFirstRem(d+80,m,dst2)!=dst2)
      Same("StrFirstRem's result",1,0);
    Same("StrFirstRem",RCmp(c,d,256,FALSE),0);

    i=RandU16%80; j=RandU16%80; n=RandU16%90-2;
    if (RandU16&1) j=i+RandU16%20-10;
    if (j<0) j=0;
    Fill(c,200); StrCpy(d,c);
    Same("MemCpy's end",MemCpy(c+j,c+i,n)-c-j,MaxI64(n,0));
    RCpy(d+j,d+i,n);
    Same("MemCpy",RCmp(c,d,200,FALSE),0);
    Same("MemSet's end",MemSet(c+j,r,n)-c-j,MaxI64(n,0));
    if (n>0) {
      Same("MemSet",c[j]==r&255 && c[j+n-1]==r&255 && !RCmp(c+j,c+j+1,n-1,FALSE),TRUE);
      MemCpy(d+j,c+j,n);
    }
    Same("around MemSet",RCmp(c,d,200,FALSE),0);
  }
  "%d rounds, %d differences\n",r,bad;
}
Main;
