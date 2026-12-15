@ The program's entry for the Caanoo's own C library (glibc 2.7), as glibc's ARM
@ start.S: __libc_start_main(main, argc, argv, init, fini, rtld_fini, stack_end).
@ Our usual toolchain (toolchain/mcc) links musl statically; this program is
@ linked against the firmware's shared libraries instead (build.sh), because
@ GPH's OpenGL ES library only loads into a glibc program.
    .text
    .globl _start
    .type _start, %function
_start:
    mov fp, #0
    mov lr, #0
    ldr a2, [sp], #4            @ argc
    mov a3, sp                  @ argv
    str a3, [sp, #-4]!          @ stack_end
    str a1, [sp, #-4]!          @ rtld_fini, from the loader
    mov ip, #0
    str ip, [sp, #-4]!          @ fini: none
    ldr a1, =main
    mov a4, #0                  @ init: none
    bl __libc_start_main
    bl abort
    .size _start, . - _start
    .section .note.GNU-stack, "", %progbits
