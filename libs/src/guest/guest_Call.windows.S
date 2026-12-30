// guest::Enter's call of a function whose x0 and x1 are read (guest_Call.h). preserve_none has SP in r12, x30 in r13 and every
// argument of a guest function in a register, so nothing on the stack moves; r10 carries none
    .text
    .globl guest_EnterPair
    .def guest_EnterPair
    .scl 2
    .type 32
    .endef
    .p2align 4
    .seh_proc guest_EnterPair
guest_EnterPair:
    subq $40, %rsp
    .seh_stackalloc 40
    .seh_endprologue
    movq %r13, %r10
    xorl %r13d, %r13d
    callq *%r10
    movq %rax, %xmm0
    movq %rdx, %xmm1
    punpcklqdq %xmm1, %xmm0
    addq $40, %rsp
    retq
    .seh_endproc
