/* AArch64 (Apple) hook dispatch.
 *
 * A hooked function's entry pad jumps to its stub, which loads the hook
 * into x17 and jumps here through x16 (arch/aarch64.c). The dispatcher saves
 * the argument registers and x8 into a tgg_regs block (layout in abi.h), lets
 * tgg_dispatch_c run the hooks and the function, and returns whatever the
 * function returned. tgg_call replays a saved block into one callee: the
 * argument registers, x8, and the first 64 bytes of the caller's stack
 * arguments, copied as they are (Apple packs stack arguments by their own
 * alignment, so the bytes are the layout).
 */
    .text

    .globl _tgg_dispatch
    .private_extern _tgg_dispatch
    .p2align 2
_tgg_dispatch:
    .cfi_startproc
    stp x29, x30, [sp, #-16]!
    .cfi_def_cfa_offset 16
    .cfi_offset x29, -16
    .cfi_offset x30, -8
    mov x29, sp
    .cfi_def_cfa x29, 16
    sub sp, sp, #304            /* tgg_regs, 16-byte aligned */
    stp x0, x1, [sp, #0]
    stp x2, x3, [sp, #16]
    stp x4, x5, [sp, #32]
    stp x6, x7, [sp, #48]
    str x8, [sp, #64]
    stp q0, q1, [sp, #80]
    stp q2, q3, [sp, #112]
    stp q4, q5, [sp, #144]
    stp q6, q7, [sp, #176]
    add x9, x29, #16            /* the first stack argument, above the saved pair */
    str x9, [sp, #288]
    mov x0, x17
    mov x1, sp
    bl _tgg_dispatch_c
    ldp x0, x1, [sp, #208]
    ldp q0, q1, [sp, #224]
    ldp q2, q3, [sp, #256]
    mov sp, x29
    ldp x29, x30, [sp], #16
    .cfi_def_cfa sp, 0
    ret
    .cfi_endproc

/* void tgg_call(const void* fn, tgg_regs* r) */
    .globl _tgg_call
    .private_extern _tgg_call
    .p2align 2
_tgg_call:
    .cfi_startproc
    stp x29, x30, [sp, #-32]!
    .cfi_def_cfa_offset 32
    .cfi_offset x29, -32
    .cfi_offset x30, -24
    mov x29, sp
    .cfi_def_cfa x29, 32
    stp x19, x20, [sp, #16]
    .cfi_offset x19, -16
    .cfi_offset x20, -8
    mov x19, x0
    mov x20, x1
    sub sp, sp, #64             /* the stack arguments; keeps 16-byte alignment */
    ldr x9, [x20, #288]
    ldp x10, x11, [x9, #0]
    stp x10, x11, [sp, #0]
    ldp x10, x11, [x9, #16]
    stp x10, x11, [sp, #16]
    ldp x10, x11, [x9, #32]
    stp x10, x11, [sp, #32]
    ldp x10, x11, [x9, #48]
    stp x10, x11, [sp, #48]
    ldp q0, q1, [x20, #80]
    ldp q2, q3, [x20, #112]
    ldp q4, q5, [x20, #144]
    ldp q6, q7, [x20, #176]
    ldp x0, x1, [x20, #0]
    ldp x2, x3, [x20, #16]
    ldp x4, x5, [x20, #32]
    ldp x6, x7, [x20, #48]
    ldr x8, [x20, #64]
    blr x19
    stp x0, x1, [x20, #208]
    stp q0, q1, [x20, #224]
    stp q2, q3, [x20, #256]
    mov sp, x29
    ldp x19, x20, [sp, #16]
    ldp x29, x30, [sp], #32
    .cfi_def_cfa sp, 0
    ret
    .cfi_endproc

    .subsections_via_symbols
