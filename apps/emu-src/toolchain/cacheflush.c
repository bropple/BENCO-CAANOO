/* Instruction-cache flush for programs that write code and run it (recompilers).
 *
 * arm-none-eabi-gcc compiles __builtin___clear_cache() to nothing: on a bare-metal
 * target it has no flush to call. On the Caanoo's ARM926 the CPU then runs the old
 * code (System Test, 2026-12-12: rewritten code still returned its old value; qemu
 * has no caches and passed). GCC also treats a direct call to __clear_cache() as
 * that same built-in and deletes it (found the same day: no call in the machine
 * code). So mcc maps both names to caanoo_clear_cache(), Linux's ARM cacheflush
 * call (0x0f0002: start, end, flags 0). __clear_cache is kept as a symbol too,
 * for anything that reaches it some other way (assembly).
 */
void caanoo_clear_cache(void *start, void *end)
{
    register long r0 __asm__("r0") = (long)start;
    register long r1 __asm__("r1") = (long)end;
    register long r2 __asm__("r2") = 0;
    register long r7 __asm__("r7") = 0x0f0002;
    __asm__ volatile("svc 0" : "+r"(r0) : "r"(r1), "r"(r2), "r"(r7) : "memory");
}

__asm__(".global __clear_cache\n.set __clear_cache, caanoo_clear_cache");
