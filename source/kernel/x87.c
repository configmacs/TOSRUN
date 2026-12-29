/* x87.c --- TempleOS's floating point routines (KMathA.HC), instruction
 * for instruction.
 *
 * TempleOS does F64 math on the x87 at 64-bit precision: FNINIT's control
 * word, 0x037F, which Linux also gives every thread.  A result is rounded
 * to F64 only where TempleOS stores it, and Pow10(), Exp() and Pow()
 * round partial results to F64 on the way.  libm and SSE round otherwise,
 * so only these sequences give TempleOS's bits.  Pow() follows SYS_POW in
 * full: Pow(x,0) is 1 and Pow(0,y) is 0, a negative base gives
 * |base|`power, negated if the power truncates to an odd number.
 *
 * Each runs as a System V leaf function and uses the red zone.  The x87
 * stack is empty again when it returns.  FSUBRP ST1,ST0 is written as its
 * bytes, DE E1: GNU as reverses the AT&T names of FSUBP and FSUBRP.
 */
#include "../tosrun.h"
#include "kernel.h"

#define FN(name) ".globl " #name "\n.type " #name ",@function\n" #name ":\n"
#define END(name) ".size " #name ",.-" #name "\n"

/* The control word with rounding toward zero, around code that uses
 * FRNDINT as Trunc(): saved at [rsp-40], the new one at [rsp-48]. */
#define CW_CHOP                                                                                    \
  "fnstcw word ptr [rsp-48]\n"                                                                     \
  "mov ax,word ptr [rsp-48]\n"                                                                     \
  "mov word ptr [rsp-40],ax\n"                                                                     \
  "or ax,0x0C00\n"                                                                                 \
  "mov word ptr [rsp-48],ax\n"                                                                     \
  "fldcw word ptr [rsp-48]\n"
#define CW_RESTORE "fldcw word ptr [rsp-40]\n"

/* 2^ST0 as TempleOS's _POW10/_EXP/SYS_POW: x stored to F64 at [rsp-8],
 * frac=x-Trunc(x) (Trunc of the unrounded x), 2^frac stored to F64, then
 * FSCALE by the stored x.  Leaves the result in [rsp-16]. */
#define EXP2_OF_ST0                                                                                \
  "fst qword ptr [rsp-8]\n"                                                                        \
  "frndint\n"                                                                                      \
  "fld qword ptr [rsp-8]\n"                                                                        \
  ".byte 0xDE,0xE1\n" /* FSUBRP ST1,ST0 */                                                         \
  "f2xm1\n"                                                                                        \
  "fld1\n"                                                                                         \
  "faddp st(1),st\n"                                                                               \
  "fstp qword ptr [rsp-16]\n"                                                                      \
  "fld qword ptr [rsp-8]\n"                                                                        \
  "fld qword ptr [rsp-16]\n"                                                                       \
  "fscale\n"

__asm__(".intel_syntax noprefix\n"
        ".text\n"

        /* F64 Pow10(F64 d) */
        FN(x87_pow10) "movsd qword ptr [rsp-8],xmm0\n" CW_CHOP "fldl2t\n"
                      "fld qword ptr [rsp-8]\n"
                      "fmulp st(1),st\n" EXP2_OF_ST0 "fstp qword ptr [rsp-16]\n"
                      "ffree st(0)\n"
                      "fincstp\n" CW_RESTORE "movsd xmm0,qword ptr [rsp-16]\n"
                      "ret\n" END(x87_pow10)

        /* F64 Exp(F64 d) */
        FN(x87_exp) "movsd qword ptr [rsp-8],xmm0\n" CW_CHOP "fldl2e\n"
                    "fld qword ptr [rsp-8]\n"
                    "fmulp st(1),st\n" EXP2_OF_ST0 "fstp qword ptr [rsp-16]\n"
                    "ffree st(0)\n"
                    "fincstp\n" CW_RESTORE "movsd xmm0,qword ptr [rsp-16]\n"
                    "ret\n" END(x87_exp)

        /* F64 Pow(F64 base,F64 power): SYS_POW, RDX=base RAX=power */
        FN(x87_pow) "movq rdx,xmm0\n"
                    "movq rax,xmm1\n"
                    "test rax,rax\n" /* to power of zero? */
                    "jnz 1f\n"
                    "mov rax,0x3FF0000000000000\n" /* 1.0 */
                    "jmp 4f\n"
                    "1: test rdx,rdx\n" /* zero to a power? */
                    "jnz 2f\n"
                    "xor eax,eax\n"
                    "jmp 4f\n"
                    "2: mov rcx,rax\n"
                    "mov qword ptr [rsp-8],rdx\n"
                    "mov qword ptr [rsp-16],rax\n" CW_CHOP "fld qword ptr [rsp-16]\n"
                    "fld qword ptr [rsp-8]\n"
                    "fabs\n" /* base should be pos */
                    "fyl2x\n" EXP2_OF_ST0 "test rdx,rdx\n" /* was base neg? */
                    "jge 3f\n"
                    "mov qword ptr [rsp-16],rcx\n"
                    "fld qword ptr [rsp-16]\n"
                    "fisttp qword ptr [rsp-16]\n"
                    "test qword ptr [rsp-16],1\n"
                    "jz 3f\n" /* was pow odd? */
                    "fchs\n"
                    "3: fstp qword ptr [rsp-8]\n"
                    "ffree st(0)\n"
                    "fincstp\n" CW_RESTORE "mov rax,qword ptr [rsp-8]\n"
                    "4: movq xmm0,rax\n"
                    "ret\n" END(x87_pow)

        /* F64 Log10(F64 d), Log2(F64 d), Ln(F64 d): FYL2X */
        FN(x87_log10) "movsd qword ptr [rsp-8],xmm0\n"
                      "fldlg2\n"
                      "fld qword ptr [rsp-8]\n"
                      "fyl2x\n"
                      "fstp qword ptr [rsp-8]\n"
                      "movsd xmm0,qword ptr [rsp-8]\n"
                      "ret\n" END(x87_log10)
        FN(x87_log2) "movsd qword ptr [rsp-8],xmm0\n"
                     "fld1\n"
                     "fld qword ptr [rsp-8]\n"
                     "fyl2x\n"
                     "fstp qword ptr [rsp-8]\n"
                     "movsd xmm0,qword ptr [rsp-8]\n"
                     "ret\n" END(x87_log2)
        FN(x87_ln) "movsd qword ptr [rsp-8],xmm0\n"
                   "fldln2\n"
                   "fld qword ptr [rsp-8]\n"
                   "fyl2x\n"
                   "fstp qword ptr [rsp-8]\n"
                   "movsd xmm0,qword ptr [rsp-8]\n"
                   "ret\n" END(x87_ln)

        /* F64 Arg(F64 x,F64 y): FPATAN of y/x */
        FN(x87_arg) "movsd qword ptr [rsp-8],xmm0\n"
                    "movsd qword ptr [rsp-16],xmm1\n"
                    "fld qword ptr [rsp-16]\n"
                    "fld qword ptr [rsp-8]\n"
                    "1: fpatan\n"
                    "fnstsw ax\n"
                    "test ax,0x400\n"
                    "jnz 1b\n"
                    "fstp qword ptr [rsp-8]\n"
                    "movsd xmm0,qword ptr [rsp-8]\n"
                    "ret\n" END(x87_arg)

        /* F64 Sqr(F64 d), as _SQR */
        FN(x87_sqr) "movsd qword ptr [rsp-8],xmm0\n"
                    "fld qword ptr [rsp-8]\n"
                    "fmul st,st\n"
                    "fstp qword ptr [rsp-8]\n"
                    "movsd xmm0,qword ptr [rsp-8]\n"
                    "ret\n" END(x87_sqr)

        /* One x87 operation on F64s, rounded to F64 by its FSTP, as
         * HolyC's d*=x, d/=x and the like compile on TempleOS. */
        FN(x87_mul) "movsd qword ptr [rsp-8],xmm0\n"
                    "movsd qword ptr [rsp-16],xmm1\n"
                    "fld qword ptr [rsp-8]\n"
                    "fmul qword ptr [rsp-16]\n"
                    "fstp qword ptr [rsp-8]\n"
                    "movsd xmm0,qword ptr [rsp-8]\n"
                    "ret\n" END(x87_mul)
        FN(x87_div) "movsd qword ptr [rsp-8],xmm0\n"
                    "movsd qword ptr [rsp-16],xmm1\n"
                    "fld qword ptr [rsp-8]\n"
                    "fdiv qword ptr [rsp-16]\n"
                    "fstp qword ptr [rsp-8]\n"
                    "movsd xmm0,qword ptr [rsp-8]\n"
                    "ret\n" END(x87_div)
        FN(x87_add) "movsd qword ptr [rsp-8],xmm0\n"
                    "movsd qword ptr [rsp-16],xmm1\n"
                    "fld qword ptr [rsp-8]\n"
                    "fadd qword ptr [rsp-16]\n"
                    "fstp qword ptr [rsp-8]\n"
                    "movsd xmm0,qword ptr [rsp-8]\n"
                    "ret\n" END(x87_add)
        FN(x87_sub) "movsd qword ptr [rsp-8],xmm0\n"
                    "movsd qword ptr [rsp-16],xmm1\n"
                    "fld qword ptr [rsp-8]\n"
                    "fsub qword ptr [rsp-16]\n"
                    "fstp qword ptr [rsp-8]\n"
                    "movsd xmm0,qword ptr [rsp-8]\n"
                    "ret\n" END(x87_sub)
        /* F64 a%b: the MOD template, FPREM until done */
        FN(x87_fprem) "movsd qword ptr [rsp-8],xmm0\n"
                      "movsd qword ptr [rsp-16],xmm1\n"
                      "fld qword ptr [rsp-16]\n"
                      "fld qword ptr [rsp-8]\n"
                      "1: fprem\n"
                      "fnstsw ax\n"
                      "test ax,0x400\n"
                      "jnz 1b\n"
                      "fstp qword ptr [rsp-8]\n"
                      "ffree st(0)\n"
                      "fincstp\n"
                      "movsd xmm0,qword ptr [rsp-8]\n"
                      "ret\n" END(x87_fprem)
        /* I64 x87_mul_trunc(F64 a,F64 b): a*b converted to an integer
         * (FISTTP) straight from the x87, as when a product is an I64
         * argument. */
        FN(x87_mul_trunc) "movsd qword ptr [rsp-8],xmm0\n"
                          "movsd qword ptr [rsp-16],xmm1\n"
                          "fld qword ptr [rsp-8]\n"
                          "fmul qword ptr [rsp-16]\n"
                          "fisttp qword ptr [rsp-8]\n"
                          "mov rax,qword ptr [rsp-8]\n"
                          "ret\n" END(x87_mul_trunc)
        FN(x87_div_trunc) "movsd qword ptr [rsp-8],xmm0\n"
                          "movsd qword ptr [rsp-16],xmm1\n"
                          "fld qword ptr [rsp-8]\n"
                          "fdiv qword ptr [rsp-16]\n"
                          "fisttp qword ptr [rsp-8]\n"
                          "mov rax,qword ptr [rsp-8]\n"
                          "ret\n" END(x87_div_trunc)
        /* I64 x87_i64_mul_div_trunc(I64 i,F64 m,F64 d): ToI64(i*m/d)
         * with each step left on the x87 */
        FN(x87_i64_mul_div_trunc) "mov qword ptr [rsp-8],rdi\n"
                                  "movsd qword ptr [rsp-16],xmm0\n"
                                  "movsd qword ptr [rsp-24],xmm1\n"
                                  "fild qword ptr [rsp-8]\n"
                                  "fmul qword ptr [rsp-16]\n"
                                  "fdiv qword ptr [rsp-24]\n"
                                  "fisttp qword ptr [rsp-8]\n"
                                  "mov rax,qword ptr [rsp-8]\n"
                                  "ret\n" END(x87_i64_mul_div_trunc)
        /* F64 x87_add_half(F64 d,F64 p): d+p/2, p/2 kept on the x87 */
        FN(x87_add_half) "movsd qword ptr [rsp-8],xmm0\n"
                         "movsd qword ptr [rsp-16],xmm1\n"
                         "mov rax,0x4000000000000000\n" /* 2.0 */
                         "mov qword ptr [rsp-24],rax\n"
                         "fld qword ptr [rsp-16]\n"
                         "fdiv qword ptr [rsp-24]\n"
                         "fadd qword ptr [rsp-8]\n"
                         "fstp qword ptr [rsp-8]\n"
                         "movsd xmm0,qword ptr [rsp-8]\n"
                         "ret\n" END(x87_add_half)
        /* F64 x87_i64_mul(I64 i,F64 p): FILD i (exact), FMUL p */
        FN(x87_i64_mul) "mov qword ptr [rsp-8],rdi\n"
                        "movsd qword ptr [rsp-16],xmm0\n"
                        "fild qword ptr [rsp-8]\n"
                        "fmul qword ptr [rsp-16]\n"
                        "fstp qword ptr [rsp-8]\n"
                        "movsd xmm0,qword ptr [rsp-8]\n"
                        "ret\n" END(x87_i64_mul)

        /* ---- CD3 (KMathA.HC _D3_*) ---- */
        /* F64 D3Norm(CD3 *d) */
        FN(x87_d3_norm) "fld qword ptr [rdi]\n"
                        "fmul st,st\n"
                        "fld qword ptr [rdi+8]\n"
                        "fmul st,st\n"
                        "faddp st(1),st\n"
                        "fld qword ptr [rdi+16]\n"
                        "fmul st,st\n"
                        "faddp st(1),st\n"
                        "fsqrt\n"
                        "fstp qword ptr [rsp-8]\n"
                        "movsd xmm0,qword ptr [rsp-8]\n"
                        "ret\n" END(x87_d3_norm)
        /* F64 D3NormSqr(CD3 *d) */
        FN(x87_d3_norm_sqr) "fld qword ptr [rdi]\n"
                            "fmul st,st\n"
                            "fld qword ptr [rdi+8]\n"
                            "fmul st,st\n"
                            "faddp st(1),st\n"
                            "fld qword ptr [rdi+16]\n"
                            "fmul st,st\n"
                            "faddp st(1),st\n"
                            "fstp qword ptr [rsp-8]\n"
                            "movsd xmm0,qword ptr [rsp-8]\n"
                            "ret\n" END(x87_d3_norm_sqr)
        /* F64 D3Dist(CD3 *d1,CD3 *d2) */
        FN(x87_d3_dist) "fld qword ptr [rdi]\n"
                        "fsub qword ptr [rsi]\n"
                        "fmul st,st\n"
                        "fld qword ptr [rdi+8]\n"
                        "fsub qword ptr [rsi+8]\n"
                        "fmul st,st\n"
                        "faddp st(1),st\n"
                        "fld qword ptr [rdi+16]\n"
                        "fsub qword ptr [rsi+16]\n"
                        "fmul st,st\n"
                        "faddp st(1),st\n"
                        "fsqrt\n"
                        "fstp qword ptr [rsp-8]\n"
                        "movsd xmm0,qword ptr [rsp-8]\n"
                        "ret\n" END(x87_d3_dist)
        /* F64 D3DistSqr(CD3 *d1,CD3 *d2) */
        FN(x87_d3_dist_sqr) "fld qword ptr [rdi]\n"
                            "fsub qword ptr [rsi]\n"
                            "fmul st,st\n"
                            "fld qword ptr [rdi+8]\n"
                            "fsub qword ptr [rsi+8]\n"
                            "fmul st,st\n"
                            "faddp st(1),st\n"
                            "fld qword ptr [rdi+16]\n"
                            "fsub qword ptr [rsi+16]\n"
                            "fmul st,st\n"
                            "faddp st(1),st\n"
                            "fstp qword ptr [rsp-8]\n"
                            "movsd xmm0,qword ptr [rsp-8]\n"
                            "ret\n" END(x87_d3_dist_sqr)
        /* CD3 *D3Cross(CD3 *prod,CD3 *d1,CD3 *d2): RAX=prod RDX=d1 RBX=d2 */
        FN(x87_d3_cross) "fld qword ptr [rsi+8]\n"
                         "fmul qword ptr [rdx+16]\n"
                         "fld qword ptr [rsi+16]\n"
                         "fmul qword ptr [rdx+8]\n"
                         ".byte 0xDE,0xE9\n" /* FSUBP ST1,ST0 */
                         "fstp qword ptr [rdi]\n"
                         "fld qword ptr [rsi]\n"
                         "fmul qword ptr [rdx+16]\n"
                         "fld qword ptr [rsi+16]\n"
                         "fmul qword ptr [rdx]\n"
                         ".byte 0xDE,0xE1\n" /* FSUBRP ST1,ST0 */
                         "fstp qword ptr [rdi+8]\n"
                         "fld qword ptr [rsi]\n"
                         "fmul qword ptr [rdx+8]\n"
                         "fld qword ptr [rsi+8]\n"
                         "fmul qword ptr [rdx]\n"
                         ".byte 0xDE,0xE9\n" /* FSUBP ST1,ST0 */
                         "fstp qword ptr [rdi+16]\n"
                         "mov rax,rdi\n"
                         "ret\n" END(x87_d3_cross)
        /* F64 D3Dot(CD3 *d1,CD3 *d2) */
        FN(x87_d3_dot) "fld qword ptr [rdi]\n"
                       "fmul qword ptr [rsi]\n"
                       "fld qword ptr [rdi+8]\n"
                       "fmul qword ptr [rsi+8]\n"
                       "faddp st(1),st\n"
                       "fld qword ptr [rdi+16]\n"
                       "fmul qword ptr [rsi+16]\n"
                       "faddp st(1),st\n"
                       "fstp qword ptr [rsp-8]\n"
                       "movsd xmm0,qword ptr [rsp-8]\n"
                       "ret\n" END(x87_d3_dot)
        /* CD3 *D3Add(CD3 *sum,CD3 *d1,CD3 *d2) */
        FN(x87_d3_add) "fld qword ptr [rsi]\n"
                       "fadd qword ptr [rdx]\n"
                       "fstp qword ptr [rdi]\n"
                       "fld qword ptr [rsi+8]\n"
                       "fadd qword ptr [rdx+8]\n"
                       "fstp qword ptr [rdi+8]\n"
                       "fld qword ptr [rsi+16]\n"
                       "fadd qword ptr [rdx+16]\n"
                       "fstp qword ptr [rdi+16]\n"
                       "mov rax,rdi\n"
                       "ret\n" END(x87_d3_add)
        /* CD3 *D3Sub(CD3 *diff,CD3 *d1,CD3 *d2) */
        FN(x87_d3_sub) "fld qword ptr [rsi]\n"
                       "fsub qword ptr [rdx]\n"
                       "fstp qword ptr [rdi]\n"
                       "fld qword ptr [rsi+8]\n"
                       "fsub qword ptr [rdx+8]\n"
                       "fstp qword ptr [rdi+8]\n"
                       "fld qword ptr [rsi+16]\n"
                       "fsub qword ptr [rdx+16]\n"
                       "fstp qword ptr [rdi+16]\n"
                       "mov rax,rdi\n"
                       "ret\n" END(x87_d3_sub)
        /* CD3 *D3Mul(CD3 *prod,F64 s,CD3 *d): prod=rdi s=xmm0 d=rsi */
        FN(x87_d3_mul) "movsd qword ptr [rsp-8],xmm0\n"
                       "fld qword ptr [rsp-8]\n"
                       "fld st(0)\n"
                       "fmul qword ptr [rsi]\n"
                       "fstp qword ptr [rdi]\n"
                       "fld st(0)\n"
                       "fmul qword ptr [rsi+8]\n"
                       "fstp qword ptr [rdi+8]\n"
                       "fmul qword ptr [rsi+16]\n"
                       "fstp qword ptr [rdi+16]\n"
                       "mov rax,rdi\n"
                       "ret\n" END(x87_d3_mul)
        /* CD3 *D3Div(CD3 *quot,CD3 *d,F64 s): quot=rdi d=rsi s=xmm0.
         * Intel FDIVR m64: ST0=m64/ST0. */
        FN(x87_d3_div) "movsd qword ptr [rsp-8],xmm0\n"
                       "fld qword ptr [rsp-8]\n"
                       "fld st(0)\n"
                       "fdivr qword ptr [rsi]\n"
                       "fstp qword ptr [rdi]\n"
                       "fld st(0)\n"
                       "fdivr qword ptr [rsi+8]\n"
                       "fstp qword ptr [rdi+8]\n"
                       "fdivr qword ptr [rsi+16]\n"
                       "fstp qword ptr [rdi+16]\n"
                       "mov rax,rdi\n"
                       "ret\n" END(x87_d3_div)
        /* CD3 *D3AddEqu(CD3 *sum,CD3 *d) */
        FN(x87_d3_add_equ) "fld qword ptr [rdi]\n"
                           "fadd qword ptr [rsi]\n"
                           "fstp qword ptr [rdi]\n"
                           "fld qword ptr [rdi+8]\n"
                           "fadd qword ptr [rsi+8]\n"
                           "fstp qword ptr [rdi+8]\n"
                           "fld qword ptr [rdi+16]\n"
                           "fadd qword ptr [rsi+16]\n"
                           "fstp qword ptr [rdi+16]\n"
                           "mov rax,rdi\n"
                           "ret\n" END(x87_d3_add_equ)
        /* CD3 *D3SubEqu(CD3 *diff,CD3 *d) */
        FN(x87_d3_sub_equ) "fld qword ptr [rdi]\n"
                           "fsub qword ptr [rsi]\n"
                           "fstp qword ptr [rdi]\n"
                           "fld qword ptr [rdi+8]\n"
                           "fsub qword ptr [rsi+8]\n"
                           "fstp qword ptr [rdi+8]\n"
                           "fld qword ptr [rdi+16]\n"
                           "fsub qword ptr [rsi+16]\n"
                           "fstp qword ptr [rdi+16]\n"
                           "mov rax,rdi\n"
                           "ret\n" END(x87_d3_sub_equ)
        /* CD3 *D3MulEqu(CD3 *prod,F64 s) */
        FN(x87_d3_mul_equ) "movsd qword ptr [rsp-8],xmm0\n"
                           "fld qword ptr [rsp-8]\n"
                           "fld st(0)\n"
                           "fmul qword ptr [rdi]\n"
                           "fstp qword ptr [rdi]\n"
                           "fld st(0)\n"
                           "fmul qword ptr [rdi+8]\n"
                           "fstp qword ptr [rdi+8]\n"
                           "fmul qword ptr [rdi+16]\n"
                           "fstp qword ptr [rdi+16]\n"
                           "mov rax,rdi\n"
                           "ret\n" END(x87_d3_mul_equ)
        /* CD3 *D3DivEqu(CD3 *quot,F64 s) */
        FN(x87_d3_div_equ) "movsd qword ptr [rsp-8],xmm0\n"
                           "fld qword ptr [rsp-8]\n"
                           "fld st(0)\n"
                           "fdivr qword ptr [rdi]\n"
                           "fstp qword ptr [rdi]\n"
                           "fld st(0)\n"
                           "fdivr qword ptr [rdi+8]\n"
                           "fstp qword ptr [rdi+8]\n"
                           "fdivr qword ptr [rdi+16]\n"
                           "fstp qword ptr [rdi+16]\n"
                           "mov rax,rdi\n"
                           "ret\n" END(x87_d3_div_equ)
        /* CD3 *D3Unit(CD3 *d): divides by the unrounded norm; a norm whose
         * F64 is +0.0 leaves d alone. */
        FN(x87_d3_unit) "fld qword ptr [rdi]\n"
                        "fmul st,st\n"
                        "fld qword ptr [rdi+8]\n"
                        "fmul st,st\n"
                        "faddp st(1),st\n"
                        "fld qword ptr [rdi+16]\n"
                        "fmul st,st\n"
                        "faddp st(1),st\n"
                        "fsqrt\n"
                        "fst qword ptr [rsp-8]\n"
                        "mov rdx,qword ptr [rsp-8]\n"
                        "test rdx,rdx\n"
                        "jz 1f\n"
                        "fld st(0)\n"
                        "fdivr qword ptr [rdi]\n"
                        "fstp qword ptr [rdi]\n"
                        "fld st(0)\n"
                        "fdivr qword ptr [rdi+8]\n"
                        "fstp qword ptr [rdi+8]\n"
                        "fdivr qword ptr [rdi+16]\n"
                        "fstp qword ptr [rdi+16]\n"
                        "mov rax,rdi\n"
                        "ret\n"
                        "1: ffree st(0)\n"
                        "fincstp\n"
                        "mov rax,rdi\n"
                        "ret\n" END(x87_d3_unit)

        ".att_syntax prefix\n");
