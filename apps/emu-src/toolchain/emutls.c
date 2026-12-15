/* Thread-local variables (__thread) for programs built with arm-none-eabi-gcc.
 *
 * That compiler is built --disable-tls, so it compiles __thread variables as
 * "emulated TLS": every access calls __emutls_get_address(). Its own libgcc
 * version assumes one thread and gives every thread the same copy (found
 * 2026-12-12: a thread's write showed up in main's copy). This one keeps a
 * copy per thread, using musl's pthread keys. mcc links it ahead of libgcc.
 */
#include <pthread.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

struct __emutls_object {
    size_t size, align;
    union { uintptr_t offset; void *ptr; } loc;   /* offset: index + 1, 0 until first use */
    void *templ;                                  /* initial value, or NULL for zeros */
};

struct table { size_t n; void *slot[]; };

static pthread_key_t key;
static pthread_once_t once = PTHREAD_ONCE_INIT;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static uintptr_t next_index;

static void free_table(void *p)
{
    struct table *t = p;
    for (size_t i = 0; i < t->n; i++)
        if (t->slot[i]) free(((void **)t->slot[i])[-1]);
    free(t);
}

static void make_key(void) { pthread_key_create(&key, free_table); }

static void *new_copy(struct __emutls_object *obj)
{
    size_t align = obj->align < sizeof(void *) ? sizeof(void *) : obj->align;
    char *raw = malloc(obj->size + align + sizeof(void *));
    if (!raw) abort();
    void **p = (void **)(((uintptr_t)raw + sizeof(void *) + align - 1) & ~(uintptr_t)(align - 1));
    p[-1] = raw;                                  /* what free_table gives back */
    if (obj->templ) memcpy(p, obj->templ, obj->size);
    else memset(p, 0, obj->size);
    return p;
}

/* GCC declares these as built-ins taking void *: match that, then use our type. */
void *__emutls_get_address(void *vobj)
{
    struct __emutls_object *obj = vobj;
    /* plain loads and stores: the ARM926 is one in-order core, and ARMv5 has no
       atomic instructions for __atomic to use */
    uintptr_t index = *(volatile uintptr_t *)&obj->loc.offset;
    if (!index) {
        pthread_once(&once, make_key);
        pthread_mutex_lock(&lock);
        index = obj->loc.offset;
        if (!index) {
            index = ++next_index;
            *(volatile uintptr_t *)&obj->loc.offset = index;
        }
        pthread_mutex_unlock(&lock);
    }
    struct table *t = pthread_getspecific(key);
    if (!t || t->n < index) {
        size_t n = index + 16;
        struct table *bigger = realloc(t, sizeof *t + n * sizeof(void *));
        if (!bigger) abort();
        memset(&bigger->slot[t ? t->n : 0], 0, (n - (t ? t->n : 0)) * sizeof(void *));
        bigger->n = n;
        t = bigger;
        pthread_setspecific(key, t);
    }
    void *p = t->slot[index - 1];
    if (!p) p = t->slot[index - 1] = new_copy(obj);
    return p;
}

void __emutls_register_common(void *vobj, size_t size, size_t align, void *templ)
{
    struct __emutls_object *obj = vobj;
    if (obj->size < size) {
        obj->size = size;
        obj->templ = NULL;
    }
    if (obj->align < align) obj->align = align;
    if (templ && size == obj->size) obj->templ = templ;
}
