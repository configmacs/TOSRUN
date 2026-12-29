Option(OPTf_WARN_UNUSED_VAR,OFF);
I64 rs=12345,bad_num=0,all_num=0;
U0 RSeed(I64 s) {rs=s*7919+1;}
I64 R() {rs=rs*6364136223846793005+1442695040888963407; return rs>>17&0x7FFFFFFF;}
I64 RN(I64 n) {return R%n;}
I64 R64() {return R<<33^R<<11^R;}
I64 RAny() {//numbers of all sizes, both signs
  I64 v=R64;
  switch (RN(8)) {
    case 0: return RN(20)-10;
    case 1: return RN(2000)-1000;
    case 2: return v>>32;
    case 3: return v>>(RN(63)+1);
    case 4: return 1<<RN(64);
    case 5: return (1<<RN(64))-1;
    case 6: return -(1<<RN(64));
  }
  return v;
}
U0 RStr(U8 *d,U8 *set,I64 max) {
  I64 n=RN(max+1),l=StrLen(set);
  while (n--) *d++=set[RN(l)];
  *d=0;
}
U0 RLst(U8 *d,U8 *set,I64 max,I64 cnt) {
  I64 i;
  for (i=0;i<cnt;i++) {
    if (!RN(4)) *d++='@';
    do RStr(d,set,max); while (!*d);
    d+=StrLen(d)+1;
  }
  *d=0;
}
U0 Esc(U8 *s) {
  I64 ch;
  "\"";
  if (!s) "NULL";
  else while (ch=*s++) if (ch<32 || ch>126 || ch=='$') "\\x%02X",ch; else "%c",ch;
  "\"";
}
I64 lim_left;
Bool Bad(U8 *what) {//TRUE: say more about it
  bad_num++;
  if (lim_left-->0) {"%s: ",what; return TRUE;}
  return FALSE;
}
U0 Part(U8 *name) {"-- %s\n",name; lim_left=4;}
U0 Sum() {"%d compared, %d differ\n",all_num,bad_num;}
