/* Included into everything mcc and mcxx compile: the real instruction-cache flush
   (cacheflush.c), which __builtin___clear_cache and __clear_cache are mapped to. */
#ifndef __ASSEMBLER__
#ifdef __cplusplus
extern "C"
#endif
void caanoo_clear_cache(void *start, void *end);
#endif
