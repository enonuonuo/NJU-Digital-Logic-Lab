    .section .text.entry
    .align 2
    .globl tcc_payload_entry
    .type tcc_payload_entry, @function
tcc_payload_entry:
    /* TinyCC needs more than the main program's 4 KiB BRAM stack.
       Preserve the caller's stack and use a dedicated 64 KiB DDR stack. */
    mv t1, sp
    mv t0, gp
    .option push
    .option norelax
    la gp, __global_pointer$
    la sp, tcc_payload_stack_top
    .option pop
    addi sp, sp, -32
    sw ra, 28(sp)
    sw t0, 24(sp)
    sw s0, 20(sp)
    sw t1, 16(sp)
    call tcc_payload_main
    lw ra, 28(sp)
    lw gp, 24(sp)
    lw s0, 20(sp)
    lw sp, 16(sp)
    ret
    .size tcc_payload_entry, .-tcc_payload_entry
