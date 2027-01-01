// WOTW-NX harness process entry for qemu-aarch64 user mode (static, non-PIE).
    .section .text._start, "ax", %progbits
    .global _start
    .type _start, %function
_start:
    mov     x29, #0
    mov     x30, #0
    mov     x0, sp              // [argc, argv..., 0, envp..., 0, auxv...]
    bl      harness_entry
1:  b       1b

    // Thread trampoline used by the harness clone(): new stack holds {fn, arg}.
    .global harness_thread_trampoline
    .type harness_thread_trampoline, %function
harness_thread_trampoline:
    ldp     x1, x0, [sp], #16   // x1 = fn, x0 = arg
    mov     x29, #0
    mov     x30, #0
    blr     x1
    mov     x8, #93             // exit (thread only)
    mov     x0, #0
    svc     #0
2:  b       2b

    // long harness_clone(flags, stack, ptid, tls, ctid): returns tid in parent.
    // The child continues at harness_thread_trampoline with the prepared stack.
    .global harness_clone
    .type harness_clone, %function
harness_clone:
    mov     x8, #220
    svc     #0
    cbz     x0, 3f
    ret
3:  b       harness_thread_trampoline
