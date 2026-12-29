//The original's compiler, and functions of the original's kernel under the name O_...
#include "::/Dif/Common"
#include "::/Ora/ora"
#include "::/Ora/env"
U8 *OFun(U8 *name) {
  CHashFun *f=HashFind(name,o_hash,HTT_FUN);
  if (!f || !f->exe_addr) {"no %s\n",name; throw('OFun');}
  return f->exe_addr;
}
U0 ODefs(U8 *names) {//"A B C": they become O_A O_B O_C
  U8 name[256],*st=MStrPrint("%s ",names);
  while (*st) {
    StrFirstRem(st," ",name);
    if (*name) {
      if (*name=='_') OPut(MStrPrint("#define %s _O%s\n",name,name));
      else OPut(MStrPrint("#define %s O_%s\n",name,name));
    }
  }
  Free(st);
}
OPut("Option(OPTf_WARN_UNUSED_VAR,OFF);");
OFile("::/Ora/types.HC");
//FS and GS belong to the C library here: Fs and Gs become calls
CTask *TosrunFs() {return Fs;}
CCPU *TosrunGs() {return Gs;}
OPut("CTask *(*o_fs)(); CCPU *(*o_gs)();");
{CHashGlblVar *o_v=HashFind("o_fs",o_hash,HTT_GLBL_VAR); *o_v->data_addr(I64 *)=&TosrunFs; o_v=HashFind("o_gs",o_hash,HTT_GLBL_VAR); *o_v->data_addr(I64 *)=&TosrunGs;}
OPut("#define Fs ((*o_fs)())\n#define Gs ((*o_gs)())\n");
{CHashExport *o_e=HashFind("SYS_POW",adam_task->hash_table,HTT_EXPORT_SYS_SYM); if (o_e && !o_e->val) HashRemDel(o_e,adam_task->hash_table);}
