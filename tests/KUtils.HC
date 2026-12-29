//test: kernel routines as KUtils.HC, KDate.HC and KDefine.HC behave (--no-patch: a December ends in November); a NULL call faults
//args: --no-patch
//type: {WAIT:1500}G;{ENTER}
//expect: mem 6 aaaaaaghij 3 -1 1 0
//expect: clamp 0 0 -5 7
//expect: call 0 0 -1 7
//expect: color 2010 10 4 40040004
//expect: date 11/29/28 12/31/26 02/29/24
//expect: Fault:0x0E
//expect-re: ^ +0 \?\?$
//expect: Except:Fault
//expect: alive
//expect: Busy(-5) comes back
//expect: field 123456789A 3456789A 1FF 91A2B3C4D0
//expect: year -3288 -1827 -366 1095 2556 739981
//expect: occ 3 0
//expect: zero -0.00 -0.0000000e0 -0.0000000e0 -0.0000000e0
//expect: scan 12 0 [] [] 0 []
//expect: Undefined Define: 'nix'.
//expect: less 1 0 0 0 0 0 1 1 1
//expect: same C C 40010004 40010004 RED,BLUE
U8 buf[32],*p;
CDate d;
I64 Sub(I64 a,I64 b) {return a-b;}
StrCpy(buf,"abcdefghij");
p=MemCpy(buf+1,buf,5);
"mem %d %s ",p-buf,buf;
"%d %d %d %d\n",MemSet(buf,'x',3)-buf,
	MemCmp("abc","abd",3),MemCmp("ab\xFF","ab\x01",3),MemCmp("abc","abd",2);
"clamp %d %d %d %d\n",ClampI64(5,10,0),ClampU64(5,10,0),ClampI64(-5,-10,10),ClampI64(7,0,10);
"call %d %d %d %d\n",Call(NULL),CallInd(NULL,1,2),CallExtStr("MemCmp","abc","abd",3),CallExtStr("Sub",10,3);
"color %X %X %X %X\n",Str2ColorU16("TWO"),Str2ColorU32("TWO"),Str2ColorU16("RED"),Str2ColorU32("RED/RED");
d=Str2Date("12/5/2027");
"date %D ",LastDayOfMon(d.date)<<32;
d=Str2Date("12/5/2026");
"%D ",LastDayOfMon(d.date)<<32;
d=Str2Date("2/10/2024");
"%D\n",LastDayOfMon(d.date)<<32;
U0 (*fp)()=NULL;
try (*fp)();
catch PutExcept;
"alive\n";
Busy(-5);
"Busy(-5) comes back\n";

//More values from TempleOS: fields of more than 32 bits, years before 1, an I64 that is no character,
//the minus of -0.0, scanning past the end of a text, comparisons of F64 variables with zero.
MemSet(buf,0,32);
BFieldOrU32(buf,3,0x123456789A); BFieldOrU32(buf,70,0x3FF);
"field %X %X %X %X\n",BFieldExtU32(buf,3,40),BFieldExtU32(buf,3,33),BFieldExtU32(buf,70,9),BFieldExtU32(buf,0,63);
I64 i,a,b;
"year";
for (i=-9;i<9;i+=4) " %d",YearStartDate(i);
" %d\n",YearStartDate(2026);
"occ %d %d\n",StrOcc("banana",'a'),StrOcc("banana",'a'+256);
F64 nz=-0.0,x=1.5;
"zero %.2f %e %g %n\n",nz,nz,nz,nz;
a=b=-1; p=StrScan("12","%d,%d",&a,&b); "scan %d %d [%s]",a,b,p;
MemSet(buf,'z',32); p=StrScan("ab","%5ts%d",buf,&b); " [%s] %d [%s]\n",buf,b,p;
try Define("nix");
catch Fs->catch_except=TRUE;
"less";
if (nz<0) " 1"; else " 0";
if (nz>=0) " 1"; else " 0";
if (0>nz) " 1"; else " 0";
if (nz==0) " 1"; else " 0";
if (x>1&&nz<0) " 1"; else " 0";
if (nz+0.0<0) " 1"; else " 0";
" %d %d %d\n",nz<0,nz!=0.0,nz<=0;
U0 Cut(U8 *st) {" %X",Str2ColorU32(st);}
U8 *col="RED,BLUE";	//TempleOS's Str2ColorU32() cuts RED off here.
"same"; for (a=0;a<2;a++) Cut("LTRED"); Cut(col); Cut(col); " %s\n",col;
