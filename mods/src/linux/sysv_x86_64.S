/* x86-64 System V hook dispatch.
 *
 * A hooked function's entry pad jumps to its stub, which loads the hook
 * into r11 (a scratch register no argument uses) and jumps here. The
 * dispatcher saves the argument registers into a tgg_regs block (layout in
 * internal.h), lets tgg_dispatch_c run the hooks and the function,
 * and returns whatever the function returned. tgg_call replays a saved
 * block into one callee. Long double (x87) returns are not carried.
 */
    .text

    .globl tgg_dispatch
    .hidden tgg_dispatch
    .type tgg_dispatch, @function
tgg_dispatch:
    .cfi_startproc
    pushq %rbp
    .cfi_def_cfa_offset 16
    .cfi_offset %rbp, -16
    movq %rsp, %rbp
    .cfi_def_cfa_register %rbp
    subq $256, %rsp             /* tgg_regs, 16-byte aligned */
    movq %rdi, 0(%rsp)
    movq %rsi, 8(%rsp)
    movq %rdx, 16(%rsp)
    movq %rcx, 24(%rsp)
    movq %r8, 32(%rsp)
    movq %r9, 40(%rsp)
    movq %rax, 48(%rsp)
    movaps %xmm0, 64(%rsp)
    movaps %xmm1, 80(%rsp)
    movaps %xmm2, 96(%rsp)
    movaps %xmm3, 112(%rsp)
    movaps %xmm4, 128(%rsp)
    movaps %xmm5, 144(%rsp)
    movaps %xmm6, 160(%rsp)
    movaps %xmm7, 176(%rsp)
    leaq 16(%rbp), %rax         /* first stack argument, above the return address */
    movq %rax, 240(%rsp)
    movq %r11, %rdi
    movq %rsp, %rsi
    call tgg_dispatch_c
    movq 192(%rsp), %rax
    movq 200(%rsp), %rdx
    movaps 208(%rsp), %xmm0
    movaps 224(%rsp), %xmm1
    leave
    .cfi_def_cfa %rsp, 8
    ret
    .cfi_endproc
    .size tgg_dispatch, .-tgg_dispatch

/* void tgg_call(const void* fn, tgg_regs* r) */
    .globl tgg_call
    .hidden tgg_call
    .type tgg_call, @function
tgg_call:
    .cfi_startproc
    pushq %rbp
    .cfi_def_cfa_offset 16
    .cfi_offset %rbp, -16
    movq %rsp, %rbp
    .cfi_def_cfa_register %rbp
    pushq %rbx
    pushq %r12
    .cfi_offset %rbx, -24
    .cfi_offset %r12, -32
    movq %rdi, %r12
    movq %rsi, %rbx
    subq $64, %rsp              /* eight stack argument slots; keeps 16-byte alignment */
    movq 240(%rbx), %rax
    movq 0(%rax), %rcx
    movq %rcx, 0(%rsp)
    movq 8(%rax), %rcx
    movq %rcx, 8(%rsp)
    movq 16(%rax), %rcx
    movq %rcx, 16(%rsp)
    movq 24(%rax), %rcx
    movq %rcx, 24(%rsp)
    movq 32(%rax), %rcx
    movq %rcx, 32(%rsp)
    movq 40(%rax), %rcx
    movq %rcx, 40(%rsp)
    movq 48(%rax), %rcx
    movq %rcx, 48(%rsp)
    movq 56(%rax), %rcx
    movq %rcx, 56(%rsp)
    movaps 64(%rbx), %xmm0
    movaps 80(%rbx), %xmm1
    movaps 96(%rbx), %xmm2
    movaps 112(%rbx), %xmm3
    movaps 128(%rbx), %xmm4
    movaps 144(%rbx), %xmm5
    movaps 160(%rbx), %xmm6
    movaps 176(%rbx), %xmm7
    movq 0(%rbx), %rdi
    movq 8(%rbx), %rsi
    movq 16(%rbx), %rdx
    movq 24(%rbx), %rcx
    movq 32(%rbx), %r8
    movq 40(%rbx), %r9
    movq 48(%rbx), %rax
    call *%r12
    movq %rax, 192(%rbx)
    movq %rdx, 200(%rbx)
    movaps %xmm0, 208(%rbx)
    movaps %xmm1, 224(%rbx)
    leaq -16(%rbp), %rsp
    popq %r12
    popq %rbx
    popq %rbp
    .cfi_def_cfa %rsp, 8
    ret
    .cfi_endproc
    .size tgg_call, .-tgg_call

    .section .note.GNU-stack,"",@progbits
