extern U0 StrPrintFunSeg(U8 *buf,I64 addr,I64 field_len,I64 flags);
#include "::/Dif/Orc"
ODefs("SPutChar OutStr MPrintTime MPrintDate MPrintQ MPrintq sys_pos_pows_lets sys_neg_pows_lets sys_pos_pows_lst sys_neg_pows_lst TMP_BUF_LEN SLOP StrPrintJoin StrPrint CatPrint Print MStrPrint PrintErr PrintWarn");
OPut("extern U8 *O_StrPrint(U8 *dst,U8 *fmt,...); extern U8 *O_MStrPrint(U8 *fmt,...);");
OFile("::/Kernel/StrPrint");
U8 *(*O_StrPrintJoin)(U8 *dst,U8 *fmt,I64 argc,I64 *argv)=OFun("O_StrPrintJoin");
F64 RF() {
  F64 d; I64 v;
  switch (RN(12)) {
    case 0: return RN(20)-10;
    case 1: return (RN(2000)-1000)/8.0;
    case 2: return (RN(2000000)-1000000)/1000.0;
    case 3: v=R64; return v(F64)*0+RN(100)/10.0;
    case 4: return Pow10I64(RN(40)-20);
    case 5: return (RN(200)-100)*Pow10I64(RN(40)-20);
    case 6: return RAny;
    case 7: return RAny/ToF64(1<<RN(62));
    case 8: return (RN(20)-10)*Pow10I64(RN(600)-300);
    case 9: d=Pow10I64(RN(20)); if (RN(2)) return d-0.5; else return d-1.0/(1<<RN(30));
    case 10: if (RN(4)) return 0.0; if (RN(2)) return -0.0; if (RN(2)) return inf; return -inf;
  }
  return R/ToF64(0x80000000);
}
U8 *lst="zero\0one\0@uno\0two\0three\0";
I64 mode=0;
U0 TstPrint(I64 num) {
  I64 k,i,n,argc1,av[40],x1,x2,ch;
  U8 fmt[400],*f,strs[4000],*s,*r1,*r2,*types;
  Part("Print");
  if (!mode) types="dduxXbBscCzqQDTefgn%";
  else if (mode==1) types="efgnfgefn";
  else types="dduxXbBscCzqQDT%";
  for (k=0;k<num;k++) {
    f=fmt; s=strs; argc1=0; all_num++;
    for (n=RN(3)+1;n>0;n--) {
      if (!RN(4)) {*f++=("AGHIJ ")[RN(6)];}
      *f++='%';
      if (!RN(3)) *f++='-';
      if (!RN(3)) *f++='0';
      switch (RN(5)) {
	case 0: case 1: *f=0; CatPrint(f,"%d",RN(30)); while (*f) f++; break;
	case 2: *f++='*'; av[argc1++]=RN(44)-6; break;
      }
      switch (RN(5)) {
	case 0: case 1: *f++='.'; *f=0; CatPrint(f,"%d",RN(20)); while (*f) f++; break;
	case 2: *f++='.'; *f++='*'; av[argc1++]=RN(24)-4; break;
	case 3: if (!RN(4)) *f++='.'; break;
      }
      ch=types[RN(StrLen(types))];
      while (!RN(3)) *f++=(",,t/l$$")[RN(6)];
      if (!RN(3)) {
	*f++='h';
	switch (RN(4)) {
	  case 0: *f++='?'; break;
	  case 1: *f++='*'; av[argc1++]=RN(49)-24; break;
	  case 2: *f++='-';
	  default: if (RN(2)) *f++='0'+RN(10); else {*f++='0'+RN(2); *f++='0'+RN(10);}
	}
      }
      while (!RN(6)) *f++=(",,t/l$$")[RN(6)];
      *f++=ch;
      switch (ch) {
	case 'e': case 'f': case 'g': case 'n': av[argc1++]=RF()(I64); break;
	case 's': case 'q': case 'Q': av[argc1++]=s; RStr(s,"ab\t\n\\\"$$%dnxX09f\x01\xE1\x7F'",20); if (!RN(20)) av[argc1-1]=NULL; else s+=StrLen(s)+1; break;
	case 'z': av[argc1++]=RN(7)-1; av[argc1++]=lst; break;
	case 'c': case 'C': av[argc1++]=R64&((1<<(8*(RN(8)+1)))-1); break;
	case 'D': case 'T': av[argc1++]=(RN(800000)<<32)+R; break;
	case '%': case 't': break;
	default: av[argc1++]=RAny;
      }
    }
    *f=0;
    if (!RN(60) && argc1) argc1--;
    r1=r2=NULL; x1=x2=0;
    try r1=StrPrintJoin(NULL,fmt,argc1,av); catch {x1=Fs->except_ch; Fs->catch_except=TRUE;}
    try r2=(*O_StrPrintJoin)(NULL,fmt,argc1,av); catch {x2=Fs->except_ch; Fs->catch_except=TRUE;}
    if (x1!=x2 || (r1 && r2 && StrCmp(r1,r2))) {
      if (Bad("Print")) {
	Esc(fmt); for (i=0;i<argc1;i++) " %X",av[i]; " (%15.8e): ",av[argc1-1]; Esc(r1); " instead of "; Esc(r2); "\n";
      }
    }
    Free(r1); Free(r2);
  }
}
RSeed(1);
lim_left=12; mode=2; TstPrint(30000);
mode=1; TstPrint(60000);
mode=0; TstPrint(30000);
Sum;
