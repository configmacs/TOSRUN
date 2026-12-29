//test: ToF64() of an F64 and ToI64() of an integer change nothing
//expect:  1.50  1.75  2.75  3.00  7.00
//expect: 7FFFFFFFFFFFFFF1 7FFFFFFFFFFFFFF1 C8 -3 -2
//expect: 200.00 -3.00
//expect: 1 3 4
//expect:  3.50 2
//expect:  2.25
F64 x=1.75,*px=&x;
I64 big=0x7FFFFFFFFFFFFFF1,n=7;
U8 b=200;
I8 neg=-3;
"%5.2f %5.2f %5.2f %5.2f %5.2f\n",ToF64(1.5),ToF64(x),ToF64(*px+1),ToF64(3),ToF64(n);
"%X %X %X %d %d\n",ToI64(big),ToI64(0x7FFFFFFFFFFFFFF1),ToI64(b),ToI64(neg),ToI64(-2.9);
"%5.2f %5.2f\n",ToF64(b),ToF64(neg);
"%d %d %d\n",ToI64(x),ToI64(ToF64(n)/2),ToI64(ToF64(9)/2);
F64 r=ToF64(x)*2;
I64 t=ToF64(x)+0.5;
"%5.2f %d\n",r,t;
"%5.2f\n",ExePrint2("ToF64(%s);","2.25")(F64); //GetF64()
