/* arch.S --- machine-level glue between C (System V ABI) and HolyC.
 *
 * HolyC calling convention (TempleOS): arguments are pushed so the first
 * is at [RBP+16]; a function with fixed arguments pops them (RET n);
 * the result is in RAX (F64 as its bit pattern); RBP, RSI, RDI and
 * R10-R15 are preserved, RAX, RBX, RCX, RDX, R8, R9 may be clobbered.
 */
	.intel_syntax noprefix
	.text

/* I64 hc_call(void *fn, I64 argc, const I64 *args)
 * Call HolyC code from C.  We do not know whether the callee pops its
 * arguments, so RSP is restored from RBP afterwards. */
	.section .text.hc_call,"ax",@progbits
	.globl hc_call
	.type hc_call,@function
hc_call:
	push	rbp
	mov	rbp,rsp
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	mov	r12,rdi			/* fn */
	mov	rcx,rsi			/* argc */
	/* push args[argc-1] .. args[0] */
1:	test	rcx,rcx
	jz	2f
	dec	rcx
	push	qword ptr [rdx+rcx*8]
	jmp	1b
2:
	.globl hc_call_there
hc_call_there:				/* a fault here: fn is no address at all */
	call	r12
	cld				/* C code relies on it */
	lea	rsp,[rbp-40]
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret
	.size hc_call,.-hc_call

/* void task_switch(I64 *save_rsp, I64 new_rsp)
 * Cooperative context switch.  Saves the registers either ABI expects
 * to survive a call.
 *
 * TempleOS keeps all of the FPU's state for each task.  Compiled code
 * leaves nothing in there but the control word, and the flags of what the
 * x87 calculated: they go to SSE2's, and Fstsw() shows both.  A program's
 * own asm can leave more: values on the x87 stack, or exceptions that it
 * wants to have, with their flags.  Those are kept below the frame
 * ([rsp+6]: there are some), and the next task doesn't fault, or find the
 * x87 stack full, for them.  (Just eight values look like none, and FXAM,
 * which can tell, takes longer than all the rest: they are lost, but the
 * next task's are not.) */
	.section .text.task_switch,"ax",@progbits
	.globl task_switch
	.type task_switch,@function
task_switch:
	push	rbp
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	push	rsi
	push	rdi
	push	r10
	push	r11
	sub	rsp,8
	stmxcsr	[rsp]
	fnstcw	[rsp+4]
	mov	word ptr [rsp+6],0
	mov	al,[rsp+4]
	not	al
	test	al,0x3F			/* all masked? */
	jnz	3f
	fnstsw	ax
	test	ah,0x38			/* the top is 0? */
	jnz	3f
	emms				/* then all are empty */
	and	eax,0x3F
	jnz	5f
1:	mov	[rdi],rsp
	mov	rsp,rsi
	cmp	word ptr [rsp+6],0
	jne	4f
	ldmxcsr	[rsp]
	fldcw	[rsp+4]
2:	add	rsp,8
	pop	r11
	pop	r10
	pop	rdi
	pop	rsi
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret
3:	lea	rax,[rsp-512]
	and	rax,-16
	fxsave64	[rax]
	fninit
	mov	word ptr [rsp+6],1
	jmp	1b
4:	lea	rax,[rsp-512]
	and	rax,-16
	fxrstor64	[rax]
	jmp	2b
5:	or	[rsp],eax
	fnclex
	jmp	1b
	.size task_switch,.-task_switch

/* stack_run(sp, fn): call fn() on the stack ending at sp; back on the
 * old stack when it returns.  Adam and the Seth tasks run on TempleOS
 * stacks this way, so every task's stack is its CTaskStk. */
	.section .text.stack_run,"ax",@progbits
	.globl stack_run
	.type stack_run,@function
stack_run:
	push	rbp
	mov	rbp,rsp
	mov	rsp,rdi
	and	rsp,-16
	call	rsi
	mov	rsp,rbp
	pop	rbp
	ret
	.size stack_run,.-stack_run

/* First code a new task runs (task_switch "returns" here). */
	.section .text.task_entry_tramp,"ax",@progbits
	.globl task_entry_tramp
	.type task_entry_tramp,@function
task_entry_tramp:
	mov	rdi,r12			/* data (see task_stk_setup in sched.c) */
	mov	rsi,r13			/* start function */
	xor	ebp,ebp
	and	rsp,-16
	call	task_entry_c		/* never returns */
	ud2
	.size task_entry_tramp,.-task_entry_tramp

/* C-level exception frames (KTRY) use a JmpBuf (tosrun.h):
 *   0 rip, 8 rsp, 16 rbp, 24 rbx, 32 r12, 40 r13, 48 r14, 56 r15,
 *  64 rsi, 72 rdi, 80 r10, 88 r11
 * I64 except_setjmp(JmpBuf *j) */
	.section .text.except_setjmp,"ax",@progbits
	.globl except_setjmp
	.type except_setjmp,@function
except_setjmp:
	mov	rax,[rsp]
	mov	[rdi],rax
	lea	rax,[rsp+8]
	mov	[rdi+8],rax
	mov	[rdi+16],rbp
	mov	[rdi+24],rbx
	mov	[rdi+32],r12
	mov	[rdi+40],r13
	mov	[rdi+48],r14
	mov	[rdi+56],r15
	mov	[rdi+64],rsi
	mov	[rdi+72],rdi
	mov	[rdi+80],r10
	mov	[rdi+88],r11
	xor	eax,eax
	ret
	.size except_setjmp,.-except_setjmp

/* void except_longjmp(JmpBuf *j): resume after except_setjmp with 1. */
	.section .text.except_longjmp,"ax",@progbits
	.globl except_longjmp
	.type except_longjmp,@function
except_longjmp:
	mov	rbp,[rdi+16]
	mov	rbx,[rdi+24]
	mov	r12,[rdi+32]
	mov	r13,[rdi+40]
	mov	r14,[rdi+48]
	mov	r15,[rdi+56]
	mov	rsi,[rdi+64]
	mov	r10,[rdi+80]
	mov	r11,[rdi+88]
	mov	rsp,[rdi+8]
	mov	rax,[rdi]
	mov	rdi,[rdi+72]
	push	rax
	mov	eax,1
	ret
	.size except_longjmp,.-except_longjmp

/* HolyC try frames use the TempleOS CExcept class:
 *   0 next, 8 last, 16 hndlr_catch, 24 hndlr_untry, 32 rsp, 40 rbp,
 *  48 rflags, 56 rsi, 64 rdi, 72 r10, 80 r11, 88 r12, 96 r13, 104 r14, 112 r15
 *
 * void except_run_catch(CExcept *t)
 * Runs a HolyC catch block as a subroutine, with the try function's
 * registers (so its locals are reachable) but on our deeper stack.
 * What the block leaves in them is what except_take() goes on with:
 * a variable can be in one (reg R12 i). */
	.section .text.except_run_catch,"ax",@progbits
	.globl except_run_catch
	.type except_run_catch,@function
except_run_catch:
	push	rbp
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	push	rsi
	push	rdi
	push	r10
	push	r11
	mov	rax,rdi
	mov	rbp,[rax+40]
	mov	rsi,[rax+56]
	mov	rdi,[rax+64]
	mov	r10,[rax+72]
	mov	r11,[rax+80]
	mov	r12,[rax+88]
	mov	r13,[rax+96]
	mov	r14,[rax+104]
	mov	r15,[rax+112]
	push	rax
	call	[rax+16]
	cld
	pop	rax
	mov	[rax+56],rsi
	mov	[rax+64],rdi
	mov	[rax+72],r10
	mov	[rax+80],r11
	mov	[rax+88],r12
	mov	[rax+96],r13
	mov	[rax+104],r14
	mov	[rax+112],r15
	pop	r11
	pop	r10
	pop	rdi
	pop	rsi
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret
	.size except_run_catch,.-except_run_catch

/* void except_take(CExcept *t): unwind to the try function and continue
 * at its untry label (which removes the frame and skips the catch). */
	.section .text.except_take,"ax",@progbits
	.globl except_take
	.type except_take,@function
except_take:
	mov	rax,rdi
	mov	rbp,[rax+40]
	mov	rsi,[rax+56]
	mov	rdi,[rax+64]
	mov	r10,[rax+72]
	mov	r11,[rax+80]
	mov	r12,[rax+88]
	mov	r13,[rax+96]
	mov	r14,[rax+104]
	mov	r15,[rax+112]
	mov	rsp,[rax+32]
	jmp	[rax+24]
	.size except_take,.-except_take

/* HolyC: U0 SysTry(U8 *catch_start,U8 *untry_start)   (callee pops 16)
 * Saves the caller's registers in a new CExcept and queues it.  What
 * TempleOS's compiler makes of a try calls it by its name, and takes for
 * granted that R9 stays as it is: so it does in TempleOS, and in SysUntry()
 * (native_thunk_raw(), in hc/exe.c).
 * Implemented here because it must see the caller's registers. */
	.section .text.hc_SysTry,"ax",@progbits
	.globl hc_SysTry
	.type hc_SysTry,@function
hc_SysTry:
	push	rbp
	mov	rbp,rsp
	push	rsi
	push	rdi
	push	r10
	push	r11
	push	r12
	push	r13
	push	r14
	push	r15
	push	r9
	cld
	/* new frame = sys_try_alloc() (C, SysV); keep stack aligned */
	mov	rbx,rsp
	and	rsp,-16
	call	sys_try_alloc
	mov	rsp,rbx
	mov	rcx,[rbp+16]
	mov	[rax+16],rcx		/* hndlr_catch */
	mov	rcx,[rbp+24]
	mov	[rax+24],rcx		/* hndlr_untry */
	lea	rcx,[rbp+32]
	mov	[rax+32],rcx		/* rsp after return */
	mov	rcx,[rbp]
	mov	[rax+40],rcx		/* caller's rbp */
	pushfq
	pop	rcx
	mov	[rax+48],rcx
	mov	rcx,[rbp-8]
	mov	[rax+56],rcx		/* rsi */
	mov	rcx,[rbp-16]
	mov	[rax+64],rcx		/* rdi */
	mov	rcx,[rbp-24]
	mov	[rax+72],rcx		/* r10 */
	mov	rcx,[rbp-32]
	mov	[rax+80],rcx		/* r11 */
	mov	rcx,[rbp-40]
	mov	[rax+88],rcx		/* r12 */
	mov	rcx,[rbp-48]
	mov	[rax+96],rcx
	mov	rcx,[rbp-56]
	mov	[rax+104],rcx
	mov	rcx,[rbp-64]
	mov	[rax+112],rcx		/* r15 */
	mov	rdi,rax
	mov	rbx,rsp
	and	rsp,-16
	call	sys_try_link
	mov	rsp,rbx
	pop	r9
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	r11
	pop	r10
	pop	rdi
	pop	rsi
	pop	rbp
	ret	16
	.size hc_SysTry,.-hc_SysTry

/* I64 hc_get_rbp(void) etc. are generated inline by the compiler. */


/* tosrun_irq_entry: an interrupt in TempleOS code (irq.c).  The signal
 * handler left [rsp] = the interrupted RIP and [rsp+8] = its RSP, as if
 * RIP had called here.  Everything is saved, tosrun_irq() runs, and the
 * code goes on with nothing changed, as after IRET. */
	.section .text.tosrun_irq_entry,"ax",@progbits
	.globl tosrun_irq_entry
	.type tosrun_irq_entry,@function
tosrun_irq_entry:
	push	rbp
	mov	rbp,rsp			/* [rbp+8] = RIP, [rbp+16] = RSP */
	pushfq
	push	rax
	push	rcx
	push	rdx
	push	rbx
	push	rsi
	push	rdi
	push	r8
	push	r9
	push	r10
	push	r11
	push	r12
	push	r13
	push	r14
	push	r15
	sub	rsp,512			/* 16 aligned: 16 pushes since the call */
	fxsave64	[rsp]
	fninit				/* FXSAVE leaves the x87 stack as it was: */
	fldcw	[rsp]			/* empty it for whatever runs, same control word */
	cld
	call	tosrun_irq
	fxrstor64	[rsp]
	mov	rax,[rbp+16]		/* RIP just below the interrupted RSP */
	mov	rcx,[rbp+8]
	mov	[rax-8],rcx
	add	rsp,512
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	r11
	pop	r10
	pop	r9
	pop	r8
	pop	rdi
	pop	rsi
	pop	rbx
	pop	rdx
	pop	rcx
	pop	rax
	popfq
	pop	rbp
	mov	rsp,[rsp+8]
	jmp	qword ptr [rsp-8]
	.size tosrun_irq_entry,.-tosrun_irq_entry
	.globl tosrun_irq_entry_end
tosrun_irq_entry_end:

/* tosrun_irq_ret: a thunk (hc/exe.c) calls this when an interrupt has come in
 * the C function that it is back from.  RAX is what that returned. */
	.section .text.tosrun_irq_ret,"ax",@progbits
	.globl tosrun_irq_ret
	.type tosrun_irq_ret,@function
tosrun_irq_ret:
	push	rbp
	mov	rbp,rsp
	push	rax
	sub	rsp,8
	call	irq_poll
	mov	rax,[rbp-8]
	leave
	ret
	.size tosrun_irq_ret,.-tosrun_irq_ret

/* void tosrun_int_call(U8 *hndlr): an interrupt, as the CPU makes one.
 * The handler ends in IRETQ: it runs on an interrupt frame, with the
 * user mode selectors, so that its IRETQ comes back here. */
	.section .text.tosrun_int_call,"ax",@progbits
	.globl tosrun_int_call
	.type tosrun_int_call,@function
tosrun_int_call:
	push	rbp
	mov	rbp,rsp
	push	rbx
	push	r12
	push	r13
	push	r14
	push	r15
	mov	rax,rsp
	and	rsp,-16
	push	0x2B			/* SS: __USER_DS */
	push	rax			/* RSP */
	pushfq
	push	0x33			/* CS: __USER_CS */
	lea	rcx,[rip+.Lint_back]
	push	rcx			/* RIP */
	jmp	rdi
.Lint_back:
	cld
	pop	r15
	pop	r14
	pop	r13
	pop	r12
	pop	rbx
	pop	rbp
	ret
	.size tosrun_int_call,.-tosrun_int_call

	.section .note.GNU-stack,"",@progbits
