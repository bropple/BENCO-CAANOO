// The little of the C++ library a header-only C++ core needs (mcxx with MCXX_STL=1:
// libstdc++'s headers, musl underneath, no libstdc++). Compile it with the same
// mcxx and link it with mcc. No exceptions in these programs: where libstdc++
// would throw, the program says why and stops.
#include <cstdio>
#include <cstdlib>
#include <new>
#include <string>

extern "C" int __cxa_atexit(void (*fn)(void *), void *obj, void *dso);

extern "C" {
void *__dso_handle = &__dso_handle;
// ARM EABI's form of __cxa_atexit (static objects' destructors), arguments swapped
int __aeabi_atexit(void *obj, void (*fn)(void *), void *dso) { return __cxa_atexit(fn, obj, dso); }
void __cxa_pure_virtual(void) { fputs("C++: pure virtual call\n", stderr); abort(); }
}

static void *alloc(std::size_t n)
{
    void *p = malloc(n ? n : 1);
    if (!p) { fprintf(stderr, "C++: out of memory (%u bytes)\n", (unsigned)n); abort(); }
    return p;
}
void *operator new(std::size_t n) { return alloc(n); }
void *operator new[](std::size_t n) { return alloc(n); }
void *operator new(std::size_t n, const std::nothrow_t &) noexcept { return malloc(n ? n : 1); }
void *operator new[](std::size_t n, const std::nothrow_t &) noexcept { return malloc(n ? n : 1); }
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, std::size_t) noexcept { free(p); }
void operator delete[](void *p, std::size_t) noexcept { free(p); }

namespace std {
[[noreturn]] static void fail(const char *what, const char *s)
{
    fprintf(stderr, "C++: %s: %s\n", what, s ? s : "");
    abort();
}
void __throw_length_error(const char *s) { fail("length error", s); }
void __throw_logic_error(const char *s) { fail("logic error", s); }
void __throw_out_of_range(const char *s) { fail("out of range", s); }
void __throw_out_of_range_fmt(const char *s, ...) { fail("out of range", s); }
void __throw_invalid_argument(const char *s) { fail("invalid argument", s); }
void __throw_bad_alloc() { fail("bad alloc", ""); }
void __throw_bad_array_new_length() { fail("bad array new length", ""); }
void __throw_bad_function_call() { fail("bad function call", ""); }

// libstdc++ declares std::string's members "extern template" and keeps them in
// the library: made here from the same headers instead
template class __cxx11::basic_string<char>;
}
