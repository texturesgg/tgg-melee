/* x86-64 Microsoft x64 hook dispatch.
 *
 * A hooked function's entry pad jumps to its stub, which loads the hook
 * into r11 (a scratch register no argument uses) and jumps here. The
 * dispatcher saves the argument registers into a tgg_regs block (layout in
 * abi.h), lets tgg_dispatch_c run the hooks and the function, and returns
 * whatever the function returned. tgg_call replays a saved block into one
 * callee, with the 32 bytes of shadow space the convention gives it. The
 * unwind directives let the crash handler walk through both.
 *
 * A variadic callee reads its register arguments back from the shadow space,
 * where the caller's stack arguments follow it, which is why the replayed
 * stack arguments sit right above it. The caller already put each float
 * argument of a variadic call in its integer register too, and both are
 * replayed as they came.
 */
    .text

    .globl tgg_dispatch
    .def tgg_dispatch; .scl 2; .type 32; .endef
    .seh_proc tgg_dispatch
tgg_dispatch:
    pushq %rbp
    .seh_pushreg %rbp
    movq %rsp, %rbp
    .seh_setframe %rbp, 0
    subq $176, %rsp             /* 32 bytes of shadow space, then tgg_regs (144) */
    .seh_stackalloc 176
    .seh_endprologue
    movq %rcx, 32+0(%rsp)
    movq %rdx, 32+8(%rsp)
    movq %r8, 32+16(%rsp)
    movq %r9, 32+24(%rsp)
    movaps %xmm0, 32+32(%rsp)
    movaps %xmm1, 32+48(%rsp)
    movaps %xmm2, 32+64(%rsp)
    movaps %xmm3, 32+80(%rsp)
    leaq 48(%rbp), %rax         /* first stack argument: above the return address and the shadow space */
    movq %rax, 32+128(%rsp)
    movq %r11, %rcx
    leaq 32(%rsp), %rdx
    call tgg_dispatch_c
    movq 32+96(%rsp), %rax
    movaps 32+112(%rsp), %xmm0
    leaq 0(%rbp), %rsp
    popq %rbp
    ret
    .seh_endproc

/* void tgg_call(const void* fn, tgg_regs* r) */
    .globl tgg_call
    .def tgg_call; .scl 2; .type 32; .endef
    .seh_proc tgg_call
tgg_call:
    pushq %rbp
    .seh_pushreg %rbp
    movq %rsp, %rbp
    .seh_setframe %rbp, 0
    pushq %rbx
    .seh_pushreg %rbx
    pushq %r12
    .seh_pushreg %r12
    subq $96, %rsp              /* shadow space and eight stack argument slots; keeps 16-byte alignment */
    .seh_stackalloc 96
    .seh_endprologue
    movq %rcx, %r12
    movq %rdx, %rbx
    movq 128(%rbx), %rax
    movq 0(%rax), %rcx
    movq %rcx, 32+0(%rsp)
    movq 8(%rax), %rcx
    movq %rcx, 32+8(%rsp)
    movq 16(%rax), %rcx
    movq %rcx, 32+16(%rsp)
    movq 24(%rax), %rcx
    movq %rcx, 32+24(%rsp)
    movq 32(%rax), %rcx
    movq %rcx, 32+32(%rsp)
    movq 40(%rax), %rcx
    movq %rcx, 32+40(%rsp)
    movq 48(%rax), %rcx
    movq %rcx, 32+48(%rsp)
    movq 56(%rax), %rcx
    movq %rcx, 32+56(%rsp)
    movaps 32(%rbx), %xmm0
    movaps 48(%rbx), %xmm1
    movaps 64(%rbx), %xmm2
    movaps 80(%rbx), %xmm3
    movq 0(%rbx), %rcx
    movq 8(%rbx), %rdx
    movq 16(%rbx), %r8
    movq 24(%rbx), %r9
    call *%r12
    movq %rax, 96(%rbx)
    movaps %xmm0, 112(%rbx)
    leaq -16(%rbp), %rsp
    popq %r12
    popq %rbx
    popq %rbp
    ret
    .seh_endproc
