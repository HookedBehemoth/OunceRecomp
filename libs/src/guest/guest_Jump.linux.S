// The PC's registers over a call, by the System V ABI (guest_Jump.cpp; HostRegisters' places are the same on Windows):
//   rbx rbp at 0 and 8, r12-r15 at 32-56, rsp after the return at 64, the return address at 72,
//   mxcsr at 240, the x87 control word at 244
    .text

// int guest_JumpSave(HostRegisters*): 0; and again the value guest_JumpBack was given
    .globl guest_JumpSave
    .hidden guest_JumpSave
    .type guest_JumpSave, @function
    .p2align 4
guest_JumpSave:
    movq %rbx, 0(%rdi)
    movq %rbp, 8(%rdi)
    movq %r12, 32(%rdi)
    movq %r13, 40(%rdi)
    movq %r14, 48(%rdi)
    movq %r15, 56(%rdi)
    leaq 8(%rsp), %rdx
    movq %rdx, 64(%rdi)
    movq (%rsp), %rdx
    movq %rdx, 72(%rdi)
    stmxcsr 240(%rdi)
    fnstcw 244(%rdi)
    xorl %eax, %eax
    ret
    .size guest_JumpSave, . - guest_JumpSave

// void guest_JumpBack(const HostRegisters*, int value): value is not 0
    .globl guest_JumpBack
    .hidden guest_JumpBack
    .type guest_JumpBack, @function
    .p2align 4
guest_JumpBack:
    movq 0(%rdi), %rbx
    movq 8(%rdi), %rbp
    movq 32(%rdi), %r12
    movq 40(%rdi), %r13
    movq 48(%rdi), %r14
    movq 56(%rdi), %r15
    ldmxcsr 240(%rdi)
    fldcw 244(%rdi)
    movl %esi, %eax
    movq 64(%rdi), %rsp
    jmpq *72(%rdi)
    .size guest_JumpBack, . - guest_JumpBack

    .section .note.GNU-stack, "", @progbits
