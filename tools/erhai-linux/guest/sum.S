// This freestanding guest has no stack, shared memory or physical devices.
// Return the sum of 1..N via one emulated 32-bit store.
.text
.global _start
_start:
    mov x1, #0x09000000
    mov w2, #0
    ldr w3, .Llimit
1:  add w2, w2, w3
    subs w3, w3, #1
    b.ne 1b
    str w2, [x1]
2:  wfi
    b 2b
// Parcel::populate sets the last word before lending memory.
.Llimit: .word 100
