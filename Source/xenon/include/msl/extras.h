/* Xenon: extras.h do MSL (strcmpi, strnicmp) sobre o CRT do XDK. */
#pragma once
#include <string.h>
#ifndef strcmpi
#define strcmpi _stricmp
#endif
#ifndef strnicmp
#define strnicmp _strnicmp
#endif

