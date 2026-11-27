// run_engine(O x0, box x1, frame x2, which x3) -> w0: 2 visible (exit at the visible join), else w8 at the result
// compare (0x800a16e8 copy 1 / 0x800a10e8 copy 2); 0xdead: an unexpected exit.
.text
.global run_engine
.p2align 2
run_engine:
  stp x29, x30, [sp, #-0x60]!
  stp x19, x20, [sp, #0x10]
  stp x21, x22, [sp, #0x20]
  stp x23, x24, [sp, #0x30]
  stp x25, x26, [sp, #0x40]
  stp x27, x28, [sp, #0x50]
  stp d8, d9, [sp, #-0x40]!
  stp d10, d11, [sp, #0x10]
  stp d12, d13, [sp, #0x20]
  stp d14, d15, [sp, #0x30]
  adrp x9, saved_sp
  mov x10, sp
  str x10, [x9, :lo12:saved_sp]
  mov sp, x2
  add x29, x2, #0xa00
  mov x21, x0
  mov x20, x1
  fmov s9, #0.5
  fmov s8, #1.0
  mov x22, #0x1111
  mov x23, #0x2222
  mov x24, #0x3333
  mov x25, #0x4444
  mov x26, #0x5555
  mov x27, #0x6666
  mov x28, #0x7777
  cbnz x3, 1f
  b L_800a0980
1:
  b L_800a0a7c
X_800a0a30:
X_800a0a40:
  mov w0, #2
  b done
X_800a16e8:
X_800a10e8:
  mov w0, w8
  b done
X_80029240:
X_8002a5f0:
X_8008f840:
X_8009fa10:
X_8009fc74:
X_800a1a6c:
X_800a2d88:
  mov w0, #0xdead
done:
  adrp x9, saved_sp
  ldr x10, [x9, :lo12:saved_sp]
  mov sp, x10
  ldp d10, d11, [sp, #0x10]
  ldp d12, d13, [sp, #0x20]
  ldp d14, d15, [sp, #0x30]
  ldp d8, d9, [sp], #0x40
  ldp x19, x20, [sp, #0x10]
  ldp x21, x22, [sp, #0x20]
  ldp x23, x24, [sp, #0x30]
  ldp x25, x26, [sp, #0x40]
  ldp x27, x28, [sp, #0x50]
  ldp x29, x30, [sp], #0x60
  ret
.bss
.p2align 3
saved_sp: .quad 0
