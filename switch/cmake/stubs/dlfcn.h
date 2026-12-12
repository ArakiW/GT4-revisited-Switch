// A stub for newlib, which has no dynamic loader interface (the Switch's programs are
// linked statically, and libnx loads its own modules through its own service calls).
//
// The only thing the engine really asks for is dladdr, to name the module a crashed
// thread was in; there is no module to name, so it reports that it found nothing.

#pragma once

#include <stddef.h>

#define RTLD_LAZY 0x0001
#define RTLD_NOW 0x0002
#define RTLD_LOCAL 0x0000
#define RTLD_GLOBAL 0x0100
#define RTLD_NODELETE 0x1000
#define RTLD_NOLOAD 0x0004
#define RTLD_DEFAULT ((void*)0)

typedef struct Dl_info {
    const char* dli_fname;
    void* dli_fbase;
    const char* dli_sname;
    void* dli_saddr;
} Dl_info;

static inline void* dlopen(const char* path, int flags) {
    (void)path;
    (void)flags;
    return (void*)0; // there is no dynamic loader to ask
}

static inline void* dlsym(void* handle, const char* name) {
    (void)handle;
    (void)name;
    return (void*)0;
}

static inline int dlclose(void* handle) {
    (void)handle;
    return -1;
}

static inline int dladdr(const void* addr, Dl_info* info) {
    (void)addr;
    if (info) {
        info->dli_fname = 0;
        info->dli_fbase = 0;
        info->dli_sname = 0;
        info->dli_saddr = 0;
    }
    return 0; // not found: there are no modules to name
}
