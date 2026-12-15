/* GCC's __sync_* atomic functions for ARMv5 programs built with arm-none-eabi-gcc.
 *
 * ARMv5 has no LDREX/STREX, so GCC turns __sync_fetch_and_add() and friends into
 * calls to library functions. A Linux toolchain's libgcc has them (linux-atomic.c),
 * built on the kernel's "kuser" helpers; the bare-metal libgcc we link has not
 * (found 2026-12-13: libretro-common's file code in PrBoom uses them). These do
 * what linux-atomic.c does: loop on the kernel's compare-and-swap helper at
 * 0xffff0fc0, which the Caanoo's kernel has (kuser helper version 3, DESIGN_RULES).
 * Only 4-byte operations; mcc links libsync.a, so only programs that use them
 * carry them.
 */
typedef int kuser_cmpxchg_t(int oldval, int newval, volatile int *ptr);  /* 0: stored */
typedef void kuser_barrier_t(void);
#define kuser_cmpxchg (*(kuser_cmpxchg_t *)0xffff0fc0)
#define kuser_barrier (*(kuser_barrier_t *)0xffff0fa0)

#define OP(name, expr)                                                         \
    unsigned int __sync_fetch_and_##name##_4(volatile void *p, unsigned int v)  \
    {                                                                          \
        volatile int *ptr = p;                                                 \
        unsigned int old;                                                      \
        do old = (unsigned int)*ptr;                                           \
        while (kuser_cmpxchg((int)old, (int)(expr), ptr));                     \
        return old;                                                            \
    }                                                                          \
    unsigned int __sync_##name##_and_fetch_4(volatile void *p, unsigned int v)  \
    {                                                                          \
        volatile int *ptr = p;                                                 \
        unsigned int old, nw;                                                  \
        do old = (unsigned int)*ptr, nw = (expr);                              \
        while (kuser_cmpxchg((int)old, (int)nw, ptr));                         \
        return nw;                                                             \
    }
OP(add, old + v)
OP(sub, old - v)
OP(or, old | v)
OP(and, old & v)
OP(xor, old ^ v)
OP(nand, ~(old & v))

unsigned int __sync_val_compare_and_swap_4(volatile void *p, unsigned int oldval, unsigned int newval)
{
    volatile int *ptr = p;
    for (;;) {
        unsigned int cur = (unsigned int)*ptr;
        if (cur != oldval) return cur;
        if (!kuser_cmpxchg((int)oldval, (int)newval, ptr)) return oldval;
    }
}

_Bool __sync_bool_compare_and_swap_4(volatile void *p, unsigned int oldval, unsigned int newval)
{
    return __sync_val_compare_and_swap_4(p, oldval, newval) == oldval;
}

unsigned int __sync_lock_test_and_set_4(volatile void *p, unsigned int v)
{
    volatile int *ptr = p;
    unsigned int old;
    do old = (unsigned int)*ptr;
    while (kuser_cmpxchg((int)old, (int)v, ptr));
    return old;
}

void __sync_lock_release_4(volatile void *p)
{
    kuser_barrier();
    *(volatile int *)p = 0;
}

void __sync_synchronize(void)
{
    kuser_barrier();
}
