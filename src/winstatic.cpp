// The static Windows build links MSYS2's static libraries, compiled against
// its headers and C runtime, with Arch's MinGW. What that leaves open:
//
//  - memset_explicit (C23): MSYS2's newer mingw-w64 C runtime has it, the
//    compiler's does not; gnutls calls it to wipe secrets
//  - gnutls_malloc / gnutls_free: gnutls.h declares these variables
//    dllimport for everyone but gnutls itself, so code using them (libquic)
//    reads them through __imp_ pointers that only a DLL's import library
//    has; here they point at the variables linked in
#include <cstddef>

extern "C" {

void *memset_explicit(void *s, int c, std::size_t n)
{
    // volatile: kept even when the memory is not read afterwards
    volatile unsigned char *p = static_cast<volatile unsigned char *>(s);
    while (n--)
        *p++ = static_cast<unsigned char>(c);
    return s;
}

extern void *gnutls_malloc;
extern void *gnutls_free;
void *__imp_gnutls_malloc = &gnutls_malloc;
void *__imp_gnutls_free = &gnutls_free;
}
