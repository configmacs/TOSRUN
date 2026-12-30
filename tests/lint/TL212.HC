// tos lint: TL212 define-arguments
#define TL212_TWICE(x) ((x)*2)  // expect: TL212
#define TL212_THREE     (1+2)
"%d\n",TL212_THREE;
