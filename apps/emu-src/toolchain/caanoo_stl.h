/* Included first by mcxx with MCXX_STL=1. arm-none-eabi-gcc's libstdc++ headers
   were built for newlib: its <bits/ctype_base.h> names newlib's character-class
   bits, which musl's <ctype.h> doesn't have. The values are newlib's. Only the
   headers compile with them; a program using C++ locales or streams would need
   libstdc++ itself, which we don't link (cxxrt.cpp has the little we use). */
#ifndef CAANOO_STL_H
#define CAANOO_STL_H
#ifdef __cplusplus
#define _U 01
#define _L 02
#define _N 04
#define _S 010
#define _P 020
#define _C 040
#define _X 0100
#define _B 0200
#endif
#endif
