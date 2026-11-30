/* Incluído à força (/FI) em todo arquivo do jogo no build do Xbox 360 (cl do XDK, VS2010 PPC).
 * Traduz o que o código feito para o CodeWarrior espera, sem mudar os arquivos da decompilação.
 * Partes adaptadas de xenon/msvc/xe_prelude.h do port do Super Mario Sunshine para Xbox 360
 * (MIT, SoftwareAura LLC), que resolveu o mesmo compilador. */
#ifndef XE_PRELUDE_H
#define XE_PRELUDE_H

#define TARGET_XENON 1

#define _USE_MATH_DEFINES /* M_PI e afins no math.h do CRT */
#include <stddef.h>
#include <stdlib.h>
#include <malloc.h>
#include <math.h>
#include <float.h>
#include "ctype_api.h" /* __ctype_map do MSL (lido direto por dois arquivos do jogo) */
#include <string.h>
#include <stdarg.h>
#include <ppcintrinsics.h>

#ifndef __cplusplus
#define inline __inline /* o C do VS2010 é C89 */
#endif

/* Como no Sunshine 360: sem isso `#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__` vale 0 == 0. */
#define __ORDER_LITTLE_ENDIAN__ 1234
#define __ORDER_BIG_ENDIAN__ 4321
#define __BYTE_ORDER__ __ORDER_BIG_ENDIAN__

/* __declspec(weak) do CodeWarrior (declarações do SDK em os.h e afins): o cl do XDK não tem símbolo fraco.
 * Cada função tem uma definição só, então vira noinline, que não muda nada numa declaração.
 * `weak` só aparece no código do jogo dentro de __declspec e em comentários (conferido em 2026-11-26). */
#define weak noinline

/* Atributos do GCC/CodeWarrior (section, aligned em posição de sufixo): ignorados, como no Sunshine 360. */
#define __attribute__(x)

/* Tipo interno do CodeWarrior para va_list (nlPrint.h). */
typedef va_list __va_list;

#ifdef __cplusplus
#include <new>
/* new[] de posicionamento com o cabeçalho do CodeWarrior: o jogo reserva tamanho + 0x10, faz `new (buf) T[n]` e depois
 * libera `ptr - 0x10` (nlConfig.cpp, ParticleSystem.cpp, EffectsGroup.cpp). O CW grava 16 bytes (tamanho do elemento,
 * quantidade) no começo do bloco e devolve bloco + 16; o new[] do MSVC não, e a liberação caía 16 bytes antes do bloco
 * (o heap do jogo se perdia no destrutor do Config: boot17 no Xenia). Tools/stage.py reescreve só esse padrão. */
template <class T> inline T* xe_cw_new_array(void* buf, unsigned long n)
{
	size_t* h = (size_t*)buf;
	T* a = (T*)((char*)buf + 16);
	unsigned long i;
	h[0] = sizeof(T);
	h[1] = (size_t)n;
	for (i = 0; i < n; i++)
		new (a + i) T;
	return a;
}

/* Compound literals `(T){ a, b, ... }` (extensão C99 aceita pelo CW em C++): Tools/stage.py reescreve em
 * xe_cl<T>(a, b, ...), inicialização de agregado por função. Mesma solução do xe_prelude.h do Sunshine 360. */
/* `((unsigned long&)p)++` da decompilação (ponteiro usado como índice): Tools/stage.py reescreve em xe_punned_inc(p),
 * o mesmo incremento por atribuição, que o cl do XDK não perde (STR-24). */
template <class T> inline void xe_punned_inc(T*& p) { p = (T*)((unsigned long)p + 1); }
template <class T> inline void xe_punned_inc(T& v) { v = (T)((unsigned long)v + 1); }

template <class T> inline T xe_cl(void) { T t = {}; return t; }
template <class T, class A> inline T xe_cl(A a) { T t = { a }; return t; }
template <class T, class A, class B> inline T xe_cl(A a, B b) { T t = { a, b }; return t; }
template <class T, class A, class B, class C> inline T xe_cl(A a, B b, C c) { T t = { a, b, c }; return t; }
template <class T, class A, class B, class C, class D> inline T xe_cl(A a, B b, C c, D d) { T t = { a, b, c, d }; return t; }
#endif

/* Intrínsecos e constantes do CodeWarrior/MSL usados pelo jogo, nos equivalentes do XDK. */
#define __alloca _alloca
#define __memcpy memcpy
#define __fabsf fabsf
#define __fabs fabs
#define __cntlzw(x) ((unsigned int)_CountLeadingZeros((long)(x)))
#ifndef copysign
#define copysign _copysign
#endif
/* Constantes do MSL (tipo int, como em include/dolphin/math.h): o jogo lê os padrões de bits pelos objetos (`*(f32*)__float_max`, `*(f32*)&__float_nan`),
 * como no math.h do MSL. Definidos em Source/xenon/platform/xe_msl.c com os mesmos bits. */
#ifdef __cplusplus
extern "C" {
#endif
extern int __float_huge[];
extern int __float_nan[];
extern int __float_max[];
#ifdef __cplusplus
}
#endif
#undef HUGE_VALF
#define HUGE_VALF (*(float*)__float_huge)
#ifndef NAN
#define NAN (*(float*)__float_nan)
#endif
#ifndef INFINITY
#define INFINITY (*(float*)__float_huge)
#endif
/* fpclassify do MSL (valores de math.h do MSL: 1 NaN, 2 infinito, 3 zero, 4 normal, 5 subnormal). */
#define FP_NAN 1
#define FP_INFINITE 2
#define FP_ZERO 3
#define FP_NORMAL 4
#define FP_SUBNORMAL 5
static __inline int __fpclassifyf(float x)
{
	unsigned int u;
	memcpy(&u, &x, 4);
	if ((u & 0x7F800000u) == 0x7F800000u)
		return (u & 0x007FFFFFu) ? 1 : 2;
	if ((u & 0x7F800000u) == 0)
		return (u & 0x007FFFFFu) ? 5 : 3;
	return 4;
}

/* Bloco MEM1 do port (xe_os.cpp). O jogo reconhece ponteiros de MEM1 pelo byte alto 0x80 do mapa do GameCube
 * (glx_GetTex); aqui o MEM1 é um XPhysicalAlloc em outro endereço, então o teste vira "dentro do bloco". */
#ifdef __cplusplus
extern "C" {
#endif
extern unsigned xe_mem1_base;
extern unsigned xe_mem1_size;
#ifdef __cplusplus
}
#endif
static __inline int xe_in_mem1(unsigned long p, unsigned long n)
{
	return p >= xe_mem1_base && p - xe_mem1_base <= xe_mem1_size - n;
}

/* Largura da tela sobre o 4:3 do GameCube (sms_gx, Source/xenon/gx/str_gx_glue.cpp): 4/3 em 16:9, 1 em 4:3. Os
 * pontos do jogo que leem o widescreen anamórfico do GameCube (mIsWidescreen) seguem isto no Xenon (patch 54). */
#ifdef __cplusplus
extern "C" float GXPC_GetWidescreen(void);
#else
float GXPC_GetWidescreen(void);
#endif
#define XE_WIDESCREEN() (GXPC_GetWidescreen() > 1.0f)

/* O CRT do XDK não tem getenv: Source/xenon/platform/xe_env.cpp lê KEY=VALUE de game:\strikers_env.txt
 * (diagnósticos; sem o arquivo toda chave fica no padrão), como o lm_env.txt do LuigisMansion-X360. */
#ifdef __cplusplus
extern "C" char* getenv(const char* name);
#else
char* getenv(const char* name);
#endif

#endif
