/*
 * win32_compat.h - funcoes POSIX que o MinGW nao fornece.
 * Incluido automaticamente pelo CMake (-include) apenas no Windows.
 * Nao inclui outros headers para nao interferir em _POSIX_C_SOURCE.
 */
#ifndef WIN32_COMPAT_H
#define WIN32_COMPAT_H

/* Versao reentrante de rand(): o estado fica em *semente; retorna 0..32767. */
static inline int rand_r(unsigned int *semente)
{
    *semente = *semente * 1103515245u + 12345u;
    return (int)((*semente >> 16) & 0x7fffu);
}

#endif /* WIN32_COMPAT_H */
