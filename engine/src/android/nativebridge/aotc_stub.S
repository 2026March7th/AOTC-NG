/* SysV x86-64 to AotcFrame. Only the method dispatcher reads xmm0..7.
   Keep a pointer to the caller stack and consume spilled arguments on demand. */
.text
.macro invoke name, dispatcher, method
.globl \name
.type \name, @function
\name:
    .cfi_startproc
    movq %rsp, %rax
    /* Stack alignment before the call is 16. */
.if \method
    subq $200, %rsp
    .cfi_adjust_cfa_offset 200
    movdqu %xmm0,  72(%rsp)
    movdqu %xmm1,  88(%rsp)
    movdqu %xmm2, 104(%rsp)
    movdqu %xmm3, 120(%rsp)
    movdqu %xmm4, 136(%rsp)
    movdqu %xmm5, 152(%rsp)
    movdqu %xmm6, 168(%rsp)
    movdqu %xmm7, 184(%rsp)
.else
    subq $72, %rsp
    .cfi_adjust_cfa_offset 72
.endif
    movq %r10,  0(%rsp)
    movq %r11,  8(%rsp)
    movq %rax, 16(%rsp)
    movq %rdi, 24(%rsp)
    movq %rsi, 32(%rsp)
    movq %rdx, 40(%rsp)
    movq %rcx, 48(%rsp)
    movq %r8,  56(%rsp)
    movq %r9,  64(%rsp)
    movq %rsp, %rdi
    call \dispatcher
.if \method
    movq %rax, %xmm0
    addq $200, %rsp
    .cfi_adjust_cfa_offset -200
.else
    addq $72, %rsp
    .cfi_adjust_cfa_offset -72
.endif
    ret
    .cfi_endproc
.size \name, .-\name
.endm

invoke aotc_stub, aotc_dispatch_c, 1
invoke aotc_onload_stub, aotc_dispatch_onload_c, 0
.section .note.GNU-stack,"",@progbits
