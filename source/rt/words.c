/* words.c --- TempleOS's list of words, for a program that looks into it.
 *
 * On TempleOS AutoComplete loads it when it starts (ACDWordsLoad()), and
 * puts each word into its hash table, too.  acd is all that others use. */
#include "../kernel/kernel.h"

RT_INIT(70, acd) {
  I64 size;
  U8 *file = FileRead((U8 *)"::/Adam/AutoComplete/ACWords.DATA.Z", &size, NULL);
  if (!file) return;
  acd.word_lst = MAlloc(size + 1, adam_task);
  memcpy(acd.word_lst, file, size + 1);
  acd.word_lst_size = size;
  acd.has_words = TRUE;
  for (const U8 *p = file, *end = file + size; p < end;) {       /* ACD_WORD_CHAR, the word, a 0, and an I16 */
    if (*p == 1) p++;
    if (*p) acd.num_words++;
    p += strlen((char *)p) + 3;
  }
  Free(file);
}
