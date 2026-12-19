/* aotc_stub.S -- the ONE shared trampoline body, assembled by the toolchain.
 *
 * Each native method gets a tiny 32-byte jump stub generated at runtime:
 *   49 BA <guest_fn:8>   movabs r10, guest_fn
 *   49 BB <shorty_ptr:8> movabs r11, shorty
 *   48 B8 <aotc_stub:8>  movabs rax, aotc_stub
 *   FF E0               jmp rax
 * Patch offsets 2 / 12 / 22, all absolute imm64 -- no relative arithmetic.
 *
 * aotc_stub saves the SysV argument registers into an AotcFrame on the stack
 * and calls aotc_dispatch_c(frame).  r10/r11 carry guest_fn/shorty past the jmp.
 *
 * SysV (ART -> native method):
 *   integer/pointer args: rdi rsi rdx rcx r8 r9
 *   float/double args:    xmm0 xmm1 xmm2 xmm3   (we spill all 8 xmm)
 *   stack args (7th+):    [entry_rsp+8 ..]
 * Return: integer in rax, float/double in xmm0 (dispatch mirrors rax->xmm0).
 */
    .text
    .globl aotc_stub
    .type  aotc_stub, @function
aotc_stub:
    /* entry rsp%16==8 (ART pushed return address); r10=guest_fn r11=shorty */
    pushq %rbp
    movq  %rsp, %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq  $0x190, %rsp
    andq  $-16, %rsp          /* rsp%16==0 -> the call below is ABI-correct */

    /* frame base = rsp; offsets MUST match struct AotcFrame in dispatch_c.c */
    movq  %r10, 0x00(%rsp)    /* frame.guest_fn */
    movq  %r11, 0x08(%rsp)    /* frame.shorty   */

    leaq  8(%rbp), %r11       /* entry_rsp (points at ART's return address) */
    movq  %r11, 0x10(%rsp)    /* frame.entry_rsp */

    movq  %rdi, 0x18(%rsp)    /* frame.gpr[0..5] */
    movq  %rsi, 0x20(%rsp)
    movq  %rdx, 0x28(%rsp)
    movq  %rcx, 0x30(%rsp)
    movq  %r8,  0x38(%rsp)
    movq  %r9,  0x40(%rsp)

    movdqu %xmm0, 0x48(%rsp)  /* frame.xmm[0..7], 16 bytes each */
    movdqu %xmm1, 0x58(%rsp)
    movdqu %xmm2, 0x68(%rsp)
    movdqu %xmm3, 0x78(%rsp)
    movdqu %xmm4, 0x88(%rsp)
    movdqu %xmm5, 0x98(%rsp)
    movdqu %xmm6, 0xa8(%rsp)
    movdqu %xmm7, 0xb8(%rsp)

    /* up to 8 stack-arg slots [entry_rsp+8 ..], into frame.stack_arg */
    movq  0x08(%r11), %rax
    movq  %rax, 0xc8(%rsp)
    movq  0x10(%r11), %rax
    movq  %rax, 0xd0(%rsp)
    movq  0x18(%r11), %rax
    movq  %rax, 0xd8(%rsp)
    movq  0x20(%r11), %rax
    movq  %rax, 0xe0(%rsp)
    movq  0x28(%r11), %rax
    movq  %rax, 0xe8(%rsp)
    movq  0x30(%r11), %rax
    movq  %rax, 0xf0(%rsp)
    movq  0x38(%r11), %rax
    movq  %rax, 0xf8(%rsp)
    movq  0x40(%r11), %rax
    movq  %rax, 0x100(%rsp)

    movq  %rsp, %rdi          /* arg1 = frame* */
    call  aotc_dispatch_c

    movq  %rax, %xmm0         /* mirror integer return into xmm0 for FP returns */

    /* rbp points at the saved old-rbp; the 5 callee-saved regs pushed after it
     * (rbx r12 r13 r14 r15 = 40 bytes) sit BELOW rbp. Restore rsp to rbp-40. */
    leaq  -40(%rbp), %rsp
    popq  %r15
    popq  %r14
    popq  %r13
    popq  %r12
    popq  %rbx
    popq  %rbp
    ret
    .size aotc_stub, .-aotc_stub

/* aotc_onload_stub -- identical frame layout to aotc_stub, but dispatches to
 * aotc_dispatch_onload_c.  ART calls JNI_OnLoad as jint(JavaVM*, void*): the
 * first SysV argument is the HOST JavaVM*, NOT a JNIEnv* (the generic method
 * path assumes a JNIEnv* in rdi).  The onload dispatcher maps that to the
 * guest JavaVM* the guest's JNI_OnLoad expects. */
    .globl aotc_onload_stub
    .type aotc_onload_stub, @function
aotc_onload_stub:
    pushq %rbp
    movq  %rsp, %rbp
    pushq %rbx
    pushq %r12
    pushq %r13
    pushq %r14
    pushq %r15
    subq  $0x190, %rsp
    andq  $-16, %rsp

    movq  %r10, 0x00(%rsp)    /* frame.guest_fn */
    movq  %r11, 0x08(%rsp)    /* frame.shorty   */

    leaq  8(%rbp), %r11
    movq  %r11, 0x10(%rsp)    /* frame.entry_rsp */

    movq  %rdi, 0x18(%rsp)    /* frame.gpr[0..5] */
    movq  %rsi, 0x20(%rsp)
    movq  %rdx, 0x28(%rsp)
    movq  %rcx, 0x30(%rsp)
    movq  %r8,  0x38(%rsp)
    movq  %r9,  0x40(%rsp)

    movdqu %xmm0, 0x48(%rsp)
    movdqu %xmm1, 0x58(%rsp)
    movdqu %xmm2, 0x68(%rsp)
    movdqu %xmm3, 0x78(%rsp)
    movdqu %xmm4, 0x88(%rsp)
    movdqu %xmm5, 0x98(%rsp)
    movdqu %xmm6, 0xa8(%rsp)
    movdqu %xmm7, 0xb8(%rsp)

    movq  0x08(%r11), %rax
    movq  %rax, 0xc8(%rsp)
    movq  0x10(%r11), %rax
    movq  %rax, 0xd0(%rsp)
    movq  0x18(%r11), %rax
    movq  %rax, 0xd8(%rsp)
    movq  0x20(%r11), %rax
    movq  %rax, 0xe0(%rsp)
    movq  0x28(%r11), %rax
    movq  %rax, 0xe8(%rsp)
    movq  0x30(%r11), %rax
    movq  %rax, 0xf0(%rsp)
    movq  0x38(%r11), %rax
    movq  %rax, 0xf8(%rsp)
    movq  0x40(%r11), %rax
    movq  %rax, 0x100(%rsp)

    movq  %rsp, %rdi          /* arg1 = frame* */
    call  aotc_dispatch_onload_c

    movq  %rax, %xmm0

    leaq  -40(%rbp), %rsp
    popq  %r15
    popq  %r14
    popq  %r13
    popq  %r12
    popq  %rbx
    popq  %rbp
    ret
    .size aotc_onload_stub, .-aotc_onload_stub
