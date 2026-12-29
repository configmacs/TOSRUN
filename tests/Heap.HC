//test: MSize as TempleOS's heap rounds: 8 bytes, 512-byte pages, powers of two; aligned blocks
//expect: small 0 8 8 16 104 1000
//expect: pages 1496 2008 60376 130008 263128 1049560
//expect: neg 0 0 OutMem OutMem
//expect: aligned 0 176 192 1 3 128 8
//expect: any alignment, misalignments below 0 too: 336, wrong 0, heap 1
//expect: far too much: OutMem OutMem
//expect: done
U8 *p,*q;
I64 ch1,ch2;
"small %d %d %d %d %d %d\n",MSize(MAlloc(0)),MSize(MAlloc(1)),MSize(MAlloc(8)),
	MSize(MAlloc(9)),MSize(MAlloc(100)),MSize(MAlloc(1000));
"pages %d %d %d %d %d %d\n",MSize(MAlloc(1001)),MSize(MAlloc(2000)),MSize(MAlloc(60000)),
	MSize(MAlloc(130000)),MSize(MAlloc(200000)),MSize(MAlloc(1<<20));
try MAlloc(-100); catch {ch1=Fs->except_ch; Fs->catch_except=TRUE;}
try MAlloc(-0x1000000000); catch {ch2=Fs->except_ch; Fs->catch_except=TRUE;}
"neg %d %d %c %c\n",MSize(MAlloc(-1)),MSize(MAlloc(-23)),ch1,ch2;
p=MAllocAligned(100,64);
q=CAllocAligned(100,16,,3);
"aligned %d %d %d %d %d %d ",p&63,MSize(p),MSize2(p),MHeapCtrl(p)==Fs->data_heap,q&15,MSize(q);
Free(p); Free(q);
p=MAlloc(5); q=MAllocIdent(p);
"%d\n",MSize(q);
Free(p); Free(q);
I64 i,j,n=0,bad=0;
for (i=-20;i<=20;i+=2)
  for (j=0;j<=1<<14;j=MaxI64(1,j<<1)) {
    q=CAllocAligned(100,j,,i+(j&1));
    MemSet(q,0xFF,100);
    if (j && q&(j-1)!=(i+(j&1))&(j-1) || !HostHeapOk(Fs->data_heap)) bad++;
    Free(q);
    n++;
  }
"any alignment, misalignments below 0 too: %d, wrong %d, heap %d\n",n,bad,HostHeapOk(Fs->data_heap);
ch1=ch2=0;
try MAllocAligned(100,1<<62); catch {ch1=Fs->except_ch; Fs->catch_except=TRUE;}
try MAllocAligned(100,16,,I64_MAX); catch {ch2=Fs->except_ch; Fs->catch_except=TRUE;}
"far too much: %c %c\n",ch1,ch2;
"done\n";
