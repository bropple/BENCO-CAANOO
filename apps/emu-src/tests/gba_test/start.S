@ GBA ROM header and start-up (ARM). The header's logo is left blank: the
@ emulator boots straight into the game ("game" boot mode, no BIOS check).
    .section .text.start, "ax"
    .arm
    .global _start
_start:
    b       reset
    .fill   156, 1, 0               @ logo (blank)
    .ascii  "CAANOOTEST  "          @ title, 12 bytes
    .ascii  "CTST"                  @ game code
    .ascii  "00"                    @ maker
    .byte   0x96, 0, 0              @ fixed value, unit, device
    .fill   7, 1, 0
    .byte   0                       @ version
    .byte   0                       @ header checksum (filled by mkrom.py)
    .fill   2, 1, 0
reset:
    mov     r0, #0x12               @ IRQ mode stack
    msr     cpsr_c, r0
    ldr     sp, =0x03007fa0
    mov     r0, #0x1f               @ system mode stack
    msr     cpsr_c, r0
    ldr     sp, =0x03007f00
    ldr     r0, =game_main
    bx      r0
    .pool
