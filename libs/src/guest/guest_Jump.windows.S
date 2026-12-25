// The PC's registers over a call, by the Win64 ABI (guest_Jump.cpp): every one it has a callee keep, xmm6-15 with them:
//   rbx rbp rdi rsi r12-r15 at 0-56, rsp after the return at 64, the return address at 72, xmm6-xmm15 at 80-224,
//   mxcsr at 240, the x87 control word at 244.
// (Not clang's __builtin_setjmp: it saves the frame address, which on Win64 sits 128 bytes below the frame pointer clang
// addresses the frame's spill slots with, and its longjmp sets rbp to it: the caller's reloads read garbage)
    .text

// int guest_JumpSave(HostRegisters*): 0; and again the value guest_JumpBack was given
    .globl guest_JumpSave
    .p2align 4
guest_JumpSave:
    movq %rbx, 0(%rcx)
    movq %rbp, 8(%rcx)
    movq %rdi, 16(%rcx)
    movq %rsi, 24(%rcx)
    movq %r12, 32(%rcx)
    movq %r13, 40(%rcx)
    movq %r14, 48(%rcx)
    movq %r15, 56(%rcx)
    leaq 8(%rsp), %rdx
    movq %rdx, 64(%rcx)
    movq (%rsp), %rdx
    movq %rdx, 72(%rcx)
    movdqu %xmm6, 80(%rcx)
    movdqu %xmm7, 96(%rcx)
    movdqu %xmm8, 112(%rcx)
    movdqu %xmm9, 128(%rcx)
    movdqu %xmm10, 144(%rcx)
    movdqu %xmm11, 160(%rcx)
    movdqu %xmm12, 176(%rcx)
    movdqu %xmm13, 192(%rcx)
    movdqu %xmm14, 208(%rcx)
    movdqu %xmm15, 224(%rcx)
    stmxcsr 240(%rcx)
    fnstcw 244(%rcx)
    xorl %eax, %eax
    ret

// void guest_JumpBack(const HostRegisters*, int value): value is not 0
    .globl guest_JumpBack
    .p2align 4
guest_JumpBack:
    movq 0(%rcx), %rbx
    movq 8(%rcx), %rbp
    movq 16(%rcx), %rdi
    movq 24(%rcx), %rsi
    movq 32(%rcx), %r12
    movq 40(%rcx), %r13
    movq 48(%rcx), %r14
    movq 56(%rcx), %r15
    movdqu 80(%rcx), %xmm6
    movdqu 96(%rcx), %xmm7
    movdqu 112(%rcx), %xmm8
    movdqu 128(%rcx), %xmm9
    movdqu 144(%rcx), %xmm10
    movdqu 160(%rcx), %xmm11
    movdqu 176(%rcx), %xmm12
    movdqu 192(%rcx), %xmm13
    movdqu 208(%rcx), %xmm14
    movdqu 224(%rcx), %xmm15
    ldmxcsr 240(%rcx)
    fldcw 244(%rcx)
    movl %edx, %eax
    movq 64(%rcx), %rsp
    jmpq *72(%rcx)
