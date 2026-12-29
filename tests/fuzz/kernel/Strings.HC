#include "::/Dif/Common"
extern U8 *O_StrPrintHex(U8 *dst,I64 num;I64 width);
extern U8 *O_LstSub(I64 sub, U8 *lst);
extern I64 O_LstMatch(U8 *needle, U8 *haystack_lst,I64 flags=0);
extern I64 O_StrOcc(U8 *src, I64 ch);
extern I64 O_Spaces2Tabs(U8 *dst,U8 *src);
extern U8 *O_StrUtil(U8 *_src,I64 flags);
extern U8 *O_StrFirstOcc(U8 *src,U8 *marker);
extern U8 *O_StrFirstRem(U8 *src,U8 *marker,U8 *dst=NULL);
extern U8 *O_StrLastOcc(U8 *src,U8 *marker);
extern U8 *O_StrLastRem(U8 *src,U8 *marker,U8 *dst=NULL);
extern U8 *O_StrFind(U8 *needle,U8 *haystack_str,I64 flags=0);
extern Bool O_WildMatch(U8 *test_str,U8 *wild_str);
extern I64 O_StrCmp(U8 *st1,U8 *st2);
extern I64 O_StrICmp(U8 *st1,U8 *st2);
extern I64 O_StrNCmp(U8 *st1,U8 *st2,I64 n);
extern I64 O_StrNICmp(U8 *st1,U8 *st2,I64 n);
extern U8 *O_StrMatch(U8 *needle,U8 *haystack_str);
extern U8 *O_StrIMatch(U8 *needle,U8 *haystack_str);
extern U0 O_StrCpy(U8 *dst,U8 *src);
extern U8 *O_Tabs2Spaces(U8 *src);
extern U8 *O_ScaleIndent(U8 *src,F64 indent_scale_factor);
extern U8 *O_MStrUtil(U8 *src,I64 flags,F64 indent_scale_factor=0);
extern U0 O_ScanFlags(U8 *_dst_flags,U8 *lst,U8 *src);
extern U8 *O_StrPrintFlags(U8 *dst,U8 *lst,I64 flags);
U8 *RSet() {
  switch (RN(9)) {
    case 0: return "ab";
    case 1: return "abAB";
    case 2: return " \ta";
    case 3: return "aZ_@0 .";
    case 4: return "\t  \n\rx\x1F\x05";
    case 5: return "a*?b";
    case 6: return "\x80\xFF\x41za$$";
    case 7: return "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 \t.,-+*/()";
  }
  return "aA";
}
U0 Two(U8 *what,U8 *a,U8 *b,I64 x,I64 y,I64 fl=0) {if (x!=y && Bad(what)) {Esc(a); " "; Esc(b); " %X: %d instead of %d\n",fl,x,y;}}
U0 TStr(U8 *what,U8 *a,U8 *b,U8 *x,U8 *y,I64 fl=0) {
  if (!x && !y) return;
  if ((!x || !y || StrCmp(x,y)) && Bad(what)) {Esc(a); " "; Esc(b); " %X: ",fl; Esc(x); " instead of "; Esc(y); "\n";}
}
U0 TstStr() {
  U8 a[400],b[400],c[400],d[400],e[400],f[400],l[400],*set,*x,*y;
  I64 i,k,n,fl,g,h; F64 sc;
  Part("Str");
  for (k=0;k<150000;k++) {
    set=RSet; all_num++;
    RStr(a,set,RN(4)+1);
    RStr(b,set,20);
    if (!RN(3)) StrCpy(a,b);
    if (!RN(4)) StrCpy(b+RN(StrLen(b)+1),a);
    n=RN(25);
    Two("StrCmp",a,b,StrCmp(a,b),O_StrCmp(a,b));
    Two("StrCmp",b,a,StrCmp(b,a),O_StrCmp(b,a));
    Two("StrICmp",a,b,StrICmp(a,b),O_StrICmp(a,b));
    Two("StrNCmp",a,b,StrNCmp(a,b,n),O_StrNCmp(a,b,n),n);
    Two("StrNICmp",a,b,StrNICmp(a,b,n),O_StrNICmp(a,b,n),n);
    Two("StrMatch",a,b,StrMatch(a,b)-b,O_StrMatch(a,b)-b);
    Two("StrIMatch",a,b,StrIMatch(a,b)-b,O_StrIMatch(a,b)-b);
    fl=RN(8);
    Two("StrFind",a,b,StrFind(a,b,fl)-b,O_StrFind(a,b,fl)-b,fl);
    Two("StrOcc",a,b,StrOcc(b,*a),O_StrOcc(b,*a));
    x=a; i=*x(I8 *); Two("StrOcc",a,b,StrOcc(b,i),O_StrOcc(b,i));
    Two("StrFirstOcc",a,b,StrFirstOcc(b,a)-b,O_StrFirstOcc(b,a)-b);
    Two("StrLastOcc",a,b,StrLastOcc(b,a)-b,O_StrLastOcc(b,a)-b);
    StrCpy(c,b); StrCpy(d,b); MemSet(e,'?',399); MemSet(f,'?',399); e[399]=f[399]=0;
    x=StrFirstRem(c,a,e); y=O_StrFirstRem(d,a,f);
    TStr("StrFirstRem",b,a,c,d); TStr("StrFirstRem dst",b,a,e,f); Two("StrFirstRem res",b,a,x-e,y-f);
    x=StrFirstRem(c,a); y=O_StrFirstRem(d,a);
    TStr("StrFirstRem0",b,a,c,d); Two("StrFirstRem0 res",b,a,x,y);
    StrCpy(c,b); StrCpy(d,b);
    x=StrLastRem(c,a,e); y=O_StrLastRem(d,a,f);
    TStr("StrLastRem",b,a,c,d); TStr("StrLastRem dst",b,a,e,f); Two("StrLastRem res",b,a,x-e,y-f);
    x=StrLastRem(c,a); y=O_StrLastRem(d,a);
    TStr("StrLastRem0",b,a,c,d); Two("StrLastRem0 res",b,a,x,y);
    Two("WildMatch",a,b,WildMatch(b,a),O_WildMatch(b,a));
    Two("WildMatch",b,a,WildMatch(a,b),O_WildMatch(a,b));
    StrCpy(c,b); StrCpy(d,b);
    fl=0; while (RN(3)) fl|=1<<RN(12);
    x=StrUtil(c,fl); y=O_StrUtil(d,fl);
    TStr("StrUtil",b,"",c,d,fl); Two("StrUtil res",b,"",x-c,y-d,fl);
    sc=RN(20)/4.0; if (!RN(9)) sc=-sc;
    if (sc>=0) {
      x=MStrUtil(b,fl,sc); y=O_MStrUtil(b,fl,sc);
      TStr("MStrUtil",b,"",x,y,fl); Free(x); Free(y);
      x=ScaleIndent(b,sc); y=O_ScaleIndent(b,sc);
      TStr("ScaleIndent",b,"",x,y,sc*4); Free(x); Free(y);
    }
    x=Tabs2Spaces(b); y=O_Tabs2Spaces(b);
    TStr("Tabs2Spaces",b,"",x,y); Free(x); Free(y);
    g=Spaces2Tabs(c,b); h=O_Spaces2Tabs(d,b);
    TStr("Spaces2Tabs",b,"",c,d); Two("Spaces2Tabs res",b,"",g,h);
    RLst(l,set,RN(3)+1,RN(6));
    i=RN(9)-1;
    x=LstSub(i,l); y=O_LstSub(i,l);
    Two("LstSub",l,"",x-l,y-l,i);
    fl=RN(4);
    Two("LstMatch",a,l,LstMatch(a,l,fl),O_LstMatch(a,l,fl),fl);
    if (y=LstSub(RN(6),l)) Two("LstMatch",y,l,LstMatch(y,l,fl),O_LstMatch(y,l,fl),fl);
    i=RAny; n=RN(17);
    x=StrPrintHex(c,i,n); y=O_StrPrintHex(d,i,n);
    if (x) *x=0; *y=0;
    TStr("StrPrintHex",a,"",c,d,i);
    i=RN(64); i=RAny&((1<<RN(8))-1);
    x=StrPrintFlags(c,l,i); y=O_StrPrintFlags(d,l,i);
    TStr("StrPrintFlags",l,"",c,d,i);
    g=h=RAny;
    x="-"; if (RN(2)) x="+"; StrPrint(a,"+%z%s%z",RN(6),l,x,RN(6),l);
    n=0; try ScanFlags(&g,l,a); catch {n=Fs->except_ch; Fs->catch_except=TRUE;}
    fl=0; try O_ScanFlags(&h,l,a); catch {fl=Fs->except_ch; Fs->catch_except=TRUE;}
    Two("ScanFlags",a,l,g,h); Two("ScanFlags ex",a,l,n,fl);
  }
}
#define PUT_HEX_U64 O_PUT_HEX_U64
#define PUT_HEX_U32 O_PUT_HEX_U32
#define PUT_HEX_U16 O_PUT_HEX_U16
#define PUT_HEX_U8 O_PUT_HEX_U8
#define PUT_CHARS O_PUT_CHARS
#define PUT_STR O_PUT_STR
#define _STRCPY _O_STRCPY
#define _STRCMP _O_STRCMP
#define TO_UPPER O_TO_UPPER
#define _STRICMP _O_STRICMP
#define _STRNCMP _O_STRNCMP
#define _STRNICMP _O_STRNICMP
#define _STRMATCH _O_STRMATCH
#define _STRIMATCH _O_STRIMATCH
#define char_bmp_alpha O_char_bmp_alpha
#define char_bmp_alpha_numeric O_char_bmp_alpha_numeric
#define char_bmp_alpha_numeric_no_at O_char_bmp_alpha_numeric_no_at
#define char_bmp_word O_char_bmp_word
#define char_bmp_filename O_char_bmp_filename
#define char_bmp_dec_numeric O_char_bmp_dec_numeric
#define char_bmp_hex_numeric O_char_bmp_hex_numeric
#define char_bmp_white_space O_char_bmp_white_space
#define char_bmp_non_eol_white_space O_char_bmp_non_eol_white_space
#define char_bmp_zero_cr_nl_cursor O_char_bmp_zero_cr_nl_cursor
#define char_bmp_zero_tab_cr_nl_cursor O_char_bmp_zero_tab_cr_nl_cursor
#define char_bmp_zero_tab_cr_nl_cursor_dollar O_char_bmp_zero_tab_cr_nl_cursor_dollar
#define char_bmp_macro O_char_bmp_macro
#define char_bmp_printable O_char_bmp_printable
#define char_bmp_displayable O_char_bmp_displayable
#define char_bmp_safe_dollar O_char_bmp_safe_dollar
#define char_bmp_non_eol O_char_bmp_non_eol
#define StrPrintHex O_StrPrintHex
#define PutHex O_PutHex
#define LstSub O_LstSub
#define LstMatch O_LstMatch
#define StrOcc O_StrOcc
#define Spaces2Tabs O_Spaces2Tabs
#define StrUtil O_StrUtil
#define StrFirstOcc O_StrFirstOcc
#define StrFirstRem O_StrFirstRem
#define StrLastOcc O_StrLastOcc
#define StrLastRem O_StrLastRem
#define StrFind O_StrFind
#define WildMatch O_WildMatch
#define StrCmp O_StrCmp
#define StrICmp O_StrICmp
#define StrNCmp O_StrNCmp
#define StrNICmp O_StrNICmp
#define StrMatch O_StrMatch
#define StrIMatch O_StrIMatch
#define StrCpy O_StrCpy
#define Tabs2Spaces O_Tabs2Spaces
#define ScaleIndent O_ScaleIndent
#define MStrUtil O_MStrUtil
#define GetOutOfDollar O_GetOutOfDollar
#define YorN O_YorN
#define PressAKey O_PressAKey
#define AreYouSure O_AreYouSure
#define Help O_Help
#define ScanFlags O_ScanFlags
#define StrPrintFlags O_StrPrintFlags
#include "::/Kernel/StrA"
#include "::/Kernel/StrB"
TstStr;
Sum;
