//test: Ctrl-Alt-C breaks what is long in the kernel and in the compiler, which are C in TOSRUN
//type: {WAIT:900}{CTRL+ALT+c}{WAIT:1500}{CTRL+ALT+c}{WAIT:1500}{CTRL+ALT+c}{WAIT:1500}{CTRL+ALT+c}
//expect: Busy broken 1
//expect: raw broken 1 0
//expect: endless macro broken 1
//expect: dump broken 1 0
//secs: 25
Bool done;
Bool Broken(U8 *src)
{//ExePutS() catches 'Break'.
  done=FALSE;
  ExePutS(src);
  return !done;
}
"Busy broken %d\n",Broken("Busy(I64_MAX);done=TRUE;");
"raw broken %d %d\n",Broken("RawPrint(1000000,\"raw\");done=TRUE;"),IsRaw;
"endless macro broken %d\n",Broken("#define AGAIN 1+AGAIN\ndone=AGAIN;\n");
"dump broken %d %d\n",Broken("RawD(1000000,&done,16);done=TRUE;"),IsRaw;
