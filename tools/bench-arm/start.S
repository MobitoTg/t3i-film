    .section .text.start
    .global _start
_start:
    ldr sp, =0x00F00000        @ stack below the input at 16 MB
    bl  bench_main
1:  b   1b
