// tos lint: nothing to find here
// Format strings whose arguments match the specifiers.
U0 GoodFormat(I64 n,U8 *s,U8 c)
{
  U8 buf[64];
  Print("%d\n",n);
  Print("%s and %s\n",s,"literal");
  Print("%c%c\n",c,'x');
  Print("%08X %x %u\n",n,n,n);
  StrPrint(buf,"%d-%d",n,n+1);
  Print("%s\n",buf);
}
