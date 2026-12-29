//test: a program's text on stdout, however it reaches its document: PutChars, PutS, DolDoc, DocPrint, Type
//expect: ABC
//expect: red tx tag link
//expect: docprint dlink
//expect: puts
//expect: 42%
//expect: Keyboard Ctrls
//expect: <F1>		Help
//expect: end
'A';
'BC';
'\n';
"$$RED$$red$$FG$$ $$TX,\"tx tag\"$$ $$LK,\"link\",A=\"MN:Print\"$$\n";
DocPrint(,"$$GREEN$$docprint$$FG$$ $$LK,\"dlink\",A=\"MN:Print\"$$\n");
PutS("puts\n");
"%d%%\n",42;
Type("::/Doc/HelpIndex.DD");
"end\n";
