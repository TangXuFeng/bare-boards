.section .text.start
.globl _start
.type _start, @function

_start:
    csrw mie, zero
    csrw mstatus, zero
    la   t0, trap_spin
    csrw mtvec, t0

.option push
.option norelax
    la   gp, __global_pointer$
.option pop
    la   sp, _stack_top


    call c_entry

trap_spin:
    wfi
    j    trap_spin
