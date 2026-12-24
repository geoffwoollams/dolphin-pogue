/* The first instructions, with a stack (the console has none yet for a game's program); the apploader has its caller's */
    .section .start, "ax"
    .globl start
start:
#if OWN_STACK
    lis 1, 0x8050
    li 0, 0
    stwu 0, -16(1)
#endif
    b _start
