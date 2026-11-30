/* Xenon: tabela de classes de caractere do MSL, que dois arquivos do jogo leem direto (simpleparser.cpp,
 * world.cpp). Bits iguais aos do MSL; a tabela fica em Source/xenon/platform/xe_msl.c. */
#pragma once
#include <ctype.h>
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned char __ctype_map[256];
#ifdef __cplusplus
}
#endif
#define __control_char 0x01
#define __motion_char 0x02
#define __space_char 0x04
#define __punctuation 0x08
#define __digit 0x10
#define __hex_digit 0x20
#define __lower_case 0x40
#define __upper_case 0x80
#define __letter (__lower_case | __upper_case)
#define __alphanumeric (__letter | __digit)
#define __graphic (__alphanumeric | __punctuation)
#define __printable (__graphic | __space_char)
#define __whitespace (__motion_char | __space_char)
#define __control (__motion_char | __control_char)
