//test: QSort() of what is worst for it, on a small stack, of elements of any width, and with a fp_compare() that contradicts itself
//expect: I64 ok 1 1 1
//expect: pointers ok 1 1
//expect: 12 bytes ok 1 1
//expect: contradicts itself: left alone 1
//expect: worst ok 1
//rc: 0
class El {I64 key; I32 num;};

I64 CmpI64(I64 a,I64 b) {if (a<b) return -1; return a>b;}
I64 CmpP(I64 *a,I64 *b) {if (*a<*b) return -1; return *a>*b;}
I64 CmpEl(El *a,El *b) {if (a->key<b->key) return -1; return a->key>b->key;}
I64 CmpLess(I64,I64) {return -1;}
I64 CmpMore(I64,I64) {return 1;}

I64 sum0,sum1;
Bool Sorted(I64 *a,I64 n)
{
  I64 i;
  sum1=0;
  for (i=0;i<n;i++) {
    sum1+=a[i]*a[i];
    if (i && a[i-1]>a[i]) return FALSE;
  }
  return sum0==sum1;
}
U0 Fill(I64 *a,I64 n,I64 kind)
{
  I64 i;
  sum0=0;
  for (i=0;i<n;i++) {
    if (kind==0) a[i]=RandI32;
    else if (kind==1) a[i]=i;
    else a[i]=RandU16%4;
    sum0+=a[i]*a[i];
  }
}

//What makes the middle element the smallest one in each part.
U0 Worst(I64 *a,I64 n)
{
  I64 i,t,*pos=MAlloc(n*sizeof(I64));
  for (i=0;i<n;i++) pos[i]=i;
  sum0=0;
  for (i=0;i<n;i++) {
    t=i+(n-i)/2;
    a[pos[t]]=i;
    sum0+=i*i;
    pos[t]=pos[i];
  }
  Free(pos);
}

I64 worst_ok=-1;
U0 Small(I64)
{
  I64 n=15000,*a=MAlloc(n*sizeof(I64));
  Worst(a,n);
  QSortI64(a,n,&CmpI64);
  worst_ok=Sorted(a,n);
}

U0 Main()
{
  I64 n=20001,*a=MAlloc((n+2)*sizeof(I64)),i,k,ok[3];
  El *e=MAlloc(n*sizeof(El));
  CTask *t;
  for (k=0;k<3;k++) {
    Fill(a,n,k); QSortI64(a,n,&CmpI64); ok[k]=Sorted(a,n);
  }
  "I64 ok %d %d %d\n",ok[0],ok[1],ok[2];
  for (k=0;k<2;k++) {
    Fill(a,n,k*2); QSort(a,n,sizeof(I64),&CmpP); ok[k]=Sorted(a,n);
  }
  "pointers ok %d %d\n",ok[0],ok[1];
  for (k=0;k<2;k++) {
    Fill(a,n,k*2);
    for (i=0;i<n;i++) {e[i].key=a[i]; e[i].num=a[i]&0xFFFF;}
    QSort(e,n,sizeof(El),&CmpEl);
    ok[k]=TRUE;
    for (i=0;i<n;i++) {
      if (e[i].key&0xFFFF!=e[i].num) ok[k]=FALSE;
      a[i]=e[i].key;
    }
    ok[k]=ok[k] && Sorted(a,n);
  }
  "%d bytes ok %d %d\n",sizeof(El),ok[0],ok[1];
  a[0]=a[n+1]=1234567;
  Fill(a+1,n,0);
  QSortI64(a+1,n,&CmpLess); QSortI64(a+1,n,&CmpMore);
  QSort(a+1,n,sizeof(I64),&CmpLess); QSort(a+1,n,sizeof(I64),&CmpMore);
  "contradicts itself: left alone %d\n",a[0]==1234567 && a[n+1]==1234567;
  t=Spawn(&Small,NULL,"Small",,,0x4000);
  while (TaskValidate(t)) Sleep(1);
  "worst ok %d\n",worst_ok;
}
Main;
