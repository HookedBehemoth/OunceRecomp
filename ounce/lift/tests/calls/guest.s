// The guest code of tests/calls.rs, one function a section of labels: each entry at 0x80001000 + its offset. Assembled words:
// guest.words (clang --target=aarch64-linux-gnu -march=armv8.2-a -c guest.s; llvm-objcopy -O binary; one word a line)
    .text
// every argument register: x0 + 2 x1 + ... + 9 x8, then d0 + ... + d7, then the word at SP
all_args:
    add x0, x0, x1, lsl #1
    add x0, x0, x2, lsl #2
    add x0, x0, x3, lsl #3
    add x0, x0, x4, lsl #4
    add x0, x0, x5, lsl #5
    add x0, x0, x6, lsl #6
    add x0, x0, x7, lsl #7
    add x0, x0, x8, lsl #8
    ldr x9, [sp]
    add x0, x0, x9
    fadd d0, d0, d1
    fadd d0, d0, d2
    fadd d0, d0, d3
    fadd d0, d0, d4
    fadd d0, d0, d5
    fadd d0, d0, d6
    fadd d0, d0, d7
    ret
// a caller that keeps x19, x20 and d8 over a BL and a BLR (x1 the code): x0 = f(x0) + g(x0) + x0, d0 = d0 * 3
keeps:
    stp x29, x30, [sp, #-48]!
    stp x19, x20, [sp, #16]
    str d8, [sp, #32]
    mov x29, sp
    mov x19, x0
    mov x20, x1
    fmov d8, d0
    bl clobbers
    mov x8, x0
    mov x0, x19
    mov x19, x8
    blr x20
    add x0, x0, x19
    fadd d0, d8, d8
    fadd d0, d0, d8
    ldr d8, [sp, #32]
    ldp x19, x20, [sp, #16]
    ldp x29, x30, [sp], #48
    ret
// x0 + 1; every callee-saved register written between its save and its restore
clobbers:
    stp x19, x20, [sp, #-32]!
    str d8, [sp, #16]
    mov x19, #-1
    mov x20, #-1
    fmov d8, xzr
    add x0, x0, #1
    ldr d8, [sp, #16]
    ldp x19, x20, [sp], #32
    ret
// a homogeneous aggregate in s0-s3 and a pair in x0, x1
results:
    fmov s0, #1.0
    fmov s1, #2.0
    fmov s2, #3.0
    fmov s3, #4.0
    mov x0, #11
    mov x1, #22
    ret
// its results passed on through a tail call of a code pointer (x0)
tail:
    mov x9, x0
    br x9
// x30 as data
return_address:
    mov x0, x30
    ret
// a function cut in two: the branch leaves with the frame allocated and x19 live
cut:
    stp x19, x30, [sp, #-16]!
    mov x19, x0
    mov x0, #5
    b cut_rest
cut_rest:
    add x0, x0, x19
    ldp x19, x30, [sp], #16
    ret
// it falls into the next entry with x9 and the flags live
falls:
    mov x9, #7
    cmp x0, #3
fallen_into:
    cinc x0, x9, eq
    ret
// a guest setjmp and longjmp, x0 a buffer
my_setjmp:
    stp x19, x20, [x0]
    stp x29, x30, [x0, #16]
    mov x2, sp
    str x2, [x0, #32]
    mov x0, #0
    ret
my_longjmp:
    ldp x19, x20, [x0]
    ldp x29, x30, [x0, #16]
    ldr x2, [x0, #32]
    mov sp, x2
    mov x0, x1
    br x30
// x0 a buffer, x1 how deep to go: 100 * longjmp's value + x1, by registers kept over the setjmp
owner:
    stp x19, x20, [sp, #-32]!
    str x30, [sp, #16]
    mov x19, x0
    mov x20, x1
    bl my_setjmp
    cbnz x0, 1f
    mov x0, x19
    mov x1, x20
    bl deep
1:  mov x8, #100
    madd x0, x0, x8, x20
    ldr x30, [sp, #16]
    ldp x19, x20, [sp], #32
    ret
deep:
    stp x19, x30, [sp, #-16]!
    mov x19, #77
    cbz x1, 1f
    sub x1, x1, #1
    bl deep
1:  mov x1, #9
    bl my_longjmp
    ldp x19, x30, [sp], #16
    ret
// a loop with a call
loop:
    stp x19, x30, [sp, #-16]!
    mov x19, #4
2:  bl clobbers
    subs x19, x19, #1
    b.ne 2b
    ldp x19, x30, [sp], #16
    ret
// the thread's state, and FRECPE under the host's MXCSR
state:
    mrs x0, tpidr_el0
    frecpe d0, d0
    ret
// a code address formed
code_address:
    adr x0, clobbers
    ret
