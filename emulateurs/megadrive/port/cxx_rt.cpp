/* MD.XOA: what C++ code needs at run time on the console (built without exceptions nor run-time types), after
 * N64.XOA's: new and delete on the C library's memory, a pure virtual call stopped, static objects never destroyed
 * (the program ends with the game), function-local statics (one thread). On the PC the PC's own library has these.
 * Written for XenonOS, GPL-2.0. */
#if defined(__powerpc__)
#include <stdlib.h>
#include <new>
#include "port.h"

static void *new_of(size_t bytes) {
    void *p = malloc(bytes ? bytes : 1);
    if (!p) video_fatal("PLUS DE MEMOIRE (NEW)");
    return p;
}
void *operator new(size_t bytes) { return new_of(bytes); }
void *operator new[](size_t bytes) { return new_of(bytes); }
void operator delete(void *p) noexcept { free(p); }
void operator delete[](void *p) noexcept { free(p); }
void operator delete(void *p, size_t) noexcept { free(p); }
void operator delete[](void *p, size_t) noexcept { free(p); }

extern "C" {
void *__dso_handle = 0;
void __cxa_pure_virtual(void) { video_fatal("APPEL VIRTUEL PUR"); }
int __cxa_atexit(void (*destructor)(void *), void *object, void *dso) {
    (void)destructor;
    (void)object;
    (void)dso;
    return 0;
}
int __cxa_guard_acquire(long long *guard) { return !*(char *)guard; }
void __cxa_guard_release(long long *guard) { *(char *)guard = 1; }
void __cxa_guard_abort(long long *guard) { (void)guard; }
}
#endif
